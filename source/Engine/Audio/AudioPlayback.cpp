#include <Engine/Audio/AudioManager.h>
#include <Engine/Audio/AudioPlayback.h>
#include <Engine/Diagnostics/Log.h>

AudioPlayback::AudioPlayback(SDL_AudioSpec format,
	size_t requiredSamples,
	size_t audioBytesPerSample,
	size_t deviceBytesPerSample) {
	Format = format;
	RequiredSamples = requiredSamples;
	BytesPerSample = audioBytesPerSample;
	DeviceBytesPerSample = deviceBytesPerSample;

	// Create sample buffers
	Buffer = (Uint8*)Memory::TrackedMalloc(
		"Playback::Buffer", requiredSamples * deviceBytesPerSample);
	UnconvertedSampleBuffer = (Uint8*)Memory::TrackedMalloc(
		"Playback::UnconvertedSampleBuffer", requiredSamples * audioBytesPerSample);

	// Create sound conversion stream
	CreateConversionStream(format);
}

bool AudioPlayback::IsSameFormat(SDL_AudioSpec format) {
	return format.format == Format.format && format.channels == Format.channels &&
		format.freq == Format.freq;
}

void AudioPlayback::SetSoundData(SoundFormat* soundData) {
	if (!SoundData) {
		SoundData = new SoundFormat;
		OwnsSoundData = true;
	}

	if (soundData) {
		soundData->CopySamples(SoundData);
	}
	else {
		SoundData->Samples.clear();
		SoundData->Samples.shrink_to_fit();
	}

	// FIXME: Shouldn't this be SeekSample(0)?
	SoundData->SampleIndex = 0;
}

void AudioPlayback::Change(SDL_AudioSpec format,
	size_t requiredSamples,
	size_t audioBytesPerSample,
	size_t deviceBytesPerSample) {
	bool formatChanged = !IsSameFormat(format);

	size_t bufSize = requiredSamples * deviceBytesPerSample;
	if (bufSize > RequiredSamples * DeviceBytesPerSample) {
		Buffer = (Uint8*)Memory::Realloc(Buffer, bufSize);
	}

	bufSize = requiredSamples * audioBytesPerSample;
	if (bufSize > RequiredSamples * BytesPerSample) {
		UnconvertedSampleBuffer = (Uint8*)Memory::Realloc(UnconvertedSampleBuffer, bufSize);
	}

	Format = format;
	RequiredSamples = requiredSamples;
	BytesPerSample = audioBytesPerSample;
	DeviceBytesPerSample = deviceBytesPerSample;

	if (formatChanged) {
		if (ConversionStream) {
			SDL_FreeAudioStream(ConversionStream);
		}
		CreateConversionStream(format);
	}
}

void AudioPlayback::CreateConversionStream(SDL_AudioSpec format) {
	ConversionStream = SDL_NewAudioStream(Format.format,
		Format.channels,
		Format.freq,
		AudioManager::DeviceFormat.format,
		AudioManager::DeviceFormat.channels,
		AudioManager::DeviceFormat.freq);
	if (ConversionStream == NULL) {
		Log::Print(
			Log::LOG_ERROR, "Conversion stream failed to create: %s", SDL_GetError());
		Log::Print(Log::LOG_INFO, "Source Format:");
		Log::Print(Log::LOG_INFO, "Format:   %04X", Format.format);
		Log::Print(Log::LOG_INFO, "Channels: %d", Format.channels);
		Log::Print(Log::LOG_INFO, "Freq:     %d", Format.freq);
		Log::Print(Log::LOG_INFO, "Device Format:");
		Log::Print(Log::LOG_INFO, "Format:   %04X", AudioManager::DeviceFormat.format);
		Log::Print(Log::LOG_INFO, "Channels: %d", AudioManager::DeviceFormat.channels);
		Log::Print(Log::LOG_INFO, "Freq:     %d", AudioManager::DeviceFormat.freq);
	}
}

void AudioPlayback::Dispose() {
	if (Buffer) {
		Memory::Free(Buffer);
		Buffer = NULL;
	}
	if (UnconvertedSampleBuffer) {
		Memory::Free(UnconvertedSampleBuffer);
		UnconvertedSampleBuffer = NULL;
	}
	if (ConversionStream) {
		SDL_FreeAudioStream(ConversionStream);
		ConversionStream = NULL;
	}

	if (SoundData) {
		if (OwnsSoundData) {
			SoundData->Dispose();
			delete SoundData;
		}
		SoundData = NULL;
	}
}

int AudioPlayback::RequestSamples(AudioChannel* channel, int samples, bool loop, int sampleToLoopTo) {
	if (!SoundData) {
		return REQUEST_ERROR;
	}

	// If the format is the same, no need to convert.
	if (Format.freq == AudioManager::DeviceFormat.freq &&
		Format.format == AudioManager::DeviceFormat.format &&
		Format.channels == AudioManager::DeviceFormat.channels) {

		// Fill 'samples' worth of sample data.
		while (BufferedSamples < (unsigned)samples) {
			Uint8* buffer = Buffer + (BufferedSamples * AudioManager::BytesPerSample);
			int remaining = samples - BufferedSamples;

			// If GetSamples returns zero, usually simply because there are no more samples, then
			// return REQUEST_EOF if 'loop' is false; otherwise, seek to 'sampleToLoopTo' and
			// try again. If for some reason GetSamples returns zero again, handle that too.
			int numSamples = SoundData->GetSamples(buffer, remaining, LoopIndex);
			if (numSamples == 0 && loop) {
				numSamples = HandleLoop(buffer, remaining, sampleToLoopTo);
				if (numSamples == REQUEST_FORMAT_CHANGED) {
					return REQUEST_FORMAT_CHANGED;
				}
			}

			if (numSamples == 0) {
				if (BufferedSamples == 0) {
					// This never obtained any sample data, so return REQUEST_EOF.
					return REQUEST_EOF;
				}
				else {
					// If some sample data was obtained, then break.
					break;
				}
			}

			BufferedSamples += numSamples;
		}

		return BufferedSamples * SoundData->SampleSize;
	}

	if (!ConversionStream) {
		return REQUEST_ERROR;
	}

	int samplesRequestedInBytes = AudioManager::BytesPerSample * samples;

	int availableBytes = SDL_AudioStreamAvailable(ConversionStream);
	while (availableBytes < samplesRequestedInBytes) {
		// Load extra samples if we have none
		int numSamples = SoundData->GetSamples(UnconvertedSampleBuffer,
			samples * AUDIO_FIRST_LOAD_SAMPLE_BOOST,
			LoopIndex);
		if (numSamples == 0 && loop) {
			numSamples = HandleLoop(UnconvertedSampleBuffer, samples, sampleToLoopTo);
		}

		if (numSamples == 0) {
			if (availableBytes == 0) {
				return REQUEST_EOF;
			}
			else {
				goto CONVERT;
			}
		}

		int result = SDL_AudioStreamPut(
			ConversionStream, UnconvertedSampleBuffer, numSamples * BytesPerSample);
		if (result == -1) {
			Log::Print(Log::LOG_ERROR,
				"Failed to put samples in conversion stream: %s",
				SDL_GetError());
			return REQUEST_ERROR;
		}

		availableBytes = SDL_AudioStreamAvailable(ConversionStream);
	}

CONVERT:
	int receivedBytes = SDL_AudioStreamGet(ConversionStream, Buffer, samplesRequestedInBytes);
	if (receivedBytes == -1) {
		Log::Print(Log::LOG_ERROR, "Failed to get converted samples: %s", SDL_GetError());
		return REQUEST_ERROR;
	}
	// Wait for data if we got none
	if (receivedBytes == 0) {
		return REQUEST_CONVERTING;
	}

	BufferedSamples = receivedBytes / AudioManager::BytesPerSample;

	return receivedBytes;
}

int AudioPlayback::HandleLoop(Uint8* buffer, int samples, int sampleToLoopTo) {
	SDL_AudioSpec currentFormat = Format;

	if (!IsSameFormat(currentFormat)) {
		return REQUEST_FORMAT_CHANGED;
	}

	SoundData->SeekSample(sampleToLoopTo);

	return SoundData->GetSamples(buffer, samples, LoopIndex);
}

void AudioPlayback::Seek(int samples) {
	if (!SoundData) {
		return;
	}

	SoundData->SeekSample(samples);
}

AudioPlayback::~AudioPlayback() {
	Dispose();
}

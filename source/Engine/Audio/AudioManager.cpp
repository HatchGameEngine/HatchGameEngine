#include <Engine/Audio/AudioManager.h>
#include <Engine/Audio/AudioPlayback.h>
#include <Engine/Diagnostics/Log.h>
#include <Engine/Diagnostics/Memory.h>
#include <Engine/ResourceTypes/SoundFormats/SoundFormat.h>

SDL_AudioDeviceID AudioManager::Device;
SDL_AudioSpec AudioManager::DeviceFormat;
bool AudioManager::AudioEnabled = false;
bool AudioManager::Interrupted = false;

Uint8 AudioManager::BytesPerSample;
Uint8* AudioManager::MixBuffer;
size_t AudioManager::MixBufferSize;

std::deque<AudioChannel*> AudioManager::MusicStack;
std::vector<AudioChannel> AudioManager::SoundArray;
int AudioManager::SoundArrayLength = 512;

float AudioManager::MasterVolume = 1.0f;
float AudioManager::MusicVolume = 1.0f;
float AudioManager::SoundVolume = 1.0f;

float AudioManager::LowPassFilter = 0.0f;

Uint8* AudioManager::AudioQueue = NULL;
size_t AudioManager::AudioQueueSize = 0;
size_t AudioManager::AudioQueueMaxSize = 0;

enum {
	FILTER_TYPE_LOW_PASS,
	FILTER_TYPE_HIGH_PASS,
};
double a0 = 0.0;
double a1 = 0.0;
double a2 = 0.0;
double b1 = 0.0;
double b2 = 0.0;
double mQuality = 1.0;
double mGain = 1.0;
double mNormalizedFreq = 1.0 / 64.0; // Good for low pass
int mFilterType = FILTER_TYPE_LOW_PASS;
// double mNormalizedFreq = 1.0 / 8.0;
// int    mFilterType = FILTER_TYPE_HIGH_PASS;
Sint16 mZx[2 * 2]; // 2 per channel
Sint16 mZy[2 * 2]; // 2 per channel
float mZxF[2 * 2]; // 2 per channel
float mZyF[2 * 2]; // 2 per channel

void AudioManager::CalculateCoeffs() {
	double theta = 2.0 * M_PI * mNormalizedFreq; // normalized frequency has been
	// precalculated as fc/fs
	double d = 0.5 * (1.0 / mQuality) * sin(theta);
	double beta = 0.5 * ((1.0 - d) / (1.0 + d));
	double gamma = (0.5 + beta) * cos(theta);

	mZx[0] = 0;
	mZx[1] = 0;
	mZy[0] = 0;
	mZy[1] = 0;

	mZxF[0] = 0;
	mZxF[1] = 0;
	mZyF[0] = 0;
	mZyF[1] = 0;

	if (mFilterType == FILTER_TYPE_LOW_PASS) {
		a0 = 0.5 * (0.5 + beta - gamma);
		a1 = 0.5 + beta - gamma;
	}
	else {
		a0 = 0.5 * (0.5 + beta + gamma);
		a1 = -(0.5 + beta + gamma);
	}

	a2 = a0;
	b1 = -2.0 * gamma;
	b2 = 2.0 * beta;
}
Sint16 AudioManager::ProcessSample(Sint16 inSample, int channel) {
	Sint16 outSample;
	int idx0 = 2 * channel;
	int idx1 = idx0 + 1;

	outSample = (Sint16)((a0 * inSample) + (a1 * mZx[idx0]) + (a2 * mZx[idx1]) -
		(b1 * mZy[idx0]) - (b2 * mZy[idx1]));

	// if (outSample > 0x3FFF)
	//     outSample = 0x3FFF;
	// if (outSample < -0x3FFF)
	//     outSample = -0x3FFF;

	mZx[idx1] = mZx[idx0];
	mZx[idx0] = inSample;
	mZy[idx1] = mZy[idx0];
	mZy[idx0] = outSample;

	return (Sint16)(inSample * (1.0 - AudioManager::LowPassFilter) +
		outSample * mGain * AudioManager::LowPassFilter);
}
float AudioManager::ProcessSampleFloat(float inSample, int channel) {
	float outSample;
	int idx0 = 2 * channel;
	int idx1 = idx0 + 1;

	outSample = (float)((a0 * inSample) + (a1 * mZxF[idx0]) + (a2 * mZxF[idx1]) -
		(b1 * mZyF[idx0]) - (b2 * mZyF[idx1]));

	mZxF[idx1] = mZxF[idx0];
	mZxF[idx0] = inSample;
	mZyF[idx1] = mZyF[idx0];
	mZyF[idx0] = outSample;

	return (float)(inSample * (1.0 - AudioManager::LowPassFilter) +
		outSample * mGain * AudioManager::LowPassFilter);
}

void AudioManager::Init() {
	CalculateCoeffs();

	SoundArray.resize(SoundArrayLength);
	for (int i = 0; i < SoundArrayLength; i++) {
		SoundArray[i].Paused = true;
	}

	SDL_AudioSpec Want;
	memset(&Want, 0, sizeof(Want));

	Want.freq = 44100;
	Want.format = AUDIO_S16SYS;
	Want.samples = 0x800;
	Want.channels = 2;
	Want.callback = AudioManager::AudioCallback;

	// Lower sample mix rate for weaker devices
	switch (Application::Platform) {
	case Platforms::Android:
		Want.samples = 0x200;
		break;
	default:
		break;
	}

	if (SDL_Init(SDL_INIT_AUDIO) < 0) {
		Log::Print(Log::LOG_INFO, "SDL_Init(SDL_INIT_AUDIO) failed with error: %s", SDL_GetError());
		return;
	}

	if (Application::Platform != Platforms::Android) {
		if (SDL_OpenAudio(&Want, &DeviceFormat) >= 0) {
			AudioEnabled = true;
			SDL_PauseAudio(0);
			Device = 1;
		}
		else {
			Log::Print(Log::LOG_ERROR, "Could not open audio device!");
		}
	}
	else {
		if ((Device = SDL_OpenAudioDevice(
			     NULL, 0, &Want, &DeviceFormat, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE))) {
			AudioEnabled = true;
			SDL_PauseAudioDevice(Device, 0);
		}
		else {
			Log::Print(Log::LOG_ERROR, "Could not open audio device!");
		}
	}

	Log::Print(Log::LOG_VERBOSE, "%s", "Audio Device:");
	Log::Print(Log::LOG_VERBOSE, "%s = %d", "Freq", DeviceFormat.freq);
	Log::Print(Log::LOG_VERBOSE,
		"%s = %s%d-bit%s",
		"Format",
		SDL_AUDIO_ISSIGNED(DeviceFormat.format) ? "signed " : "unsigned ",
		SDL_AUDIO_BITSIZE(DeviceFormat.format),
		SDL_AUDIO_ISFLOAT(DeviceFormat.format)               ? " (float)"
			: SDL_AUDIO_ISBIGENDIAN(DeviceFormat.format) ? " BE"
								     : " LE");
	Log::Print(Log::LOG_VERBOSE, "%s = %X", "Samples", DeviceFormat.samples);
	Log::Print(Log::LOG_VERBOSE, "%s = %X", "Channels", DeviceFormat.channels);

	BytesPerSample = ((DeviceFormat.format & 0xFF) >> 3) * DeviceFormat.channels;

	if (DeviceFormat.channels == 2) {
		MixBufferSize = DeviceFormat.samples;
		MixBuffer = (Uint8*)Memory::Malloc(MixBufferSize * BytesPerSample);
	}

	AudioQueueMaxSize = 0x1000;
	AudioQueueSize = 0;
	AudioQueue = (Uint8*)Memory::Calloc(8, AudioQueueMaxSize);
}

void AudioManager::ClampParams(float& pan, float& speed, float& volume) {
	if (pan < -1.0f) {
		pan = -1.0f;
	}
	else if (pan > 1.0f) {
		pan = 1.0f;
	}

	if (speed < 0.0f) {
		speed = 0.0f;
	}

	if (volume > 1.0f) {
		volume = 1.0f;
	}
	else if (volume < 0.0f) {
		volume = 0.0f;
	}
}

void AudioManager::SetSound(int channel, ISound* sound) {
	AudioManager::SetSound(channel, sound, false, 0, 0.0f, 1.0f, 1.0f, nullptr);
}
void AudioManager::SetSound(int channel,
	ISound* sound,
	bool loop,
	int loopPoint,
	float pan,
	float speed,
	float volume,
	void* origin) {
	AudioManager::Lock();

	AudioChannel* audio = &SoundArray[channel];

	audio->SetAudio(sound, loop, loopPoint, pan, speed, volume, origin);

	AudioManager::Unlock();
}
int AudioManager::PlaySound(ISound* music,
	bool loop,
	int loopPoint,
	float pan,
	float speed,
	float volume,
	void* origin) {
	for (int i = 0; i < SoundArrayLength; i++) {
		AudioChannel* audio = &SoundArray[i];
		if (!audio->Audio || audio->Stopped) {
			AudioManager::SetSound(
				i, music, loop, loopPoint, pan, speed, volume, origin);
			return i;
		}
	}

	return -1;
}

void AudioManager::PushMusic(ISound* music,
	double at,
	bool loop,
	Uint32 lp,
	float pan,
	float speed,
	float volume,
	double fadeInAfterFinished) {
	AudioManager::Lock();

	if (MusicStack.size() > 0 && fadeInAfterFinished > 0.0) {
		AudioChannel* front = MusicStack.front();

		// If there already is a fade out happening, don't interrupt it.
		if (!front->StopAfterFadeOut) {
			front->FadeEffect.Set(0.0f, 1.0f, fadeInAfterFinished);
		}
	}

	AudioManager::ClampParams(pan, speed, volume);

	AudioChannel* newms = new AudioChannel();
	newms->Audio = music;
	newms->Playback = music->CreatePlayer();
	newms->Loop = loop;
	newms->LoopPoint = lp;
	newms->Pan = pan;
	newms->Speed = speed;
	newms->Volume = volume;

	int start_sample = (int)std::ceil(at * music->Format.freq);

	newms->Playback->Seek(start_sample);
	if (newms->Playback->ConversionStream) {
		SDL_AudioStreamClear(newms->Playback->ConversionStream);
	}

	if (loop) {
		newms->Playback->LoopIndex = (Sint32)lp;
	}

	MusicStack.push_front(newms);

	AudioManager::Unlock();
}
void AudioManager::RefreshMusicPosition() {
	if (MusicStack.size() > 0) {
		MusicStack[0]->RefreshPosition();
	}
}
void AudioManager::RemoveMusic() {
	AudioManager::Lock();
	if (MusicStack.size() > 0) {
		delete MusicStack[0];
		MusicStack.pop_front();
	}
	RefreshMusicPosition();
	AudioManager::Unlock();
}
void AudioManager::RemoveMusic(ISound* music) {
	AudioManager::Lock();
	for (size_t i = 0; i < MusicStack.size(); i++) {
		if (MusicStack[i]->Audio == music) {
			delete MusicStack[i];
			MusicStack.erase(MusicStack.begin() + i);
			RefreshMusicPosition();
			i--;
		}
	}
	AudioManager::Unlock();
}
bool AudioManager::IsPlayingMusic() {
	bool isPlaying;

	AudioManager::Lock();
	isPlaying = MusicStack.size() > 0;
	AudioManager::Unlock();

	return isPlaying;
}
bool AudioManager::IsPlayingMusic(ISound* music) {
	bool isPlaying = false;

	AudioManager::Lock();
	for (size_t i = 0; i < MusicStack.size(); i++) {
		if (MusicStack[i]->Audio == music) {
			isPlaying = true;
			break;
		}
	}
	AudioManager::Unlock();

	return isPlaying;
}
void AudioManager::ClearMusic() {
	AudioManager::Lock();
	for (size_t i = 0; i < MusicStack.size(); i++) {
		delete MusicStack[i];
	}
	MusicStack.clear();
	AudioManager::Unlock();
}
void AudioManager::ClearSounds() {
	AudioManager::Lock();
	for (int i = 0; i < SoundArrayLength; i++) {
		SoundArray[i].Stopped = true;
		if (SoundArray[i].Playback) {
			delete SoundArray[i].Playback;
			SoundArray[i].Playback = NULL;
		}
	}
	AudioManager::Unlock();
}
void AudioManager::FadeOutMusic(double seconds) {
	AudioManager::Lock();
	if (MusicStack.size() > 0) {
		MusicStack[0]->FadeEffect.Set(1.0f, 0.0f, seconds);
		MusicStack[0]->StopAfterFadeOut = true;
	}
	AudioManager::Unlock();
}
void AudioManager::AlterMusic(float pan, float speed, float volume) {
	AudioManager::Lock();
	if (MusicStack.size() > 0) {
		AudioManager::ClampParams(pan, speed, volume);
		MusicStack[0]->Pan = pan;
		MusicStack[0]->Speed = speed;
		MusicStack[0]->Volume = volume;
	}
	AudioManager::Unlock();
}
double AudioManager::GetMusicDuration() {
	AudioManager::Lock();
	double duration = 0.0;
	if (MusicStack.size() > 0) {
		duration = MusicStack[0]->GetDuration();
	}
	AudioManager::Unlock();
	return duration;
}
double AudioManager::GetMusicPosition() {
	AudioManager::Lock();
	double position = 0.0;
	if (MusicStack.size() > 0) {
		position = MusicStack[0]->GetPosition();
	}
	AudioManager::Unlock();
	return position;
}
double AudioManager::GetMusicDuration(ISound* music) {
	AudioManager::Lock();
	double duration = 0.0;
	for (size_t i = 0; i < MusicStack.size(); i++) {
		if (MusicStack[i]->Audio == music) {
			duration = MusicStack[i]->GetDuration();
			break;
		}
	}
	AudioManager::Unlock();
	return duration;
}
double AudioManager::GetMusicPosition(ISound* music) {
	AudioManager::Lock();
	double position = 0.0;
	for (size_t i = 0; i < MusicStack.size(); i++) {
		if (MusicStack[i]->Audio == music) {
			position = MusicStack[i]->GetPosition();
			break;
		}
	}
	AudioManager::Unlock();
	return position;
}

void AudioManager::Lock() {
	SDL_LockAudioDevice(Device);
}
void AudioManager::Unlock() {
	SDL_UnlockAudioDevice(Device);
}

int AudioManager::GetFreeChannel() {
	AudioManager::Lock();
	int channel = -1;
	for (int i = 0; i < SoundArrayLength; i++) {
		if (SoundArray[i].Stopped) {
			channel = i;
			break;
		}
	}
	AudioManager::Unlock();
	return channel;
}
void AudioManager::AlterChannel(int channel, float pan, float speed, float volume) {
	AudioManager::Lock();
	if (!SoundArray[channel].Stopped && !SoundArray[channel].Paused) {
		AudioManager::ClampParams(pan, speed, volume);
		SoundArray[channel].Pan = pan;
		SoundArray[channel].Speed = speed;
		SoundArray[channel].Volume = volume;
	}
	AudioManager::Unlock();
}
bool AudioManager::AudioIsPlaying(int channel) {
	bool isPlaying = false;
	AudioManager::Lock();
	isPlaying = !SoundArray[channel].Stopped && !SoundArray[channel].Paused;
	AudioManager::Unlock();
	return isPlaying;
}
bool AudioManager::AudioIsPlaying(ISound* audio) {
	bool isPlaying = false;
	AudioManager::Lock();
	for (int i = 0; i < SoundArrayLength; i++) {
		AudioChannel* channel = &SoundArray[i];
		if (!channel->Stopped && !channel->Paused && channel->Audio == audio) {
			isPlaying = true;
		}
	}
	AudioManager::Unlock();
	return isPlaying;
}
void AudioManager::AudioUnpause(int channel) {
	AudioManager::Lock();
	SoundArray[channel].Paused = false;
	AudioManager::Unlock();
}
void AudioManager::AudioUnpause(ISound* audio) {
	AudioManager::Lock();
	for (int i = 0; i < SoundArrayLength; i++) {
		if (SoundArray[i].Audio == audio) {
			SoundArray[i].Paused = false;
		}
	}
	AudioManager::Unlock();
}
void AudioManager::AudioPause(int channel) {
	AudioManager::Lock();
	SoundArray[channel].Paused = true;
	AudioManager::Unlock();
}
void AudioManager::AudioPause(ISound* audio) {
	AudioManager::Lock();
	for (int i = 0; i < SoundArrayLength; i++) {
		if (SoundArray[i].Audio == audio) {
			SoundArray[i].Paused = true;
		}
	}
	AudioManager::Unlock();
}
void AudioManager::AudioStop(int channel) {
	AudioManager::Lock();
	SoundArray[channel].Stopped = true;
	AudioManager::Unlock();
}
void AudioManager::AudioStop(ISound* audio) {
	AudioManager::Lock();
	for (int i = 0; i < SoundArrayLength; i++) {
		if (SoundArray[i].Audio == audio) {
			SoundArray[i].Stopped = true;
		}
	}
	AudioManager::Unlock();
}
void AudioManager::AudioRemove(ISound* audio) {
	AudioManager::Lock();
	for (int i = 0; i < SoundArrayLength; i++) {
		if (SoundArray[i].Audio == audio) {
			SoundArray[i].Stopped = true;
			if (SoundArray[i].Playback) {
				delete SoundArray[i].Playback;
				SoundArray[i].Playback = NULL;
			}
		}
	}
	AudioManager::Unlock();
}
void AudioManager::AudioUnpauseAll() {
	AudioManager::Lock();
	for (int i = 0; i < SoundArrayLength; i++) {
		SoundArray[i].Paused = false;
	}
	AudioManager::Unlock();
}
void AudioManager::AudioPauseAll() {
	AudioManager::Lock();
	for (int i = 0; i < SoundArrayLength; i++) {
		SoundArray[i].Paused = true;
	}
	AudioManager::Unlock();
}
void AudioManager::AudioStopAll() {
	AudioManager::Lock();
	for (int i = 0; i < SoundArrayLength; i++) {
		SoundArray[i].Stopped = true;
	}
	AudioManager::Unlock();
}

bool AudioManager::IsOriginPlaying(void* origin, ISound* audio) {
	bool isPlaying = false;
	AudioManager::Lock();
	for (int i = 0; i < SoundArrayLength; i++) {
		AudioChannel* channel = &SoundArray[i];
		if (!channel->Stopped && !channel->Paused && channel->Audio == audio &&
			channel->Origin == origin) {
			isPlaying = true;
		}
	}
	AudioManager::Unlock();
	return isPlaying;
}
void AudioManager::StopOriginSound(void* origin, ISound* audio) {
	AudioManager::Lock();
	for (int i = 0; i < SoundArrayLength; i++) {
		if (SoundArray[i].Audio == audio && SoundArray[i].Origin == origin) {
			SoundArray[i].Stopped = true;
		}
	}
	AudioManager::Unlock();
}
void AudioManager::StopAllOriginSounds(void* origin) {
	AudioManager::Lock();
	for (int i = 0; i < SoundArrayLength; i++) {
		if (SoundArray[i].Origin == origin) {
			SoundArray[i].Stopped = true;
		}
	}
	AudioManager::Unlock();
}

void AudioManager::SetInterrupted(bool interrupted) {
	AudioManager::Lock();
	AudioManager::Interrupted = interrupted;
	AudioManager::Unlock();
}

void AudioManager::MixAudioLR(Uint8* dest, Uint8* src, size_t len, float volumeL, float volumeR) {
#define DEFINE_STREAM_PTR(type) \
	type* src##type; \
	type* dest##type
#define PAN_STREAM_PTR(type) \
	src##type = (type*)(src); \
	dest##type = (type*)(dest); \
	for (Uint32 o = 0; o < len; o++) { \
		dest##type[0] = (type)(src##type[0] * volumeL); \
		dest##type[1] = (type)(src##type[1] * volumeR); \
		src##type += 2; \
		dest##type += 2; \
	}

	DEFINE_STREAM_PTR(Uint8);
	DEFINE_STREAM_PTR(Sint8);
	DEFINE_STREAM_PTR(Uint16);
	DEFINE_STREAM_PTR(Sint16);
	DEFINE_STREAM_PTR(Sint32);
	DEFINE_STREAM_PTR(float);

	switch (DeviceFormat.format) {
	case AUDIO_U8:
		PAN_STREAM_PTR(Uint8);
		break;
	case AUDIO_S8:
		PAN_STREAM_PTR(Sint8);
		break;
	case AUDIO_U16SYS:
		PAN_STREAM_PTR(Uint16);
		break;
	case AUDIO_S16SYS:
		PAN_STREAM_PTR(Sint16);
		break;
	case AUDIO_S32SYS:
		PAN_STREAM_PTR(Sint32);
		break;
	case AUDIO_F32SYS:
		PAN_STREAM_PTR(float);
		break;
	}
#undef DEFINE_STREAM_PTR
#undef PAN_STREAM_PTR
}

enum {
	CHANNEL_UPDATE_STOPPED,
	CHANNEL_UPDATE_DONE,
	CHANNEL_UPDATE_CONTINUE
};

int AudioManager::UpdateChannel(AudioChannel* audio, Uint8* stream, int len, float volumeMultiplier) {
	AudioPlayback* playback = audio->Playback;
	if (!playback || !audio->Playback->SoundData) {
		return CHANNEL_UPDATE_DONE;
	}

	float effectTick = (double)DeviceFormat.samples / DeviceFormat.freq;

	if (audio->FadeEffect.Active) {
		if (audio->FadeEffect.Update(effectTick) && audio->StopAfterFadeOut) {
			return CHANNEL_UPDATE_STOPPED;
		}
	}

	int bytes = playback->BufferedSamples * BytesPerSample;

	// Read more bytes
	if (bytes == 0) {
		bytes = playback->RequestSamples(
			audio, DeviceFormat.samples, audio->Loop, audio->LoopPoint);

		while (bytes == AudioPlayback::REQUEST_FORMAT_CHANGED) {
			bytes = playback->RequestSamples(
				audio, DeviceFormat.samples, audio->Loop, audio->LoopPoint);
		}

		switch (bytes) {
		// End of file
		case AudioPlayback::REQUEST_EOF:
			return CHANNEL_UPDATE_STOPPED; // Stop playing audio.
		// Waiting
		case AudioPlayback::REQUEST_CONVERTING:
			return CHANNEL_UPDATE_DONE;
		// Error
		case AudioPlayback::REQUEST_ERROR:
			return CHANNEL_UPDATE_DONE;
		}

		audio->BufferIndex = 0;
	}
	else {
		audio->BufferIndex = len - bytes;
	}

	playback->SampleIndex = playback->SoundData->SampleIndex;

	// Do volume mixing
	if (audio->VolumeEffect.Active) {
		audio->VolumeEffect.Update(effectTick);
		audio->Volume = Math::Clamp(audio->VolumeEffect.GetValue(), 0.0f, 1.0f);
	}

	float finalVolume = audio->Volume;

	if (audio->FadeEffect.Active) {
		// This is 0.0 - 1.0
		finalVolume *= audio->FadeEffect.GetValue();
	}

	finalVolume *= volumeMultiplier;

	// Do panning
	if (audio->PanningEffect.Active) {
		audio->PanningEffect.Update(effectTick);
		audio->Pan = Math::Clamp(audio->PanningEffect.GetValue(), -1.0f, 1.0f);
	}

	bool doPanning = false;
	float panning = audio->Pan;
	float volumeL = 1.0f;
	float volumeR = 1.0f;

	if (panning != 0.0f && DeviceFormat.channels == 2) {
		if (panning < 0.f) {
			volumeR += panning;
		}
		else {
			volumeL -= panning;
		}

		doPanning = true;
	}

	// Do speed changes
	if (audio->SpeedEffect.Active) {
		audio->SpeedEffect.Update(effectTick);
		audio->Speed = audio->SpeedEffect.GetValue();

		if (audio->Speed < 0.0f) {
			audio->Speed = 0.0f;
		}
	}

	audio->SampleReadIndex = 0;
	audio->SampleReadAccumulator = 0;
	audio->SampleWriteIndex = 0;

	// Now mix it
	int mixVolume = (int)(SDL_MIX_MAXVOLUME * finalVolume);
	unsigned speed = (unsigned)(audio->Speed * 0x10000);

	if (DoMixing(audio, stream, bytes, len, mixVolume, volumeL, volumeR, speed, doPanning)) {
		return CHANNEL_UPDATE_CONTINUE;
	}

	return CHANNEL_UPDATE_DONE;
}

bool AudioManager::DoMixing(AudioChannel* audio,
	Uint8* stream,
	int bytes,
	Uint32 len,
	int volume,
	float volumeL,
	float volumeR,
	unsigned speed,
	bool doPanning) {
	AudioPlayback* playback = audio->Playback;

	if (speed == 0x10000 && (bytes / BytesPerSample) == DeviceFormat.samples) {
		if (!doPanning) {
			SDL_MixAudioFormat(stream,
				playback->Buffer,
				DeviceFormat.format,
				(Uint32)bytes,
				volume);
		}
		else {
			Uint32 mixAdvance = MixBufferSize * BytesPerSample;
			for (; audio->SampleWriteIndex < len; audio->SampleWriteIndex += mixAdvance) {
				MixAudioLR(MixBuffer,
					playback->Buffer + audio->BufferIndex,
					MixBufferSize,
					volumeL,
					volumeR);

				SDL_MixAudioFormat(stream + audio->SampleWriteIndex,
					MixBuffer,
					DeviceFormat.format,
					mixAdvance,
					volume);

				audio->BufferIndex += mixAdvance;
			}
		}

		playback->BufferedSamples -= bytes / BytesPerSample;

		return false;
	}

	for (; audio->SampleWriteIndex < len; audio->SampleWriteIndex += BytesPerSample) {
		audio->SampleReadAccumulator += speed;
		audio->SampleReadIndex = audio->SampleReadAccumulator >> 16;
		audio->SampleReadAccumulator &= 0xFFFF;

		if (doPanning) {
			MixAudioLR(MixBuffer,
				playback->Buffer + audio->BufferIndex,
				1,
				volumeL,
				volumeR);

			SDL_MixAudioFormat(stream + audio->SampleWriteIndex,
				MixBuffer,
				DeviceFormat.format,
				(Uint32)BytesPerSample,
				volume);
		}
		else {
			SDL_MixAudioFormat(stream + audio->SampleWriteIndex,
				playback->Buffer + audio->BufferIndex,
				DeviceFormat.format,
				(Uint32)BytesPerSample,
				volume);
		}

		audio->BufferIndex += audio->SampleReadIndex * BytesPerSample;

		if (audio->SampleReadIndex < playback->BufferedSamples) {
			playback->BufferedSamples -= audio->SampleReadIndex;
		}
		else {
			audio->BufferIndex = 0;

			playback->BufferedSamples = 0;

			bytes = playback->RequestSamples(audio,
				DeviceFormat.samples,
				audio->Loop,
				audio->LoopPoint);

			switch (bytes) {
			// End of file
			case AudioPlayback::REQUEST_EOF:
				return CHANNEL_UPDATE_STOPPED; // Stop playing audio.
			// Waiting
			case AudioPlayback::REQUEST_CONVERTING:
				return CHANNEL_UPDATE_DONE;
			// Error
			case AudioPlayback::REQUEST_ERROR:
				return CHANNEL_UPDATE_DONE;
			// Format changed
			case AudioPlayback::REQUEST_FORMAT_CHANGED:
				return CHANNEL_UPDATE_CONTINUE;
			}
		}
	}

	return false;
}

void AudioManager::AudioCallback(void* data, Uint8* stream, int len) {
	memset(stream, 0x00, len);

	if (Interrupted) {
		return;
	}

	if (AudioManager::AudioQueueSize >= (size_t)len) {
		SDL_MixAudioFormat(stream,
			AudioManager::AudioQueue,
			DeviceFormat.format,
			(Uint32)len,
			(int)(SDL_MIX_MAXVOLUME * MasterVolume));

		AudioManager::AudioQueueSize -= len;
		if (AudioManager::AudioQueueSize > 0) {
			memmove(AudioManager::AudioQueue,
				AudioManager::AudioQueue + len,
				AudioManager::AudioQueueSize);
		}
	}

	// Make track system
	if (MusicStack.size() > 0) {
		AudioChannel* audio = MusicStack.front();
		if (!audio->Paused) {
			int status = 0;
			do {
				status = UpdateChannel(audio, stream, len, MusicVolume * MasterVolume);
			} while (status == CHANNEL_UPDATE_CONTINUE);

			if (status == CHANNEL_UPDATE_STOPPED) {
				delete audio;
				MusicStack.pop_front();
				RefreshMusicPosition();
			}
		}
	}

	for (int i = 0; i < SoundArrayLength; i++) {
		AudioChannel* audio = &SoundArray[i];
		if (!audio->Audio || audio->Stopped || audio->Paused) {
			continue;
		}

		int status = 0;
		do {
			status = UpdateChannel(audio, stream, len, SoundVolume * MasterVolume);
		} while (status == CHANNEL_UPDATE_CONTINUE);

		if (status == CHANNEL_UPDATE_STOPPED) {
			audio->Stopped = true;
		}
	}

	if (LowPassFilter > 0.0) {
		size_t channels = 2;
		if (SDL_AUDIO_ISFLOAT(DeviceFormat.format)) {
			size_t samples = len / sizeof(float) / channels;

			float* in = (float*)stream;
			float* out = (float*)stream;
			for (size_t i = 0; i < samples; i++) {
				*out++ = ProcessSampleFloat(*in++, 1);
				*out++ = ProcessSampleFloat(*in++, 0);
			}
		}
		else {
			size_t samples = len / sizeof(Sint16) / channels;

			Sint16* in = (Sint16*)stream;
			Sint16* out = (Sint16*)stream;
			for (size_t i = 0; i < samples; i++) {
				*out++ = (Sint16)ProcessSample(*in++, 1);
				*out++ = (Sint16)ProcessSample(*in++, 0);
			}
		}
	}
}

void AudioManager::Dispose() {
	if (SoundArray.size()) {
		AudioManager::ClearSounds();
	}

	SoundArray.clear();

	Memory::Free(AudioQueue);
	Memory::Free(MixBuffer);

	SDL_PauseAudioDevice(Device, 1);
	SDL_CloseAudioDevice(Device);
}

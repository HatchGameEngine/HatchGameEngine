#include <Engine/Audio/AudioManager.h>
#include <Engine/Audio/AudioChannel.h>

// Important: This doesn't acquire the lock, so it assumes that it's being called from inside of
// the audio thread, or that you already acquired the lock yourself.
void AudioChannel::SetAudio(ISound* sound,
	bool loop,
	int loopPoint,
	float pan,
	float speed,
	float volume,
	void* origin) {
	AudioManager::ClampParams(pan, speed, volume);

	Audio = sound;
	Origin = origin;
	Loop = loop;
	LoopPoint = loopPoint;
	Pan = pan;
	Speed = speed;
	Volume = volume;

	Stopped = false;
	Paused = false;
	FadeEffect.Active = false;
	StopAfterFadeOut = false;

	int requiredSamples = AudioManager::DeviceFormat.samples * AUDIO_FIRST_LOAD_SAMPLE_BOOST;
	if (Playback == nullptr) {
		Playback = new AudioPlayback(sound->Format,
			requiredSamples,
			sound->BytesPerSample,
			AudioManager::BytesPerSample);
	}
	else {
		Playback->Change(sound->Format,
			requiredSamples,
			sound->BytesPerSample,
			AudioManager::BytesPerSample);
	}

	Playback->SetSoundData(sound->SoundData);
	Playback->Seek(0);

	if (Playback->ConversionStream) {
		SDL_AudioStreamClear(Playback->ConversionStream);
	}
}

void AudioChannel::RefreshPosition() {
	if (Playback && Playback->SoundData) {
		Playback->SoundData->SeekSample(Playback->SampleIndex);
	}
}

float AudioChannel::GetVolume() {
	float finalVolume = Volume;

	if (FadeEffect.Active) {
		finalVolume *= FadeEffect.GetValue();
	}

	return finalVolume;
}

float AudioChannel::GetDuration() {
	if (Playback && Playback->SoundData) {
		return Playback->SoundData->GetDuration();
	}

	return 0.0f;
}

float AudioChannel::GetPosition() {
	if (Playback && Playback->SoundData) {
		return (double)Playback->SampleIndex / Playback->SoundData->InputFormat.freq;
	}

	return 0.0f;
}

AudioChannel::~AudioChannel() {
	delete Playback;
	Playback = nullptr;
}

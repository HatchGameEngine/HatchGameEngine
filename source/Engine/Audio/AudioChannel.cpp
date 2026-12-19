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
	float filterAmount,
	void* origin) {
	Origin = origin;
	Loop = loop;
	LoopPoint = loopPoint;

	SetPanning(pan);
	SetSpeed(speed);
	SetVolume(volume);
	SetFilterAmount(filterAmount);

	Stopped = false;
	Paused = false;
	FadeEffect.Active = false;
	StopAfterFadeOut = false;

	if (Audio == sound) {
		if (Playback) {
			Playback->Seek(0);
		}
		return;
	}

	Audio = sound;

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
}

void AudioChannel::RefreshPosition() {
	if (Playback && Playback->SoundData) {
		Playback->SoundData->SeekSample(Playback->SampleIndex);
	}
}

float AudioChannel::GetVolume() {
	if (Stopped) {
		return 1.0f;
	}

	float finalVolume = Volume;

	if (FadeEffect.Active) {
		finalVolume *= FadeEffect.GetValue();
	}

	return finalVolume;
}
float AudioChannel::GetPanning() {
	if (Stopped) {
		return 0.0f;
	}

	return Pan;
}
float AudioChannel::GetSpeed() {
	if (Stopped) {
		return 1.0f;
	}

	return Speed;
}
float AudioChannel::GetFilterAmount() {
	if (!Stopped && Filter != nullptr) {
		return Filter->Amount;
	}

	return 0.0f;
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

void AudioChannel::SetVolume(float volume) {
	Volume = Math::Clamp(volume, 0.0f, 1.0f);
}
void AudioChannel::SetPanning(float panning) {
	Pan = Math::Clamp(panning, -1.0f, 1.0f);
}
void AudioChannel::SetSpeed(float speed) {
	Speed = Math::Max(0.0f, speed);
}
void AudioChannel::SetFilterAmount(float amount) {
	if (Filter == nullptr) {
		if (amount == 0.0f) {
			return;
		}

		Filter = new AudioFilter();
	}

	Filter->Amount = Math::Clamp(amount, 0.0f, 1.0f);
}

void AudioChannel::Stop() {
	Stopped = true;

	Speed = 1.0f;
	Pan = 0.0f;
	Volume = 0.0f;

	if (Filter) {
		Filter->Amount = 0.0f;
	}

	VolumeEffect.Active = false;
	PanningEffect.Active = false;
	SpeedEffect.Active = false;
	FilterAmountEffect.Active = false;
	FadeEffect.Active = false;
}

void AudioChannel::Dispose() {
	Stop();

	delete Filter;
	delete Playback;

	Filter = nullptr;
	Playback = nullptr;
}

AudioChannel::~AudioChannel() {
	delete Filter;
	delete Playback;
}

#ifndef ENGINE_AUDIO_AUDIOCHANNEL_H
#define ENGINE_AUDIO_AUDIOCHANNEL_H

class ISound;

#include <Engine/Audio/AudioIncludes.h>
#include <Engine/Audio/AudioPlayback.h>

struct AudioChannelEffect {
	bool Active = false;
	float Start = 0.0;
	float End = 1.0;
	float Duration = 1.0;
	float Timer = 0.0;

	void Set(float start, float end, float duration) {
		Active = true;
		Start = start;
		End = end;
		Duration = duration;
		Timer = 0.0;
	}

	bool Update(float effectTick) {
		Timer += effectTick;
		if (Timer >= Duration) {
			Timer = Duration;
			Active = false;
			return true;
		}

		return false;
	}

	float GetValue() {
		if (Duration <= 0.0) {
			return 0.0;
		}

		float elapsed = Timer / Duration;

		return (1.0 - elapsed) * Start + elapsed * End;
	}
};

struct AudioChannel {
	ISound* Audio = nullptr;
	AudioPlayback* Playback = nullptr;
	bool Loop = false;
	Uint32 LoopPoint = 0;
	bool Paused = false;
	bool Stopped = false;
	float Speed = 1.0;
	float Pan = 0.0f;
	float Volume = 0.0f;
	void* Origin = nullptr;

	AudioChannelEffect VolumeEffect;
	AudioChannelEffect PanningEffect;
	AudioChannelEffect SpeedEffect;
	AudioChannelEffect FadeEffect;
	bool StopAfterFadeOut = false;

	void RefreshPosition() {
		if (Playback && Playback->SoundData) {
			Playback->SoundData->SeekSample(Playback->SampleIndex);
		}
	}

	float GetVolume() {
		float finalVolume = Volume;

		if (FadeEffect.Active) {
			finalVolume *= FadeEffect.GetValue();
		}

		return finalVolume;
	}

	float GetDuration() {
		if (Playback && Playback->SoundData) {
			return Playback->SoundData->GetDuration();
		}

		return 0.0f;
	}

	float GetPosition() {
		if (Playback && Playback->SoundData) {
			return (double)Playback->SampleIndex / Playback->SoundData->InputFormat.freq;
		}

		return 0.0f;
	}

	~AudioChannel() {
		delete Playback;
		Playback = nullptr;
	}
};

#endif /* ENGINE_AUDIO_AUDIOCHANNEL_H */

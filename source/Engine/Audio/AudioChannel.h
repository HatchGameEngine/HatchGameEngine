#ifndef ENGINE_AUDIO_AUDIOCHANNEL_H
#define ENGINE_AUDIO_AUDIOCHANNEL_H

class ISound;

#include <Engine/Audio/AudioFilter.h>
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

class AudioChannel {
public:
	ISound* Audio = nullptr;
	AudioPlayback* Playback = nullptr;
	bool Loop = false;
	Uint32 LoopPoint = 0;
	bool Paused = false;
	bool Stopped = false;
	float Speed = 1.0f;
	float Pan = 0.0f;
	float Volume = 0.0f;
	float LowPass = 0.0f;
	void* Origin = nullptr;
	AudioFilter* Filter = nullptr;

	AudioChannelEffect VolumeEffect;
	AudioChannelEffect PanningEffect;
	AudioChannelEffect SpeedEffect;
	AudioChannelEffect FilterAmountEffect;
	AudioChannelEffect FadeEffect;
	bool StopAfterFadeOut = false;

	unsigned SampleReadIndex = 0;
	unsigned SampleReadAccumulator = 0;
	unsigned SampleWriteIndex = 0;
	unsigned BufferIndex = 0;

	void SetAudio(ISound* sound, bool loop, int loopPoint, float pan, float speed, float volume, void* origin);
	void UpdatePlayer(SoundFormat* soundData);
	void RefreshPosition();

	float GetVolume();
	float GetDuration();
	float GetPosition();

	~AudioChannel();
};

#endif /* ENGINE_AUDIO_AUDIOCHANNEL_H */

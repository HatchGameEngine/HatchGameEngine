#ifndef ENGINE_AUDIO_AUDIOMANAGER_H
#define ENGINE_AUDIO_AUDIOMANAGER_H

#include <Engine/Application.h>
#include <Engine/Audio/AudioChannel.h>
#include <Engine/Audio/AudioFilter.h>
#include <Engine/Includes/Standard.h>
#include <Engine/Includes/StandardSDL2.h>
#include <Engine/ResourceTypes/ISound.h>

class AudioManager {
private:
	static int UpdateChannel(AudioChannel* audio, Uint8* stream, int len, float volumeMultiplier);
	static int DoMixing(AudioChannel* audio,
		Uint8* stream,
		Uint32 len,
		float panning,
		float volume,
		float speed);
	static void UpdateChannelPlayer(AudioPlayback* playback, ISound* sound);
	static void RefreshMusicPosition();
	static void DoFiltering(AudioFilter* filter, Uint8* stream, int len, size_t channels);

public:
	static SDL_AudioDeviceID Device;
	static SDL_AudioSpec DeviceFormat;
	static bool AudioEnabled;
	static bool Interrupted;
	static Uint8 BytesPerSample;
	static Uint8* MixBuffer;
	static size_t MixBufferSize;
	static std::deque<AudioChannel*> MusicStack;
	static std::vector<AudioChannel> SoundArray;
	static int SoundArrayLength;
	static float MasterVolume;
	static float MusicVolume;
	static float SoundVolume;
	static AudioFilter* Filter;
	static float LowPassFilter;
	static Uint8* AudioQueue;
	static size_t AudioQueueSize;
	static size_t AudioQueueMaxSize;

	static void Init();
	static void SetSound(int channel, ISound* sound);
	static void SetSound(int channel,
		ISound* sound,
		bool loop,
		int loopPoint,
		float pan,
		float speed,
		float volume,
		float filterAmount,
		void* origin);
	static int PlaySound(ISound* sound,
		bool loop,
		int loopPoint,
		float pan,
		float speed,
		float volume,
		float filterAmount,
		void* origin);
	static void PushMusic(ISound* music,
		double at,
		bool loop,
		Uint32 lp,
		float pan,
		float speed,
		float volume,
		float filterAmount,
		float fadeInAfterFinished);
	static void RemoveMusic();
	static void RemoveMusic(ISound* music);
	static bool IsPlayingMusic();
	static bool IsPlayingMusic(ISound* music);
	static void ClearMusic();
	static void ClearSounds();
	static void FadeOutMusic(double seconds);
	static void AlterMusic(float pan, float speed, float volume);
	static double GetMusicDuration();
	static double GetMusicPosition();
	static double GetMusicDuration(ISound* music);
	static double GetMusicPosition(ISound* music);
	static void Lock();
	static void Unlock();
	static AudioChannel* GetSoundChannel(int channel);
	static int GetFreeChannel();
	static float GetChannelVolume(int channel);
	static float GetChannelPanning(int channel);
	static float GetChannelSpeed(int channel);
	static float GetChannelFilterAmount(int channel);
	static void AlterChannel(int channel, float pan, float speed, float volume);
	static void SetChannelVolume(int channel, float volume);
	static void SetChannelPanning(int channel, float pan);
	static void SetChannelSpeed(int channel, float speed);
	static void SetChannelFilterAmount(int channel, float amount);
	static bool AudioIsPlaying(int channel);
	static bool AudioIsPlaying(ISound* audio);
	static void AudioUnpause(int channel);
	static void AudioUnpause(ISound* audio);
	static void AudioPause(int channel);
	static void AudioPause(ISound* audio);
	static void AudioStop(int channel);
	static void AudioStop(ISound* audio);
	static void AudioRemove(ISound* audio);
	static void AudioUnpauseAll();
	static void AudioPauseAll();
	static void AudioStopAll();
	static bool IsOriginPlaying(void* origin, ISound* audio);
	static void StopOriginSound(void* origin, ISound* audio);
	static void StopAllOriginSounds(void* origin);
	static void SetInterrupted(bool interrupted);
	static void MixAudioLR(Uint8* dest, Uint8* src, size_t len, float volumeL, float volumeR);
	static void AudioCallback(void* data, Uint8* stream, int len);
	static void Dispose();
};

#endif /* ENGINE_AUDIO_AUDIOMANAGER_H */

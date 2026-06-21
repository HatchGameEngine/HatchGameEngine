#ifndef ENGINE_AUDIO_AUDIOPLAYBACK_H
#define ENGINE_AUDIO_AUDIOPLAYBACK_H

#include <Engine/Includes/Standard.h>
#include <Engine/Includes/StandardSDL2.h>
#include <Engine/ResourceTypes/SoundFormats/SoundFormat.h>

class AudioChannel;

class AudioPlayback {
private:
	bool IsSameFormat(SDL_AudioSpec format);
	void CreateConversionStream(SDL_AudioSpec format);
	int HandleLoop(Uint8* buffer, int samples, int sampleToLoopTo);

public:
	Uint8* Buffer = NULL;
	Uint8* UnconvertedSampleBuffer = NULL;
	Uint32 BufferedSamples = 0;
	SDL_AudioSpec Format;
	size_t SampleIndex = 0;
	size_t BytesPerSample = 0;
	size_t RequiredSamples = 0;
	size_t DeviceBytesPerSample = 0;
	SDL_AudioStream* ConversionStream = NULL;
	SoundFormat* SoundData = NULL;
	bool OwnsSoundData = false;
	Sint32 LoopIndex = -1;

	enum {
		REQUEST_EOF = 0,
		REQUEST_ERROR = -1,
		REQUEST_CONVERTING = -2,
		REQUEST_FORMAT_CHANGED = -3
	};

	AudioPlayback(SDL_AudioSpec format,
		size_t requiredSamples,
		size_t audioBytesPerSample,
		size_t deviceBytesPerSample);
	void SetSoundData(SoundFormat* soundData);
	void Change(SDL_AudioSpec format,
		size_t requiredSamples,
		size_t audioBytesPerSample,
		size_t deviceBytesPerSample);
	void Dispose();
	int RequestSamples(AudioChannel* channel, int samples, bool loop, int sampleToLoopTo);
	void Seek(int samples);
	~AudioPlayback();
};

#endif /* ENGINE_AUDIO_AUDIOPLAYBACK_H */

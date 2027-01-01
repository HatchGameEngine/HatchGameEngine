#ifndef ENGINE_MEDIA_VIDEOPLAYER_H
#define ENGINE_MEDIA_VIDEOPLAYER_H

#include <Engine/IO/Stream.h>
#include <Engine/Includes/Standard.h>
#include <Engine/Rendering/Texture.h>

class VideoPlayer {
public:
	enum {
		STATE_STOPPED,
		STATE_PLAYING,
		STATE_PAUSED,
		STATE_FINISHED
	};

	virtual ~VideoPlayer() {}

	virtual void Play() = 0;
	virtual void Pause() = 0;
	virtual void Stop() = 0;
	virtual void Seek(double position) = 0;
	virtual void SetLooping(bool looping) = 0;
	virtual void SetFrozen(bool frozen) = 0;
	virtual Uint32 GetState() = 0;
	virtual bool IsBuffering() = 0;
	virtual double GetPosition() = 0;
	virtual double GetDuration() = 0;
	virtual double GetBufferPosition() = 0;
	virtual int GetWidth() = 0;
	virtual int GetHeight() = 0;
	virtual int GetTextureFormat() = 0;
	virtual void Update(Texture* texture) = 0;
	virtual int GetAudioData(Uint8* buffer, int length) = 0;

	static VideoPlayer* Open(Stream* stream);
};

#endif /* ENGINE_MEDIA_VIDEOPLAYER_H */

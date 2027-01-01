#ifndef ENGINE_MEDIA_FFMPEGPLAYER_H
#define ENGINE_MEDIA_FFMPEGPLAYER_H

#include <Engine/Includes/Standard.h>
#include <Engine/Media/VideoPlayer.h>

#ifdef USING_FFMPEG
#include <Engine/Media/MediaPlayer.h>
#include <Engine/Media/MediaSource.h>

class FFmpegPlayer : public VideoPlayer {
private:
	MediaSource* Source = NULL;
	MediaPlayer* Player = NULL;
	PlayerInfo Info;
	bool Started = false;
	bool Looping = false;
	bool Frozen = false;

	bool IsAtEnd();

public:
	static FFmpegPlayer* Open(Stream* stream);
	~FFmpegPlayer();

	void Play();
	void Pause();
	void Stop();
	void Seek(double position);
	void SetLooping(bool looping);
	void SetFrozen(bool frozen);
	Uint32 GetState();
	bool IsBuffering();
	double GetPosition();
	double GetDuration();
	double GetBufferPosition();
	int GetWidth();
	int GetHeight();
	int GetTextureFormat();
	void Update(Texture* texture);
	int GetAudioData(Uint8* buffer, int length);
};
#endif

#endif /* ENGINE_MEDIA_FFMPEGPLAYER_H */

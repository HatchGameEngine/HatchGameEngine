#ifndef ENGINE_MEDIA_THEORAPLAYER_H
#define ENGINE_MEDIA_THEORAPLAYER_H

#include <Engine/Includes/Standard.h>
#include <Engine/Includes/StandardSDL2.h>
#include <Engine/Media/VideoPlayer.h>

#include <ogg/ogg.h>
#include <theora/theoradec.h>

struct stb_vorbis;

class TheoraPlayer : public VideoPlayer {
private:
	Stream* StreamPtr = NULL;
	Uint32 State = STATE_STOPPED;
	bool Looping = false;
	bool Initialized = false;
	bool Frozen = false;

	ogg_sync_state Sync;
	ogg_stream_state VideoStream;
	th_info Info;
	th_comment Comment;
	th_setup_info* Setup = NULL;
	th_dec_ctx* Decoder = NULL;
	bool HasVideoStream = false;
	bool EndOfFile = false;
	bool VideoEnded = false;
	Sint64 CurrentFrame = -1;
	double FramesPerSecond = 0.0;
	double Duration = 0.0;

	bool HasAudio = false;
	int AudioSerial = 0;
	stb_vorbis* Vorbis = NULL;
	vector<Uint8> AudioPages;
	size_t AudioPagesRead = 0;
	vector<float> AudioInterleaved;
	SDL_AudioStream* AudioConverter = NULL;
	bool AudioEnded = false;
	size_t AudioBytesOut = 0;
	double AudioClockStart = 0.0;
	double AudioSkip = 0.0;

	double Position = 0.0;
	double LastTicks = 0.0;

	bool Init();
	void Cleanup();
	bool Restart();
	bool ReadRawPage(ogg_page* page);
	bool ReadPage();
	void QueuePage(ogg_page* page);
	bool UsingAudioClock();
	double GetAudioClock();
	bool DecodeAudio();
	void ConvertFrame(Texture* texture);
	void FindDuration();
	void ClearAudioQueue();

public:
	static TheoraPlayer* Open(Stream* stream);
	~TheoraPlayer();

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

#endif /* ENGINE_MEDIA_THEORAPLAYER_H */

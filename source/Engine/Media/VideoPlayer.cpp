#include <Engine/Media/VideoPlayer.h>

#include <Engine/Diagnostics/Log.h>
#include <Engine/Media/FFmpegPlayer.h>
#include <Engine/Media/TheoraPlayer.h>

VideoPlayer* VideoPlayer::Open(Stream* stream) {
	VideoPlayer* player = TheoraPlayer::Open(stream);
	if (player) {
		return player;
	}

#ifdef USING_FFMPEG
	stream->Seek(0);
	player = FFmpegPlayer::Open(stream);
	if (player) {
		return player;
	}
#else
	Log::Print(Log::LOG_ERROR, "This video is not Ogg Theora, and this build has no FFmpeg support!");
#endif

	stream->Close();
	return NULL;
}

#include <Engine/Media/FFmpegPlayer.h>

#ifdef USING_FFMPEG
#include <Engine/Diagnostics/Log.h>
#include <Engine/Scene.h>

FFmpegPlayer* FFmpegPlayer::Open(Stream* stream) {
	MediaSource* source = MediaSource::CreateSourceFromStream(stream);
	if (!source) {
		return NULL;
	}

	MediaPlayer* player = MediaPlayer::Create(source, source->GetBestStream(MediaSource::STREAMTYPE_VIDEO), source->GetBestStream(MediaSource::STREAMTYPE_AUDIO), source->GetBestStream(MediaSource::STREAMTYPE_SUBTITLE), Scene::Views[0].Width, Scene::Views[0].Height);
	if (!player) {
		source->StreamPtr = NULL;
		source->Close();
		return NULL;
	}

	FFmpegPlayer* result = new (std::nothrow) FFmpegPlayer();
	if (!result) {
		player->Close();
		source->StreamPtr = NULL;
		source->Close();
		return NULL;
	}

	result->Source = source;
	result->Player = player;
	player->GetInfo(&result->Info);

	if (player->GetVideoStream() > -1) {
		Log::Print(Log::LOG_VERBOSE, "FFmpeg video: %d x %d", result->Info.Video.Output.Width, result->Info.Video.Output.Height);
	}
	if (player->GetAudioStream() > -1) {
		Log::Print(Log::LOG_VERBOSE, "FFmpeg audio: %d Hz, %d-bit, %d channels", result->Info.Audio.Output.SampleRate, result->Info.Audio.Output.Format & 0xFF, result->Info.Audio.Output.Channels);
	}

	return result;
}
FFmpegPlayer::~FFmpegPlayer() {
	if (Player) {
		Player->Close();
	}
	if (Source) {
		Source->Close();
	}
}

bool FFmpegPlayer::IsAtEnd() {
	// The decoder thread stops by itself at the end of the file.
	return Started && Player->GetPlayerState() == MediaPlayer::KIT_STOPPED && Player->IsOutputEmpty();
}

void FFmpegPlayer::Play() {
	if (IsAtEnd()) {
		Player->Seek(0.0);
	}
	Player->Play();
	Started = true;
	Frozen = false;
}
void FFmpegPlayer::Pause() {
	Player->Pause();
	Frozen = false;
}
void FFmpegPlayer::Stop() {
	Frozen = false;
	Player->Stop();
	Player->Seek(0.0);
	Started = false;
}
void FFmpegPlayer::Seek(double position) {
	Player->Seek(position);
}
void FFmpegPlayer::SetLooping(bool looping) {
	Looping = looping;
}
void FFmpegPlayer::SetFrozen(bool frozen) {
	if (Frozen == frozen) {
		return;
	}

	Frozen = frozen;
	if (Frozen) {
		if (Player->GetPlayerState() == MediaPlayer::KIT_PLAYING) {
			Player->Pause();
		}
		else {
			Frozen = false;
		}
	}
	else {
		Player->Play();
	}
}

Uint32 FFmpegPlayer::GetState() {
	switch (Player->GetPlayerState()) {
	case MediaPlayer::KIT_PLAYING:
		return STATE_PLAYING;
	case MediaPlayer::KIT_PAUSED:
		return STATE_PAUSED;
	case MediaPlayer::KIT_WAITING_TO_BE_PLAYABLE:
		return Started ? STATE_PLAYING : STATE_STOPPED;
	case MediaPlayer::KIT_STOPPED:
		if (IsAtEnd() && !Looping) {
			return STATE_FINISHED;
		}
		return Started ? STATE_PLAYING : STATE_STOPPED;
	default:
		return STATE_STOPPED;
	}
}
bool FFmpegPlayer::IsBuffering() {
	return Player->IsOutputEmpty();
}
double FFmpegPlayer::GetPosition() {
	return Player->GetPosition();
}
double FFmpegPlayer::GetDuration() {
	return Player->GetDuration();
}
double FFmpegPlayer::GetBufferPosition() {
	return Player->GetBufferPosition();
}
int FFmpegPlayer::GetWidth() {
	return Info.Video.Output.Width;
}
int FFmpegPlayer::GetHeight() {
	return Info.Video.Output.Height;
}
int FFmpegPlayer::GetTextureFormat() {
	return (int)Info.Video.Output.Format;
}
void FFmpegPlayer::Update(Texture* texture) {
	if (Looping && IsAtEnd()) {
		Player->Seek(0.0);
		Player->Play();
	}

	if (texture) {
		Player->GetVideoData(texture);
	}
}
int FFmpegPlayer::GetAudioData(Uint8* buffer, int length) {
	return Player->GetAudioData(buffer, length);
}
#endif

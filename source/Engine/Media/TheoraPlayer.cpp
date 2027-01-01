#include <Engine/Media/TheoraPlayer.h>

#include <Engine/Audio/AudioManager.h>
#include <Engine/Diagnostics/Clock.h>
#include <Engine/Diagnostics/Log.h>
#include <Engine/Graphics.h>

#include <Libraries/stb_vorbis.h>

#define READ_CHUNK_SIZE 0x1000
#define AUDIO_PAGES_COMPACT_SIZE 0x10000
#define DURATION_SCAN_SIZE 0x10000
#define DURATION_SCAN_SIZE_MAX 0x400000

static int YTable[256];
static int RVTable[256];
static int GUTable[256];
static int GVTable[256];
static int BUTable[256];
static bool TablesReady = false;

static void InitTables() {
	if (TablesReady) {
		return;
	}

	for (int i = 0; i < 256; i++) {
		YTable[i] = 298 * (i - 16) + 128;
		RVTable[i] = 409 * (i - 128);
		GUTable[i] = -100 * (i - 128);
		GVTable[i] = -208 * (i - 128);
		BUTable[i] = 516 * (i - 128);
	}

	TablesReady = true;
}
static inline Uint8 ClampColor(int value) {
	value >>= 8;
	if (value < 0) {
		return 0;
	}
	if (value > 255) {
		return 255;
	}
	return (Uint8)value;
}

TheoraPlayer* TheoraPlayer::Open(Stream* stream) {
	TheoraPlayer* player = new (std::nothrow) TheoraPlayer();
	if (!player) {
		return NULL;
	}

	// Leave anything that isn't Ogg to the other decoders without scanning it
	char magic[4];
	size_t start = stream->Position();
	size_t read = stream->ReadBytes(magic, 4);
	stream->Seek((Sint64)start);
	if (read != 4 || memcmp(magic, "OggS", 4)) {
		delete player;
		return NULL;
	}

	player->StreamPtr = stream;
	if (!player->Init()) {
		// The caller keeps the stream so another decoder can try it
		player->StreamPtr = NULL;
		delete player;
		return NULL;
	}

	player->FindDuration();

	Log::Print(Log::LOG_VERBOSE, "Theora video: %d x %d, %.3f fps, %.2f seconds%s", player->GetWidth(), player->GetHeight(), player->FramesPerSecond, player->Duration, player->HasAudio ? ", Vorbis audio" : "");

	return player;
}
TheoraPlayer::~TheoraPlayer() {
	Cleanup();
	if (StreamPtr) {
		StreamPtr->Close();
		StreamPtr = NULL;
	}
}

bool TheoraPlayer::Init() {
	InitTables();

	ogg_sync_init(&Sync);
	th_info_init(&Info);
	th_comment_init(&Comment);
	Initialized = true;

	Setup = NULL;
	Decoder = NULL;
	HasVideoStream = false;
	HasAudio = false;
	EndOfFile = false;
	VideoEnded = false;
	AudioEnded = false;
	CurrentFrame = -1;
	AudioPages.clear();
	AudioPagesRead = 0;
	AudioBytesOut = 0;

	// Find the streams from their beginning-of-stream pages
	ogg_page page;
	ogg_packet packet;
	int headers = 0;
	while (ReadRawPage(&page)) {
		if (!ogg_page_bos(&page)) {
			QueuePage(&page);
			break;
		}

		ogg_stream_state test;
		ogg_stream_init(&test, ogg_page_serialno(&page));
		ogg_stream_pagein(&test, &page);
		if (ogg_stream_packetout(&test, &packet) == 1) {
			if (!HasVideoStream && th_decode_headerin(&Info, &Comment, &Setup, &packet) > 0) {
				memcpy(&VideoStream, &test, sizeof(test));
				HasVideoStream = true;
				headers = 1;
				continue;
			}
			if (!HasAudio && AudioManager::AudioEnabled && packet.bytes >= 7 && packet.packet[0] == 1 && !memcmp(packet.packet + 1, "vorbis", 6)) {
				HasAudio = true;
				AudioSerial = ogg_page_serialno(&page);
				QueuePage(&page);
			}
		}
		ogg_stream_clear(&test);
	}

	if (!HasVideoStream) {
		Cleanup();
		return false;
	}

	while (headers < 3) {
		int result = ogg_stream_packetout(&VideoStream, &packet);
		if (result < 0) {
			Log::Print(Log::LOG_ERROR, "Theora video has corrupt stream headers!");
			Cleanup();
			return false;
		}
		if (result == 0) {
			if (!ReadPage()) {
				Log::Print(Log::LOG_ERROR, "Theora video ended before its stream headers did!");
				Cleanup();
				return false;
			}
			continue;
		}
		if (th_decode_headerin(&Info, &Comment, &Setup, &packet) <= 0) {
			Log::Print(Log::LOG_ERROR, "Theora video has corrupt stream headers!");
			Cleanup();
			return false;
		}
		headers++;
	}

	Decoder = th_decode_alloc(&Info, Setup);
	th_setup_free(Setup);
	Setup = NULL;
	if (!Decoder) {
		Log::Print(Log::LOG_ERROR, "Couldn't create the Theora decoder!");
		Cleanup();
		return false;
	}

	if (Info.fps_numerator && Info.fps_denominator) {
		FramesPerSecond = (double)Info.fps_numerator / Info.fps_denominator;
	}
	else {
		FramesPerSecond = 30.0;
	}

	return true;
}
void TheoraPlayer::Cleanup() {
	if (Vorbis) {
		stb_vorbis_close(Vorbis);
		Vorbis = NULL;
	}
	if (AudioConverter) {
		SDL_FreeAudioStream(AudioConverter);
		AudioConverter = NULL;
	}
	AudioPages.clear();
	AudioPagesRead = 0;

	if (Decoder) {
		th_decode_free(Decoder);
		Decoder = NULL;
	}
	if (Setup) {
		th_setup_free(Setup);
		Setup = NULL;
	}
	if (HasVideoStream) {
		ogg_stream_clear(&VideoStream);
		HasVideoStream = false;
	}

	if (Initialized) {
		th_comment_clear(&Comment);
		th_info_clear(&Info);
		ogg_sync_clear(&Sync);
		Initialized = false;
	}
}
bool TheoraPlayer::Restart() {
	Cleanup();
	StreamPtr->Seek(0);
	AudioSkip = 0.0;
	if (!Init()) {
		State = STATE_FINISHED;
		return false;
	}
	return true;
}

bool TheoraPlayer::ReadRawPage(ogg_page* page) {
	while (true) {
		int result = ogg_sync_pageout(&Sync, page);
		if (result == 1) {
			return true;
		}
		if (result < 0) {
			continue;
		}
		if (EndOfFile) {
			return false;
		}

		char* buffer = ogg_sync_buffer(&Sync, READ_CHUNK_SIZE);
		size_t read = StreamPtr->ReadBytes(buffer, READ_CHUNK_SIZE);
		if (read == 0) {
			EndOfFile = true;
			return false;
		}
		ogg_sync_wrote(&Sync, (long)read);
	}
}
bool TheoraPlayer::ReadPage() {
	ogg_page page;
	if (!ReadRawPage(&page)) {
		return false;
	}
	QueuePage(&page);
	return true;
}
void TheoraPlayer::QueuePage(ogg_page* page) {
	int serial = ogg_page_serialno(page);
	if (HasVideoStream && serial == VideoStream.serialno) {
		ogg_stream_pagein(&VideoStream, page);
	}
	else if (HasAudio && serial == AudioSerial) {
		AudioPages.insert(AudioPages.end(), page->header, page->header + page->header_len);
		AudioPages.insert(AudioPages.end(), page->body, page->body + page->body_len);
	}
}

void TheoraPlayer::ClearAudioQueue() {
	if (!HasAudio) {
		return;
	}

	AudioManager::Lock();
	AudioManager::AudioQueueSize = 0;
	AudioManager::Unlock();
	AudioBytesOut = 0;
}
bool TheoraPlayer::UsingAudioClock() {
	if (!HasAudio || !AudioConverter) {
		return false;
	}

	if (AudioEnded && SDL_AudioStreamAvailable(AudioConverter) == 0) {
		AudioManager::Lock();
		size_t queued = AudioManager::AudioQueueSize;
		AudioManager::Unlock();

		if (queued < (size_t)AudioManager::DeviceFormat.samples * AudioManager::BytesPerSample) {
			return false;
		}
	}

	return true;
}
double TheoraPlayer::GetAudioClock() {
	AudioManager::Lock();
	size_t queued = AudioManager::AudioQueueSize;
	AudioManager::Unlock();

	size_t played = AudioBytesOut > queued ? AudioBytesOut - queued : 0;
	double bytesPerSecond = (double)AudioManager::BytesPerSample * AudioManager::DeviceFormat.freq;
	if (bytesPerSecond <= 0.0) {
		return AudioClockStart;
	}

	return AudioClockStart + played / bytesPerSecond;
}
bool TheoraPlayer::DecodeAudio() {
	if (AudioEnded) {
		return false;
	}

	const unsigned char* data = AudioPages.data() + AudioPagesRead;
	int available = (int)(AudioPages.size() - AudioPagesRead);

	if (!Vorbis) {
		int used = 0;
		int error = 0;
		if (available > 0) {
			Vorbis = stb_vorbis_open_pushdata(data, available, &used, &error, NULL);
		}
		if (!Vorbis) {
			if (available > 0 && error != VORBIS_need_more_data) {
				Log::Print(Log::LOG_ERROR, "Couldn't read the video's Vorbis audio! (error %d)", error);
				AudioEnded = true;
				return false;
			}
			if (!ReadPage()) {
				AudioEnded = true;
				return false;
			}
			return true;
		}

		AudioPagesRead += used;

		stb_vorbis_info info = stb_vorbis_get_info(Vorbis);
		AudioConverter = SDL_NewAudioStream(AUDIO_F32SYS, info.channels, info.sample_rate, AudioManager::DeviceFormat.format, AudioManager::DeviceFormat.channels, AudioManager::DeviceFormat.freq);
		if (!AudioConverter) {
			Log::Print(Log::LOG_ERROR, "Couldn't convert the video's audio: %s", SDL_GetError());
			AudioEnded = true;
			return false;
		}
		return true;
	}

	int channels = 0;
	int samples = 0;
	float** output = NULL;
	int used = stb_vorbis_decode_frame_pushdata(Vorbis, data, available, &channels, &output, &samples);
	if (used == 0) {
		if (!ReadPage()) {
			AudioEnded = true;
			SDL_AudioStreamFlush(AudioConverter);
			return false;
		}
		return true;
	}

	AudioPagesRead += used;

	int first = 0;
	if (AudioSkip > 0.0 && samples > 0) {
		stb_vorbis_info info = stb_vorbis_get_info(Vorbis);
		int skip = (int)ceil(AudioSkip * info.sample_rate);
		if (skip > samples) {
			skip = samples;
		}
		AudioSkip -= (double)skip / info.sample_rate;
		first = skip;
	}

	if (samples > first && channels > 0) {
		int count = samples - first;
		AudioInterleaved.resize((size_t)count * channels);
		float* out = AudioInterleaved.data();
		for (int i = first; i < samples; i++) {
			for (int c = 0; c < channels; c++) {
				*out++ = output[c][i];
			}
		}
		SDL_AudioStreamPut(AudioConverter, AudioInterleaved.data(), (int)(AudioInterleaved.size() * sizeof(float)));
	}

	if (AudioPagesRead >= AUDIO_PAGES_COMPACT_SIZE) {
		AudioPages.erase(AudioPages.begin(), AudioPages.begin() + AudioPagesRead);
		AudioPagesRead = 0;
	}

	return true;
}
int TheoraPlayer::GetAudioData(Uint8* buffer, int length) {
	if (!HasAudio || State != STATE_PLAYING || Frozen) {
		return 0;
	}

	int frameSize = AudioManager::BytesPerSample;
	if (frameSize > 0) {
		length -= length % frameSize;
	}
	if (length <= 0) {
		return 0;
	}

	while (!AudioEnded && (!AudioConverter || SDL_AudioStreamAvailable(AudioConverter) < length)) {
		if (!DecodeAudio()) {
			break;
		}
	}

	if (!AudioConverter) {
		return 0;
	}

	int got = SDL_AudioStreamGet(AudioConverter, buffer, length);
	if (got <= 0) {
		return 0;
	}

	AudioBytesOut += got;
	return got;
}

void TheoraPlayer::FindDuration() {
	Duration = 0.0;

	size_t length = StreamPtr->Length();
	size_t resume = StreamPtr->Position();
	Sint64 lastGranule = -1;

	for (size_t scanSize = DURATION_SCAN_SIZE; lastGranule < 0; scanSize *= 4) {
		if (scanSize > length) {
			scanSize = length;
		}

		vector<Uint8> data(scanSize);
		StreamPtr->Seek((Sint64)(length - scanSize));
		size_t read = StreamPtr->ReadBytes(data.data(), scanSize);

		for (size_t i = 0; i + 27 <= read; i++) {
			if (memcmp(&data[i], "OggS", 4)) {
				continue;
			}

			Uint32 serial = data[i + 14] | (data[i + 15] << 8) | (data[i + 16] << 16) | ((Uint32)data[i + 17] << 24);
			if ((int)serial != VideoStream.serialno) {
				continue;
			}

			Sint64 granule = 0;
			for (int b = 7; b >= 0; b--) {
				granule = (granule << 8) | data[i + 6 + b];
			}
			if (granule >= 0) {
				lastGranule = granule;
			}
		}

		if (scanSize >= length || scanSize >= DURATION_SCAN_SIZE_MAX) {
			break;
		}
	}

	StreamPtr->Seek((Sint64)resume);

	if (lastGranule >= 0 && FramesPerSecond > 0.0) {
		Duration = (th_granule_frame(Decoder, lastGranule) + 1) / FramesPerSecond;
	}
}

void TheoraPlayer::ConvertFrame(Texture* texture) {
	th_ycbcr_buffer ycbcr;
	if (th_decode_ycbcr_out(Decoder, ycbcr) != 0) {
		return;
	}

	int width = (int)Info.pic_width;
	int height = (int)Info.pic_height;
	if (width > (int)texture->Width) {
		width = (int)texture->Width;
	}
	if (height > (int)texture->Height) {
		height = (int)texture->Height;
	}

	// Byte offsets of each channel
	int ro = 0;
	int go = 1;
	int bo = 2;
	int ao = 3;
	if (texture->Format == TextureFormat_ARGB8888) {
		ao = 0;
		ro = 1;
		go = 2;
		bo = 3;
	}
	else if (texture->Format == TextureFormat_ABGR8888) {
		ao = 0;
		bo = 1;
		go = 2;
		ro = 3;
	}

	int xdec = !(Info.pixel_fmt & 1);
	int ydec = !(Info.pixel_fmt & 2);

	Uint8* pixels = (Uint8*)texture->Pixels;
	for (int y = 0; y < height; y++) {
		int row = (int)Info.pic_y + y;
		unsigned char* lumaRow = ycbcr[0].data + (ptrdiff_t)row * ycbcr[0].stride;
		unsigned char* cbRow = ycbcr[1].data + (ptrdiff_t)(row >> ydec) * ycbcr[1].stride;
		unsigned char* crRow = ycbcr[2].data + (ptrdiff_t)(row >> ydec) * ycbcr[2].stride;
		Uint8* out = pixels + (size_t)y * texture->Pitch;

		for (int x = 0; x < width; x++) {
			int column = (int)Info.pic_x + x;
			int luma = YTable[lumaRow[column]];
			int cb = cbRow[column >> xdec];
			int cr = crRow[column >> xdec];

			out[ro] = ClampColor(luma + RVTable[cr]);
			out[go] = ClampColor(luma + GUTable[cb] + GVTable[cr]);
			out[bo] = ClampColor(luma + BUTable[cb]);
			out[ao] = 0xFF;
			out += 4;
		}
	}

	Graphics::UpdateTexture(texture, NULL, texture->Pixels, texture->Pitch);
}
void TheoraPlayer::Update(Texture* texture) {
	if (!Decoder) {
		return;
	}

	double now = Clock::GetTicks();
	if (State == STATE_PLAYING && !Frozen) {
		if (UsingAudioClock()) {
			Position = GetAudioClock();
		}
		else {
			Position += (now - LastTicks) / 1000.0;
		}
	}
	LastTicks = now;

	// Decode every frame up to the current time but only convert the last one
	Sint64 targetFrame = (Sint64)(Position * FramesPerSecond);
	bool decoded = false;
	while (!VideoEnded && CurrentFrame < targetFrame) {
		ogg_packet packet;
		int result = ogg_stream_packetout(&VideoStream, &packet);
		if (result == 0) {
			if (!ReadPage()) {
				VideoEnded = true;
			}
			continue;
		}
		if (result < 0) {
			continue;
		}

		ogg_int64_t granule = -1;
		int decodeResult = th_decode_packetin(Decoder, &packet, &granule);
		if (decodeResult == 0 || decodeResult == TH_DUPFRAME) {
			Sint64 frame = th_granule_frame(Decoder, granule);
			CurrentFrame = frame >= 0 ? frame : CurrentFrame + 1;
			decoded = true;
		}
	}

	if (decoded && texture) {
		ConvertFrame(texture);
	}

	if (State == STATE_PLAYING && VideoEnded && !UsingAudioClock() && (!HasAudio || AudioEnded)) {
		if (Looping && Restart()) {
			Position = 0.0;
			AudioClockStart = 0.0;
			AudioBytesOut = 0;
		}
		else {
			if (Duration > 0.0) {
				Position = Duration;
			}
			State = STATE_FINISHED;
		}
	}
}

void TheoraPlayer::Play() {
	if (State == STATE_PLAYING) {
		return;
	}
	if (State == STATE_FINISHED) {
		if (!Restart()) {
			return;
		}
		Position = 0.0;
	}

	State = STATE_PLAYING;
	LastTicks = Clock::GetTicks();
	AudioClockStart = Position;
	AudioBytesOut = 0;
}
void TheoraPlayer::Pause() {
	if (State != STATE_PLAYING) {
		return;
	}

	State = STATE_PAUSED;
	ClearAudioQueue();
}
void TheoraPlayer::Stop() {
	State = STATE_STOPPED;
	ClearAudioQueue();
	Restart();
	State = STATE_STOPPED;
	Position = 0.0;
	AudioClockStart = 0.0;
}
void TheoraPlayer::Seek(double position) {
	if (position < 0.0) {
		position = 0.0;
	}
	if (Duration > 0.0 && position > Duration) {
		position = Duration;
	}

	Uint32 state = State;
	ClearAudioQueue();
	if (!Restart()) {
		return;
	}

	// Theora has no index, so the next update decodes forward to the new position
	State = state == STATE_FINISHED ? STATE_PAUSED : state;
	Position = position;
	AudioSkip = position;
	AudioClockStart = position;
	AudioBytesOut = 0;
	LastTicks = Clock::GetTicks();
}
void TheoraPlayer::SetLooping(bool looping) {
	Looping = looping;
}
void TheoraPlayer::SetFrozen(bool frozen) {
	if (Frozen == frozen) {
		return;
	}

	Frozen = frozen;
	if (State != STATE_PLAYING) {
		return;
	}

	if (Frozen) {
		ClearAudioQueue();
	}
	else {
		AudioClockStart = Position;
		AudioBytesOut = 0;
	}
}

Uint32 TheoraPlayer::GetState() {
	return State;
}
bool TheoraPlayer::IsBuffering() {
	return false;
}
double TheoraPlayer::GetPosition() {
	return Position;
}
double TheoraPlayer::GetDuration() {
	return Duration;
}
double TheoraPlayer::GetBufferPosition() {
	return Position;
}
int TheoraPlayer::GetWidth() {
	return (int)Info.pic_width;
}
int TheoraPlayer::GetHeight() {
	return (int)Info.pic_height;
}
int TheoraPlayer::GetTextureFormat() {
	int format = Graphics::TextureFormat;
	if (format == TextureFormat_RGBA8888 || format == TextureFormat_ARGB8888 || format == TextureFormat_ABGR8888) {
		return format;
	}
	return TextureFormat_RGBA8888;
}

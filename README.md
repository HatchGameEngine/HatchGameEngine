# Hatch Game Engine

![Hatch](https://cdn.tohoku.ac/hatchbg2.jpg)

Multiplatform engine powering projects and making ideas into reality.

[Discord Server](https://discord.gg/ZSw23t2sSd)

## Documentation
The documentation is available at https://hatchgameengine.github.io/docs/. If you would like to contribute to it, check out the [docs](docs/) folder.

## Building
### Microsoft Windows
Included in `/VisualC` is a Visual Studio 2019 solution. You'll need the
x86 version of the [Microsoft Visual C++ Redistributable for Visual
Studio 2015, 2017 and 2019](https://support.microsoft.com/en-us/topic/the-latest-supported-visual-c-downloads-2647da03-1eea-4433-9aff-95f26a218cc0)
installed to compile in Visual Studio.

### GNU/Linux
Use the provided `CMakeLists.txt` file.

### Apple macOS
Use the provided `Makefile`.

## Dependencies
Required:
- [SDL2](https://libsdl.org/)
- Visual C++ (for Windows building)

Optional:
- [Open Asset Import Library
  (`assimp`)](https://github.com/assimp/assimp)
- libpng
- libogg
- [FFmpeg](https://ffmpeg.org/) for videos that aren't Ogg Theora

## Video
Ogg Theora videos (`.ogv`, with or without Vorbis audio) play on every
platform with no extra dependencies through the copies of
[libogg](https://gitlab.xiph.org/xiph/ogg) and
[libtheora](https://gitlab.xiph.org/xiph/theora) in `source/Libraries`.

Other formats need FFmpeg. With CMake, turn on `USING_FFMPEG`
and either have pkg-config find FFmpeg or set `FFMPEG_DIR` to a folder
with `include/` and `lib/`. In Visual Studio, set the `FFMPEG_DIR`
environment variable to an FFmpeg shared build (with `include/`, `lib/` and
`bin/`) before opening the solution; the build then copies the FFmpeg DLLs
next to the executable. Other build systems need `USING_FFMPEG` and
`USING_LIBAV` defined and the `avcodec`, `avformat`, `avutil`,
`swresample` and `swscale` libraries linked. Videos made this way have
to ship with the FFmpeg libraries.
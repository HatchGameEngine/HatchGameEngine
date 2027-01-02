# Hatch Game Engine

![Hatch](https://cdn.tohoku.ac/hatchbg2.jpg)

Multiplatform engine powering projects and making ideas into reality.

[Discord Server](https://discord.gg/ZSw23t2sSd)

## Documentation
The documentation is available at https://hatchgameengine.github.io/docs/. If you would like to contribute to it, check out the [docs](docs/) folder.

## Building
The scripting language is in a separate repository, [hsl](https://github.com/HatchGameEngine/hsl),
which is included as a submodule.
Clone this repository with `git clone --recurse-submodules`, or run `git submodule update --init` if you've already cloned it.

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

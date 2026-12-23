# GRIDLOCK '02

New York City, fall 2002. Skate through Hell’s Kitchen, take a cab through Midtown, or cross the bridge into New Jersey. There are twelve jobs to play through and a whole city to explore between them.

<p align="center">
  <a href="hells-kitchen.jpg"><img src="hells-kitchen.jpg" width="49%" alt="Skating toward a block party in Hell’s Kitchen"></a>
  <a href="midtown.jpg"><img src="midtown.jpg" width="49%" alt="Driving a yellow cab through Midtown at dusk"></a>
</p>

This is the game from Bijan Bowen’s Claude Opus 5.6 test. The entire game lives in [`gridlock.cpp`](gridlock.cpp). It generates the streets, vehicles, people, sound effects and music at startup.

## Run it on macOS

You’ll need Apple’s Command Line Tools. If you don’t have them, run `xcode-select --install` in Terminal first.

Choose **Code → Download ZIP**, unzip the folder, then open Terminal in the folder containing `gridlock.cpp` and run

```sh
clang++ -std=c++17 -O2 gridlock.cpp -o gridlock \
  -framework Cocoa -framework OpenGL -framework CoreText \
  -framework CoreGraphics -framework AudioToolbox
./gridlock
```

The game uses macOS frameworks and needs no extra assets or libraries.

## Run it on Windows

You’ll need Windows 10 or 11, a graphics card with OpenGL 4.1 and [MinGW-w64](https://winlibs.com). If you don’t have it, run `winget install BrechtSanders.WinLibs.POSIX.UCRT` first and open a new terminal. Then, in the folder containing `gridlock.cpp`, run

```bat
.\build-windows.bat
.\gridlock.exe
```

The result is a single file that runs without anything else installed. The code that stands in for the macOS frameworks is in [`port`](port). Signs and lettering use the closest typefaces your PC has, so they look a little different from the Mac version.

## Run it on Linux

You’ll need a C++ compiler (`sudo apt install g++` on Debian and Ubuntu) and a desktop with OpenGL 4.1. In the folder containing `gridlock.cpp`, run

```sh
./build-linux.sh
./gridlock
```

It needs no development packages: X11, OpenGL, fonts and sound are looked up when the game starts, and any ordinary desktop has them. On Wayland it runs through XWayland. The more typefaces are installed, the closer the signs come to the Mac version; `sudo apt install fonts-liberation fonts-roboto fonts-comic-neue` helps on Debian and Ubuntu.

It also runs in WSL on Windows 11. For sound, run `sudo apt install libpulse0` there first. A window from WSL cannot hold the mouse pointer, so to keep turning, leave the pointer at the left or right edge. The Windows version is faster and has neither limit.

## First ride

Press **G** to grab your skateboard, **W** to push and **Space** to ollie. Land a trick or wreck a car, then hit **Z** to watch the replay.

| Key | Action |
| --- | --- |
| WASD or arrow keys | Move or steer |
| Mouse | Look around |
| F | Get in or out of a vehicle |
| G | Get on or off the skateboard |
| Space | Jump, ollie, hop or use the handbrake |
| Shift | Sprint, manual or wheelie |
| E | Talk, buy something or answer the phone |
| M | Open the city map |
| Z | Replay the last trick, stunt or crash |
| Tab | Show all controls |
| Cmd F, on Windows and Linux F11 | Full screen |
| Esc | Pause |

Progress is saved in `~/Library/Application Support/GRIDLOCK 02/save.txt`, on Windows in `%APPDATA%\GRIDLOCK 02\save.txt` and on Linux in `~/.local/share/GRIDLOCK 02/save.txt`.

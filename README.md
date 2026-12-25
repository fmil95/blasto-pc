# Blasto PC

A native Windows port of the PlayStation game **Blasto** (1998), built from
its decompilation ([blasto-decomp](https://github.com/fmil95/blasto-decomp)).

The game's own code is compiled for x86 as it is. The PlayStation libraries
it was written against (PsyQ) are reimplemented natively:
- graphics go through a Direct3D 11 renderer or a software renderer;
- the GTE, the PS1's geometry coprocessor, is a C library;
- movies are decoded natively.

Only the sound chip (SPU) and the memory card are emulated, each behind its
own interface. This is not an emulator: there is no PS1 CPU and no PS1
memory map.

> **Status: work in progress.** The game boots, plays its movies and runs
> its levels, but it isn't fully playable from start to finish yet. There
> are no downloads: **a release will be published as soon as the game is
> fully playable.** Until then, you can build it yourself as described below.

## You need your own copy of the game

This repository contains no game data. The port reads everything (levels,
textures, sounds, movies) from a disc image of **Blasto (USA)** that you
make from your own disc. The image must be a single-track **MODE2/2352**
`.bin`, or the `.cue` that names one. Most disc-ripping tools make this
kind of image, for example in the Redump format.

Other regions aren't supported yet.

## Building

### Requirements

- **Windows 10 or 11**
- **Visual Studio 2022** (Community is fine) with the
  **Desktop development with C++** workload. Only MSVC can build the port.
- **CMake 3.20** or later (the one that comes with Visual Studio works)
- **Python 3**, on the `PATH`: the build runs scripts from `port/tools`
- **Git**

The hardware renderer needs a GPU with Direct3D 11. The software renderer
works without one.

### Get the source

The decompilation is a submodule, on its `pc-port` branch, so clone with
submodules:

```powershell
git clone --recurse-submodules https://github.com/fmil95/blasto-pc.git
cd blasto-pc
```

If you already cloned without them:

```powershell
git submodule update --init
```

### Configure and build

The port is **32-bit only**, because the game code keeps pointers in 32-bit
fields. Configure for `Win32`:

```powershell
cmake -S . -B build -A Win32
```

```powershell
cmake --build build --config Release
```

To work in Visual Studio instead, open `build\blasto_pc.sln` after the
configure step.

The build puts everything in `build\bin\Release`:

| File | What it is |
| --- | --- |
| `launcher.exe` | Picks the video settings, then starts the game |
| `blasto.exe` | The game |
| `psx.dll` | The native PlayStation libraries: renderers, sound, input, disc |
| `frontend.dll` | The game's front end: title, menus, movies |
| `blasto.dll` | The game itself |

## Running

1. Tell the game where your disc image is. The launcher asks for it the
   first time you press **Play**, or you can create `blasto.ini` next to
   `blasto.exe` with a line such as:

   ```ini
   disc=C:\Games\Blasto\Blasto (USA).bin
   ```

   You can also pass the path on the command line:
   `blasto.exe "C:\Games\Blasto\Blasto (USA).bin"`.

2. Start **`launcher.exe`**, choose your video settings, whether to skip
   the intros, and optionally an episode to start in, then press **Play**.
   The launcher writes the settings to `blasto.ini` and keeps every other
   line of the file. If it can't find the disc image, it says so and lets
   you browse for it, then remembers your choice in `blasto.ini`. You can
   also start `blasto.exe` directly.

Saves go to `memcards\card1.mcd` next to the game. It's a standard memory
card image, which PS1 emulators can also read.

### Settings (`blasto.ini`)

| Key | Values | Default |
| --- | --- | --- |
| `disc` | Path to the `.bin` or `.cue` | Required |
| `display` | `windowed`, `fullscreen`, `borderless`, or `horplus`: borderless with the Hor+ view (see below) | `windowed` |
| `resolution` | `WIDTHxHEIGHT@HZ`, for example `1920x1080@60`: the window's size, or the monitor's mode in fullscreen and borderless | `960x720` |
| `renderer` | `hardware` (Direct3D 11) or `software` | `hardware` |
| `scale` | Internal resolution of the hardware renderer: `1` to `8` times the PS1's, or `0` to follow the screen | `4` |
| `scaling` | How the picture is scaled to the window: `nearest` keeps hard pixels, `bilinear` smooths them | `nearest` |
| `filter` | Texture filtering of the hardware renderer: `off` or `bilinear` | `off` |
| `antialias` | Antialiasing of polygon edges in the hardware renderer: `0` (off), `2`, `4` or `8` samples a pixel | `0` |
| `stable_geometry` | `1` draws polygons from exact positions with their depth, so models do not wobble and textures do not bend (hardware renderer); `0` rounds them as the PS1 does | `0` |
| `pillarbox` | `1` keeps the 4:3 picture; `0` stretches it to the window | `1` |
| `dither` | `1` keeps the PS1's dithering; `0` gives full colour without banding | `1` |
| `vsync` | `1` waits for the monitor's refresh, and runs the game's clock from it when the monitor is at 60 or 120 Hz | `1` |
| `skip_intros` | `0` plays the logos and intro movie; `1` starts at the title menu (Start or Options); `2` starts the game at Episode 1 | `0` |
| `episode` | Starts the game in that episode, using the game's own number: `0`, `1` and `2` (Uranian Spaceport), `7` (Uranian Dunes), `8` (Uranian Caves), `9` (Depths of Uranus), `12` (Alienville), `15` (The Spire Maze), `17` (Bosc's Fortress), `23` (Alien Ruins), `14` (The Sewers), `24` (Alien Ruins), `21` (Bosc's Throne Room). Only the first game started takes it; `-1` starts normally | `-1` |
| `mouse_invert` | `1` inverts vertical mouse aiming | `0` |
| `mouse_sensitivity` | Mouse aiming speed, for example `1.5` | `1` |
| `trace` | `1` writes a performance line every second to `blasto.log` | `0` |

The game runs at 30 frames a second, as on the PS1. Those frames can only be
shown evenly when the monitor runs at 60 or 120 Hz. At other rates, such as
75 or 144 Hz, some frames stay on screen longer than others and motion
stutters. Use `display=fullscreen` or `display=borderless` with a 60 Hz
`resolution`, for example `1920x1080@60`, to switch the monitor to 60 Hz while
you play. Fullscreen gives the desktop its own mode back whenever you switch
away from the game; borderless keeps the game's mode until the game closes.

On a screen wider than 4:3, `display=horplus` ("Hor+ (widescreen)" in the
launcher) fills it without stretching the picture: the levels are drawn wider
and show more at the sides, with the same height of view as on the PS1. It
takes the shape of the monitor, up to about 2.6:1. The status displays and
menus stay in the 4:3 middle, and the title menu, the movies and the map
picture, which were made in 4:3, keep that shape. Add `horplus=1` to a
different `display` to have the wide view there, for example in a window.

The game writes problems and crashes to `blasto.log` next to `blasto.exe`.
Include it when you report an issue.

### Controls

| Action | Keyboard and mouse | Controller (XInput) |
| --- | --- | --- |
| Move | W A S D or the arrow keys | D-pad or left stick |
| Jump; skips each logo at start-up | Space | A |
| Shoot | Left mouse button | X |
| Aim (the mouse moves the reticle) | Right mouse button or Q | LB |
| Special weapon | Middle mouse button or X | B |
| Use (red switches), or back in menus | E or Esc | Y |
| Walk | Left Ctrl | RB |
| Strafe left / right | Left Shift / Right Shift | LT / RT |
| Start / pause | Enter | Start |
| Map (Select) | M | Back |

## How it's put together

- `decomp/`: the decompilation (a submodule). The same C builds the
  PlayStation executable and, with `PLATFORM_PC` defined, this port. Changes
  for the PC sit under `#ifdef PLATFORM_PC`, so the decompilation still
  builds a matching PS1 executable.
- `port/src/psx/`: the native PlayStation layer:
  - the PsyQ library replacements (`libgpu`, `libgte`, `libcd`, `libsnd`, `libpad` and the rest);
  - the Direct3D 11 and software renderers;
  - the disc reader and the MDEC movie decoder;
  - the SPU and memory card emulation;
  - the Windows platform code.
- `port/src/overlay/`: PC support code for the game's executables. They're
  built as DLLs (`frontend.dll`, `blasto.dll`) that the host loads the way
  the PS1 loaded its overlays.
- `port/src/host/`: `blasto.exe`, the host.
- `port/src/launcher/`: `launcher.exe`.
- `port/tools/`: scripts the build runs. Among them, `mips2c.py` translates
  the game's hand-written GTE assembly into C, instruction by instruction.

## Legal

Blasto is © its respective owners. This project isn't affiliated with or
endorsed by them, and it doesn't include or distribute any of the game's
data. You need your own copy of the game to play it.

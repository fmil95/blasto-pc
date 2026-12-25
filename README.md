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

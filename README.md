<h1 align=center>re_tasm-nx</h1>

<p align=center>An unofficial Nintendo Switch port of <b>The Amazing Spider-Man</b> (Xbox 360), made by static recompilation.</p>

> [!IMPORTANT]
> This is a fan project. It is not affiliated with or endorsed by Activision, Marvel, Nintendo or Microsoft.
> **No game files are included, here or in the releases.** You need your own copy of the Xbox 360 game. Do not ask for
> game files, and do not share builds or packages that contain them.

## What it is

re_tasm-nx runs the Xbox 360 version of The Amazing Spider-Man (2012) natively on the Nintendo Switch, from your own copy
of the game. It is not an emulator: the game's PowerPC program was translated ahead of time into ARM64 code for the
Switch's CPU, so the game runs as a regular homebrew program.

### How it works

- **The program:** the game's `default.xex`, with title update 2, is translated function by function into C++ by the
  [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk)'s static recompiler, then compiled for the Switch with LTO and a
  profile of real play (PGO). The SDK's Switch layer stands in for the Xbox 360 kernel and system: files, threads,
  memory, audio (the game's Wwise engine, on its own core), input, saves, profiles and achievements.
- **The graphics:** [reNut](https://github.com/masterspike52/reNut)'s renderer takes the game's Direct3D 9 calls and draws
  them with deko3d, the Switch's own GPU API. The game's Xenos shaders are translated ahead of time to GLSL and
  compiled for the Switch's GPU, and the compiled ones are kept on the SD card.
- **The game's data** (textures, models, sounds, videos, text) is never part of this project: the NRO reads it from your
  disc's files, or straight from its ISO, at run time.

### Features

- **The whole game:** the story to the end, the open city, the DLC challenges and title update 2, in English, French,
  German, Italian and Spanish as on the disc.
- **A start menu** before the game: it checks your files (the base game as files or as an ISO, title update 2, each
  DLC) and says what is missing or the wrong version, installs title update 2 by itself, and shows the steps when
  something is not there.
- **The port's menu** (from the start menu, or A+B+X+Y+L+R in game), in the game's five languages:
  - Graphics and performance, with a profile for handheld and one for docked (ZL / ZR) and the presets Default,
    Xbox 360 and Custom: frame rate cap, fixed or dynamic resolution, city crowds and detail distance, effects.
  - Interface: language, Xbox or Nintendo button pictures (they change at once, with no restart), Nintendo-style A/B in
    the game's menus, the menu's colour, a small FPS counter.
  - Controls: the button mapping per player, laid out as the Switch's buttons, and rumble.
  - Achievements: every achievement of the game with its icon, what unlocks it and its Gamerscore; a small notice with
    the icon pops up when one unlocks.
- **A HOME Menu icon:** open the NRO once from the Album and press A to install a shortcut that starts it as a full
  application, with the memory and the fourth CPU core the game needs.
- **QR codes** on the start menu to this repository and to the author's support page.

### Status

Tested on a retail Switch at stock clocks, handheld:

- The story can be played to the end. The DLC challenges and title update 2 work.
- Interiors run at about 30 fps. The open city runs at about 25-30 fps; the game lowers city crowds and detail distance by
  itself (Auto) while frames are slow, and the 3D resolution moves between 540 and 720 lines.

## What you need

- A Switch that runs homebrew (Atmosphère), with a recent firmware.
- Your own Xbox 360 disc of The Amazing Spider-Man (title ID 415608B5): its ISO, or its files extracted (`Default.xex`,
  `Data` and `Video`, about 7 GB in all). On a FAT32 card, split an ISO into parts of under 4 GB first.
- **Title update 2** for the game (its `TU_...` file), from your own console.
- Optional: the game's DLC packages (Xbox LIVE content files), from your own console.

## Installing

The [releases page](https://github.com/daitama/re_tasm-nx/releases) has two NROs. Pick one way:

**A. The web installer (recommended).** Open the
[web installer](https://daitama.github.io/re_tasm-nx-installer/), choose the release's `re_tasm-nx.nro` and your
extracted disc (or the ISO), and it makes a zip with the NRO, the game's shaders and, when ticked, the shaders compiled
for the Switch's GPU, so the first visit to each area does not stutter. It runs in your browser: your files are read
on your computer and never uploaded. Copy the zip's `switch/` folder to the SD card, then your game's files as below.

**B. The NRO with the shaders built in.** Copy the release's `re_tasm-nx-full.nro` to the SD card as
`re_tasm-nx.nro` (no other file needed; it is larger, and the shaders are compiled as they are met).

Either way, the SD card holds:

```
sdmc:/switch/re_tasm-nx/re_tasm-nx.nro
sdmc:/switch/re_tasm-nx/game_root/Default.xex      your extracted disc (or the .iso)
sdmc:/switch/re_tasm-nx/game_root/Data/
sdmc:/switch/re_tasm-nx/game_root/Video/
sdmc:/switch/re_tasm-nx/dlc/TU_...                 title update 2
sdmc:/switch/re_tasm-nx/dlc/...                    DLC packages (optional, sub-folders are fine)
```

1. Start it as a full application, through a **forwarder**: open the NRO once from the Album and install its HOME Menu
   icon (A), or use Sphaira's "Install Forwarder" on the NRO. The game needs nearly all of the console's memory, which
   the album (applet) mode does not have.
2. The start menu checks your files and says what is missing or the wrong version. Title update 2 is installed from
   `dlc/` at the first start. When every line is ticked, press **Start**.

Updating from a build that used `sdmc:/switch/tasm-nx/`: rename that folder to `re_tasm-nx` and its NRO to
`re_tasm-nx.nro`, then install the HOME Menu icon again. The saves move from `renut/` to `userdata/` by themselves.

The port uses the console's fourth core (Wwise audio and part of the renderer run there). If your forwarder only gives
it three, the NRO writes `atmosphere/contents/<forwarder id>/exefs/main.npdm` once, and the next start has four.

## Settings and controls

- **Start menu → Settings**, or hold **A+B+X+Y+L+R** in game: the port's menu (language, frame rate cap, dynamic
  resolution, city crowds and detail, effects, rumble, controller layout, Nintendo-style A/B in the game's menus, FPS
  counter, ...).
- `sdmc:/switch/re_tasm-nx/tasm.toml` holds the same options and the button mapping per player. It is written at the first
  start; delete it to get the defaults back. Extra lines go above the first `[table]`.
- Saves, the profile and achievements are kept in `sdmc:/switch/re_tasm-nx/userdata/` (an older build's `renut/` folder is
  moved there at the first start).
- **The first visit to each area can stutter**, and some things may appear a moment late: the console compiles the shaders
  it meets for the first time and keeps them in `deko3d_shaders.bin` and `pipeline_list.bin` next to the NRO. Keep both
  files when you update the NRO. Without them nothing breaks, they are only made again.

## Known issues

- A rare crash while loading, seen once in testing.
- Busy city streets can still drop below 30 fps.

## Building from source

Windows, with LLVM clang and the Visual Studio Build Tools (CMake, Ninja), devkitPro (devkitA64, libnx, deko3d) and
Python 3 with `xxhash` and `Pillow`. The code generator and the shader tools read your own game, so nothing made from it
is in this repository (`app/generated`, `app/assets`, `out/` and `app/out/` are ignored).

1. Extract your disc (`tools/extract_iso.py`) and put title update 2's `Default.xexp` next to `Default.xex` (the
   NRO's start menu writes it into `game_root` on the SD card when it installs the update; copy it from there). Make
   `app/assets` point at the folder that holds them (a junction: `mklink /J app\assets <folder>`). The code is
   generated from the updated program.
2. The host tools, once: `tools\build_host.bat` (the code generator), `tools\build_glslang.bat` (glslangValidator,
   for the renderer's EDRAM shaders) and `tools\deko3d_build_tools.bat <SPIRV-Cross source>` (a checkout of KhronosGroup/SPIRV-Cross; SPIRV-Cross and the
   PC uam, with devkitPro's MSYS2 clang).
3. `tools\build_pc.bat`: code generation (`app/renut_manifest.toml`), the post-codegen passes
   (`tools/post_codegen.py`), the shader dump (`out/renut_shader_dump`: the containers in the program and in the `.pkz`
   packages, `tools/renut_shader_dump.py` and `tools/pkz_shader_dump.py`) and the shader translation.
4. `powershell -File tools\switch_shaders.ps1`: the Switch shaders (GLSL for deko3d, `app/out/renut_switch`).
5. `tools\build_switch.bat`: the NRO, in `app/out/switch/`.

About 370 of the game's shaders are made while it runs and are in no file of the disc, so a first build lacks them:
the NRO draws without each one the first time and saves it to `/switch/re_tasm-nx/shader_capture/` on the SD card (the PC
build to `app/out/pc/shader_capture/`). Copy those into `app/out/pc/shader_capture/`, then build again from step 3.

For the NRO to share, `tools\build_switch_release.bat` (`app/out/switch-release`, about an hour): LTO, the PGO profile
in `pgo-inplace/`, the player's log files and `TASM_PUBLIC` (no `out/tasm_patch.bin`; the icon is `tools/switch/icon/tasm_icon.jpg` when you have one, else the
project's plain icon).

The profile holds execution counts only, no game code. It fits the code generated from the disc's program with title
update 2; a function that differs is compiled without it. A few SDK files have no counts in this repository, because GCC
ties theirs to the folder they were built in.

[docs/building.md](docs/building.md) describes the shared base in detail (it was written for the base's first game, so
its file names are that game's).

A build for others must not contain anything from the game beyond the translated program and shaders: leave out
`out/tasm_patch.bin` (button pictures and texts `tools/tasm_patch.py` takes from a Wii U copy, for your own use) and any
cover art in `tools/switch/icon/tasm_icon.jpg`. Without them the NRO uses Kenney's Nintendo button pictures and this project's
plain icon.

## Credits

Built on the work of many projects; [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) lists them with their licenses. In
short: [reNut](https://github.com/masterspike52/reNut)'s renderer by masterspike52, the Switch ports and
[katamari-nx](https://github.com/ChanseyIsTheBest/katamari-nx) by ChanseyIsTheBest that this tree comes from,
masseffect-nx, nfsmw-nx and NFSMW Recompiled, the [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk) with parts of
[Xenia](https://xenia.jp), and [XenosRecomp](https://github.com/hedge-dev/XenosRecomp).

## License

GPL-3.0 ([LICENSE](LICENSE)) for `app/`, `tools/` and `docs/`; `sdk/` is BSD-3-Clause and `shaders/` MIT, as
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) explains.

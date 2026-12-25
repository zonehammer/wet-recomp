<p align="center"><img src="docs/banner.jpg" alt="WET Recompiled - native PC port" width="100%"></p>

# WET Recompiled

A native Windows port of **WET** (Xbox 360, 2009) made by **static recompilation**: the
game's PowerPC code is translated to C++ and compiled for x64, then run on a small
runtime that plays the part of the console. Graphics and audio use
[Xenia](https://github.com/xenia-project/xenia)'s GPU and audio emulation; the
recompiler is [XenonRecomp](https://github.com/hedge-dev/XenonRecomp).

**This repository contains no game data.** You need your own copy of WET (title ID
`425307DB`). The build extracts your disc and generates the C++ on your machine;
nothing derived from the game is ever committed.

## Features

- Plays through the game: Direct3D 12 rendering (Vulkan fallback), full audio, saves,
  intro and cutscene videos.
- **Any frame rate from 30 to 360 FPS** (or match the monitor) at the correct game speed; G-Sync / FreeSync work.
- **Even frame pacing**: with V-Sync on and an FPS setting that divides the screen's refresh rate
  (40 at 120 Hz, 60 at 60, 120 or 240 Hz), every frame stays on screen for the same number of
  refreshes (Direct3D 12). `WET_PRESENT_INTERVAL=0` turns it off, `1` to `4` force the number.
- **Resolution scaling** to 1440p or 4K, **AMD FSR / CAS** and **NVIDIA Image Scaling**,
  FXAA, and a **film grain** slider.
- **Picture settings**: brightness, contrast, gamma and colour (saturation), in the launcher
  and F1 > Graphics.
- **Controllers**: Xbox, PlayStation 4/5 including the DualSense Edge (USB or Bluetooth, SDL 2.30),
  Switch Pro and others, with rumble. Every connected controller plays as Rubi (the one used last), so handhelds such as
  the ROG Ally and Steam Deck work without a sign-in prompt.
- **Keyboard and mouse**: WASD movement and mouse aim, with on-screen button prompts
  that show your keys and mouse buttons (or Xbox / PlayStation symbols with a controller).
- **Five languages** (English, German, French, Spanish, Italian; text and speech), chosen
  automatically from Windows or in the settings.
- **Options the console didn't have**: field of view, widescreen / ultrawide, and
  motion blur, depth of field and camera shake on or off.
- **Achievements** with on-screen pop-ups and a list in the overlay.
- **Shader cache**, built in the background so the game starts straight away; shader
  compilation stutter only happens once.
- **Settings picked for your graphics card** on the first start.
- A **launcher** and an in-game settings menu (**F1**, or Back + Start) made like grindhouse film:
  the same sections, options and lettering in both, and both work with a mouse, a keyboard or a
  controller (LB / RB change section, A selects, B goes back; Start plays from the launcher).
- **Handheld preset** (launcher and F1): one click for handheld PCs such as the ROG Ally
  (720p upscaled with AMD FSR, FXAA, 40 FPS, V-Sync, shaders built before play).
- **Photo mode** (F5): freeze the game, hide the HUD and fly a free camera; **F12** screenshots.
- **Your own music**: a playlist from a folder (MP3, M4A, FLAC, WAV, WMA) instead of the
  game's music, either a new song whenever the game's music starts or all the time; media keys
  skip. Set it up under Music in the launcher or F1; the game's own music is
  muted while your songs play.
- **Rubi's outfit colour** (her top and trousers): Original, red, blue, black, white, green, purple or pink
- **Rubi's hair colour**: Original, blonde, platinum, red, pink, blue, purple, green or brown
  (Customise, in the launcher and F1; changes straight away).
- **Skip intro movies**, **16x texture filtering** and an automatic **save backup** at each
  start (the last 10 are kept in `game\hdd\save-backups`), all on by default.
- **Quit to desktop** from the pause menu (hold Back / Backspace) or the F1 overlay.

## What's new in 0.3.8

- New launcher and F1 menu, drawn for WET: film strips, poster lettering, a katana and bullets.
  Every option is in both, and the launcher now works with a controller too.
- New in the F1 menu: Reset to defaults, Shader cache, Build shaders first and a Music section.
- Fast memory tracking is now off unless you turn it on: it could make textures or models glitch.
- V-Sync applies at once, and the handheld preset turns it on for even frame pacing.
- The fixes our newest recompilations have, in the recompiler, kernel and renderer. Shaders are
  built once more after this update.

## Building (Windows 10/11, 64-bit)

You need your WET disc image. Visual Studio is **not** required. Tested with the US/EU disc
(Redump: *WET (USA, Europe) (En,Fr,De,Es,It)*, SHA-1 `56f459e11ee9a7b3b7ce786d0d36cc1c331b5749`);
other dumps of the same disc (title ID `425307DB`) should work too.

**The easy way: WetSetup.exe.** Download it from the
[latest release](https://github.com/zonehammer/wet-recomp/releases/latest), pick your ISO
(or a folder with an already extracted disc, from extract-xiso, Xenia and so on) and a
folder, press Install. It downloads whatever tools are missing (Git, CMake, Ninja,
Clang, Python - into the install folder, nothing system-wide), the source code, extracts
your disc and builds; then the desktop shortcut starts the launcher. Run it again to
update and rebuild, or use **Update now** in the launcher (Help > Check for updates) when a
new release is out. The first build takes 10-30 minutes and about 14 GB of disk; tick
**Free up space** to delete the build tools and leftovers afterwards (2-4 GB; the next
update gets them again), and **Delete the disc image** if you don't need the ISO any more.
The launcher's **Saves** button backs up and imports saves (from a backup zip, Xenia or
another PC), and **Clean up** frees disk space or clears the shader cache.

**By hand:**

**1. Install the tools** (once):

- [Python 3](https://www.python.org/downloads/) (tick "Add python.exe to PATH") and
  [Git for Windows](https://git-scm.com).
- CMake and Ninja: `pip install cmake ninja`
- Clang: the latest **llvm-mingw** release (`llvm-mingw-<date>-ucrt-x86_64.zip` from
  [github.com/mstorsjo/llvm-mingw/releases](https://github.com/mstorsjo/llvm-mingw/releases)),
  unzipped to e.g. `C:\llvm-mingw`, with its `bin` folder added to your `PATH`.

**2. Build** (Command Prompt or PowerShell):

```bat
git clone --recursive https://github.com/zonehammer/wet-recomp.git
cd wet-recomp
python tools\build.py --iso "D:\path\to\WET.iso"
```

This extracts the disc into `game\extracted`, recompiles `default.xex` into
`generated\ppc` and builds everything. The first build compiles ~250 MB of generated C++
(5–15 minutes on a modern CPU); later, `python tools\build.py` only redoes what changed.

*With Visual Studio 2022 and "C++ Clang tools for Windows"*, run
`python tools\build.py --toolchain clang-cl` from an x64 Native Tools prompt instead.

**3. Play**: `build\runtime\WetLauncher.exe` (settings, then Play) or
`build\runtime\WetRecomp.exe` (straight in).
For your own picture behind the launcher, put `launcher_background.png` or `.jpg` (16:9) next to it.

**Ready-to-run folder**: `python tools\package.py --with-game --with-saves --zip` makes
`dist\WET-Recomp-<version>` with the launcher, the game exe, a player README and the
licence notices. It contains code translated from your copy of the game, so it is for
**your own machines only**: don't upload or share it.

## Steam Deck, Bazzite and other Linux (experimental)

> **Linux support is experimental and not actively worked on.** It's provided as is: it
> builds and runs under Proton (tested on a ROG Ally with Bazzite), but Linux-specific
> problems may not get fixed. Windows is the supported platform.

The game is built as the Windows program and runs with Proton. Everything is built on the
Deck / PC itself from your disc image; no root and nothing installed system-wide (the
tools go into the install folder). You need git and python3, which SteamOS and Bazzite
already have. On the Deck, use Desktop Mode and open Konsole:

```sh
git clone https://github.com/zonehammer/wet-recomp.git ~/wet-setup
python3 ~/wet-setup/tools/setup_linux.py --iso "$HOME/path/to/WET.iso"
```

Keep the quotes around the disc image's path: file names like `Wet (USA).iso` have spaces
and brackets, which the terminal otherwise reads as part of the command ("syntax error near
unexpected token"). Dragging the file into the Konsole window types its path for you.

It downloads CMake, Ninja, llvm-mingw and (when there's no clang) zig into `~/WET-Recomp/tools`,
builds the latest release into `~/WET-Recomp/wet-recomp`, and prints what to add to Steam:
`build/windows/runtime/WetLauncher.exe` as a non-Steam game, with Proton forced in its
Compatibility settings. The first build takes a long time on the Deck (an hour or more);
run the same command again (without `--iso`) to update.

By hand: `python3 tools/build.py --iso ... --llvm-mingw <llvm-mingw folder>` (needs clang,
CMake and Ninja).

Settings for handhelds, and what limits performance there:
[docs/handheld-performance.md](docs/handheld-performance.md).

## Controls

| Action | Controller | Keyboard / mouse |
|---|---|---|
| Move | Left stick | WASD |
| Camera / aim | Right stick | Mouse |
| Shoot / LT | RT / LT | Left / right click |
| A / B / X / Y | A / B / X / Y (PlayStation: Cross / Circle / Square / Triangle) | Space / Esc / X / Y |
| Bumpers / triggers | LB / RB, LT / RT | Q / E, Z / C |
| D-pad, Start, Back | D-pad, Start (Options), Back (Share / touchpad) | Arrows, Enter, Backspace |
| Stick clicks | L3 / R3 | Left Shift / V |

Every keyboard key can be rebound: in the F1 overlay (Keyboard bindings: click an
action, press a key), with the launcher's **Key / mouse...** button (mouse buttons too), or in `wet.ini`
(`key_a = SPACE`, two keys as `key_lb = Q, F`).

| Key | |
|---|---|
| F1 | Settings overlay (General, Display, Graphics, Performance, Controls and Achievements tabs; Quit to desktop); frees the mouse. On a controller, hold **Back + Start** (View + Menu; Create + Options on a DualSense): d-pad or left stick moves, A picks, B goes back or closes, LB / RB change tab |
| F5 | **Photo mode** (also L3 + R3): the game freezes, the HUD hides, a free camera flies anywhere (WASD / left stick, mouse / right stick, E / Q up and down, Shift faster, clicks or triggers zoom, Y HUD, Space / A screenshot, X reset, Esc / B leave) |
| F6 | Cycle the frame rate |
| F11 | Fullscreen |
| F12 | Screenshot to `screenshots\` (the game's picture at its full rendering resolution, without overlays) |
| F8 | Save the next 48 frames to `frames\` (bug reports; only with `WET_DEBUG_KEYS=1`) |
| F10 | Profiler on/off (`profile.txt`, bug reports; only with `WET_DEBUG_KEYS=1`) |

The launcher and the F1 overlay show the same settings and save to the same `wet.ini`, so a
setting changed in one shows in the other.

In the pause menu, **hold Back (Backspace) for 1.5 seconds to quit to desktop**.

Settings live in `wet.ini` next to the exe; the mouse buttons can be rebound there
(`mouse_left = RT` ...) as well as the keys. Widescreen / ultrawide (`widescreen = 1`, also in F1 and the launcher) fills 21:9 and
32:9 screens with a wider view and keeps the HUD 16:9 in the middle. The field of view is `fov` (horizontal degrees at 16:9, 90 = original; also in F1 and
the launcher). With mouse aim on, the mouse turns the third-person camera by an angle
per pixel moved (native mouse look, as nikolaygorb/WetRecomp does it: no stick dead
zone, curve, turn speed or slow-motion scaling); `mouse_sensitivity` 1-200 sets the
angle. Elsewhere (turrets, menus) direct mouse aim (`mouse_direct`) turns as far as the
mouse moves with no stick speed limit, or the mouse acts as a stick with it off. `language` picks the game's
language (0 = the Windows language, 1 English, 3 German, 4 French, 5 Spanish, 6 Italian)
and `button_prompts` the prompt symbols (0 automatic, 1 Xbox, 2 PlayStation, 3 keyboard /
mouse). Saves, `achievements.ini` and the shader cache are in
`game\hdd`. `WetRecomp.exe --console` shows the log live; `wet.log` always has it.

## Testing a build

`python tools/soak_test.py` starts the game with an empty save folder and plays it with
scripted input: New Game, into the first level, a couple of minutes of moving and shooting,
the pause menu, then a clean exit. It fails on a crash, a hang (the log stops) or an early
exit, and lists any unimplemented system functions the game called. Logs go to `soak\`.
`--runs 3` repeats it; `--script` takes your own steps (see `runtime/src/input.cpp`).
`--record` lets you play it once yourself (from an empty save folder, until you quit);
after that every run replays your recording (`soak\recording.txt`) instead of the script.

## How it works

1. `tools/prepare_game.py` extracts the disc into `game/extracted/`.
2. A patched XenonRecomp translates `default.xex` into ~440 C++ files in `generated/ppc/`,
   guided by `config/WET_config.toml` and `config/WET_switch_tables.toml` (jump tables found
   by `tools/find_jump_tables.py`).
3. `runtime/` provides what the console did: guest memory with the 0xA/0xC/0xE physical
   views, threads and synchronisation, files, input, achievements and ~240 kernel/XAM
   functions.
4. The GPU commands the game submits run through Xenia's command processor, shader
   translator and caches (`runtime/src/gpu/xenia_bridge.cpp`); XMA audio is decoded by
   Xenia's decoder and played with XAudio2.

## Repository layout

```
config/       XenonRecomp configuration for WET
patches/      changes to XenonRecomp and Xenia (applied automatically by CMake)
runtime/      the host program (src/, src/kernel/, src/gpu/, xenia_shim/)
launcher/     the settings launcher
tools/        build.py, package.py, disc extraction and analysis scripts
cmake/        builds the parts of Xenia and SDL2 the runtime needs
ci/           stand-in for the generated code, for CI builds without game files
thirdparty/   XenonRecomp and Xenia (git submodules)
game/         YOUR game files (ignored by git)
generated/    generated C++ (ignored by git)
```

## Status and known issues

- Intro and cutscene videos run at 30 FPS ("Videos at 30 FPS", on by default) to avoid a
  flicker at the top of the picture caused by a timing race at higher frame rates.
- Achievements earned in saves from before achievement support aren't shown as unlocked.
- Tested on one game copy and a few PCs; please report problems with "Report a bug..." in the launcher (it zips `wet.log`, `wet.ini` and system info).

Planned work is in [ROADMAP.md](ROADMAP.md).

## Credits

- [XenonRecomp](https://github.com/hedge-dev/XenonRecomp) (hedge-dev) — the recompiler;
  [UnleashedRecomp](https://github.com/hedge-dev/UnleashedRecomp) showed how a finished
  recompilation project fits together.
- [Xenia](https://github.com/xenia-project/xenia) — GPU and audio emulation, and the
  reference for the console's behaviour.
- [SDL2](https://www.libsdl.org/), [Dear ImGui](https://github.com/ocornut/imgui),
  [FFmpeg](https://ffmpeg.org/), [NVIDIA Image Scaling](https://github.com/NVIDIAGameWorks/NVIDIAImageScaling).
- The menus' lettering: Barlow Condensed and Anton, under the SIL Open Font Licence (`menu/fonts`).

## Legal

WET Recompiled's own code is released under the [MIT licence](LICENSE); the third-party
projects keep their own licences. This project contains no game code or assets and is
intended for people who own a legitimate copy of WET. It is not affiliated with or
endorsed by Bethesda Softworks or Artificial Mind and Movement. WET is a trademark of
its respective owner.

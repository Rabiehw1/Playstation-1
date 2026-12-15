# Scarab

Scarab is a PlayStation emulator for [Arcadia](https://github.com/Rabiehw1/arcadia). It runs
the [Beetle PSX HW](https://github.com/libretro/beetle-psx-libretro) core inside a front end
of its own, so PlayStation games get the same experience as Arcadia's other emulators:
the Arcadia game menu on the Guide button, save states, memory cards, controller
remapping, rumble, logs and crash reports Arcadia can read.

Scarab is released for 64-bit Windows only. Every push to `main` builds a release with a
`manifest.json` that Arcadia installs from.

## Games and the BIOS

Scarab never uses a console BIOS. Games run on Scarab BIOS, built into the core: our
version of [OpenBIOS](https://github.com/pcsx-redux/nugget/tree/main/openbios), the
open-source PlayStation BIOS the PCSX-Redux authors wrote from scratch. There is nothing
to find or copy. Nearly every game runs on it; a few that rely on details of Sony's BIOS
do not start. Its source is in `external/scarab-bios` (see `SCARAB.md` there), and every
release builds it from that source.

Games load from `.cue`/`.bin`, `.chd`, `.pbp`, `.ccd`, `.toc`, `.m3u` (multi-disc sets)
and PlayStation executables (`.exe`).

## Using it

```
scarab [--fullscreen | --windowed] [--config-dir DIR] game.cue
```

Arcadia starts it as `scarab -config_path <data> -logs_path <logs> <game>`.

| Key or button | |
|---|---|
| Guide (Xbox) button, Select + Start held for a second, F2, Esc | Game menu |
| F5 / F7 / F6 | Save state / Load state / Next slot |
| F11, Alt + Enter | Full screen |
| F12 | Screenshot |
| Tab (held) | Fast forward |
| P | Pause |

Keyboard play on port 1: arrows, Z = Cross, X = Circle, A = Square, S = Triangle,
Q / W = L1 / R1, 1 / 2 = L2 / R2, Enter = Start, Right Shift = Select.

### The game menu

The same menu as Arcadia's other emulators: Resume game, Save state, Load state,
Controllers, Settings, Change disc (for multi-disc games), Screenshot, Restart game,
Manage saves and Return to library. Settings has every setting: Scarab's own (display,
sound, controllers and button mapping) and all of Beetle PSX's options, on pages named
after the core's categories. LB / RB change page.

### Files

Under the config folder (Arcadia's `data` folder for the console):

| | |
|---|---|
| `scarab.cfg` | Settings, in the Mupen64Plus INI format Arcadia edits |
| `saves/<game>.srm` | Memory card 1 |
| `saves/<game>.1.mcr` | Memory card 2 (kept by the core) |
| `states/<game>.state0` - `.state9` | Save states |
| `screenshots/` | Screenshots |
| `scarab.log`, `last-session.json` | The run's log and outcome, for Arcadia (in the logs folder) |

If the picture stops for ten seconds, Scarab logs what the emulator was doing and writes
`scarab-hang.dmp`; crashes write `scarab-crash.dmp`. The symbols to read them are in the
release's `-symbols.zip`.

## Building

The core is built with its own Makefile and MinGW-w64; the front end with CMake and
MSVC (SDL2 from vcpkg). See `.github/workflows/scarab-release.yml`.

```
sh external/scarab-bios/build.sh    # Scarab BIOS, into the core (needs gcc-mipsel-linux-gnu)
cd external/beetle-psx
make platform=win HAVE_HW=1 SCARAB=1 CC=x86_64-w64-mingw32-gcc CXX=x86_64-w64-mingw32-g++
# -> mednafen_psx_hw_libretro.dll, shipped as scarab-core.dll

cmake -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake
cmake --build build
```

`SCARAB=1` makes the core use its built-in Scarab BIOS only and links it without MinGW
runtime DLLs. `-DSCARAB_DEV_LINUX=ON` builds the front end on Linux for development and
the automated tests (`scarab --headless --frames N --dump DIR`); Linux is not released.

`tests/hello` is a small PlayStation program of our own that the release build runs to
check the picture and the controller end to end.

## Licence

GPL-2.0 (see `LICENSE`), as Beetle PSX. Third-party parts and their licences are listed
in `external/UPSTREAM.txt` and shipped in the package's `licenses` folder.

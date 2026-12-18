# Scarab BIOS

Scarab BIOS is the PlayStation BIOS Scarab runs games on. It is
[OpenBIOS](https://github.com/pcsx-redux/nugget/tree/main/openbios), the open-source
PlayStation BIOS written from scratch by the PCSX-Redux authors, with Scarab's changes.
No part of it comes from Sony's BIOS.

## Credits and licence

OpenBIOS, and the rest of this folder, is copyright (C) 2019-2026 PCSX-Redux authors
and released under the MIT License (`LICENSE`). Scarab's changes are copyright (C) 2026
Scarab contributors and released under the same MIT License. Both notices go with every
copy of Scarab BIOS, in source or built into Scarab.

Third-party parts it builds with:

- EASTL and EABase (`third_party/`), BSD 3-Clause (their `LICENSE` files and
  `third_party/EASTL/3RDPARTYLICENSES.TXT`).

## Source

From [pcsx-redux/nugget](https://github.com/pcsx-redux/nugget) at commit
`8a116567ad5202c53161266eaa2b9cc80460c689`, the version PCSX-Redux build
30495.20261107.24 uses. Only what the BIOS build needs is kept: `openbios` (here `scarabbios`), `common`,
`monitor` (headers the kernel includes), `shello` (the boot animation), `shell` (its
music), `modplayer`, `psyqo` (without its examples), EASTL and EABase (without tests,
benchmarks and documentation), and the shared build files. nugget's own README is
`NUGGET-README.md`.

## Scarab's changes

- The built-in image uses the firmware's fast boot mode. It omits the
  animated shell and its music while retaining the kernel, CD-ROM bootstrap
  and the shell entry point used to launch PS-X EXE programs. This applies
  both to standalone launches and launches from Arcadia.

- `scarabbios/main/main.c`: the kernel's start-up banner reads
  "PS-X Realtime Kernel Scarab BIOS" and credits OpenBIOS and Scarab.
- `scarabbios/kernel/misc.c`: GetSystemInfo(2) names the kernel "Scarab BIOS".
- `scarabbios/kernel/alloc.c` implements word-aligned user allocations with the
  size and free flag immediately before each returned pointer.
- Everywhere: the source says Scarab BIOS where nugget says OpenBIOS. The `openbios`
  folder is `scarabbios`, `common/kernel/openbios.h` is `common/kernel/scarabbios.h`,
  and names such as `OPENBIOS_*`, `getOpenBiosApiVersion()` and `__openbios_*` are
  `SCARABBIOS_*`, `getScarabBiosApiVersion()` and `__scarabbios_*`. Credits, licence
  notices, links to nugget and `scarabbios/COMPATIBILITY.md` (which lists emulators
  that ship nugget's OpenBIOS) keep the OpenBIOS name.

The eight-byte "OpenBIOS" mark near the start of the ROM (`scarabbios/boot/psx.s`) is
left as it is: tools use it to recognise this family of BIOSes.

The core finds Scarab BIOS's shell call by its banner (`find_bios_shell_call` in
`external/beetle-psx/libretro.c`), which it needs to start `.exe` programs. Keep the two
in step if the banner changes.

## Building

```
sh external/scarab-bios/build.sh
```

This builds the BIOS with a MIPS cross-compiler (on Ubuntu, `gcc-mipsel-linux-gnu` and
`g++-mipsel-linux-gnu`) and installs it into the core as
`external/beetle-psx/deps/openbios/openbios.bin` and `openbios.bin.h`. Use the Debian versions listed in
`external/beetle-psx/deps/openbios/README.md` to regenerate release firmware.
Commit both generated files and the updated README digest together.

Run `sh external/scarab-bios/verify.sh` to build twice in temporary directories,
decode each compressed header and compare both file pairs with the tracked outputs and check the README digest.
At 84fab0d the checked-in MSYS2 build differed from Debian. Even relocating
one Debian toolchain changed the embedded GNU build ID. Stripping debug
information during linking removes that path dependence while retaining the ID.
A test-only edit to the firmware name in kernel/misc.c must fail verification
until the tracked pair is regenerated. To roll back, revert the firmware
change and generated files together, then rerun verification.

## Release checks

On Linux amd64 run `bash .github/scripts/core-checks.sh true true` from
a clean checkout with Docker installed. The two arguments select BIOS
and CHD respectively. The script pins the container image by digest and
uses the signed Debian package snapshot from 2026-11-23. It reads the
checkout without writing to it. The release workflow checks both suites
before tagging and compiles the exact verified header. Development
pushes and pull requests select tests by path. See the
`scarab-core-checks` artifact for the logs, including on failure.

Checks use only generated discs, the in-tree EXE and freely distributed
firmware. At 84fab0d the old test expected a slower boot without Skip
BIOS and chdman 0.276 failed to index a child image as a parent. The
quiet build now reaches the probe at frame 175 with both settings and
the direct EXE at frame 1. The test program changes background blue from
16 to 128 on Cross. The CHD suite uses a standalone copy of the child to
create a grandchild, then resolves the real three-image chain. All 12
file and memory-cache comparisons covered 2,400 sectors each with no
differences under ASan and UBSan. Revert the checks commit to restore
the previous workflow and harnesses. Revert the generated pair and
firmware build change together if returning to the original image.

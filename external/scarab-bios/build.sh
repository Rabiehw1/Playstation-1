#!/bin/sh
# Builds Scarab BIOS (OpenBIOS, with Scarab's changes) and installs it into the
# core: external/beetle-psx/deps/openbios/openbios.bin and openbios.bin.h, which
# the core decodes into its BIOS ROM.
#
# Needs a MIPS cross-compiler: on Ubuntu, gcc-mipsel-linux-gnu and
# g++-mipsel-linux-gnu (PREFIX and FORMAT below suit those; a mipsel-none-elf
# toolchain works with PREFIX=mipsel-none-elf FORMAT=elf32-littlemips).
#
#   sh external/scarab-bios/build.sh
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
DEPS="$HERE/../beetle-psx/deps/openbios"
PREFIX="${PREFIX:-mipsel-linux-gnu}"
FORMAT="${FORMAT:-elf32-tradlittlemips}"
JOBS="${JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)}"

# Build in a copy, so the source tree stays clean.
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp -R "$HERE/." "$WORK/"
# The linker computes a build ID embedded in ROM. Exclude debug information
# containing both temporary source paths and host toolchain include paths.
MAP="-ffile-prefix-map=$WORK=/scarab-bios"
LDFLAGS="-Wl,--strip-debug" make -C "$WORK/scarabbios" -j"$JOBS" BOOT_MODE=fast PREFIX="$PREFIX" FORMAT="$FORMAT" \
	CC="$PREFIX-gcc $MAP" CXX="$PREFIX-g++ $MAP"

# Keep the shell entry point for PS-X EXE loading, but never link the
# animated shell or its music into Scarab's built-in firmware.
"$PREFIX-nm" "$WORK/scarabbios/scarabbios.elf" > "$WORK/symbols"
if ! grep -q ' startShell$' "$WORK/symbols" || grep -q ' _binary_shell_bin_start$' "$WORK/symbols"; then
	echo "build.sh: expected the fast boot stub without the animated shell" >&2
	exit 1
fi
BIN="$WORK/scarabbios/scarabbios.bin"
if ! grep -a -q "PS-X Realtime Kernel Scarab BIOS" "$BIN"; then
	echo "build.sh: the image has no Scarab BIOS banner" >&2
	exit 1
fi
OUT=${BIOS_OUTPUT:-$DEPS}
cp "$BIN" "$OUT/openbios.bin"
sh "$DEPS/convert.sh" "$OUT/openbios.bin.h" "$OUT/openbios.bin"
echo "Scarab BIOS: $(sha256sum "$OUT/openbios.bin" | cut -d' ' -f1)"

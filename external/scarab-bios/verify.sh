#!/bin/sh
# Verify from the repository root without overwriting the tracked pair.
set -eu
cd "$(dirname "$0")/../.."
core=external/beetle-psx
tracked=$core/deps/openbios
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mipsel-linux-gnu-gcc --version
mipsel-linux-gnu-ld --version
cc --version
sha256sum "$core"/libretro-common/encodings/encoding_rzstd.c "$core"/tools/openbios/pack.c
for pass in first second; do
    out=$work/$pass
    mkdir "$out"
    BIOS_OUTPUT="$out" sh external/scarab-bios/build.sh
    cc -O2 -I"$out" -I"$core/libretro-common/include" \
        "$core"/tools/openbios/check_header.c \
        "$core"/libretro-common/encodings/encoding_rzstd.c \
        "$core"/libretro-common/encodings/encoding_xxh64.c -o "$out/check"
    "$out/check" < "$out/openbios.bin"
done
for file in openbios.bin openbios.bin.h; do
    cmp "$work/first/$file" "$work/second/$file"
    cmp "$work/first/$file" "$tracked/$file"
done
sum=$(sha256sum "$tracked/openbios.bin" | cut -d' ' -f1)
grep -F "openbios.bin\` SHA-256: \`$sum\`" "$tracked/README.md"

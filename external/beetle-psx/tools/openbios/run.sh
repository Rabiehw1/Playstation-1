#!/bin/sh
# OpenBIOS lane: the image matches the header built from it and the SHA-256
# in deps/openbios/README.md; then the built-in OpenBIOS boots a disc and a
# side-loaded EXE with Skip BIOS off and on (openbios_boot_test.c), and
# Skip BIOS reaches the disc's program sooner than the full boot does.
#
# usage: tools/openbios/run.sh [core] [--heap|--cd-dir|--kernel-prefix]
#   core defaults to the core in the tree root (MSYS2: the .dll)
#   --heap tests the user allocation ABI against a core built with the current
#   BIOS sources. Older checked-in bootstrap images lack this ABI.
#   --cd-dir tests changing and using the working directory on CD-ROM.
#   --kernel-prefix checks the zeroed low RAM prefix with a rebuilt BIOS.
set -e
cd "$(dirname "$0")/../.."
CC="${CC:-cc}"

case "$(uname -s)" in
   MINGW*|MSYS*|CYGWIN*)
      CORE="${1:-mednafen_psx_libretro.dll}"
      HOST=tools/openbios/openbios_boot_test.exe
      LIBS=""
      ;;
   *)
      CORE="${1:-./mednafen_psx_libretro.so}"
      HOST=tools/openbios/openbios_boot_test
      LIBS="-ldl"
      ;;
esac

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

# The image and what the tree says of it
sh deps/openbios/convert.sh "$WORK/openbios.bin.h"
cmp -s "$WORK/openbios.bin.h" deps/openbios/openbios.bin.h \
   || { echo "FAIL openbios.bin.h is not convert.sh's output for openbios.bin"; exit 1; }
sum="$(sha256sum deps/openbios/openbios.bin | cut -d' ' -f1)"
grep -q "$sum" deps/openbios/README.md \
   || { echo "FAIL README.md does not give openbios.bin's SHA-256 ($sum)"; exit 1; }
echo "ok   openbios image: header and README match ($sum)"
rm -f "$WORK"/*

[ -f "$CORE" ] || { echo "no core at $CORE - build it first (make)"; exit 2; }
case "$CORE" in
   /*) ;;
   *) CORE="$(pwd)/$CORE" ;;
esac

$CC -std=c89 -pedantic -Wall -Wno-long-long -O1 -Ilibretro-common/include \
   -o "$HOST" tools/openbios/openbios_boot_test.c $LIBS
HOST="$(pwd)/$HOST"

fail=0
for content in cd exe; do
   for skip in noskip skip; do
      (cd "$WORK" && $RUN "$HOST" "$CORE" $content $skip) \
         > "$WORK/$content.$skip.log" || fail=1
      cat "$WORK/$content.$skip.log"
   done
done
(cd "$WORK" && $RUN "$HOST" "$CORE" cd-bad-dir noskip) || fail=1
(cd "$WORK" && $RUN "$HOST" "$CORE" cd-root-id noskip) || fail=1
if [ "${2:-}" = --heap ]; then
   (cd "$WORK" && $RUN "$HOST" "$CORE" heap noskip) || fail=1
fi
if [ "${2:-}" = --cd-dir ]; then
   (cd "$WORK" && $RUN "$HOST" "$CORE" cd-dir noskip) || fail=1
fi
if [ "${2:-}" = --kernel-prefix ]; then
   (cd "$WORK" && $RUN "$HOST" "$CORE" cd-kernel-prefix noskip) || fail=1
fi
full="$(sed -n 's/.*from frame \([0-9]*\).*/\1/p' "$WORK/cd.noskip.log")"
fast="$(sed -n 's/.*from frame \([0-9]*\).*/\1/p' "$WORK/cd.skip.log")"
if [ -n "$full" ] && [ -n "$fast" ]; then
   if [ "$fast" -lt "$full" ]; then
      echo "ok   openbios Skip BIOS: frame $fast, full boot frame $full"
   else
      echo "FAIL openbios Skip BIOS: frame $fast, no sooner than full boot's $full"
      fail=1
   fi
fi
rm -f "$HOST"
exit $fail

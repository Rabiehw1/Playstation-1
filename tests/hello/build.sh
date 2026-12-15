#!/bin/sh
# Builds hello.exe (needs gcc-mipsel-linux-gnu).
set -e
cd "$(dirname "$0")"
mipsel-linux-gnu-gcc -O2 -march=r3000 -mabi=32 -mfp32 -msoft-float -mno-abicalls -fno-pic -G0 -ffreestanding -nostdlib \
	-fno-builtin -Wall -Wextra -T link.ld -Wl,--build-id=none -o hello.elf hello.c
mipsel-linux-gnu-objcopy -O binary hello.elf hello.bin
entry=$(mipsel-linux-gnu-nm hello.elf | awk '$3 == "start" { print $1 }')
python3 make-exe.py hello.bin hello.exe "$entry"
rm -f hello.elf hello.bin

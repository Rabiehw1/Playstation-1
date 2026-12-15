#!/usr/bin/env python3
"""Wraps a raw binary loaded at 0x80010000 in a PS-X EXE header."""
import struct, sys

data = open(sys.argv[1], 'rb').read()
entry = int(sys.argv[3], 16)
data += b'\0' * (-len(data) % 2048)
header = bytearray(2048)
header[0:8] = b'PS-X EXE'
struct.pack_into('<IIII', header, 0x10, entry, 0, 0x80010000, len(data))
struct.pack_into('<II', header, 0x30, 0x801ffff0, 0)
marker = b'Sony Computer Entertainment Inc. for North America area'
header[0x4c:0x4c + len(marker)] = marker
open(sys.argv[2], 'wb').write(bytes(header) + data)

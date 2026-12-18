# Scarab BIOS (based on OpenBIOS)

In Scarab, `openbios.bin` is Scarab BIOS: OpenBIOS from the PCSX-Redux
authors with Scarab's changes, built from `external/scarab-bios` (see its
`SCARAB.md` for the source revision, the changes and the credits).

- `openbios.bin` SHA-256: `e831c71a870b0a37d280c597b2fd5c2f3fa4aa9e08c99a0d43e91de075ccedb4`
  (built with mips64-elf GCC 16.2.0 under MSYS2 using
  `ASFLAGS=-Wa,-I.. PREFIX=mips64-elf FORMAT=elf32-littlemips`)

`openbios.bin.h` is the image as one zstd frame (`tools/openbios/pack.c`),
which the core decodes straight into the BIOS ROM. Rebuild both from source:

```sh
sh external/scarab-bios/build.sh
```

or, after replacing the binary by hand, regenerate the header:

```sh
sh deps/openbios/convert.sh
```

OpenBIOS is distributed under the MIT license in `LICENSE.txt`.

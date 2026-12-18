# Scarab BIOS (based on OpenBIOS)

In Scarab, `openbios.bin` is Scarab BIOS: OpenBIOS from the PCSX-Redux
authors with Scarab's changes, built from `external/scarab-bios` (see its
`SCARAB.md` for the source revision, the changes and the credits).

- `openbios.bin` SHA-256: `22e6f7bf32032b19da293da76aa54628e18925f31de85b40ea4a61562e09699a`
- Release toolchain on Debian trixie amd64: GCC 14.2.0-13cross1 for
  mipsel-linux-gnu, binutils 2.44-3cross1+nmu1+b1, host GCC 14.2.0-19.
  Compression uses the in-tree rzstd at level 9. CI records the exact
  packer and codec hashes for each run.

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

# Scarab BIOS (based on OpenBIOS)

In Scarab, `openbios.bin` is Scarab BIOS: OpenBIOS from the PCSX-Redux
authors with Scarab's changes, built from `external/scarab-bios` (see its
`SCARAB.md` for the source revision, the changes and the credits).

- `openbios.bin` SHA-256: `e91ec2fe6886db91f499f6cc2a8b37ae01945d53694826b9b817c2e48aa0bae4`
  (built with Ubuntu 24.04's mipsel-linux-gnu GCC 12.4)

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

"""Route NUL-separated git diff paths to the two Scarab regression suites."""
import sys

bios = chd = False
for path in sys.stdin.buffer.read().decode(errors="replace").split("\0"):
    core = "external/beetle-psx/"
    if path.endswith((".md", ".rst", ".txt")) and path != core + "deps/openbios/README.md":
        continue
    if path.startswith(("external/scarab-bios/", "tests/hello/", core + "deps/openbios/", core + "tools/openbios/")):
        bios = True
    elif path.startswith((core + "tools/chd/", core + "mednafen/cdrom/", core + "mednafen/cdstream.")):
        chd = True
    elif path.startswith((core, ".github/workflows/scarab-", ".github/scripts/core-")):
        # Both depend on the core build flags, libretro-common and disc bootstrap.
        bios = chd = True
print(f"bios={str(bios).lower()}\nchd={str(chd).lower()}")

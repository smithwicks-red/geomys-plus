# Building Geomys

## Prerequisites

- Linux host (cross-compilation)
- [Retro68](https://github.com/autc04/Retro68) toolchain built from source (68k only)
- CMake 3.1+
- A working C compiler for the host (GCC or Clang)

## Building the Retro68 Toolchain

Clone and build Retro68 (68k target only - no PowerPC or Carbon):

```bash
git clone https://github.com/autc04/Retro68.git
cd Retro68 && git submodule update --init && cd ..
mkdir Retro68-build && cd Retro68-build
bash ../Retro68/build-toolchain.bash --no-ppc --no-carbon --prefix=$(pwd)/toolchain
```

The toolchain is expected at `Retro68-build/toolchain/` relative to the repository root.

## Building Geomys

```bash
./scripts/build.sh
```

This produces:

- `build/Geomys.dsk` - 800K floppy disk image
- `build/Geomys.bin` - MacBinary encoded binary
- `build/Geomys.hqx` - BinHex archive
- `build/Geomys.sit` - StuffIt 1.5.1 archive containing Geomys and About Geomys
  (requires the shared `sit` tool at `~/emulators/tools/sit` — run
  `~/emulators/scripts/setup-sit.sh` once to bootstrap; skipped with a note if
  the tooling isn't installed)

The full path of created disk images is printed on completion.

## One Application

Geomys+ has a single configuration, with every feature below on, 3 windows and a 3584 KB partition. The smaller presets of the original Geomys (`lite`, `minimal`, `512ke`) are gone on purpose: they would leave out Gemini, which is what Geomys+ is for. Smaller Macs are served by [Geomys](https://github.com/ecliptik/geomys).

The feature flags remain for development.

## Feature Flags

The build system uses CMake feature flags to enable or disable components at compile time. Each flag can be toggled independently via command-line options (see below).

| Flag | Purpose | Geomys+ |
|------|---------|------|
| `GEOMYS_MAX_WINDOWS` | Max simultaneous windows | 3 |
| `GEOMYS_OFFSCREEN` | Offscreen double-buffer | ON |
| `GEOMYS_STATUS_BAR` | Status bar | ON |
| `GEOMYS_FAVORITES` | Favorites system | ON |
| `GEOMYS_COLOR` | 256-color support | ON |
| `GEOMYS_THEMES` | Theme system (16 themes) | ON |
| `GEOMYS_DOWNLOAD` | File downloads and image save | ON |
| `GEOMYS_GOPHER_PLUS` | Gopher+ protocol support | ON |
| `GEOMYS_GLYPHS` | Unicode glyph rendering | ON |
| `GEOMYS_CP437` | CP437 character set | ON |
| `GEOMYS_UTF8` | Auto-detected UTF-8 decoding | ON |
| `GEOMYS_STYLES` | Page format styles (text/icons) | ON |
| `GEOMYS_CACHE` | Local page caching | ON |
| `GEOMYS_CLIPBOARD` | Text selection and clipboard | ON |
| `GEOMYS_HTML` | HTML content stripping | ON |
| `GEOMYS_TELNET` | Telnet session info dialog | ON |
| `GEOMYS_SMOLNET` | Finger, Spartan, Nex, loading animations | ON |
| `GEOMYS_GEMINI` | Gemini over TLS | ON |


### Dependencies

- **CP437 requires GLYPHS** - enabling `--cp437` automatically enables `--glyphs` if it is not already on.
- **THEMES requires OFFSCREEN** - enabling `--themes` automatically enables `--offscreen` for flicker-free redraw.
- **UTF-8 shares the glyph table** - when `GEOMYS_GLYPHS` is on, `GEOMYS_UTF8` uses the curated glyph table's ASCII character as a fallback for code points outside Mac Roman.

- **GEMINI requires SMOLNET** - enabling `--gemini` automatically enables `--smolnet`; `--no-smolnet` turns both off.

### Small-internet protocols

`GEOMYS_SMOLNET` widens the selector kept with each item from 128 to 256 bytes, so directories take about 40% more memory. `GEOMYS_GEMINI` adds the TLS engine (about 110 KB) and uses 20 to 55 KB of heap while a Gemini page loads; it also makes a Random Seed and a Known Hosts file next to the preferences. With both off, nothing of this is compiled in.

The code is in `src/smolnet/` (see [SMOLNET_PLAN.md](SMOLNET_PLAN.md)) and `src/tls/`. Run its host tests with `./tests/smolnet/core/run_tests.sh`.

### UTF-8 Decoding

`GEOMYS_UTF8` auto-detects UTF-8 per line on both Gopher directory item titles and text-file content. A line that is valid multi-byte UTF-8 is transcoded to Mac Roman; otherwise it falls through to the existing CP437/Mac Roman path (so legacy CP437 ASCII art still renders). Detection is automatic with no UI. Umlauts and Western European accents map directly into Mac Roman; code points outside Mac Roman fall back to a curated glyph character, then accent-stripping transliteration, then `?` (CJK and emoji show `?`).

## Command-Line Flags

Individual feature flags can be toggled on or off. Use `--flag` to enable or `--no-flag` to disable:

| Enable | Disable | Feature |
|--------|---------|---------|
| `--offscreen` | `--no-offscreen` | Double-buffered rendering |
| `--statusbar` | `--no-statusbar` | Status bar |
| `--favorites` | `--no-favorites` | Favorites system |
| `--color` | `--no-color` | 256-color support |
| `--themes` | `--no-themes` | Theme system |
| `--download` | `--no-download` | File downloads and image save |
| `--gopher-plus` | `--no-gopher-plus` | Gopher+ protocol |
| `--glyphs` | `--no-glyphs` | Unicode glyph rendering |
| `--cp437` | `--no-cp437` | CP437 character set |
| `--utf8` | `--no-utf8` | UTF-8 decoding |
| `--styles` | `--no-styles` | Page format styles |
| `--cache` | `--no-cache` | Local page caching |
| `--clipboard` | `--no-clipboard` | Text selection and clipboard |
| `--html` | `--no-html` | HTML content stripping |
| `--telnet` | `--no-telnet` | Telnet session info dialog |
| `--smolnet` | `--no-smolnet` | Finger, Spartan, Nex, loading animations |
| `--gemini` | `--no-gemini` | Gemini over TLS |

### Window Count

Use `--max-windows N` to set the maximum number of simultaneous windows:

```bash
./scripts/build.sh --max-windows 3                # custom window limit
```

When `GEOMYS_MAX_WINDOWS` is 1, multi-window code compiles with zero overhead (no Window menu, no session switching). Cache slots scale automatically: 3 slots for 1 window, 4 for 2, 6 for 3+.

## Compiler Flags

The build targets Motorola 68000 with size optimization:

```
-m68000 -Os -ffunction-sections -fdata-sections -Wl,-gc-sections
```

- `-m68000` - Target 68000 CPU (Mac Plus compatible, no 68020+ instructions)
- `-Os` - Optimize for size
- `-ffunction-sections -fdata-sections -Wl,-gc-sections` - Dead code elimination

## Clean Build

```bash
rm -rf build/
./scripts/build.sh
```

## Disk Image Output

The build produces an 800K `.dsk` floppy image suitable for use with emulators (Snow, Mini vMac) or writing to physical floppy disks. The `.bin` (MacBinary), `.hqx` (BinHex), and `.sit` (StuffIt 1.5.1) formats can be transferred via serial or network to a real Macintosh or through text-only channels.

# Geomys+

Geomys+ is a browser for the small internet on classic Macintosh computers: [Gopher](https://en.wikipedia.org/wiki/Gopher_(protocol)), [Gemini](https://geminiprotocol.net/), Finger, [Spartan](https://github.com/michael-lazar/spartan) and [Nex](https://nex.nightfall.city/). Its reason to exist is Gemini on old Macs, encryption included. It is one application for 68k Macs and Power Macs.

It is a fork of [Geomys](https://github.com/ecliptik/geomys) by Micheal Waltz (ecliptik), who wrote the Gopher browser underneath: the windows, themes, favorites, Gopher+, downloads and everything else that makes it pleasant. If you want Gopher alone, or your Mac is too small for Gemini, his original is the one to get: it comes in editions down to a 512K Mac.

This fork is built by AI: its code and documents are written with [Claude Code](https://docs.anthropic.com/en/docs/claude-code), directed and tested by smithwicks-red. The original was built the same way.

> **Status: 1.4.0 is a test version.** The first test build runs well on a real PowerBook G3 (Pismo). Other Macs, System 6 and System 7 haven't been tried yet; reports are welcome.

<p align="center">
<a href="#protocols">Protocols</a> · <a href="#download">Download</a> · <a href="#features">Features</a> · <a href="#keyboard-shortcuts">Keyboard Shortcuts</a> · <a href="#themes">Themes</a> · <a href="#building">Building</a> · <a href="#testing">Testing</a> · <a href="#acknowledgments">Acknowledgments</a> · <a href="#license">License</a>
</p>

## Protocols

| Protocol | Try | Notes |
|----------|-----|-------|
| Gopher | `gopher://sdf.org` | All of Geomys, Gopher+ included. A bare host name means Gopher. |
| Gemini | `gemini://geminiprotocol.net/` | TLS 1.3 and 1.2 built in, no extensions to install |
| Finger | `finger://happynetbox.com/random` | `user@host` works too |
| Spartan | `spartan://spartan.mozz.us/` | Prompt links ask for text |
| Nex | `nex://nightfall.city/` | |

Geomys+ opens on a home page of its own, with a short welcome and places to begin. It is built in, so it is there without a network; choose Options > Home Page to start elsewhere.

Links between them just work, also from a Gopher menu's `URL:` items. Web links go to your web browser. While a page loads, a small ASCII picture keeps you company: a gopher digging, a Gemini capsule drifting in orbit, a pointing hand, a sword, a night train. It plays through once even if the page is quick; click or press a key to skip it.

**Gemini and trust.** Gemini sites mostly sign their own certificates. As the protocol suggests, Geomys+ remembers the first certificate a site shows and asks you if it ever changes, before sending anything. It does not check certificate authorities or dates. The random numbers behind the encryption come from mouse movement, timing and a saved seed, which is modest by modern standards: good enough to keep a reading habit private from someone watching the network, not for secrets that matter. The first contact with a site takes a while on a slow Mac.

**Identities.** Message boards, games and other capsules can ask who you are. Instead of a password you show them an identity: a key with a name on it (a *client certificate*). When a capsule asks, pick one or make a new one, and choose whether it counts for the whole capsule or one folder. Nothing else ever sees it. The status bar says when you are signed in, and Options > Identities is where to make, stop using or delete them. Making one asks you to wiggle the mouse, because that is the best source of chance an old Mac has. The keys are saved unencrypted in the file `Geomys+ Identities` in your Preferences folder: back it up, since nobody can replace a lost key, and remember that anyone who can use the Mac can use them.

| | |
|:---:|:---:|
| ![A Gemini home page in Geomys+](docs/screenshots/plus-home-gemini.png) | ![A long Gemini page with headings, lists and quotes](docs/screenshots/plus-gemini-long.png) |
| **A Gemini page** | **Headings, lists, quotes and art** |
| ![The alert for a changed certificate](docs/screenshots/plus-cert-changed.png) | ![The five loading animations](docs/screenshots/plus-loading.gif) |
| **A changed certificate asks first** | **While you wait** (drawn on a modern computer) |
| ![The About panel](docs/screenshots/plus-about.png) | ![A pint being poured in the Smithwicks theme](docs/screenshots/plus-smithwicks.png) |
| **About Geomys+** | **The Smithwicks theme, now and then** |

The screenshots were taken in the [Executor 2000](https://github.com/autc04/executor) emulator. The pictures below are from the original Geomys.

### System 6

| | |
|:---:|:---:|
| ![Geomys browsing SDF.org](docs/screenshots/geomys-sdf.png) | ![Geomys multi-window with search](docs/screenshots/geomys-multiwindow.png) |
| **Directory Browsing** | **Multi-Window & Search** |
| ![Geomys text page with Courier font](docs/screenshots/geomys-textpage-courier.png) | ![Geomys dark mode with favorites](docs/screenshots/geomys-darkmode-favorites.png) |
| **Text Page & Clipboard** | **Dark Mode** |

### System 7

| |
|:---:|
| ![Geomys on System 7 with 256-color theme and multi-window](docs/screenshots/geomys-system7-color.png) |
| **Themes and Multiple Windows** |

---

## Download

The application will be on the [Releases](https://github.com/smithwicks-red/geomys-plus/releases) page as a BinHex (`.hqx`) file once a version is published. Until then, [build it](#building).

There is one Geomys+, with everything in it: all five protocols, 3 windows, 256-color themes, Gopher+ and downloads. There are no smaller editions, because a Mac that can't run Gemini is better served by the original [Geomys](https://github.com/ecliptik/geomys).

Geomys+ keeps its own preferences and has its own creator code, so it can live next to Geomys.

## Requirements

- A 68k Mac or a Power Macintosh with 4 MB of RAM; 8 MB is better. Geomys+ asks for 3584 KB and needs at least 2176 KB
- A 68030 or faster, or any Power Macintosh, is recommended. It is built for the 68000, but by our estimate a Macintosh Plus needs most of a minute to open the first page of a Gemini site
- System 6.0.8 or later with MacTCP, up to Mac OS 9
- On a Power Macintosh it runs in the built-in 68k emulation and uses Open Transport's MacTCP support
- 256-color themes require Mac II or later with Color QuickDraw

## Features

**Protocol**
- Gemini with redirects, input (hidden for sensitive input), headings, lists, quotes and preformatted text
- Finger, Spartan (with data upload) and Nex
- [RFC 1436](https://datatracker.ietf.org/doc/html/rfc1436) / [RFC 4266](https://datatracker.ietf.org/doc/html/rfc4266) - all 19 Gopher item types with [Gopher+](https://en.wikipedia.org/wiki/Gopher%2B) support
- Binary file downloads with progress dialog
- HTML rendering, CSO/ph queries, search dialogs, telnet handoff
- Content negotiation, interactive forms, search scoring (Gopher+)

**Browsing**
- Multi-window browsing (up to 3 windows, configurable with `--max-windows`)
- Address bar, back/forward/home, refresh, status bar
- Local page cache with 20 persistent favorites
- Find in Page, browsing history, Save Page As, Print

**Display**
- 16 built-in [themes](#themes) with 256-color support on System 7 ([create your own](docs/THEMES.md))
- 8 fonts with size selection (9, 10, 12, 14)
- Horizontal scrolling, or Wrap Long Lines for text pages (Options menu)
- Double-buffered rendering with SICN/cicn icons
- Auto-detected UTF-8 and CP437 decoding to Mac Roman, with Unicode glyph fallbacks

**System Integration**
- MultiFinder and Apple Events (odoc/pdoc) support
- Notification Manager alerts for background loads (System 7)
- Optional AppleScript and Drag Manager via build flags
- Aligned with [Apple Human Interface Guidelines](https://archive.org/details/apple-human-interface-guidelines-1992)

## Keyboard Shortcuts

| Action | Keys | Notes |
|--------|------|-------|
| Back | Cmd+[ | Previous page |
| Forward | Cmd+] | Next page |
| Refresh | Cmd+R | Reload current page |
| Stop | Cmd+. | Cancel loading |
| Open | Cmd+L | Focus address bar |
| Find | Cmd+F | Search current page |
| Find Again | Cmd+G | Next match |
| New Window | Cmd+N | Open new browser window |
| Close Window | Cmd+W | Close active window |
| Save Page As | Cmd+S | Save as text file |
| Print | Cmd+P | Print current page |
| Get Info | Cmd+I | Gopher+ item attributes |
| Add Favorite | Cmd+D | Bookmark current page |
| Manage Favorites | Cmd+B | Open bookmark manager |
| Copy | Cmd+C | Copy selection to clipboard |
| Undo | Cmd+Z | Undo address bar edit |
| Scroll up/down | Arrow keys | One row at a time |
| Scroll page | Page Up/Down | One page at a time |
| Top/Bottom | Home/End | Jump to start or end |
| Select link | Up/Down (content) | Navigate links with keyboard |
| Follow link | Return | Open selected link |
| Cycle focus | Tab | Switch between address bar and content |
| Quit | Cmd+Q | Quit Geomys+ |

## Themes

Geomys+ ships with 16 built-in themes selectable from Options > Theme. Each window can have its own theme - changing the theme applies only to the active window, and new windows inherit the active window's theme.

| Theme | Type | Description |
|-------|------|-------------|
| [Light](src/themes/light.h) | Mono | White on black, default. Works on all systems. |
| [Dark](src/themes/dark.h) | Mono | Black on white. Works on all systems. |
| [Solarized Light](src/themes/solarized_light.h) / [Dark](src/themes/solarized_dark.h) | Color | Ethan Schoonover's Solarized palette. |
| [TokyoNight Day](src/themes/tokyo_light.h) / [TokyoNight](src/themes/tokyo_dark.h) | Color | Based on the Tokyo Night color scheme. |
| [Amber CRT](src/themes/amber_crt.h) | Color | Amber phosphor CRT aesthetic. |
| [System 7](src/themes/system7.h) | Color | Macintosh System 7 with CLUT accent colors. |
| [Dracula](src/themes/dracula.h) | Color | Dark purple-accented palette. |
| [Nord](src/themes/nord.h) | Color | Arctic blue-tinted palette. |
| [Green Screen](src/themes/green_screen.h) | Color | Phosphor green on black CRT aesthetic. |
| [Classic](src/themes/classic.h) | Color | 1990s web browser colors. |
| [Monokai](src/themes/monokai.h) | Color | Dark warm palette with vivid accents. |
| [Gruvbox](src/themes/gruvbox.h) | Color | Retro earthy palette with warm accents. |
| [Claude](src/themes/claude.h) | Color | Claude orange with white text. |
| [Smithwicks](src/themes/smithwicks.h) | Color | Red ale, with text the color of the foam. |

The last two keep a small surprise for while a page loads.

To create custom themes or learn how the theme engine works, see the full [Theme Guide](docs/THEMES.md).

## Building

Requires the [Retro68](https://github.com/autc04/Retro68) cross-compilation toolchain. Build it from source (68k only):

```bash
git clone https://github.com/autc04/Retro68.git
cd Retro68 && git submodule update --init && cd ..
mkdir Retro68-build && cd Retro68-build
bash ../Retro68/build-toolchain.bash --no-ppc --no-carbon --prefix=$(pwd)/toolchain
```

Then build Geomys+:

```bash
./scripts/build.sh
```

That builds the one application, all features on. For experiments, single features can be toggled with `--feature` / `--no-feature` flags:

```bash
./scripts/build.sh --max-windows 2 --no-cache
```

See [docs/BUILD.md](docs/BUILD.md) for the complete list of build flags, feature details, memory costs, and examples.

### Memory and Multi-Window

On System 7 with MultiFinder, Geomys requests a memory partition via the SIZE resource. It asks for 3584 KB and runs with 2176 KB or more.

Large Gopher directories (1000+ items) use significant memory (~430KB per directory). With multiple windows open, the second and third windows may show fewer items if heap space runs low. This is normal on a 4MB Mac.

**To increase memory on machines with more RAM**: select the Geomys application in Finder, choose File > Get Info, and increase the "Application Memory Size" field. No rebuild required.

## Testing

Host tests for the new protocols need only a C compiler, Python 3 and OpenSSL. They run the real page loader against local test servers:

```bash
./tests/smolnet/core/run_tests.sh
```

`tests/smolnet/servers.py` can also serve an emulator or a real Mac on your network. Upstream Geomys is tested with:

- **System 6 (monochrome)**: [Snow](https://snowemu.com/) emulator (v1.3.1) with Mac Plus ROM and System 6.0.8 SCSI hard drive image. DaynaPORT SCSI/Link Ethernet emulation for MacTCP networking.
- **System 7 (color)**: [Basilisk II](https://basilisk.cebix.net/) emulator with Macintosh IIci ROM and System 7.6.1. Color QuickDraw support for 256-color themes and multi-window testing.

## Acknowledgments

- **[Geomys](https://github.com/ecliptik/geomys)** by Micheal Waltz, the browser this is a fork of. ISC license.
- **[BearSSL](https://bearssl.org/)** by Thomas Pornin and **[macTLS](https://github.com/mplsllc/macTLS)**, the cryptography and TLS 1.3 behind Gemini. macTLS adapts [Certainly](https://github.com/minorbug/certainly) by Matt Baker. MIT license.
- **[EB Garamond](https://github.com/georgd/EB-Garamond)** by Georg Duffner, the lettering of the About panel. SIL Open Font License.
- **[Claude Code](https://claude.ai/code)** by [Anthropic](https://www.anthropic.com/)
- **[Retro68](https://github.com/autc04/Retro68)** by Wolfgang Thaller
- **[Snow](https://snowemu.com/)** emulator
- **[wallops](https://jcs.org/wallops)** by joshua stein - MacTCP wrapper (`tcp.c`/`tcp.h`), utility functions (`sysutil.c`/`sysutil.h`) and `MacTCP.h`. ISC license.
- **[subtext](https://jcs.org/subtext)** by joshua stein - Shares the same MacTCP wrapper. ISC license.
- **[Flynn](https://github.com/ecliptik/flynn)** - Sibling Telnet client project and architectural reference. ISC license.
- **University of Illinois Board of Trustees** - TCP networking code (`tcp.c`, 1990-1992)

## License

ISC License. See [LICENSE](LICENSE) for full details.

Geomys contains code from other projects. Their copyright and license notices are in [THIRD-PARTY-NOTICES](THIRD-PARTY-NOTICES), also at the top of every `.hqx`.

---

> **Note:** Issues and pull requests are welcome on [GitHub](https://github.com/smithwicks-red/geomys-plus). Please report problems with Geomys+ here, not to the author of Geomys.

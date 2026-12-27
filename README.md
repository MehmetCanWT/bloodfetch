<div align="center">

# BloodFetch

**Fast, zero-bloat Linux system fetch written in [Blood](https://github.com/anomalyco/blood) with native C media & sysinfo shims.**

[![Version](https://img.shields.io/badge/version-v1.2.0-dc2626?style=flat-square)](https://github.com/MehmetCanWT/bloodfetch/releases)
[![Language](https://img.shields.io/badge/written%20in-Blood%20%2B%20C-b91c1c?style=flat-square)](https://github.com/anomalyco/blood)
[![Binary](https://img.shields.io/badge/binary-1.74%20MiB-262626?style=flat-square)](#benchmarks)
[![Latency](https://img.shields.io/badge/latency-~1.1%20ms-4ade80?style=flat-square)](#benchmarks)
[![Platform](https://img.shields.io/badge/platform-Linux-60a5fa?style=flat-square)](#installation)
[![License](https://img.shields.io/badge/license-MIT-a3a3a3?style=flat-square)](LICENSE)

![BloodFetch Preview](docs/preview.png)

*1.74 MiB release binary · ~1.1 ms warm latency · 49 offline modules · Kitty / Sixel / iTerm2 / Octant / Sextant / Video / 3D / SVG · Resize-safe for Fish, Zsh & Bash*

</div>

---

## Highlights

- **Tiny & blazing fast:** `1.74 MiB` native binary (`BLOOD_CPU=native --release --opt 3 --lto thin`), **0 external package crates**, `mmap` batch PCI lookup, parallel subprocess prefetch, and atomic `fast.cache` (`v=3`).
- **49 offline telemetry modules** (+ opt-in `publicip`, `weather`, and `updates`): includes `vram`, `gpu_usage`, `zram`, `failed_units`, `containers`, `vulkan`, `opencl`, `cpu_detail`, `physicaldisk`, `diskio`, `wallpaper`, and more.
- **Full terminal graphics stack:** Kitty placeholders / direct / behind (`z=-1`) / animation / delta rects, Sixel (single-pass), iTerm2, Unicode 16.0 **octants & sextants**, DIN99d 2-means quantization, Bayer 4×4 & Floyd-Steinberg dithering, Braille, halfblock, ASCII art & animation, and `ffmpeg`/`ffplay` video playback.
- **Next-level visuals:** `--music-cover` (MPRIS album art → `auto_color`), `--theme wal|pywal|wallust|matugen`, `--layout bento` (two-column boxed grid), `--border-gradient`, `--gradient`, `--header-style`, `--palette-style`, `--icon-style`, `--bar-style smooth|gradient`, `--vcenter`, real-time **3D rotating droplet (`--3d`)**, and standalone **SVG export (`--export-svg`)**.
- **Resize-safe across windows:** Per-TTY pinned images (`~/.cache/bloodfetch/tty/`), card-width-aware layout (no unnecessary `...` truncation), and splash-only `SIGWINCH` redraw handlers for **Fish**, **Zsh**, and **Bash** that disarm on your first command.
- **Zero-friction setup:** One-line installer (`install.sh`), SHA-256 verified `--update`, `--import-fastfetch`, `--no-config`, `--repo`, `--live` dashboard, `--setup` TUI configurator, completions for **5 shells** (Bash, Zsh, Fish, Nushell, Elvish), man page, Arch `PKGBUILD`, and Nix `flake.nix`.

---

## Benchmarks

### BloodFetch `1.2.0` vs Fastfetch `2.73.1`

Measured on the same machine (`CachyOS`, Linux `7.3.9-1-cachyos`, `i5-11400H`, `RTX 3050 Mobile`), **25 runs + 3 warmup** per scenario:

| Metric / Scenario | BloodFetch `1.2.0` | Fastfetch `2.73.1` | Speedup |
|---|---:|---:|---:|
| **Release binary size** | **`1,827,912 B` (`1.74 MiB`)** | `2,046,360 B` (`1.95 MiB`) | **-10.7%** |
| **`default` (no config)** | **`1.17 ms`** (min `1.10 ms`) | `6.18 ms` (min `5.28 ms`) | **5.30× faster** |
| **`--no-logo`** | **`1.19 ms`** (min `1.15 ms`) | `5.40 ms` (min `5.21 ms`) | **4.53× faster** |
| **`--json`** | **`1.04 ms`** (min `0.96 ms`) | `5.52 ms` (min `5.34 ms`) | **5.33× faster** |
| **cold (`--no-cache`)** | **`3.74 ms`** (min `3.27 ms`) | `5.53 ms` (min `5.22 ms`) | **1.48× faster** |
| **image Kitty (warm)** | **`1.06 ms`** (min `0.99 ms`) | `7.81 ms` (min `6.14 ms`) | **7.35× faster** |
| **image halfblock vs kitty-direct** | **`1.41 ms`** (min `1.12 ms`) | `7.98 ms` (min `6.19 ms`) | **5.67× faster** |
| **all modules** (`--all` vs `all.jsonc`) | **`61.46 ms`** (min `56.22 ms`) | `578.47 ms` (min `540.10 ms`) | **9.41× faster** |

Exact commands used:
- BloodFetch: `bloodfetch --no-config`, `--no-logo`, `--json`, `--no-cache`, `-i <png> --protocol kitty|halfblock`, `--all` (49 offline modules)
- Fastfetch: `fastfetch -c none`, `-l none`, `--format json`, `--logo-type kitty-icat|kitty-direct --logo <png>`, `-c all.jsonc`

> Quality gates: `clang -Wall -Wextra -Wpedantic -Wconversion -Wshadow` (**0 warnings**), `blood test` (**28/28 passed** across 5 modular files under `tests/`), `blood lint --dead --entry bloodfetch.main` (**0 lint, 0 dead, 0 test-only**).

---

## Installation

### One-Line Installer (Recommended)

Downloads a SHA-256 verified release tarball when available, or falls back to building from source automatically:

```sh
curl -fsSL https://raw.githubusercontent.com/MehmetCanWT/bloodfetch/main/install.sh | bash
```

Installer flags:

```sh
bash ./install.sh --from-source               # build from local checkout / clone
bash ./install.sh --prefix ~/.local --shell fish
bash ./install.sh --no-hook --no-completions --no-config
bash ./install.sh --uninstall                 # remove binary, hooks, completions & man page
bash ./install.sh --uninstall --purge         # also remove ~/.cache/bloodfetch
```

### Arch / CachyOS (PKGBUILD) & Nix

- **PKGBUILD:** see [packaging/PKGBUILD](packaging/PKGBUILD)
- **Nix flake:** `nix develop` or `nix run github:MehmetCanWT/bloodfetch` via [flake.nix](flake.nix)

### Building from Source

Dependencies: **Clang 16+**, [Blood toolchain](https://github.com/anomalyco/blood) (`~/.blood/bin`), `libpng`, `libjpeg-turbo`, `giflib`, `libwebp` (`webpdemux`). Optional runtime tools: `ffmpeg`/`ffplay` (video), `playerctl` (MPRIS / `--music-cover`), `curl` (`--update`, `--check-update`, opt-in `publicip`/`weather`), `vulkaninfo`, `wpctl`, `bluetoothctl`, `iw`, `docker`/`podman`.

```sh
make check     # strict C warnings + blood check --all-errors
make test      # run modular test suite under tests/
make lint      # blood lint --dead --entry bloodfetch.main
make install   # build release binary and install to ~/.local/bin + man page
```

---

## Quick Start

```sh
bloodfetch                          # default fetch (uses ~/.config/bloodfetch/config)
bloodfetch --no-config              # ignore config file, run with built-in defaults
bloodfetch --all                    # all 49 offline modules
bloodfetch --layout bento           # two-column boxed grid (System | Hardware & Net)
bloodfetch --music-cover            # MPRIS album art logo + auto_color theme
bloodfetch --theme matugen          # load matugen / pywal / wallust colors
bloodfetch --border --border-gradient "#ff4e5c,#facc15,#4ade80"
bloodfetch --3d --3d-shading blocks # real-time 3D rotating Blood droplet
bloodfetch --export-svg card.svg    # standalone dark-window SVG export
bloodfetch --import-fastfetch       # convert Fastfetch JSONC config
bloodfetch --repo .                 # Git repository summary
bloodfetch --live                   # live telemetry dashboard (alt-screen)
bloodfetch --setup                  # interactive TUI configurator with live preview
bloodfetch --theme-preview          # preview all built-in + external themes
bloodfetch --logo-grid              # preview image or ASCII logo gallery
bloodfetch --doctor                 # diagnostics (TTY, active probe, mux, cache)
bloodfetch --check-update           # check GitHub releases for newer version
bloodfetch --update                 # SHA-256 verified self-update
```

---

## Visual & Layout Options

| Feature | Flag / Config | Values |
|---|---|---|
| Layout | `--layout` | `default`, `bento` (two-column boxed grid) |
| Centering | `--center`, `--vcenter` | horizontal / vertical centering |
| Icon style | `--icon-style` | `auto` (ASCII on `linux`/`dumb`, else Nerd), `nerd`, `ascii`, `emoji`, `none` |
| Header style | `--header-style` | `underline`, `pill`, `gradient`, `plain` |
| Palette style | `--palette-style` | `block`, `pill`, `circle`, `diamond`, `square` |
| Progress bars | `--bar-style` | `blocks`, `smooth` (⅛ blocks), `gradient` (green→yellow→red), `line`, `dots`, `ascii` |
| Logo gradient | `--gradient`, `--gradient-dir` | `#ff4e5c,#dc2626,#fff5f5` with `h`, `v`, `d` |
| Border gradient | `--border-gradient` | `#ff4e5c,#facc15,#4ade80` |
| External themes | `--theme` | `wal`, `pywal`, `wallust`, `matugen` (+ 15 built-in themes) |
| Graphics protocol | `--protocol` | `auto`, `kitty`, `kitty-direct`, `sixel`, `iterm`, `octant`, `sextant`, `braille`, `halfblock`, `ascii` |
| Logo placement | `--logo-position` | `left`, `right`, `top`, `bottom`, `behind` (Kitty `z=-1`), `none` |
| Dithering | `--dither` | `none`, `ordered` (Bayer 4×4), `diffusion` (Floyd-Steinberg) |
| 3D droplet | `--3d`, `--3d-speed`, `--3d-shading` | `ascii`, `blocks`, `braille`, `octant`, `wireframe` |
| Music cover | `--music-cover` | MPRIS `artUrl` auto-logo + `auto_color` |
| SVG export | `--export-svg <PATH>` | standalone dark-window SVG card |
| Fastfetch import | `--import-fastfetch [PATH]` | converts JSONC safely (refuses overwrite without `--force`) |

---

## Shell Integration (Resize-Safe)

`bloodfetch --install-hook <fish|zsh|bash>` adds a minimal 1-line loader to your shell config. On startup it runs `bloodfetch`; before your first command is entered, resizing the terminal clears the screen and runs `bloodfetch --redraw` using **that TTY's pinned image** (`~/.cache/bloodfetch/tty/`). Once you run any command, the `SIGWINCH` handler disarms so your scrollback is never wiped.

```sh
bloodfetch --install-completions fish   # bash, zsh, fish, nushell, or elvish
bloodfetch --install-hook fish          # bash, zsh, or fish
bloodfetch --generate-config            # safe: refuses overwrite without --force
```

See `man bloodfetch` ([docs/bloodfetch.1](docs/bloodfetch.1)) for the full reference.

---

## Project Layout

```text
bloodfetch/
├── src/
│   ├── main.blood              # CLI, orchestration, live dashboard, render pipeline
│   ├── config.blood            # Section-aware parser, presets, [[modules]] blocks
│   ├── cache.blood             # Atomic fast.cache (v=3), media cache, cpu_stat delta
│   ├── util.blood              # Shared string, path, and parsing helpers
│   ├── render/
│   │   ├── render.blood        # Themes (incl. wal/matugen), bento, gradients, SVG, layout
│   │   ├── logos.blood         # Built-in ASCII distro logos
│   │   ├── ascii.blood         # Custom ASCII art & frame animation parser
│   │   └── threed.blood        # Pure Blood 3D rotating Blood droplet renderer
│   ├── media/
│   │   ├── media.blood         # Kitty, Sixel, iTerm2, Octant, Sextant, DIN99d, dithering
│   │   ├── probe.blood         # Active terminal capability probe (XTVERSION/DA1/Kitty)
│   │   └── video.blood         # ffmpeg/ffplay streaming video playback
│   ├── sys/
│   │   ├── core.blood          # OS, host, kernel, uptime, packages, desktop, terminal
│   │   ├── hw.blood            # CPU, GPU, memory, swap, disk, battery, display
│   │   ├── extra.blood         # OS age, font, CPU usage, power, sound, wifi, FFI decls
│   │   └── ext2.blood          # VRAM, GPU usage, ZRAM, failed units, containers, covers
│   └── features/
│       ├── setup.blood         # Interactive TUI configurator (--setup)
│       ├── repo.blood          # Git repository summary (--repo)
│       ├── shell.blood         # Completions (5 shells), resize-safe init, self-update
│       └── import_ff.blood     # Fastfetch JSONC config importer
├── c/                          # Native C shims (libpng, libjpeg, giflib, libwebp, shm, pty)
├── tests/                      # Modular test suite (28 tests, 0 inline prod tests)
├── packaging/PKGBUILD          # Arch/CachyOS packaging
├── docs/                       # Preview screenshot and bloodfetch(1) manual page
├── flake.nix                   # Nix flake (devShell + app)
├── install.sh                  # One-line installer (release download + source fallback)
├── Makefile                    # Build, check, test, lint, install, dist
└── package.blood               # Blood package manifest & FFI links
```

---

## License

MIT — see [LICENSE](LICENSE).

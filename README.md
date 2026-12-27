# BloodFetch

Fast, lightweight, zero-bloat Linux system fetch written in [Blood](https://github.com/anomalyco/blood) with native C media/sysinfo shims.

![BloodFetch Preview](docs/preview.png)

- **~1.7 MB** release binary
- **~1.1–1.4 ms** warm default latency (`fast.cache` `v=3`), **~1.1 ms** cached image mode
- **49 offline telemetry modules** (+ opt-in `publicip`, `weather`, and `updates`)
- **Rich terminal graphics:** Kitty placeholders/direct/behind(`z=-1`)/animation/delta-rects, Sixel, iTerm2, Unicode 16.0 octants & sextants, DIN99d + Bayer/Floyd-Steinberg dithering, Braille, halfblock, ASCII art & animation, `ffmpeg` video playback, **real-time 3D rotating droplet (`--3d`)**, and **SVG export (`--export-svg`)**
- **Automatic resize & centering:** Per-TTY image pinning, card-width-aware layout (no unnecessary `...` truncation), and splash-only `SIGWINCH` redraw handlers for **Fish**, **Zsh**, and **Bash**

## One-Line Install

```sh
curl -fsSL https://raw.githubusercontent.com/MehmetCanWT/bloodfetch/main/install.sh | bash
```

Options:

```sh
# Install from a local checkout
bash ./install.sh --from-source

# Custom prefix / shell / skip hooks
bash ./install.sh --prefix ~/.local --shell fish
bash ./install.sh --no-hook --no-completions --no-config

# Uninstall (keeps your config) or purge cache too
bash ./install.sh --uninstall
bash ./install.sh --uninstall --purge
```

## Quick Start

```sh
bloodfetch                          # default fetch
bloodfetch --all                    # all 49 offline modules
bloodfetch --layout bento           # two-column Bento layout
bloodfetch --music-cover            # MPRIS album art + auto_color
bloodfetch --3d --3d-shading blocks # real-time 3D rotating droplet
bloodfetch --export-svg card.svg    # standalone SVG card export
bloodfetch --import-fastfetch       # convert Fastfetch JSONC config
bloodfetch --repo .                 # Git repository summary
bloodfetch --live                   # live telemetry dashboard (alt-screen)
bloodfetch --setup                  # interactive TUI configurator
bloodfetch --theme-preview          # preview all built-in + wal/matugen themes
bloodfetch --logo-grid              # preview image or ASCII logo gallery
bloodfetch --doctor                 # diagnostics (TTY, probe, mux, cache)
bloodfetch --check-update           # check GitHub releases for newer version
bloodfetch --update                 # SHA-256 verified self-update
```

## Visual & Layout Options

| Feature | Flag / Config | Values |
|---|---|---|
| Centering | `--center`, `--vcenter` | horizontal / vertical centering |
| Icon style | `--icon-style` | `auto` (ASCII on `linux`/`dumb`, else Nerd), `nerd`, `ascii`, `emoji`, `none` |
| Header style | `--header-style` | `underline`, `pill`, `gradient`, `plain` |
| Palette style | `--palette-style` | `block`, `pill`, `circle`, `diamond`, `square` |
| Progress bars | `--bar-style` | `blocks`, `smooth` (⅛ blocks), `gradient` (green→yellow→red), `line`, `dots`, `ascii` |
| Logo gradient | `--gradient`, `--gradient-dir` | `#ff4e5c,#dc2626,#fff5f5` with `h`, `v`, `d` |
| Layout | `--layout` | `default`, `bento` (two-column boxed grid) |
| Border gradient | `--border-gradient` | `#ff4e5c,#facc15,#4ade80` |
| External themes | `--theme` | `wal`, `pywal`, `wallust`, `matugen` |
| Background image | `--logo-position behind` | Kitty `z=-1` behind text |
| 3D logo | `--3d`, `--3d-shading` | `ascii`, `blocks`, `braille`, `octant`, `wireframe` |
| SVG export | `--export-svg` | standalone dark-window SVG card |
| Music cover | `--music-cover` | MPRIS `artUrl` auto-logo + `auto_color` |
| Fastfetch import | `--import-fastfetch [PATH]` | converts JSONC safely (no overwrite without `--force`) |
| Graphics protocol | `--protocol` | `auto`, `kitty`, `kitty-direct`, `sixel`, `iterm`, `octant`, `sextant`, `braille`, `halfblock`, `ascii` |
| Dithering | `--dither` | `none`, `ordered`, `diffusion` |

## Shell Integration (Resize-Safe)

`bloodfetch --install-hook <fish|zsh|bash>` adds a minimal 1-line loader to your shell config. On startup it runs `bloodfetch`; while you haven't entered a command yet, resizing the terminal clears and runs `bloodfetch --redraw` with **that window's pinned image** (stored in `~/.cache/bloodfetch/tty/`). As soon as you run your first command, the `SIGWINCH` handler disarms so your scrollback is never wiped.

```sh
bloodfetch --install-completions fish   # or bash / zsh
bloodfetch --install-hook fish          # or bash / zsh
```

Generate a default config safely (refuses to overwrite unless `--force` is passed):

```sh
bloodfetch --generate-config
```

## Building from Source

Dependencies: Clang 16+, Blood toolchain (`~/.blood/bin`), `libpng`, `libjpeg`, `giflib`, `libwebp` (`webpdemux`), `zlib`/`libm`. Optional runtime tools: `ffmpeg`/`ffplay` (video), `curl` (`--check-update`, opt-in `publicip`/`weather`), `vulkaninfo`, `wpctl`, `playerctl`, `bluetoothctl`, `iw`.

```sh
make check    # C strict warnings + blood check --all-errors
make test     # Run modular suite under tests/
make lint     # blood lint --dead --entry bloodfetch.main
make install  # Build release binary and install to ~/.local/bin
```

## License

MIT — see [LICENSE](LICENSE).

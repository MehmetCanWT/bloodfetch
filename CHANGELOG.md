# Changelog

All notable changes to BloodFetch are documented in this file.

## v1.2.0 — 2026-12-27

### Added
- **Now Playing album art (`--music-cover`):** Reads `mpris:artUrl` (`file://` URL-decoded or cached `http(s)://`) and feeds it into `auto_color` theme extraction.
- **External desktop themes:** `--theme wal|pywal|wallust|matugen` reads `~/.cache/wal/colors`, `~/.config/wallust/colors`, and `matugen/colors.json`.
- **Two-column Bento layout (`--layout bento`) & gradient borders (`--border-gradient`).**
- **Real-time 3D rotating Blood droplet (`--3d`, `--3d-speed`, `--3d-shading`):** `ascii`, `blocks`, `braille`, `octant`, `wireframe` with Z-buffer and directional lighting.
- **Background image mode (`--logo-position behind`):** Kitty `z=-1` layering behind text.
- **SVG export (`--export-svg PATH`):** Renders ANSI-styled terminal cards into standalone dark-window SVGs.
- **Fastfetch importer (`--import-fastfetch [PATH]`):** Converts JSONC configs (including disk/custom/command objects) safely.
- **Self-updater (`--update`):** SHA-256 verified atomic binary update from GitHub Releases.
- **6 new telemetry modules:** `vram`, `gpu_usage`, `zram`, `failed_units`, `containers`, and opt-in cached `updates` (49 offline modules total).
- **Warm benchmarking:** `--benchmark --cache` now respects `fast.cache`.
- **Ecosystem & packaging:** `nushell` & `elvish` completions, `docs/bloodfetch.1` man page, `packaging/PKGBUILD`, and `flake.nix`.

## v1.1.0 — 2026-12-27

### Added
- **Version control & distribution:** `.gitignore`, MIT `LICENSE`, `Makefile`, `README.md`, `CHANGELOG.md`, GitHub Actions CI & Release workflows, and one-line installer `install.sh` (prebuilt SHA-256 verified release download + automatic source-build fallback + `--uninstall`/`--purge`).
- **Update checker:** `--check-update` queries GitHub Releases API (`BLOODFETCH_REPO` configurable) and compares semantic versions.
- **Cross-shell portability:** `--install-completions <bash|zsh|fish>`, splash-only `SIGWINCH` redraw handlers for `bash` (`DEBUG` trap disarm), `zsh` (`TRAPWINCH` + `zle reset-prompt`), and `fish` (`fish_preexec` + Pure 2-line prompt protection), plus minimal 1-line `--install-hook` loaders.
- **Visual upgrades:**
  - `--vcenter` / `--no-vcenter` vertical centering.
  - `--icon-style <auto|nerd|ascii|emoji|none>` with automatic ASCII fallback on `linux`/`dumb` terminals.
  - `--header-style <underline|pill|gradient|plain>`.
  - `--palette-style <block|pill|circle|diamond|square>`.
  - `--bar-style smooth` (8-step fractional Unicode blocks) and `--bar-style gradient` (green → yellow → red per-cell RGB interpolation).
- **Modular test suite:** Split tests out of root into `tests/{sys,render,media,config_cli,shell_ffi}_tests.blood`.

### Fixed
- `--generate-config` now refuses to overwrite an existing config unless `--force` is passed.
- `compose_direct_media` now properly positions Sixel, iTerm2, and Kitty direct graphics for `left`, `right`, `top`, and `bottom`.
- Non-banner ASCII/gradient mode automatically stacks vertically on narrow split panes instead of crushing text columns.
- `theme_from_image_palette` lifts `separator` and `dim` luminance so dark images never produce invisible underlines or dividers.
- Resize handling: per-TTY image pinning (`bf_tty_name` + `~/.cache/bloodfetch/tty/`), card-width-aware `plan_image_layout`, and `--redraw` prevent image slicing, stale left-alignment, unnecessary `...` truncation, and multi-window image clobbering.

## v1.0.0 — 2026-12-27
- Phase 2 & 3 complete: Unicode 16.0 octants/sextants, DIN99d 2-means quantization, Bayer/Floyd-Steinberg dithering, animated WebP & GIF loop count, Kitty `t=f`/`t=s`/`t=t` + delta rects, active terminal probe (`XTVERSION` + `CSI 16 t` + Kitty `a=q` + `DA1`), video playback (`ffmpeg`/`ffplay`), gradients, smart formats, threshold colors, sparklines, 44 offline modules, `--repo`, `--setup` TUI, `--live` dashboard, `--theme-preview`, `--logo-grid`.

## v0.6.5 — 2026-12-27
- Parallel subprocess prefetch (`bf_run_cmds_parallel`), `mmap` batch PCI lookup (`bf_pci_lookup_batch`), delta `cpu_usage`, 3-tier cached `temp`, single-pass Sixel, lazy GIF decoding, `v=2` atomic disk cache.

## v0.6.0 — 2026-12-27
- GIF de-interlacing & premultiplied 2D resize, async-signal-safe TTY cleanup, tmux/screen/zellij mux passthrough, Kitty continuation chunks & `C=1`, section-aware config parser with `[[modules]]` round-trip, JSON v2, CLI `--flag=val`/`--` validation.

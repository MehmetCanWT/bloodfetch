#!/usr/bin/env bash
set -euo pipefail

REPO="${BLOODFETCH_REPO:-MehmetCanWT/bloodfetch}"
PREFIX="${PREFIX:-$HOME/.local}"
BINDIR="$PREFIX/bin"
DO_HOOK=1
DO_COMPLETIONS=1
DO_CONFIG=1
DO_UNINSTALL=0
DO_PURGE=0
SHELL_NAME=""

usage() {
    cat <<'EOF'
BloodFetch installer (builds directly from main / local checkout)

Usage:
  install.sh [options]

Options:
  --prefix DIR       Install binary to DIR/bin (default: ~/.local)
  --shell NAME       Target shell: bash, zsh, fish, nushell, or elvish (auto-detected)
  --from-source      Compatibility flag (source build is always used)
  --no-hook          Do not install shell startup hook
  --no-completions   Do not install shell completions
  --no-config        Do not generate default config when absent
  --uninstall        Remove binary, shell hooks, completions, and man page
  --purge            With --uninstall, also remove ~/.cache/bloodfetch
  -h, --help         Show this help
EOF
}

log() { printf '[bloodfetch] %s\n' "$*"; }
warn() { printf '[bloodfetch] WARN: %s\n' "$*" >&2; }
die() { printf '[bloodfetch] ERROR: %s\n' "$*" >&2; exit 1; }

while [ "$#" -gt 0 ]; do
    case "$1" in
        --prefix)
            [ "$#" -ge 2 ] || die "--prefix requires a directory"
            PREFIX="$2"; BINDIR="$PREFIX/bin"; shift 2 ;;
        --shell)
            [ "$#" -ge 2 ] || die "--shell requires bash, zsh, fish, nushell, or elvish"
            SHELL_NAME="$2"; shift 2 ;;
        --from-source) shift ;;
        --no-hook) DO_HOOK=0; shift ;;
        --no-completions) DO_COMPLETIONS=0; shift ;;
        --no-config) DO_CONFIG=0; shift ;;
        --uninstall) DO_UNINSTALL=1; shift ;;
        --purge) DO_PURGE=1; shift ;;
        -h|--help) usage; exit 0 ;;
        *) die "unknown option: $1 (try --help)" ;;
    esac
done

detect_shell() {
    if [ -n "$SHELL_NAME" ]; then
        printf '%s' "$SHELL_NAME"
        return 0
    fi
    local base
    base="$(basename "${SHELL:-}")"
    case "$base" in
        fish|zsh|bash|nu|nushell|elvish) printf '%s' "$base" ;;
        *) printf 'bash' ;;
    esac
}

if [ "$DO_UNINSTALL" -eq 1 ]; then
    BIN="$BINDIR/bloodfetch"
    if [ -x "$BIN" ]; then
        for sh in fish bash zsh; do
            "$BIN" --uninstall-hook "$sh" >/dev/null 2>&1 || true
        done
    fi
    rm -f "$BIN"
    rm -f "${XDG_CONFIG_HOME:-$HOME/.config}/fish/completions/bloodfetch.fish" \
          "${XDG_DATA_HOME:-$HOME/.local/share}/bash-completion/completions/bloodfetch" \
          "${XDG_DATA_HOME:-$HOME/.local/share}/zsh/site-functions/_bloodfetch" \
          "${XDG_CONFIG_HOME:-$HOME/.config}/nushell/completions/bloodfetch.nu" \
          "${XDG_CONFIG_HOME:-$HOME/.config}/elvish/lib/bloodfetch.elv" \
          "$PREFIX/share/man/man1/bloodfetch.1"
    if [ "$DO_PURGE" -eq 1 ]; then
        rm -rf "${XDG_CACHE_HOME:-$HOME/.cache}/bloodfetch"
        log "removed binary, hooks, completions, man page, and cache"
    else
        log "removed binary, hooks, completions, and man page"
    fi
    cfg_path="${XDG_CONFIG_HOME:-$HOME/.config}/bloodfetch/config"
    if [ -f "$cfg_path" ]; then
        log "kept user config at $cfg_path"
    fi
    exit 0
fi

TMPDIR_WORK="$(mktemp -d)"
cleanup() { rm -rf "$TMPDIR_WORK"; }
trap cleanup EXIT

print_dep_hints() {
    warn "Build dependencies needed: clang, git, curl, libpng, libjpeg, giflib, libwebp (webpdemux)."
    warn "  Arch/CachyOS : sudo pacman -S clang git curl libpng libjpeg-turbo giflib libwebp"
    warn "  Debian/Ubuntu: sudo apt install clang git curl libpng-dev libjpeg-dev libgif-dev libwebp-dev"
    warn "  Fedora       : sudo dnf install clang git curl libpng-devel libjpeg-turbo-devel giflib-devel libwebp-devel"
}

find_or_install_blood() {
    if command -v blood >/dev/null 2>&1; then
        command -v blood
        return 0
    fi
    if [ -x "$HOME/.blood/bin/blood" ]; then
        printf '%s' "$HOME/.blood/bin/blood"
        return 0
    fi
    command -v curl >/dev/null 2>&1 || { print_dep_hints; die "curl is required to install the Blood toolchain"; }
    log "Blood compiler not found; installing into ~/.blood..."
    curl -fsSL https://raw.githubusercontent.com/anomalyco/blood/HEAD/tools/install/install.sh | sh || {
        print_dep_hints
        die "failed to install Blood toolchain"
    }
    [ -x "$HOME/.blood/bin/blood" ] || die "Blood compiler missing after install"
    printf '%s' "$HOME/.blood/bin/blood"
}

if ! command -v clang >/dev/null 2>&1; then
    print_dep_hints
    die "clang is required to build BloodFetch"
fi

BLOOD_BIN="$(find_or_install_blood)"
if [ -f "./package.blood" ] && grep -q 'name: "bloodfetch"' ./package.blood 2>/dev/null; then
    SRC_DIR="$PWD"
else
    command -v git >/dev/null 2>&1 || { print_dep_hints; die "git is required to clone https://github.com/$REPO.git"; }
    SRC_DIR="$TMPDIR_WORK/src"
    log "cloning https://github.com/$REPO.git..."
    git clone --depth 1 "https://github.com/$REPO.git" "$SRC_DIR" || die "git clone failed"
fi

log "building release binary with $BLOOD_BIN..."
(
    cd "$SRC_DIR"
    BLOOD_CPU=native "$BLOOD_BIN" build --release --opt 3 --lto thin -o "$TMPDIR_WORK/bloodfetch"
) || {
    print_dep_hints
    die "source build failed"
}

mkdir -p "$BINDIR"
install -m 755 "$TMPDIR_WORK/bloodfetch" "$BINDIR/bloodfetch.tmp"
mv -f "$BINDIR/bloodfetch.tmp" "$BINDIR/bloodfetch"
BIN="$BINDIR/bloodfetch"
log "installed $BIN ($("$BIN" --version))"

if [ -f "$SRC_DIR/docs/bloodfetch.1" ]; then
    install -Dm644 "$SRC_DIR/docs/bloodfetch.1" "$PREFIX/share/man/man1/bloodfetch.1" 2>/dev/null || true
fi

TARGET_SHELL="$(detect_shell)"
if [ "$DO_CONFIG" -eq 1 ]; then
    cfg_path="${XDG_CONFIG_HOME:-$HOME/.config}/bloodfetch/config"
    if [ ! -f "$cfg_path" ]; then
        "$BIN" --generate-config || warn "could not write default config"
    else
        log "keeping existing config at $cfg_path"
    fi
fi

if [ "$DO_COMPLETIONS" -eq 1 ]; then
    "$BIN" --install-completions "$TARGET_SHELL" || warn "could not install completions for $TARGET_SHELL"
fi

if [ "$DO_HOOK" -eq 1 ]; then
    case "$TARGET_SHELL" in
        bash|zsh|fish) "$BIN" --install-hook "$TARGET_SHELL" || warn "could not install hook for $TARGET_SHELL" ;;
        *) log "skipping startup hook for $TARGET_SHELL (completions installed)" ;;
    esac
fi

case ":$PATH:" in
    *":$BINDIR:"*) ;;
    *) warn "$BINDIR is not in PATH. Add: export PATH=\"$BINDIR:\$PATH\"" ;;
esac

log "done! Open a new $TARGET_SHELL terminal or run: $BIN"

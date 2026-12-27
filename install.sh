#!/usr/bin/env bash
set -euo pipefail

REPO="${BLOODFETCH_REPO:-MehmetCanWT/bloodfetch}"
PREFIX="${PREFIX:-$HOME/.local}"
BINDIR="$PREFIX/bin"
FROM_SOURCE=0
DO_HOOK=1
DO_COMPLETIONS=1
DO_CONFIG=1
DO_UNINSTALL=0
DO_PURGE=0
SHELL_NAME=""

usage() {
    cat <<'EOF'
BloodFetch installer

Usage:
  install.sh [options]

Options:
  --prefix DIR       Install binary to DIR/bin (default: ~/.local)
  --shell NAME       Target shell: bash, zsh, fish, nushell, or elvish (auto-detected)
  --from-source      Build from local checkout or git clone instead of downloading release
  --no-hook          Do not install shell startup hook
  --no-completions   Do not install shell completions
  --no-config        Do not generate default config when absent
  --uninstall        Remove binary, shell hooks, and completions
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
        --from-source) FROM_SOURCE=1; shift ;;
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
        log "removed binary, hooks, completions, and cache"
    else
        log "removed binary, hooks, and completions"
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

find_blood() {
    if command -v blood >/dev/null 2>&1; then
        command -v blood
    elif [ -x "$HOME/.blood/bin/blood" ]; then
        printf '%s' "$HOME/.blood/bin/blood"
    else
        return 1
    fi
}

print_dep_hints() {
    warn "Build dependencies needed: clang, blood, libpng, libjpeg, giflib, libwebp (webpdemux)."
    warn "  Arch/CachyOS : sudo pacman -S clang libpng libjpeg-turbo giflib libwebp"
    warn "  Debian/Ubuntu: sudo apt install clang libpng-dev libjpeg-dev libgif-dev libwebp-dev"
    warn "  Fedora       : sudo dnf install clang libpng-devel libjpeg-turbo-devel giflib-devel libwebp-devel"
}

try_prebuilt() {
    command -v curl >/dev/null 2>&1 || return 1
    command -v tar >/dev/null 2>&1 || return 1
    local os arch
    os="$(uname -s | tr '[:upper:]' '[:lower:]')"
    arch="$(uname -m)"
    [ "$os" = "linux" ] || return 1
    local json tag archive base
    json="$(curl -fsSL --max-time 6 "https://api.github.com/repos/$REPO/releases/latest" 2>/dev/null)" || return 1
    tag="$(printf '%s' "$json" | sed -n 's/.*"tag_name"[[:space:]]*:[[:space:]]*"\([^"]*\)".*/\1/p' | head -n1)"
    [ -n "$tag" ] || return 1
    local ver="${tag#v}"
    archive="bloodfetch-${ver}-linux-${arch}.tar.gz"
    base="https://github.com/$REPO/releases/download/$tag"
    log "downloading $archive from $REPO ($tag)..."
    curl -fsSL "$base/$archive" -o "$TMPDIR_WORK/$archive" || return 1
    curl -fsSL "$base/SHA256SUMS.txt" -o "$TMPDIR_WORK/SHA256SUMS.txt" || return 1
    (
        cd "$TMPDIR_WORK"
        grep "  $archive\$" SHA256SUMS.txt > archive.sha256 || exit 1
        if command -v sha256sum >/dev/null 2>&1; then
            sha256sum -c archive.sha256
        elif command -v shasum >/dev/null 2>&1; then
            shasum -a 256 -c archive.sha256
        else
            exit 1
        fi
    ) || die "SHA-256 verification failed for $archive"
    tar -xzf "$TMPDIR_WORK/$archive" -C "$TMPDIR_WORK" || return 1
    [ -x "$TMPDIR_WORK/bloodfetch" ] || return 1
    BUILT_BIN="$TMPDIR_WORK/bloodfetch"
    return 0
}

build_from_source() {
    local blood_bin src_dir
    blood_bin="$(find_blood)" || {
        print_dep_hints
        die "Blood compiler not found. Install Blood (https://github.com/anomalyco/blood) or download a prebuilt release."
    }
    if [ -f "./package.blood" ] && grep -q 'name: "bloodfetch"' ./package.blood 2>/dev/null; then
        src_dir="$PWD"
    else
        command -v git >/dev/null 2>&1 || die "git is required to clone https://github.com/$REPO.git"
        src_dir="$TMPDIR_WORK/src"
        log "cloning https://github.com/$REPO.git..."
        git clone --depth 1 "https://github.com/$REPO.git" "$src_dir" || die "git clone failed"
    fi
    if ! command -v clang >/dev/null 2>&1; then
        print_dep_hints
        die "clang is required to build BloodFetch from source."
    fi
    log "building release binary with $blood_bin..."
    (
        cd "$src_dir"
        BLOOD_CPU=native "$blood_bin" build --release --opt 3 --lto thin -o "$TMPDIR_WORK/bloodfetch"
    ) || {
        print_dep_hints
        die "source build failed"
    }
    BUILT_BIN="$TMPDIR_WORK/bloodfetch"
}

BUILT_BIN=""
if [ "$FROM_SOURCE" -eq 0 ] && try_prebuilt; then
    log "verified prebuilt release binary"
else
    if [ "$FROM_SOURCE" -eq 0 ]; then
        log "no matching prebuilt release found; falling back to source build"
    fi
    build_from_source
fi

mkdir -p "$BINDIR"
install -m 755 "$BUILT_BIN" "$BINDIR/bloodfetch.tmp"
mv -f "$BINDIR/bloodfetch.tmp" "$BINDIR/bloodfetch"
BIN="$BINDIR/bloodfetch"
log "installed $BIN ($("$BIN" --version))"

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

if [ -f "./docs/bloodfetch.1" ]; then
    install -Dm644 "./docs/bloodfetch.1" "$PREFIX/share/man/man1/bloodfetch.1" 2>/dev/null || true
fi

case ":$PATH:" in
    *":$BINDIR:"*) ;;
    *) warn "$BINDIR is not in PATH. Add: export PATH=\"$BINDIR:\$PATH\"" ;;
esac

log "done! Open a new $TARGET_SHELL terminal or run: $BIN"

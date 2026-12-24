#!/usr/bin/env bash
set -Eeuo pipefail

ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
GAME_INPUT="${GAME:-}"
JOBS_INPUT="${JOBS:-}"
OUTPUT_INPUT="${OUTPUT:-}"

usage() {
    cat <<'EOF'
Usage: build-windows.bat [--game DIR] [--output DIR] [--jobs N]

Builds the Windows runtime, updater and launcher.
Defaults: game=<repository>/data, output=<repository>/build

The game directory must contain exefs/main and romfs.
If generated game code is missing or stale, exefs/sdk is also required.
EOF
}

fail() {
    printf 'build-windows: %s\n' "$*" >&2
    exit 1
}

while (($#)); do
    case "$1" in
        --game)
            (($# >= 2)) || fail "--game requires a directory"
            GAME_INPUT="$2"
            shift 2
            ;;
        --output)
            (($# >= 2)) || fail "--output requires a directory"
            OUTPUT_INPUT="$2"
            shift 2
            ;;
        --jobs)
            (($# >= 2)) || fail "--jobs requires a positive integer"
            JOBS_INPUT="$2"
            shift 2
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            fail "unknown option: $1"
            ;;
    esac
done

export MSYSTEM=UCRT64
set +e
source /etc/profile
PROFILE_STATUS=$?
set -e
((PROFILE_STATUS == 0)) || fail "could not initialize the MSYS2 UCRT64 environment"
cd "$ROOT"

normalize_windows_path() {
    if [[ "$1" == /* ]]; then
        printf '%s' "$1"
    else
        cygpath -u "$1"
    fi
}

for tool in make git python3 clang clang++ cmake ninja node npm cargo rustc; do
    command -v "$tool" >/dev/null 2>&1 || fail "required tool not found: $tool"
done

NODE_MAJOR="$(node --version)"
NODE_MAJOR="${NODE_MAJOR#v}"
NODE_MAJOR="${NODE_MAJOR%%.*}"
[[ "$NODE_MAJOR" =~ ^[0-9]+$ ]] || fail "could not parse Node.js version"
((NODE_MAJOR >= 22)) || fail "Node.js 22 or newer is required"

if [[ -z "$JOBS_INPUT" ]]; then
    JOBS_INPUT="$(nproc 2>/dev/null || printf '4')"
fi
[[ "$JOBS_INPUT" =~ ^[1-9][0-9]*$ ]] || fail "job count must be a positive integer"

if [[ -z "$OUTPUT_INPUT" ]]; then
    OUTPUT_DIR="$ROOT/build"
else
    OUTPUT_DIR="$(normalize_windows_path "$OUTPUT_INPUT")"
    mkdir -p "$OUTPUT_DIR"
    OUTPUT_DIR="$(cd "$OUTPUT_DIR" && pwd -P)"
fi

if [[ -z "$GAME_INPUT" ]]; then
    GAME_DIR="$ROOT/data"
else
    GAME_DIR="$(normalize_windows_path "$GAME_INPUT")"
    [[ -d "$GAME_DIR" ]] || fail "game directory not found: $GAME_INPUT"
    GAME_DIR="$(cd "$GAME_DIR" && pwd -P)"
fi

pacman -S --needed --noconfirm \
    mingw-w64-ucrt-x86_64-hidapi \
    mingw-w64-ucrt-x86_64-libusb \
    mingw-w64-ucrt-x86_64-python-lz4 \
    mingw-w64-ucrt-x86_64-python-capstone \
    mingw-w64-ucrt-x86_64-python-unicorn
PYTHON="$(command -v python3)"
"$PYTHON" -c 'import lz4, capstone, unicorn; print("Python build dependencies: OK")'

if [[ -d "$GAME_DIR/exefs" && -d "$GAME_DIR/romfs" && -f "$GAME_DIR/exefs/main" ]]; then
    EXEFS_DIR="$GAME_DIR/exefs"
    ROMFS_DIR="$GAME_DIR/romfs"
    HAS_GAME=1
else
    EXEFS_DIR="$(find "$GAME_DIR" -mindepth 1 -maxdepth 1 -type d -iname exefs -print -quit 2>/dev/null || true)"
    ROMFS_DIR="$(find "$GAME_DIR" -mindepth 1 -maxdepth 1 -type d -iname romfs -print -quit 2>/dev/null || true)"
    if [[ -n "$EXEFS_DIR" && -n "$ROMFS_DIR" && -f "$EXEFS_DIR/main" ]]; then
        HAS_GAME=1
    else
        HAS_GAME=0
    fi
fi

GEN_SRCS=(tools/gen.py tools/lifter.py tools/neon.py tools/nso.py runtime/hle/hle_symbols.txt)
GEN_ID="$(cat "${GEN_SRCS[@]}" | tr -d '\r' | sha256sum | cut -c1-16)"
HAS_GENERATED_CODE=0
if [[ -f generated/gen.id && "$(tr -d '\r\n' < generated/gen.id)" == "$GEN_ID" ]] \
    && find generated/main -maxdepth 1 -type f -name '*.c' -print -quit 2>/dev/null | grep -q . \
    && find generated/sdk -maxdepth 1 -type f -name '*.c' -print -quit 2>/dev/null | grep -q .; then
    HAS_GENERATED_CODE=1
fi

MAKE_GAME="$GAME_DIR"
GAME_REL="$(cygpath -u "$(realpath --relative-to="$ROOT" "$GAME_DIR" 2>/dev/null || printf '%s' "$GAME_DIR")")"

if ((HAS_GAME)); then
    if ((HAS_GENERATED_CODE)); then
        printf 'Using current generated game code (gen.id %s)\n' "$GEN_ID"
    else
        SDK_FILE="$EXEFS_DIR/sdk"
        [[ -f "$SDK_FILE" ]] || fail "generated game code is missing or stale, and exefs/sdk was not found in $GAME_DIR"
        printf 'Generating game code from %s\n' "$GAME_DIR"
        make gen PY="$PYTHON" GAME="$GAME_REL"
    fi
else
    printf 'No game dump found at %s; building runtime and launcher without mhgugame.dll\n' "$GAME_DIR"
fi

npm ci
npm test
npm run build:launcher
cargo test --manifest-path src-tauri/Cargo.toml
cargo build --manifest-path src-tauri/Cargo.toml --release
mkdir -p "$OUTPUT_DIR"
cp src-tauri/target/release/mhgu-launcher.exe "$OUTPUT_DIR/MHGU-Launcher.exe"

OBJ_DIR="$ROOT/obj"
if ((HAS_GAME)); then
    make -j"$JOBS_INPUT" PLATFORM=windows B="$OUTPUT_DIR" O="$OBJ_DIR" PY="$PYTHON" GAME="$GAME_REL" bundle data licenses launcher LAUNCHER_PREBUILT=1
else
    make -j"$JOBS_INPUT" PLATFORM=windows B="$OUTPUT_DIR" O="$OBJ_DIR" PY="$PYTHON" SKIP_GAMELIB=1 bundle launcher LAUNCHER_PREBUILT=1
fi

cp README.md LICENSE THIRD_PARTY_NOTICES "$OUTPUT_DIR/"

printf '\nBuild complete: %s\n' "$OUTPUT_DIR"

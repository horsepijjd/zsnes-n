#!/bin/sh
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
emulator_only=false
no_build=false
headless=false

usage() {
    echo 'Usage: ./test.sh [--headless] [--emulator-only] [--no-build]'
}

for option in "$@"; do
    case "$option" in
        --headless) headless=true ;;
        --emulator-only) emulator_only=true ;;
        --no-build) no_build=true ;;
        --help|-h) usage; exit 0 ;;
        *) usage >&2; exit 2 ;;
    esac
done

fail() {
    printf '%s\n' "$*" >&2
    exit 2
}

if [ "$(uname -s)" != Linux ]; then
    fail 'Run test.sh from Linux or the WSL shell.'
fi

if [ -f "$here/ZSNES-N/test-linux.sh" ]; then
    repo=$here/ZSNES-N
else
    repo=$(CDPATH= cd -- "$here/.." && pwd)
fi
zlinker=${ZLINKER_RS_DIR:-$repo/../zlinker-rs}
directory=${ZBATTLE_II_DIR:-$repo/../ZBattle-II}
server=${ZLINKER_SERVER:-$zlinker/target/release/zlinker-rs}
directory_server=${ZBATTLE_II_SERVER:-$directory/target/release/zbattle-ii}

for tool in python3 xdotool xwd; do
    command -v "$tool" >/dev/null || fail "Missing $tool. See linux-testing/README.md for the package command."
done
if ! command -v magick >/dev/null && ! command -v convert >/dev/null; then
    fail 'Missing ImageMagick. See linux-testing/README.md for the package command.'
fi
if $headless; then unset DISPLAY; fi
if [ -z "${DISPLAY:-}" ]; then
    command -v xvfb-run >/dev/null && command -v xauth >/dev/null ||
        fail 'Install xvfb and xauth for a headless run, or open a WSLg/Linux desktop shell.'
fi

usable_client() {
    [ -x "$1" ] && grep -aFq '3X INTEGER WIN' "$1" &&
        { [ "$2" = 137 ] || grep -aFq 'ROM TRANSFER' "$1"; }
}

prepare_client() {
    client=$1
    version=$2
    override=$3
    if usable_client "$client" "$version"; then return; fi
    if $no_build || [ -n "$override" ]; then
        fail "Select a current prebuilt SDL executable for release $version. Missing or older file at $client."
    fi
    echo "Building missing or older SDL client $version"
    sh "$repo/zsnes-1.37N/build-linux.sh" "$version"
}

client137=${ZSNES137_CLIENT:-$repo/zsnes-1.37N/zsnes137n-linux}
client138=${ZSNES138_CLIENT:-$repo/zsnes-1.38N/zsnes138n-linux}
client139=${ZSNES139_CLIENT:-$repo/zsnes-1.39N/zsnes139n-linux}
prepare_client "$client137" 137 "${ZSNES137_CLIENT:-}"
prepare_client "$client138" 138 "${ZSNES138_CLIENT:-}"
prepare_client "$client139" 139 "${ZSNES139_CLIENT:-}"

if ! $emulator_only; then
    if [ ! -x "$server" ]; then
        if $no_build || [ -n "${ZLINKER_SERVER:-}" ]; then
            fail "Missing prebuilt ZLinker server at $server."
        fi
        [ -f "$zlinker/Cargo.toml" ] || fail 'Set ZLINKER_RS_DIR to the zlinker-rs checkout.'
        command -v cargo >/dev/null || fail 'Install Cargo to build ZLinker.'
        cargo build --manifest-path "$zlinker/Cargo.toml" --target-dir "$zlinker/target" --bin zlinker-rs --release --locked
    fi
    if [ ! -x "$directory_server" ]; then
        if $no_build || [ -n "${ZBATTLE_II_SERVER:-}" ]; then
            fail "Missing prebuilt ZBattle II directory at $directory_server."
        fi
        [ -f "$directory/Cargo.toml" ] || fail 'Set ZBATTLE_II_DIR to the Rust ZBattle II checkout.'
        command -v cargo >/dev/null || fail 'Install Cargo to build ZBattle II.'
        cargo build --manifest-path "$directory/Cargo.toml" --target-dir "$directory/target" --release --locked
    fi
fi

export ZSNES137_CLIENT="$client137" ZSNES138_CLIENT="$client138" ZSNES139_CLIENT="$client139"
export ZLINKER_RS_DIR="$zlinker" ZLINKER_SERVER="$server" ZBATTLE_II_DIR="$directory"
export ZBATTLE_II_SERVER="$directory_server"
export ZSNES_SCREENSHOTS="${ZSNES_SCREENSHOTS:-$here/screenshots}"
if $no_build; then export ZSNES_TEST_NO_BUILD=1; fi
set -- --gui
if $emulator_only; then set -- "$@" --emulator-only; fi
exec sh "$repo/test-linux.sh" "$@"

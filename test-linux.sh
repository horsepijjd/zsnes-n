#!/bin/sh
# Run from a Linux host with the three release checkouts as siblings.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
emulator_only=false
no_build=false
gui=false
for option in "$@"; do
    case "$option" in
        --emulator-only) emulator_only=true ;;
        --no-build) no_build=true ;;
        --gui) gui=true; no_build=true ;;
        --help|-h)
            echo 'Usage: sh test-linux.sh [--emulator-only] [--no-build] [--gui]'
            exit 0 ;;
        *) echo 'Usage: sh test-linux.sh [--emulator-only] [--no-build] [--gui]' >&2; exit 2 ;;
    esac
done
if [ "$(uname -s)" != Linux ]; then
    echo 'Run this script in a Linux shell.' >&2
    exit 2
fi

work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT HUP INT TERM
src=$root/zsnes-1.36/src
if ! $no_build; then
    "${CC:-cc}" -std=gnu89 -O2 -o "$work/core" \
        "$root/zsnes-1.37N/tests/core.c" "$src/win/release137.c" \
        "$src/chips/sa1dma.c" "$src/water.c" "$src/smoke.c" "$src/fixsin.c" \
        "$root/zsnes_1_51/src/effects/burn.c" -lm
    "$work/core"
    python3 -B "$root/zsnes-1.37N/test-archives.py"
    for release in 137 138; do
        sh "$root/zsnes-1.37N/build-linux.sh" "$release"
    done
fi
client137=${ZSNES137_CLIENT:-$root/zsnes-1.37N/zsnes137n-linux}
client138=${ZSNES138_CLIENT:-$root/zsnes-1.38N/zsnes138n-linux}
if $no_build; then
    for client in "$client137" "$client138"; do
        if [ ! -x "$client" ]; then
            echo "Missing prebuilt SDL executable at $client" >&2
            exit 2
        fi
        mkdir -p "$work/home"
        HOME="$work/home" "$client" '-?' > "$work/usage.txt"
        grep -m1 'Usage : zsnes' "$work/usage.txt"
    done
fi

if $emulator_only && ! $gui; then exit 0; fi
zlinker=${ZLINKER_RS_DIR:-$root/../zlinker-rs}
directory=${ZBATTLE_II_DIR:-$root/../ZBattle-II}
if [ -z "${ZLINKER_RS_DIR:-}" ] && [ -d "$root/zlinker-rs" ]; then zlinker=$root/zlinker-rs; fi
if [ -z "${ZBATTLE_II_DIR:-}" ] && [ -d "$root/zbattle-ii" ]; then directory=$root/zbattle-ii; fi
if $gui; then
    set -- --client "$client138" --client137 "$client137" \
        --screenshots "${ZSNES_SCREENSHOTS:-$root/screenshots/linux}"
    if ! $emulator_only; then
        set -- "$@" --server "${ZLINKER_SERVER:-$zlinker/target/release/zlinker-rs}" \
            --directory "$directory/zbattle.py"
    fi
    if [ -n "${DISPLAY:-}" ]; then
        python3 -B "$root/zsnes-1.37N/test-linux-gui.py" "$@"
    else
        xvfb-run -a -s '-screen 0 1280x960x24' python3 -B "$root/zsnes-1.37N/test-linux-gui.py" "$@"
    fi
    exit 0
fi
if [ ! -f "$zlinker/Cargo.toml" ] || [ ! -f "$directory/zbattle.py" ]; then
    echo 'Set ZLINKER_RS_DIR and ZBATTLE_II_DIR to the server checkouts.' >&2
    exit 2
fi
if $no_build; then
    server=${ZLINKER_SERVER:-$zlinker/target/release/zlinker-rs}
    if [ ! -x "$server" ]; then
        echo "Missing prebuilt public ZLinker server at $server" >&2
        exit 2
    fi
else
    cargo test --locked --offline --manifest-path "$zlinker/Cargo.toml" --target-dir "$work/rust"
    cargo build --release --locked --offline --manifest-path "$zlinker/Cargo.toml" --target-dir "$work/rust"
    server=$work/rust/release/zlinker-rs
fi
python3 -B "$zlinker/test-messages.py" --server "$server"
python3 -B "$zlinker/test-directory.py" --server "$server" --directory "$directory/zbattle.py"
python3 -B "$directory/test-directory.py" --server "$server"

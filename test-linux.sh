#!/bin/sh
# Run from a Linux host with the three release checkouts as siblings.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
case ${1:-} in
    ''|--emulator-only) ;;
    *) echo 'Usage: sh test-linux.sh [--emulator-only]' >&2; exit 2 ;;
esac
if [ "$(uname -s)" != Linux ]; then
    echo 'Run this script in a Linux shell.' >&2
    exit 2
fi

work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT HUP INT TERM
src=$root/zsnes-1.36/src
"${CC:-cc}" -std=gnu89 -O2 -o "$work/core" \
    "$root/zsnes-1.37N/tests/core.c" "$src/win/release137.c" \
    "$src/chips/sa1dma.c" "$src/water.c" "$src/smoke.c" "$src/fixsin.c" \
    "$root/zsnes_1_51/src/effects/burn.c" -lm
"$work/core"
python3 -B "$root/zsnes-1.37N/test-archives.py"
for release in 137 138; do
    sh "$root/zsnes-1.37N/build-linux.sh" "$release"
done

if [ "${1:-}" = --emulator-only ]; then exit 0; fi
zlinker=${ZLINKER_RS_DIR:-$root/../zlinker-rs}
directory=${ZBATTLE_II_DIR:-$root/../ZBattle-II}
if [ -z "${ZLINKER_RS_DIR:-}" ] && [ -d "$root/zlinker-rs" ]; then zlinker=$root/zlinker-rs; fi
if [ -z "${ZBATTLE_II_DIR:-}" ] && [ -d "$root/zbattle-ii" ]; then directory=$root/zbattle-ii; fi
if [ ! -f "$zlinker/Cargo.toml" ] || [ ! -f "$directory/zbattle.py" ]; then
    echo 'Set ZLINKER_RS_DIR and ZBATTLE_II_DIR to the server checkouts.' >&2
    exit 2
fi
cargo test --locked --offline --manifest-path "$zlinker/Cargo.toml" --target-dir "$work/rust"
cargo build --release --locked --offline --manifest-path "$zlinker/Cargo.toml" --target-dir "$work/rust"
server=$work/rust/release/zlinker-rs
python3 -B "$zlinker/test-messages.py" --server "$server"
python3 -B "$zlinker/test-directory.py" --server "$server" --directory "$directory/zbattle.py"
python3 -B "$directory/test-directory.py" --server "$server"

#!/bin/sh
set -eu

if [ "$#" -lt 1 ] || [ "$#" -gt 2 ]; then
    echo 'Usage: sh package-prebuilt.sh SOURCE-BUNDLE [OUTPUT-BUNDLE]' >&2
    exit 2
fi
if [ "$(uname -s):$(uname -m)" != Linux:x86_64 ]; then
    echo 'Build the precompiled bundle on x86-64 Linux or WSL.' >&2
    exit 2
fi

source=$1
output=${2:-ZSNES-N-Linux-Testing-Prebuilt.tar.gz}
if [ -e "$output" ]; then
    printf 'Output already exists at %s\n' "$output" >&2
    exit 2
fi

work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
trap 'exit 1' HUP INT TERM
tar -xzf "$source" -C "$work"
bundle=$work/linux-testing
repo=$bundle/ZSNES-N
zlinker=$bundle/zlinker-rs

for version in 137 138; do
    sh "$repo/zsnes-1.37N/build-linux.sh" "$version"
done
sh "$repo/zsnes-1.37N/build-test-input.sh"
cargo build --manifest-path "$zlinker/Cargo.toml" --target-dir "$work/rust" \
    --bin zlinker-rs --release --locked --offline
install -D -m 755 "$work/rust/release/zlinker-rs" "$zlinker/target/release/zlinker-rs"
"$zlinker/target/release/zlinker-rs" --help

tar -czf "$work/bundle.tar.gz" -C "$work" linux-testing
mv -- "$work/bundle.tar.gz" "$output"
printf 'Created %s\n' "$output"

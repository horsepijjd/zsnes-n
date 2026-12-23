#!/bin/sh
# Check the Misc Options code (zsnes-1.36/src/nopts.c) on the host for the DOS, Windows and Linux builds.
set -eu
release=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
for platform in __MSDOS__ __WIN32__ __LINUX__; do
    ${CC:-cc} -std=c99 -Wall -Wno-unused-function -D$platform -o "$out/nopts-$platform" "$release/tests/nopts-test.c"
    printf '%s: ' "$platform"
    "$out/nopts-$platform"
done

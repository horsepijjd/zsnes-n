#!/bin/sh
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
output=$here/tests/sdl-test-input.so
temporary=$(mktemp "$output.XXXXXX")
trap 'rm -f -- "$temporary"' EXIT
trap 'exit 1' HUP INT TERM
flags=$(sdl-config --cflags)
# sdl-config prints separate compiler flags.
"${CC:-cc}" $flags -m32 -O2 -Wall -Wextra -shared -fPIC \
    -o "$temporary" "$here/tests/sdl-test-input.c" -ldl
chmod 755 "$temporary"
mv -f -- "$temporary" "$output"

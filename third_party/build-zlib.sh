#!/bin/sh
# Arguments are the dependency directory, a fresh build directory and the C compiler.
set -eu
deps=$1
output=$2
if [ ! -f "$deps/zlib/zlib.h" ]; then
    echo 'Initialize zlib 1.4 with: git submodule update --init third_party/zlib' >&2
    exit 1
fi
mkdir "$output"
cp "$deps/zlib/"*.[ch] "$deps/zlib-sources.mk" "$output"
make -C "$output" -f "$deps/zlib.mk" -j"${JOBS:-4}" "CC=$3"

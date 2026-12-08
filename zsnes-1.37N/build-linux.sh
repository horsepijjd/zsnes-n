#!/bin/sh
# Build the 32-bit SDL client in a fresh tree so DOS and Linux objects never mix.
set -eu
release=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
version=${1:-137}
case "$version:${2:-}:$#" in
    137::0|137::1|138::1|137:--build-only:2|138:--build-only:2) ;;
    *) echo "Usage: sh build-linux.sh [137|138] [--build-only]" >&2; exit 2 ;;
esac
build=$(mktemp -d)
trap 'rm -rf -- "$build"' EXIT
cp -R "$release/../zsnes-1.36/src" "$build/src"
cd "$build/src"
find . -name '*.o' -delete
cp "$release/../zsnes_1_51/src/effects/burn.c" burn137.c
chmod +x config.guess config.sub install-sh
cc=${CC:-gcc}
assembler=$(command -v yasm || command -v nasm)
arch=$($cc -m32 -print-multiarch)
sh "$release/../third_party/build-zlib.sh" "$release/../third_party" "$build/zlib" "$cc -m32"
CC="$cc -m32 -std=gnu89 -I../zlib" LDFLAGS="-L../zlib" NASMPATH="$assembler" NFLAGS=-I./ \
    sh ./configure --host=i686-pc-linux-gnu --target=i686-pc-linux-gnu \
    --without-opengl --x-includes=/usr/include --x-libraries="/usr/lib/$arch"
make -j"${JOBS:-4}" RELEASE="$version" CC="$cc" BURN_SOURCE=burn137.c
file zsnes
if [ "${2:-}" != --build-only ]; then
    mkdir "$build/home"
    HOME="$build/home" ./zsnes '-?' > "$build/usage.txt"
    grep -m1 'Usage : zsnes' "$build/usage.txt"
fi
install -m 755 zsnes "$release/../zsnes-1.${version#1}N/zsnes${version}n-linux"

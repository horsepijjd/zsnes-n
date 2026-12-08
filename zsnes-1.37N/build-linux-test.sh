#!/bin/sh
# Build a Linux netplay test client: the regular SDL build plus
# tests/linux-netplay-hook.c, which reads the harness's environment variables.
# Usage: sh build-linux-test.sh 137|138 OUTPUT
set -eu
release=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
version=${1:?release}
output=${2:?output path}
case "$output" in /*) ;; *) output="$PWD/$output" ;; esac
case "$version" in 137|138) ;; *) echo 'Release must be 137 or 138' >&2; exit 2 ;; esac
build=$(mktemp -d)
trap 'rm -rf -- "$build"' EXIT
# ZSNES_SRC selects another source tree, for example a release baseline.
cp -R "${ZSNES_SRC:-$release/../zsnes-1.36/src}" "$build/src"
cd "$build/src"
find . -name '*.o' -delete
cp "$release/../zsnes_1_51/src/effects/burn.c" burn137.c
chmod +x config.guess config.sub install-sh
cc=${CC:-gcc}
assembler=$(command -v yasm || command -v nasm)
arch=$($cc -m32 -print-multiarch)
defines="-DZSNES_136N -DZSNES_137N"
[ "$version" = 138 ] && defines="$defines -DZSNES_138N"
$cc -m32 -std=gnu89 -O2 $defines -c -o netplay-hook.o "$release/tests/linux-netplay-hook.c"
sh "$release/../third_party/build-zlib.sh" "$release/../third_party" "$build/zlib" "$cc -m32" >/dev/null
CC="$cc -m32 -std=gnu89 -I../zlib" LDFLAGS="-L../zlib" NASMPATH="$assembler" NFLAGS=-I./ \
    sh ./configure --host=i686-pc-linux-gnu --target=i686-pc-linux-gnu \
    --without-opengl --x-includes=/usr/include --x-libraries="/usr/lib/$arch" ${ZSNES_SRC:+--without-png} >/dev/null
# PORT_LDFLAGS is appended to the link line. Keep the makefile's value and add the hook.
make -j"${JOBS:-4}" RELEASE="$version" CC="$cc" BURN_SOURCE=burn137.c \
    PORT_LDFLAGS="-m32 -no-pie -lm -Wl,--wrap=zstart $build/src/netplay-hook.o" >/dev/null
install -D -m 755 zsnes "$output"
file "$output"

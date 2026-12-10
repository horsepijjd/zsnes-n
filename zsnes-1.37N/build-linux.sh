#!/bin/sh
# Build the 32-bit SDL client in a fresh tree so DOS and Linux objects never mix.
set -eu
release=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
version=${1:-137}
case "$version:${2:-}:$#" in
    137::0|137::1|138::1|139::1|137:--build-only:2|138:--build-only:2|139:--build-only:2|139:--crypto-test:2) ;;
    *) echo "Usage: sh build-linux.sh [137|138|139] [--build-only|--crypto-test]" >&2; exit 2 ;;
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
if [ "$version" = 139 ]; then
    deps="$release/../third_party"
    aes_flags='-DWOLFSSL_AESNI -DWOLFSSL_X86_BUILD'
    "$cc" -m32 -DWOLFSSL_X86_BUILD -I"$deps/wolfssl" -c \
        "$deps/wolfssl/wolfcrypt/src/aes_asm.S" -o "$build/aesni.o"
    cmake -C "$deps/build-wolfssl.cmake" -S "$deps/wolfssl" -B "$build/wolfssl" \
        -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=i686 -DCMAKE_PROJECT_INCLUDE="$deps/wolf-i386.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER="$cc" \
        "-DCMAKE_C_FLAGS=-m32 -DSendData=wolfSSL_InternalSendData $aes_flags"
    cmake --build "$build/wolfssl" --parallel "${JOBS:-4}" --target wolfssl
    cmake -C "$deps/build-curl.cmake" -S "$deps/curl" -B "$build/curl" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER="$cc" \
        "-DCMAKE_C_FLAGS=-m32 -I$build/wolfssl" \
        "-DWOLFSSL_INCLUDE_DIR=$deps/wolfssl" "-DWOLFSSL_LIBRARY=$build/wolfssl/libwolfssl.a"
    cmake --build "$build/curl" --parallel "${JOBS:-4}" --target libcurl_static
    python3 -B "$release/../zsnes-1.39N/mkca.py" "$build/rootca.h" --offline
    crypto_cflags="-I$build/wolfssl -I$deps/wolfssl -I$deps/curl/include -I$build $aes_flags -DCURL_STATICLIB"
    crypto_libs="$build/curl/lib/libcurl.a $build/wolfssl/libwolfssl.a $build/aesni.o -lpthread -lm"
else
    crypto_cflags=
    crypto_libs=
fi
sh "$release/../third_party/build-zlib.sh" "$release/../third_party" "$build/zlib" "$cc -m32"
CC="$cc -m32 -std=gnu89 -I../zlib" LDFLAGS="-L../zlib" NASMPATH="$assembler" NFLAGS=-I./ \
    sh ./configure --host=i686-pc-linux-gnu --target=i686-pc-linux-gnu \
    --without-opengl --x-includes=/usr/include --x-libraries="/usr/lib/$arch"
make -j"${JOBS:-4}" RELEASE="$version" CC="$cc" BURN_SOURCE=burn137.c \
    "CRYPTO_CFLAGS=$crypto_cflags" "CRYPTO_LIBS=$crypto_libs"
if [ "${2:-}" = --crypto-test ]; then
    "$cc" -m32 $aes_flags -I"$build/wolfssl" -I"$deps/wolfssl" \
        -o "$build/aestest" "$release/../zsnes-1.39N/aestest.c" $crypto_libs
    "$build/aestest"
    "$build/aestest" --software
    "$cc" -std=gnu89 -m32 -D__LINUX__ -fno-pie -no-pie -I. \
        -o "$build/netbench" "$release/../zsnes-1.39N/netbench.c" win/netcrypt.o dos/netca.o $crypto_libs
    python3 -B "$release/../zsnes-1.39N/test-linux-crypto.py" "$build/netbench"
fi
file zsnes
if [ "${2:-}" != --build-only ]; then
    mkdir "$build/home"
    HOME="$build/home" ./zsnes '-?' > "$build/usage.txt"
    grep -m1 'Usage : zsnes' "$build/usage.txt"
fi
install -m 755 zsnes "$release/../zsnes-1.${version#1}N/zsnes${version}n-linux"

#!/bin/sh
# Run the DOS GUI handlers with synthetic input on Linux (i386 or x86-64).
set -eu
release=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
cd "$release/../zsnes-1.36/src"
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
testsrc="$release/tests/joypad.asm"
nasm -w-label-orphan -O1 -f elf32 -DELF -D__MSDOS__ -DZSNES_136N -DZSNES_137N -DZSNES_138N -DZSNES_139N "$testsrc" -o "$out/gui.o"
nasm -f elf32 -DSTUBS "$testsrc" -o "$out/inputs.o"
# The legacy GUI stores writable data in .text. Unused emulator routines
# are not linked. A call outside the stubbed dependencies faults the test.
ld -m elf_i386 -N --unresolved-symbols=ignore-all "$out/gui.o" "$out/inputs.o" -o "$out/test"
"$out/test" || { echo "GUI input check failed ($?)" >&2; exit 1; }
echo "Joypad and shortcut checks passed"

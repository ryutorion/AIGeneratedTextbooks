#!/bin/sh
# 使い方: build-elf.sh <ソースのフォルダー> <出力先のフォルダー>
set -e
src=$(cd "$1" && pwd); mkdir -p "$2"; out=$(cd "$2" && pwd)
work=$(mktemp -d); cp "$src"/*.c "$src"/libadd.map "$work"; cd "$work"
map="-ffile-prefix-map=$work=."
gcc -g "$map" -shared -fPIC -Wl,--hash-style=both -Wl,--version-script=libadd.map -Wl,-soname,libadd.so lib.c -o libadd.so
gcc -g "$map" hello.c ./libadd.so -o main
gcc -no-pie -Wl,-z,lazy hello.c ./libadd.so -o main-lazy
gcc -shared -fPIC -Wl,-z,pack-relative-relocs lib.c -o libadd-relr.so
gcc -g "$map" -c lib.c -o lib.o
gcc -m32 -nostdlib -shared -fPIC lib.c -o libadd-32.so
gcc -m32 -c lib.c -o lib-32.o
a=aarch64-linux-gnu-gcc
$a -shared -fPIC -Wl,-soname,libadd-arm64.so lib.c -o libadd-arm64.so
$a hello.c ./libadd-arm64.so -o main-arm64
$a -mbig-endian -nostdlib -shared -fPIC lib.c -o libadd-be.so
$a -mbig-endian -c lib.c -o lib-be.o
objcopy --strip-section-headers main main-nosections || echo "objcopyが古いためmain-nosectionsは作りません"
cp main main-lazy main-arm64 main-nosections *.so *.o "$out"/ 2>/dev/null || true
rm -r "$work"
echo "ELF: OK"

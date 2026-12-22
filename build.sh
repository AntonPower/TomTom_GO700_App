#!/bin/sh
# Baut build/testapp fuer den TomTom. Braucht nur clang (Xcode-Befehlszeilenwerkzeuge) und python3.
set -e
cd "$(dirname "$0")"
mkdir -p build
CF="--target=armv4t-none-linux-gnueabi -marm -mfloat-abi=soft -O2 -ffreestanding -fno-pic -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-builtin -Wall"
for f in app tomtom; do clang $CF -c src/$f.c -o build/$f.o; done
python3 tools/link.py build/testapp build/app.o build/tomtom.o
cp build/testapp tomtom/testapp/testapp

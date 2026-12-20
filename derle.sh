#!/bin/sh
# MinGW-w64 ile derler (Linux: apt install g++-mingw-w64-x86-64, Windows: MSYS2)
set -e
cd "$(dirname "$0")"
mkdir -p build
P=x86_64-w64-mingw32-
command -v ${P}windres >/dev/null || P=
(cd src && ${P}windres -c 65001 app.rc -O coff -o ../build/app.res)
${P:-}g++ $EK -std=gnu++17 -O3 -msse2 -DUNICODE -D_UNICODE -municode -mwindows -static -s -Wall -Wno-misleading-indentation -Wno-unknown-pragmas \
  src/main.cpp build/app.res -o "build/${CIKTI:-SesMasasi.exe}" -lole32 -luuid -lgdiplus -ldwmapi -lavrt -lshell32 -lgdi32 -ladvapi32 -lversion

#!/bin/sh
# Requires MinGW-w64. Builds the app and the tray-only edition.
set -e
FLAGS="-std=c++17 -O2 -Wall -Wextra -municode -mwindows -static -s"
LIBS="-lgdi32 -lshell32 -luser32 -ladvapi32"

x86_64-w64-mingw32-windres app.rc -O coff -o app.res
x86_64-w64-mingw32-g++ $FLAGS main.cpp engine.cpp window.cpp skin.cpp app.res -o CrimsonTrailblazer.exe $LIBS -lgdiplus -ldwmapi -lole32 -lcomdlg32

x86_64-w64-mingw32-windres -DTRAY_ONLY app.rc -O coff -o tray.res
x86_64-w64-mingw32-g++ $FLAGS -DTRAY_ONLY main.cpp engine.cpp tray.res -o CursorTrailblazer-Tray.exe $LIBS

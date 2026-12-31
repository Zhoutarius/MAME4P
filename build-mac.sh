#!/bin/zsh
# Builds MAME4P on Apple silicon or Intel Macs. Needs: brew install sdl3 sdl3_ttf ccache
# usage: ./build-mac.sh [make arguments], e.g. SOURCES=src/mame/pacman/pacman.cpp SUBTARGET=pac
cd "${0:A:h}" || exit 1
export CCACHE_MAXSIZE=${CCACHE_MAXSIZE:-8G}
export CCACHE_SLOPPINESS=pch_defines,time_macros,include_file_mtime,include_file_ctime
# the netplay handshake compares this name: every player needs the same build
exec nice -n 5 make -j$(sysctl -n hw.ncpu) TARGETOS=macosx OSD=sdl3 USE_LIBSDL=1 PYTHON_EXECUTABLE=python3 \
	NEW_GIT_VERSION=release-1.0 OVERRIDE_CC="ccache clang" OVERRIDE_CXX="ccache clang++" "$@"

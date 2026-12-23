#!/bin/sh
# Builds ./gridlock. It takes a C++17 compiler and nothing else: X11, OpenGL, the fonts and the sound are looked up when the game starts.
#
#   Debian, Ubuntu:  sudo apt install g++        Fedora:  sudo dnf install gcc-c++        Arch:  sudo pacman -S gcc
#
# When there is a clang++ it is preferred: it works out the arguments of a call from left to right as Apple's does, and the city, which is drawn by
# dice, comes out the same as on a Mac. With g++ details differ. To choose:  CXX=g++ ./build-linux.sh
set -e
cd "$(dirname "$0")"
if [ -z "$CXX" ]; then
  for c in clang++ g++ c++; do command -v $c >/dev/null 2>&1 && CXX=$c && break; done
fi
if [ -z "$CXX" ]; then
  echo "There is no C++ compiler. On Debian and Ubuntu:  sudo apt install g++" >&2
  exit 1
fi
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
echo "Compiling with $CXX ... this takes a minute or two."
flags="-std=c++17 -O2 -pthread"
case $($CXX --version) in
  *clang*) ;;
  *) flags="$flags -Wno-stringop-overflow" ;;  # GCC 13 sees an overflow in a list of notes where there is none
esac
pids=
for f in gridlock.cpp port/paint.cpp port/linux.cpp port/linux_fonts.cpp; do
  $CXX $flags -c "$f" -o "$out/$(basename "$f" .cpp).o" &
  pids="$pids $!"
done
for p in $pids; do wait "$p"; done
$CXX -pthread -static-libstdc++ -static-libgcc "$out"/*.o -o gridlock -ldl
echo "Done: ./gridlock"

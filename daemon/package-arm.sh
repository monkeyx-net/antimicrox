#!/bin/sh
# Builds antimicroxd for ARM handhelds on a x86_64 or ARM computer:
#   daemon/package-arm.sh OUTPUT_DIRECTORY [aarch64] [armhf]
#
# Needs cmake, pkg-config, curl, dpkg-deb, python3 with venv and pip.
# The programs work with glibc 2.17 and SDL 2.0.10 or newer. SDL is used from
# the device because its version is often adapted to the hardware, everything
# else is part of the program.
set -eu

ZIG_VERSION=0.17.1
SDL_VERSION=2.0.10+dfsg1-3
PUGIXML_VERSION=1.14
GLIBC_VERSION=2.17

SOURCE=$(cd "$(dirname "$0")" && pwd)
[ $# -ge 1 ] || { echo "Usage: $0 OUTPUT_DIRECTORY [aarch64] [armhf]" >&2; exit 1; }
mkdir -p "$1"
OUTPUT=$(cd "$1" && pwd)
shift
[ $# -ge 1 ] || set -- aarch64 armhf
WORK=$OUTPUT/work
PACKAGE_DIR=$WORK/package/antimicroxd
rm -rf "$WORK/package"
mkdir -p "$PACKAGE_DIR/licenses"

if [ ! -x "$WORK/venv/bin/python" ] || ! "$WORK/venv/bin/python" -m ziglang version >/dev/null 2>&1; then
    python3 -m venv "$WORK/venv"
    "$WORK/venv/bin/pip" install --quiet "ziglang==$ZIG_VERSION"
fi

PUGIXML=$WORK/pugixml-$PUGIXML_VERSION
if [ ! -d "$PUGIXML" ]; then
    curl -fsSL "http://archive.ubuntu.com/ubuntu/pool/universe/p/pugixml/pugixml_$PUGIXML_VERSION.orig.tar.gz" \
        -o "$WORK/pugixml.tar.gz"
    tar -xzf "$WORK/pugixml.tar.gz" -C "$WORK"
fi

for ARCH in "$@"; do
    case $ARCH in
    aarch64) DEB=arm64 TRIPLET=aarch64-linux-gnu TARGET=aarch64-linux-gnu.$GLIBC_VERSION CPU=cortex_a35 ;;
    armhf) DEB=armhf TRIPLET=arm-linux-gnueabihf TARGET=arm-linux-gnueabihf.$GLIBC_VERSION CPU=cortex_a7 ;;
    *) echo "Unknown architecture $ARCH" >&2; exit 1 ;;
    esac
    DIR=$WORK/$ARCH
    ROOT=$DIR/root
    mkdir -p "$ROOT" "$DIR/pkgconfig"

    for PACKAGE in libsdl2-2.0-0 libsdl2-dev; do
        FILE=$DIR/$PACKAGE.deb
        [ -f "$FILE" ] || curl -fsSL -o "$FILE" \
            "http://ports.ubuntu.com/ubuntu-ports/pool/universe/libs/libsdl2/${PACKAGE}_${SDL_VERSION}_$DEB.deb"
        dpkg-deb -x "$FILE" "$ROOT"
    done

    # Separate directory, otherwise the headers of glibc would be mixed with others
    cat >"$DIR/pkgconfig/sdl2.pc" <<PC
Name: sdl2
Description: SDL
Version: 2.0.10
Libs: $ROOT/usr/lib/$TRIPLET/libSDL2-2.0.so.0
Cflags: -I$ROOT/usr/include/SDL2 -I$ROOT/usr/include/$TRIPLET
PC
    for TOOL in cc c++ ar ranlib; do
        FLAGS=
        case $TOOL in c*) FLAGS="-target $TARGET -mcpu=$CPU" ;; esac
        printf '#!/bin/sh\nexec "%s" -m ziglang %s %s "$@"\n' "$WORK/venv/bin/python" "$TOOL" "$FLAGS" >"$DIR/$TOOL"
        chmod +x "$DIR/$TOOL"
    done
    cat >"$DIR/toolchain.cmake" <<CMAKE
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR $ARCH)
set(CMAKE_C_COMPILER "$DIR/cc")
set(CMAKE_CXX_COMPILER "$DIR/c++")
set(CMAKE_AR "$DIR/ar" CACHE FILEPATH "")
set(CMAKE_RANLIB "$DIR/ranlib" CACHE FILEPATH "")
set(CMAKE_FIND_ROOT_PATH "$DIR/prefix")
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
CMAKE

    cmake -S "$PUGIXML" -B "$DIR/pugixml" -DCMAKE_TOOLCHAIN_FILE="$DIR/toolchain.cmake" \
        -DCMAKE_BUILD_TYPE=MinSizeRel -DCMAKE_INSTALL_PREFIX="$DIR/prefix" >/dev/null
    cmake --build "$DIR/pugixml" --target install >/dev/null
    PKG_CONFIG_LIBDIR=$DIR/pkgconfig cmake -S "$SOURCE" -B "$DIR/build" \
        -DCMAKE_TOOLCHAIN_FILE="$DIR/toolchain.cmake" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_EXE_LINKER_FLAGS=-s -DWITH_TESTS="${WITH_TESTS:-OFF}" >/dev/null
    cmake --build "$DIR/build" --parallel "$(getconf _NPROCESSORS_ONLN)"
    cp "$DIR/build/antimicroxd" "$PACKAGE_DIR/antimicroxd.$ARCH"
done

cp "$SOURCE/README.md" "$PACKAGE_DIR/"
cp "$SOURCE/../share/gamecontrollerdb_linux.txt" "$PACKAGE_DIR/gamecontrollerdb.txt"
cp "$SOURCE/../LICENSE" "$PACKAGE_DIR/licenses/antimicroxd"
cp "$SOURCE/../share/LICENSE_SDL_GameControllerDB" "$PACKAGE_DIR/licenses/SDL_GameControllerDB"
cp "$PUGIXML/LICENSE.md" "$PACKAGE_DIR/licenses/pugixml"
cp "$("$WORK/venv/bin/python" -c 'import os, ziglang; print(os.path.dirname(ziglang.__file__))')/lib/libcxx/LICENSE.TXT" \
    "$PACKAGE_DIR/licenses/libcxx"
tar -czf "$OUTPUT/antimicroxd-arm.tar.gz" -C "$WORK/package" --owner=0 --group=0 antimicroxd
tar -tvzf "$OUTPUT/antimicroxd-arm.tar.gz"

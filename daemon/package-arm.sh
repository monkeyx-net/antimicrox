#!/bin/sh
# Builds antimicroxd for ARM handhelds on a x86_64 or ARM computer:
#   daemon/package-arm.sh OUTPUT_DIRECTORY [aarch64] [armhf]
#
# Needs cmake, curl, python3 with venv and pip.
# The programs only need glibc 2.17 or newer. They use the SDL of the device (2.0.9
# or newer). With --bundled-sdl they use their own copy which supports nothing but
# controllers and needs much less memory, because it does not load libraries for
# sound and graphics.
set -eu

ZIG_VERSION=0.17.1
SDL_VERSION=2.32.10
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

SDL=$WORK/SDL2-$SDL_VERSION
if [ ! -d "$SDL" ]; then
    curl -fsSL "http://archive.ubuntu.com/ubuntu/pool/main/libs/libsdl2/libsdl2_$SDL_VERSION+dfsg.orig.tar.gz" \
        -o "$WORK/sdl.tar.gz"
    rm -rf "$WORK/sdl"
    mkdir "$WORK/sdl"
    tar -xzf "$WORK/sdl.tar.gz" -C "$WORK/sdl" --strip-components=1
    # The table for replacing SDL at runtime would keep all unused functions
    sed -i 's/#define SDL_DYNAMIC_API 1/#define SDL_DYNAMIC_API 0/' "$WORK/sdl/src/dynapi/SDL_dynapi.h"
    # SDL only recognizes controllers with analog sticks if it is built without
    # udev. Many handhelds have none, udev itself accepts them because of their buttons.
    sed -i 's/^    if (GuessDeviceClass(fd) & SDL_UDEV_DEVICE_JOYSTICK) {/    unsigned long keys[NBITS(KEY_MAX)] = { 0 };\n    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) >= 0 \&\&\n        (test_bit(BTN_GAMEPAD, keys) || test_bit(BTN_DPAD_UP, keys))) {\n        return 1;\n    }\n&/' \
        "$WORK/sdl/src/joystick/linux/SDL_sysjoystick.c"
    grep -q 'test_bit(BTN_DPAD_UP, keys)' "$WORK/sdl/src/joystick/linux/SDL_sysjoystick.c"
    mv "$WORK/sdl" "$SDL"
fi

for ARCH in "$@"; do
    case $ARCH in
    # The x86_64 program is only useful for tests
    x86_64) TARGET=x86_64-linux-gnu.$GLIBC_VERSION CPU=baseline ;;
    aarch64) TARGET=aarch64-linux-gnu.$GLIBC_VERSION CPU=cortex_a35 ;;
    armhf) TARGET=arm-linux-gnueabihf.$GLIBC_VERSION CPU=cortex_a7 ;;
    *) echo "Unknown architecture $ARCH" >&2; exit 1 ;;
    esac
    DIR=$WORK/$ARCH
    mkdir -p "$DIR"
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
    cmake -S "$SDL" -B "$DIR/sdl" -DCMAKE_TOOLCHAIN_FILE="$DIR/toolchain.cmake" \
        -DCMAKE_BUILD_TYPE=MinSizeRel -DCMAKE_INSTALL_PREFIX="$DIR/prefix" \
        -DCMAKE_C_FLAGS="-ffunction-sections -fdata-sections" -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TEST=OFF \
        -DSDL_AUDIO=OFF -DSDL_VIDEO=OFF -DSDL_RENDER=OFF -DSDL_HAPTIC=OFF -DSDL_POWER=OFF -DSDL_SENSOR=OFF \
        -DSDL_HIDAPI=OFF -DSDL_FILESYSTEM=OFF -DSDL_LOCALE=OFF -DSDL_MISC=OFF -DSDL_DBUS=OFF -DSDL_IBUS=OFF \
        -DSDL_LIBUDEV=OFF >"$DIR/sdl.log" 2>&1
    cmake --build "$DIR/sdl" --parallel "$(getconf _NPROCESSORS_ONLN)" --target install >>"$DIR/sdl.log" 2>&1 ||
        { tail -20 "$DIR/sdl.log" >&2; exit 1; }
    cmake -S "$SOURCE" -B "$DIR/build" \
        -DCMAKE_TOOLCHAIN_FILE="$DIR/toolchain.cmake" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_EXE_LINKER_FLAGS="-s -Wl,--gc-sections" -DBUNDLED_SDL=ON -DWITH_TESTS="${WITH_TESTS:-OFF}" >/dev/null
    cmake --build "$DIR/build" --parallel "$(getconf _NPROCESSORS_ONLN)"
    cp "$DIR/build/antimicroxd" "$PACKAGE_DIR/antimicroxd.$ARCH"
done

cp "$SOURCE/README.md" "$PACKAGE_DIR/"
cp "$SOURCE/../share/gamecontrollerdb_linux.txt" "$PACKAGE_DIR/gamecontrollerdb.txt"
cp "$SOURCE/../LICENSE" "$PACKAGE_DIR/licenses/antimicroxd"
cp "$SOURCE/../share/LICENSE_SDL_GameControllerDB" "$PACKAGE_DIR/licenses/SDL_GameControllerDB"
cp "$SDL/LICENSE.txt" "$PACKAGE_DIR/licenses/SDL"
cp "$PUGIXML/LICENSE.md" "$PACKAGE_DIR/licenses/pugixml"
cp "$("$WORK/venv/bin/python" -c 'import os, ziglang; print(os.path.dirname(ziglang.__file__))')/lib/libcxx/LICENSE.TXT" \
    "$PACKAGE_DIR/licenses/libcxx"
tar -czf "$OUTPUT/antimicroxd-arm.tar.gz" -C "$WORK/package" --owner=0 --group=0 antimicroxd
tar -tvzf "$OUTPUT/antimicroxd-arm.tar.gz"

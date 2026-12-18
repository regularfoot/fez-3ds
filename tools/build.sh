#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
: "${DEVKITPRO:=/opt/devkitpro}"
: "${DEVKITARM:=$DEVKITPRO/devkitARM}"
export PATH="$DEVKITARM/bin:$DEVKITPRO/tools/bin:$PATH"
ctr="$DEVKITPRO/libctru"
arm="$DEVKITARM/arm-none-eabi/lib"
if [ ! -r "$ctr/lib/libcitro3d.a" ]; then
    echo "Set DEVKITPRO to a devkitPro installation containing libctru and citro3d" >&2
    exit 1
fi
mkdir -p build
case "$#:$*" in
    0:) name=fez; variant= ;;
    1:--diagnostics) name=fez-diagnostics; variant=-DFEZ_DIAGNOSTICS ;;
    *) echo "Usage: sh tools/build.sh [--diagnostics]" >&2; exit 2 ;;
esac
picasso -o build/room.shbin source/room.v.pica
(
    cd build
    arm-none-eabi-objcopy -I binary -O elf32-littlearm -B arm \
        --set-section-alignment .data=4 room.shbin room-shader.o
)
arm-none-eabi-gcc -std=gnu++17 -O2 -Wall -Wextra -Werror -fno-exceptions -fno-rtti \
    -march=armv6k -marm -mtune=mpcore -mfpu=vfp -mfloat-abi=hard -mtp=soft \
    -ffunction-sections -fdata-sections -D__3DS__ $variant -isystem "$ctr/include" \
    -B"$arm/" -specs=3dsx.specs -L"$ctr/lib" source/*.cpp build/room-shader.o \
    -Wl,--start-group -lcitro3d -lctru -lm -lc -lsysbase -lgcc -Wl,--end-group \
    -o "build/$name.elf"
arm-none-eabi-size "build/$name.elf"
python3 -B tools/package.py "$name"
if [ "$name" = fez ]; then
    python3 -B tests/check_package.py
fi

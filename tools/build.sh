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
if [ -n "${FEZ_PRIVATE_COVER:-}" ]; then variant="$variant -DFEZ_PRIVATE_COVER"; fi
# All draws use the same output layout, including texture unit 1.
picasso -o build/room.shbin source/room.v.pica
picasso -o build/horizontal.shbin source/horizontal.v.pica
(
    cd build
    if [ -n "${FEZ_PRIVATE_COVER:-}" ]; then
        cp "$FEZ_PRIVATE_COVER" loading.bgr
    else
        python3 -B ../tools/boot_art.py loading.bgr
    fi
    test "$(wc -c < loading.bgr)" -eq 288000
    arm-none-eabi-objcopy -I binary -O elf32-littlearm -B arm \
        --rename-section .data=.rodata,alloc,load,readonly,data,contents loading.bgr loading.o
    arm-none-eabi-objcopy -I binary -O elf32-littlearm -B arm \
        --set-section-alignment .data=4 room.shbin room-shader.o
    arm-none-eabi-objcopy -I binary -O elf32-littlearm -B arm \
        --set-section-alignment .data=4 horizontal.shbin horizontal-shader.o
)
arm-none-eabi-gcc -std=gnu++17 -O2 -Wall -Wextra -Werror -fno-exceptions -fno-rtti \
    -march=armv6k -marm -mtune=mpcore -mfpu=vfp -mfloat-abi=hard -mtp=soft \
    -ffunction-sections -fdata-sections -D__3DS__ $variant -isystem "$ctr/include" \
    -B"$arm/" -specs=3dsx.specs -L"$ctr/lib" source/*.cpp build/loading.o build/room-shader.o build/horizontal-shader.o \
    -Wl,--wrap=GX_BindQueue -Wl,--start-group -lcitro3d -lctru -lm -lc -lsysbase -lgcc -Wl,--end-group \
    -o "build/$name.elf"
arm-none-eabi-size "build/$name.elf"
python3 -B tools/package.py "$name"
if [ "$name" = fez ]; then
    python3 -B tests/check_package.py ${FEZ_PRIVATE_COVER:+--private-cover "$FEZ_PRIVATE_COVER"}
fi

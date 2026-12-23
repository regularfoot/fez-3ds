"""Preserve each warp layer with exact 16x16 tile deduplication."""
import struct
import zlib
from fez_content import check

# Logical order also defines GateImage in source/portals.hpp.
LAYERS = (
    "other textures/warp/nature/background",
    "skies/waterfront/waterfront_c", "skies/waterfront/waterfront_b",
    "skies/waterfront/waterfront_a",
    "other textures/warp/graveyard/back",
    "skies/grave/grave_cloud_c", "skies/grave/grave_cloud_b", "skies/grave/grave_cloud_a",
    "other textures/warp/graveyard/rainoverlay",
    "other textures/warp/industrial/background",
    "other textures/warp/industrial/indust_cloud_b", "other textures/warp/industrial/indust_cloud_f",
    "skies/sewer/brick_background", "other textures/warp/sewer/sewage",
    "other textures/warp/zu/back",
    "skies/above/above_c", "skies/above/above_b", "skies/above/above_a",
)


def build(content, output):
    tiles, images, indices = {}, [], []
    atlas = bytearray(512*512*4)
    for name in LAYERS:
        image = content.open(name).texture()
        w, h = image.w, image.h
        check(w in (4,16,64,128,256,512) and h%16==0 and 0<h<=512, name)
        images.append((w,h,len(indices),zlib.crc32(image.pixels)))
        for top in range(0,h,16):
            for left in range(0,w,16):
                block = bytearray()
                for y in range(top,top+16):
                    pos = (w*y+left)*4
                    row = image.pixels[pos:pos+4*min(w,16)]
                    block.extend(row+row[-4:]*(16-min(w,16)))
                key = bytes(block)
                if key not in tiles:
                    tile = len(tiles)
                    check(tile < 1024, "warp tile atlas overflow")
                    x, y = tile%32*16, tile//32*16
                    tiles[key] = tile
                    for v in range(16):
                        for u in range(16):
                            src = 4*(v*16+u)
                            morton = (u&1)+2*(v&1)+2*(u&2)+4*(v&2)+4*(u&4)+8*(v&4)
                            dst = 4*(((y+v)//8*64+(x+u)//8)*64+morton)
                            atlas[dst:dst+4] = key[src:src+4][::-1]
                indices.append(tiles[key])
    check(len(indices)<=12288, "warp table overflow")
    with (output/"portals.bin").open("wb") as file:
        file.write(struct.pack("<4s3I",b"FGT1",len(images),len(tiles),len(indices)))
        for entry in images:
            file.write(struct.pack("<2H2I",*entry))
        file.write(struct.pack(f"<{len(indices)}H",*indices))
        file.write(atlas)

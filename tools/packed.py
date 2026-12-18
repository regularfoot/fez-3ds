"""Independent 64 KiB LZ4 blocks. Metadata stays seekable for level transitions."""
from ctypes import CDLL, c_int, c_void_p, create_string_buffer
from ctypes.util import find_library
from functools import lru_cache
import struct
import zlib

BLOCK=65536


@lru_cache(maxsize=1)
def compressor():
    for path in (find_library("lz4"),"liblz4.so.1","liblz4.dylib",
                 "/opt/homebrew/opt/lz4/lib/liblz4.dylib","/usr/local/lib/liblz4.dylib","lz4.dll"):
        if not path:
            continue
        try:
            lib=CDLL(path)
            fn=lib.LZ4_compress_default
        except (OSError,AttributeError):
            continue
        fn.argtypes=(c_void_p,c_void_p,c_int,c_int)
        fn.restype=c_int
        scratch=create_string_buffer(BLOCK)
        def encode(data):
            size=fn(data,scratch,len(data),len(data)-1)
            return scratch.raw[:size] if size>0 else data
        return encode
    # The format permits verbatim blocks on machines without liblz4.
    return lambda data:data


def write(out,raw):
    encode=compressor()
    out.write(struct.pack("<I",len(raw)))
    for i in range(0,len(raw),BLOCK):
        payload=encode(bytes(raw[i:i+BLOCK]))
        out.write(struct.pack("<I",len(payload)))
        out.write(payload)
    return zlib.crc32(raw)


def mesh(out,scene,prefix):
    """The first vertex pages of the outdoor renderer are all quads.
    Restore this fixed index pattern on load, including the wrap at 65532.
    Arbitrary triangulation and the indoor wall planes remain verbatim.
    """
    assert 0<=prefix<=len(scene.indices) and prefix%6==0
    data=bytearray(len(scene.vertices)*16)
    pack=struct.Struct("<6h4B").pack_into
    for i,(x,y,z,u,v,r,g,b,a) in enumerate(scene.vertices):
        pack(data,i*16,round(x*64),round(y*64),round(z*64),64,
             round(u*16384),round(v*16384),r,g,b,a)
    vcrc=write(out,data)
    del data
    raw=struct.pack(f"<{len(scene.indices)}H", *scene.indices)
    idx=zlib.crc32(raw)
    out.write(struct.pack("<I",prefix))
    write(out,raw[prefix*2:])
    return vcrc,idx

"""Fixture-free checks for registered and moving regions of the LCD audit."""
import zlib

from check_biomes import check_lava_player, check_picture, compare, grid, metrics, registration


def transport():
    from biome_report import png
    # Non-square image, column-major, BGR, bottom to top.
    raw=bytes(range(18))
    normal=png(raw,2,3,lcd=True)
    length=int.from_bytes(normal[33:37],'big')
    assert normal[37:41]==b'IDAT'
    assert zlib.decompress(normal[41:41+length])==bytes([
        0,8,7,6,17,16,15, 0,5,4,3,14,13,12, 0,2,1,0,11,10,9])
    mac=png(raw[:16],2,2)
    assert mac[25]==normal[25]==2
    assert zlib.decompress(mac[41:])==bytes([0,0,1,2,4,5,6, 0,8,9,10,12,13,14])
    opaque=bytearray(raw[:16])
    opaque[3::4]=b'\xff'*4
    assert mac==png(opaque,2,2)
    try:
        png(raw[:-1],2,3,lcd=True)
    except ValueError:
        pass
    else:
        raise AssertionError('short framebuffer accepted')


def lava_player():
    # Project onto a noncentral position after a quarter turn.
    row=dict(x=0,y=0,z=0,px=0,py=1,pz=2,side=1,pixels=24)
    raw=bytearray(400*240*3)
    for color in (b'\0\1\xfe',b'\xff\xff\xff',b'\xfe\1\0'):
        for u in range(146,158):
            start=3*(u*240+240-104)
            raw[start:start+48]=color*16
        try:
            check_lava_player(raw,row)
        except ValueError as exc:
            assert 'palette' in str(exc) and color[2]!=254
        else:
            assert color[2]==254


def run():
    transport()
    lava_player()
    width,height=960,540
    pc=bytearray(width*height*4)
    ds=bytearray(400*240*3)
    repeat=bytearray(pc)
    # A stable colour error must survive, even when a separate cloud moves
    # between the Mac captures. Taps are in raw 3DS column-major order.
    tiles=grid(width,height)
    for a,p in tiles[0]:
        ds[a+2]=120
        repeat[p]=120
    for a,p in tiles[1]:
        pc[p+2]=96
        repeat[p+2]=96
    marks=[]
    d=metrics(ds,pc,repeat=repeat,marks=marks)
    assert marks==[(50,0,40,1),(62,0,32,0)],marks
    marks=[]
    metrics(ds,pc,marks=marks)
    assert not marks
    n=len(tiles)
    assert d['gap']==round(72/n,2)
    assert d['repeatGap']==round(40/n,2)
    assert d['stableGap']==round(32/(n-1),2)
    assert d['stableFraction']==round(1-1/n,4)
    assert metrics(ds,pc)['gap']==d['gap']
    # Completely changing references don't certify a zero error.
    assert metrics(ds,pc,repeat=bytes([255])*len(pc))['stableGap'] is None

    # A visible inventory outside the play area must not rescue a black reference.
    pc[0:4]=bytes([255])*4
    try:
        check_picture(pc,width,height)
    except ValueError:
        pass
    else:
        raise AssertionError("HUD-only frame accepted")
    pc[(width*(height//4)+width//4)*4]=17
    check_picture(pc,width,height)
    center='{X:2 Y:1 Z:3}'
    view=dict(x=2,y=1,z=3,side=0,pixels=24,px=2,py=1,pz=3,water=4,liquid=1)
    pose=dict(hat=center,player=center,object='{X:0 Y:0 Z:1}')
    flags='Front|0.5|0.4|1|Blue|off|False|False|False|4|1|Fog|0.1|0.2|960|540'.split('|')
    class Frame:
        stem='pc-83'
        def read_bytes(self):
            pack=zlib.compressobj(1,wbits=-15)
            return pack.compress(pc)+pack.flush()
    ref=(Frame(),pose,flags)
    assert registration(view,ref)['comparable']
    assert not registration(dict(view,px=3),ref)['comparable']
    assert not registration(dict(view,water=3),ref)['comparable']
    assert not registration(dict(view,side=1),ref)['matched']
    assert not registration(dict(view,pixels=16),ref)['matched']
    moved=(ref[0],dict(pose,hat='{X:2.4 Y:1 Z:3}'),flags)
    result=compare(view,ds,ref,moved)
    assert result['comparable'] and not result['repeatMatched'] and 'stableGap' not in result
    assert compare(view,ds,ref,ref)['stableFraction']==1
    print('OK: reference alignment, water height and independent moving-tile exclusion')


if __name__=="__main__":
    run()


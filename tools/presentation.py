"""UI resources from the local game. The small Latin and Zu fonts use different encodings."""
from support import schema
import portals
import re
import struct
from types import SimpleNamespace
from fez_content import check
from dialogue import encode_line, wrap

TOKENS=("A","B","X","Y","UP","DOWN","LEFT","RIGHT","LS","RS")


CREDITS = ("PolytronProduction Design ArtLevelDesignCredits Programming ProgrammingCredits "
           "Producer ProducerCredits Music MusicCredits SoundEffects SoundEffectsCredits "
           "Animation AnimationCredits MacLinuxDeveloper MacLinuxDeveloperCredits "
           "MacLinuxQaTeam MacLinuxQaTeamCredits PcQaTeam PcQaTeamCredits SupportedBy "
           "SupportedByCredits PhilSpecialThanks PhilSpecialThanksCredits RenoSpecialThanks "
           "RenoSpecialThanksCredits XblaSpecialThanks XblaSpecialThanksCredits EndMusicCredits "
           "ThirdParty ThirdPartyCredits LicenseInfo PolytronFooter").split()


def resources(content,key,*,all_languages=False):
    obj=content.open("resources/"+key)
    obj.tag()
    result={}
    for _ in obj.count():
        name=obj.text()
        result[name]=obj.mapping(obj.text,obj.text)
    obj.done()
    return result if all_languages else result[""]


def keycaps(text):
    text=text.replace("{Х}","{X}").replace("{RT}","R").replace("{LT}","L").replace("{BACK}","SELECT")
    for n,key in enumerate(TOKENS):
        text=text.replace("{"+key+"}",chr(0xe000+n))
    return text.replace("\r","")


def splash_texture(t,w,h):
    """Integrate the full-size splash over each LCD pixel in premultiplied RGBA."""
    def spans(n,m):
        return [[(j,min((i+1)*n,(j+1)*m)-max(i*n,j*m))
                 for j in range(i*n//m,((i+1)*n+m-1)//m)] for i in range(m)]
    xs,ys=spans(t.w,w),spans(t.h,h)
    result=bytearray()
    for row in ys:
        for column in xs:
            r=g=b=a=0
            for y,dy in row:
                for x,dx in column:
                    p=(y*t.w+x)*4
                    cr,cg,cb,ca=t.pixels[p:p+4]
                    weight=ca*dx*dy
                    r+=cr*weight
                    g+=cg*weight
                    b+=cb*weight
                    a+=weight
            rgb=[(v+a//2)//a for v in (r,g,b)] if a else [0]*3
            result.extend((*rgb,(a+t.w*t.h//2)//(t.w*t.h)))
    return w,h,result

def resize(t,step,stars):
    if step==1:
        return t.w,t.h,t.pixels
    w,h=t.w//step,t.h//step
    src=t.pixels
    pixels=bytearray()
    for y in range(h):
        for x in range(w):
            p=((y*t.w+x)*step)*4
            box=[src[q:q+4] for j in range(step)
                 for q in range(p+j*t.w*4,p+(j*t.w+step)*4,4)]
            if stars:
                pixels.extend(max(box,key=sum))
            else:
                a=sum(v[3] for v in box)
                if not a:
                    pixels.extend(bytes(4))
                else:
                    pixels.extend(sum(v[c]*v[3] for v in box)//a for c in range(3))
                    pixels.append(a//len(box))
    return w,h,pixels


def tiled_texture(sky,output,height,width=512):
    check((sky.w,sky.h)==(width,height) and width%8==height%8==0,str(output))
    tiled=bytearray(len(sky.pixels))
    for y in range(sky.h):
        for x in range(sky.w):
            p=4*(y*sky.w+x)
            q=4*((y//8*(width//8)+x//8)*64+(x&1)+2*(y&1)+2*(x&2)+4*(y&2)+4*(x&4)+8*(y&4))
            tiled[q:q+4]=sky.pixels[p:p+4][::-1]
    output.write_bytes(tiled)


def noise_texture(content,output):
    image=content.open("other textures/noise").texture()
    p=image.pixels
    check((image.w,image.h)==(1024,512) and p[0::4]==p[1::4]==p[2::4]
          and p[3::4]==b"\xff"*(1024*512),"noise luminance")
    # Keep every sample of the original greyscale image in PICA L8.
    pixels=bytearray(1024*512)
    for y in range(512):
        row=(y//8)*8192+2*(y&1)+4*(y&2)+8*(y&4)
        for x in range(1024):
            q=row+(x//8)*64+(x&1)+2*(x&2)+4*(x&4)
            pixels[q]=p[4*(y*1024+x)]
    (output/"noise.bin").write_bytes(pixels)


def build(content,font,zu,output):
    portals.build(content,output)
    noise_texture(content,output)
    for part in ("stars","rips"):
        tiled_texture(content.open("other textures/black_hole/"+part).texture(),
                      output/("hole-"+part+".bin"),64,64)
    tiled_texture(content.open("skies/blue/stars").texture(),output/"stars.bin",256)
    tiled_texture(content.open("other textures/glitches/glitch_atlas").texture(),output/"glitch.bin",512)
    game=resources(content,"gametext")
    labels=resources(content,"statictext")
    latin={g.ch:g for g in font.glyphs}
    latin.update({chr(0xe000+i):SimpleNamespace(advance=17) for i in range(len(TOKENS))})
    check(len(font.glyphs)<=256 and len(zu.glyphs)<=128,"font capacity")
    with (output/"panel.bin").open("wb") as f:
        f.write(b"FUI5")
        for face in (font,zu):
            f.write(struct.pack("<I",len(face.glyphs)))
            for g in sorted(face.glyphs,key=lambda g:g.ch):
                check(g.width<=32 and g.height<=18,f"oversized glyph {g.ch}")
                f.write(struct.pack("<HbbBBBx18I",ord(g.ch),g.left,g.top,g.width,g.height,
                                    g.advance,*(g.rows+[0]*(18-g.height))))
        for line in schema("labels.inc").splitlines():
            kind,key=re.fullmatch(r"(TEXT|TIP|GAME)\((\w+)\)",line).groups()
            s=keycaps(game["TUTO_"+key] if kind=="TIP" else (game if kind=="GAME" else labels)[key])
            if key=="FPVIEW_INSTRUCTIONS":
                s=s.replace(chr(0xe000+TOKENS.index("LS")),chr(0xe000+TOKENS.index("B")))
            if key=="GEEZER_LETTER":
                # The upper LCD can display the sheet at full font size
                # with a 12-pixel margin and a separate continue prompt.
                s="\n".join("\n".join(wrap(row,latin,148)) for row in s.split("\n"))
                check(sum(15 if row else 9 for row in s.split("\n"))<=184,key)
            if kind=="TIP" or key.endswith("_INSTRUCTIONS"):
                s="\n".join(wrap(s,latin,628))
                check(s.count("\n")<4,key)
            elif kind=="TEXT" and (len(s)>32 or key in ("SaveIndicator","SaveCopySourceTitle")):
                s="\n".join(wrap(s,latin,356))
            check(set(s)<=set(latin),f"no glyphs for {key}: {set(s)-set(latin)}")
            f.write(encode_line(s,160))
        for line in schema("art.inc").splitlines():
            name,key,w,h=re.fullmatch(r'ART\((\w+),"(.+)",(\d+),(\d+)\)',line).groups()
            t=content.open("other textures/"+key).texture()
            check((t.w,t.h)==(int(w),int(h)),key)
            bounds=dict(Polytron=(170,43),Trapdoor=(340,86),Trixel=(170,85),FEZ=(128,128))
            if name in bounds:
                w,h,pixels=splash_texture(t,*bounds[name])
            else:
                w,h,pixels=resize(t,3 if name=="Stars" else 1,name=="Stars")
            f.write(struct.pack("<HH",w,h))
            f.write(pixels)
        credits=resources(content,"creditstext")
        lines=[]
        for key in CREDITS:
            title=not key.endswith("Credits")
            for i,s in enumerate(wrap(credits[key],latin,366)):
                lines.append((title and i==0,s))
        check(len(lines)<256,"credits")
        f.write(struct.pack("<I",len(lines)))
        for title,s in lines:
            f.write(struct.pack("<I",int(title)))
            f.write(encode_line(s,80))

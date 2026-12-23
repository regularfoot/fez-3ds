"""Build the project's two SMDH icons and GitHub wordmark without game assets."""
from pathlib import Path
import re
import struct
import zlib

ROOT = Path(__file__).resolve().parents[1]
HEADER = (ROOT / "source/branding.hpp").read_text(encoding="utf-8")
GLYPHS = {ch: [int(part) for part in raw.split(",")]
          for raw, ch in re.findall(r"\{([\d,]+)\},\s*// ([FEZ3DS])\n", HEADER)}
IVORY, INK = 0xffffff, 0x14132b


def cube(cx, cy, radius, height, draw, background=IVORY):
    def mark(face, u, v):
        if not (0 <= u < 1 and 0 <= v < 1):
            return False
        col, row = int(u*5), int(v*7)
        return bool(GLYPHS["3DS"[face]][row] & (16 >> col))

    w = 1/(6*radius)
    for j in range(-height, height):
        for i in range(-radius, radius):
            inside = white = 0
            for sy in range(4):
                for sx in range(4):
                    x = (i+(sx+.5)/4)/radius
                    y = (j+(sy+.5)/4)/height
                    edge = abs(x)*.5
                    if not -1+edge <= y < 1-edge:
                        continue
                    inside += 1
                    if y < -edge:
                        face, u, v = 0, y+1+x*.5, y+1-x*.5
                    else:
                        face, u, v = (1 if x < 0 else 2), x % 1, y+edge
                    if (min(u, v, 1-u, 1-v) < w or
                            mark(face, u-w, v) != mark(face, u+w, v) or
                            mark(face, u, v-w) != mark(face, u, v+w)):
                        white += 1
            if inside:
                color = sum(round((white*255 + (16-inside)*((background >> s) & 255))/16) << s
                            for s in (0, 8, 16))
                draw(cx+i, cy+j, 1, 1, color)


def icon(size):
    pixels = [[IVORY] * size for _ in range(size)]

    def fill(x, y, w, h, color):
        pixels[y][x] = color

    cube(size//2, size//2, round(size*.433), size//2, fill)

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag+data))
    scan = b"".join(b"\0" + b"".join(c.to_bytes(3, "big") for c in row) for row in pixels)
    fmt = struct.pack(">2I5B", size, size, 8, 2, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", fmt) +
            chunk(b"IDAT", zlib.compress(scan, 9)) + chunk(b"IEND", b""))


def banner(*, home=False):
    """Export the title pose from the port's geometry without any game files."""
    source = (ROOT / "source/title_mesh.hpp").read_text(encoding="utf-8")
    def table(name):
        body = source.split("int "+name+"[]", 1)[1].split(";", 1)[0]
        return [tuple(map(int, row.split(","))) for row in re.findall(r"\{([0-9,]+)\}", body)]

    def project(x, y, z):
        x, y, z = x-5.5, y-2, z-.5
        return f"{200+24*(x+z)/2**.5:.3f},{120-24*(x+2*y-z)/6**.5:.3f}"

    faces, lines = [], []
    def quad(a, b, c, d):
        faces.append(f"M{a}L{b} {c} {d}Z")
    def wire(a, b):
        lines.append(f"M{a}L{b}")

    for x, y, r, h in table("blocks"):
        a, b, c, d = project(x,y,1), project(x,h,1), project(r,h,1), project(x,h,0)
        quad(a,project(r,y,1),c,b)
        quad(a,b,d,project(x,y,0))
        quad(b,c,project(r,h,0),d)
    edges = table("edges")
    for i, p in enumerate(edges):
        n = {7:0, 17:8, 27:22, 28:18}.get(i, i+1)
        for z in (0, 1):
            wire(project(*p,z), project(*edges[n],z))
        wire(project(*p,0),project(*p,1))
    for z in (0,1):
        wire(project(*edges[22],z),project(*edges[28],z))

    if home:
        # HOME shows its theme through the background and the fine edges.
        return "\n".join([
            '<svg xmlns="http://www.w3.org/2000/svg" width="256" height="128" viewBox="-12 14 424 212">',
            '  <defs><mask id="cut" maskUnits="userSpaceOnUse" x="-12" y="14" width="424" height="212">',
            '    <rect x="-12" y="14" width="424" height="212" fill="white"/>',
            '    <path fill="none" stroke="black" stroke-width="1" d="'+"".join(lines)+'"/>',
            '  </mask></defs>',
            '  <path fill="black" stroke="black" stroke-width=".08" mask="url(#cut)" d="'+"".join(faces)+'"/>',
            '</svg>', ''])

    for face, ch in enumerate("3DS"):
        def point(i, j):
            u, v = 1.5*i/5, 1.5*j/7
            if face == 0:
                return project(14.1-v, 2.75, -.25+u)
            if face == 1:
                return project(12.6, 2.75-v, -.25+u)
            return project(12.6+u, 2.75-v, 1.25)
        corners = [point(0,0), point(5,0), point(5,7), point(0,7)]
        quad(*corners)
        for i in range(4):
            wire(corners[i-1],corners[i])
        for j, row in enumerate(GLYPHS[ch]):
            for i in range(5):
                mask = 16 >> i
                if i and bool(row & mask) != bool(row & (mask << 1)):
                    wire(point(i,j),point(i,j+1))
                if j and (row ^ GLYPHS[ch][j-1]) & mask:
                    wire(point(i,j),point(i+1,j))

    return "\n".join([
        '<svg xmlns="http://www.w3.org/2000/svg" width="600" height="360" viewBox="28 0 400 240" role="img">',
        '  <title>FEZ³DS</title>',
        '  <rect x="28" width="400" height="240" rx="8" fill="white"/>',
        '  <path fill="black" stroke="black" stroke-width=".08" d="'+"".join(faces)+'"/>',
        '  <path fill="none" stroke="white" stroke-width=".3333" d="'+"".join(lines)+'"/>',
        '</svg>', ''])


if __name__ == "__main__":
    (ROOT / "docs/fez-3ds.svg").write_bytes(banner().encode("utf-8"))

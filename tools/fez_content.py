"""Host-side reader for the FEZ 1.12 XNB objects used in the 3DS build.

Field layout references: FEZ Modding Wiki, FEZRepacker/Core/Definitions/Game.
No assemblies, shaders or game code are executed on the build machine.
"""
from io import BytesIO
import codecs
from pathlib import Path
import struct
from types import SimpleNamespace as Record

from audit_fez import PACKS, check, read_packs, string, take, u32, unpack_xnb, varint


def installed(path):
    """Resolve Content, an installation root or a macOS application bundle."""
    root = Path(path).expanduser()
    if not root.is_dir():
        raise ValueError(f"FEZ directory not found: {root}")
    best = {}
    for sub in ("", "Content", "Contents/Resources/Content", "Contents/MacOS/Content", "FEZ/Content"):
        folder = root
        for component in Path(sub).parts:
            if not folder.is_dir():
                break
            folder = next((p for p in folder.iterdir() if p.name.lower() == component.lower()),
                          folder / component)
        if not folder.is_dir():
            continue
        items = {p.name.lower(): p for p in folder.iterdir() if p.is_file()}
        matches = {k: items[k.lower()+".pak"] for k in PACKS if k.lower()+".pak" in items}
        if len(matches) == len(PACKS):
            return matches
        if len(matches) > len(best):
            best = matches
    missing = ", ".join(name+".pak" for name in PACKS if name not in best)
    raise ValueError(f"Select the FEZ installation or its Content folder. Missing: {missing}")


class Content:
    def __init__(self, source, audio=False):
        path = Path(source)
        order = ("Essentials", "Updates", "Other")
        extra={}
        if path.is_dir():
            sources = installed(path)
            path = sources["Essentials"].parent
            packs = {}
            for name in (*order, "Music") if audio else order:
                file = sources[name]
                check(4 <= file.stat().st_size <= 256 * 2**20, f"Unexpected size of {file.name}")
                packs[name] = file.read_bytes()
            if audio:
                sounds=next((p for p in path.iterdir() if p.name.lower()=="sounds"),path/"Sounds")
                for folder in (sounds, path):
                    if not folder.is_dir():
                        continue
                    s=next((p for p in folder.iterdir() if p.name.lower()=="soundlevels.sdl"),None)
                    if s and s.is_file():
                        check(s.stat().st_size < 2**20, "Unexpected SoundLevels.sdl size")
                        extra["volumes"] = s.read_bytes()
                        break
        else:
            packs = read_packs(path,extra)
        if audio:
            self.volumes=extra.get("volumes",b"").decode("utf-8-sig")
            self.songs={}
            f=BytesIO(packs["Music"])
            for _ in range(u32(f)):
                key=string(f).lower().replace("\\","/")
                size = u32(f)
                check(f.tell() + size <= len(packs["Music"]), "Invalid Music.pak entry size")
                self.songs[key] = take(f, size)
            check(f.tell() == len(packs["Music"]), "Invalid Music.pak size")
        self.index = {}
        self.used = set()
        for name in order:
            pak = packs[name]
            f = BytesIO(pak)
            for _ in range(u32(f)):
                key = string(f).replace("\\", "/").lower()
                size = u32(f)
                start = f.tell()
                check(start + size <= len(pak), f"Invalid {name}.pak entry size")
                self.index.setdefault(key, (pak, start, size))
                f.seek(size, 1)
            check(f.tell() == len(pak), f"Invalid PAK size: {name}")

    def open(self, path):
        key = path.lower().replace("\\", "/")
        pak, start, size = self.index[key]
        self.used.add(key)
        return Xnb(key, unpack_xnb(pak[start:start + size]))


class Xnb(BytesIO):
    def __init__(self, key, payload):
        super().__init__(payload)
        self.key = key
        self.end = len(payload)
        self.readers = [None]
        for _ in range(varint(self)):
            self.readers.append(string(self).split("`")[0].split(",")[0].split(".")[-1].removesuffix("Reader"))
            u32(self)
        check(varint(self) == 0, "shared resource table unsupported")

    def require(self, ok, reason):
        check(ok, f"{self.key} at {self.tell():#x}: {reason}")

    def done(self):
        self.require(self.tell() == self.end, f"unread {self.end - self.tell()} bytes")

    def unpack(self, fmt):
        return struct.unpack("<" + fmt, take(self, struct.calcsize("<" + fmt)))

    def tag(self, expected=None, nullable=False):
        idx = varint(self)
        if idx == 0 and nullable:
            return None
        self.require(0 < idx < len(self.readers), f"invalid reader {idx}, expected {expected}")
        reader = self.readers[idx]
        self.require(expected is None or reader == expected, f"expected {expected}, got {reader}")
        return reader

    def integer(self):
        return self.unpack("i")[0]

    def real(self):
        return self.unpack("f")[0]

    def boolean(self):
        value = take(self, 1)[0]
        self.require(value <= 1, "invalid boolean")
        return bool(value)

    def text(self):
        return string(self) if self.tag("String", True) else None

    def number(self):
        return self.integer() if self.tag(nullable=True) else None

    def duration(self):
        return self.unpack("q")[0] / 10_000_000 if self.tag("TimeSpan", True) else None

    def count(self):
        count = self.integer()
        self.require(0 <= count <= self.end - self.tell(), "invalid collection count")
        return range(count)

    def array(self, item, kind="Array"):
        if not self.tag(kind, True):
            return []
        return [item() for _ in self.count()]

    def mapping(self, item, key=None):
        if not self.tag("Dictionary", True):
            return {}
        key = key or self.integer
        return {key(): item() for _ in self.count()}

    def texture(self):
        self.tag("Texture2D")
        fmt, w, h, levels = self.unpack("4i")
        self.require(fmt == 0 and 0 < w <= 4096 and 0 < h <= 4096 and 1 <= levels <= max(w,h).bit_length(),
                     f"unsupported texture {(fmt, w, h, levels)}")
        base=self.rgba(w,h)
        for i in range(1,levels):
            self.rgba(max(1,w>>i),max(1,h>>i))
        return base

    def rgba(self, w, h):
        size = u32(self)
        self.require(0 < size == w * h * 4, "bad texture size")
        return Record(w=w, h=h, pixels=take(self, size))

    def font(self):
        self.tag("SpriteFont")
        self.tag("Texture2D")
        fmt, w, h, levels, size = self.unpack("5i")
        self.require(fmt == 5 and w % 4 == h % 4 == 0 and levels == 1 and size == w*h,
                     "expected a DXT3 font")
        blocks = take(self, size)
        bounds = self.array(lambda: self.unpack("4i"), "List")
        crops = self.array(lambda: self.unpack("4i"), "List")
        self.tag("List")
        n = len(self.count())
        dec = codecs.getincrementaldecoder("utf-8")()
        letters = ""
        while len(letters) < n:
            letters += dec.decode(take(self, 1))
        line_height, spacing = self.unpack("if")
        metrics = self.array(lambda: self.unpack("3f"), "List")
        if self.boolean():
            while not dec.decode(take(self, 1)):
                pass
        self.done()
        self.require(len(bounds) == len(crops) == len(metrics) == n, "font tables")
        glyphs = []
        for ch, bounds_i, crop, abc in zip(letters, bounds, crops, metrics):
            x, y, width, height = bounds_i
            self.require(x >= 0 and y >= 0 and x+width <= w and y+height <= h, "glyph bounds")
            rows = []
            # Only DXT3's 4-bit alpha channel is needed for the monochrome pixel font.
            for py in range(y, y+height):
                bits = 0
                for px in range(x, x+width):
                    block = (py//4 * (w//4) + px//4)*16
                    pair = blocks[block + (py%4)*2 + px%4//2]
                    if (pair >> (4*(px%2))) & 8:
                        bits |= 1 << (px-x)
                rows.append(bits)
            glyphs.append(Record(ch=ch, width=width, height=height, rows=rows,
                                 left=round(abc[0])+crop[0], top=crop[1],
                                 advance=round(sum(abc)+spacing)))
        return Record(line_height=line_height, glyphs=glyphs)

    def animation(self):
        self.tag("AnimatedTexture")
        w, h, fw, fh = self.unpack("4i")
        texture = self.rgba(w, h)

        def frame():
            self.tag("Frame")
            seconds = self.duration()
            self.tag("Rectangle")
            x, y, width, height = self.unpack("4i")
            self.require(x >= 0 and y >= 0 and x+width <= w and y+height <= h, "frame beyond atlas")
            return Record(seconds=seconds, rect=(x, y, width, height))

        frames = self.array(frame, "List")
        self.done()
        return Record(texture=texture, frames=frames, fw=fw, fh=fh)

    def tracked_song(self):
        self.tag("TrackedSong")
        self.tag("List")
        loops=[]
        for _ in self.count():
            self.tag("Loop")
            length,min_repeats,max_repeats=self.unpack("3i")
            name=string(self)
            earliest,latest,delay=self.unpack("3i")
            night,day,dusk,dawn,fractional,exclusive,cut=(self.boolean() for _ in range(7))
            loops.append(Record(name=name,length=length,repeats=(min_repeats,max_repeats),
                                trigger=(earliest,latest),delay=delay,phase=(dawn,day,dusk,night),
                                fractional=fractional,exclusive=exclusive,cut=cut))
        song=Record(loops=loops,name=string(self),tempo=self.integer(),meter=self.integer())
        song.notes=[self.integer() for _ in self.count()] if self.tag("Array",True) else []
        self.tag("Enum")
        song.chord=self.integer()
        song.random=self.boolean()
        song.order=[self.integer() for _ in self.count()] if self.tag("Array",True) else []
        self.done()
        return song

    def geometry(self):
        if not self.tag("ShaderInstancedIndexedPrimitives", True):
            return Record(vertices=[], indices=[])
        self.require(self.number() == 0, "expected triangle list")
        self.tag("Array")
        count = len(self.count())
        vertices = list(struct.iter_unpack("<3fB2f", take(self, count * 21)))
        self.tag("Array")
        indices = self.unpack(f"{len(self.count())}H")
        self.require(len(indices) % 3 == 0 and max(indices, default=-1) < count, "bad mesh")
        return Record(vertices=vertices, indices=indices)

    def art(self):
        self.tag("ArtObject")
        art = Record(name=string(self), texture=self.texture(), size=self.unpack("3f"),
                     mesh=self.geometry(), actor=self.number(), no_silhouette=self.boolean())
        self.done()
        return art

    def trile_set(self):
        self.tag("TrileSet")

        def trile():
            self.tag("Trile")
            t = Record(name=string(self), cubemap=string(self), size=self.unpack("3f"), offset=self.unpack("3f"),
                       immaterial=self.boolean(), see_through=self.boolean(), thin=self.boolean(),
                       force_hugging=self.boolean(), faces=self.mapping(self.integer), mesh=self.geometry(),
                       actor=self.number(), face=self.number(), surface=self.number(), atlas_offset=self.unpack("2f"))
            return t

        result = Record(name=string(self), tiles=self.mapping(trile), texture=self.texture())
        self.done()
        return result

    def volume(self):
        self.tag("Volume")
        v = Record(faces=self.array(self.integer), start=self.unpack("3f"), end=self.unpack("3f"))
        if self.tag("VolumeActorSettings", True):
            v.offset = self.unpack("2f")
            v.poi = self.boolean()

            def line():
                self.tag("DotDialogueLine")
                return self.text(), self.boolean()

            v.lines = self.array(line, "List")
            v.water_lock = self.boolean()
            v.code = self.array(self.integer)
            v.flags = self.unpack("3?")
        return v

    def script(self):
        self.tag("Script")

        def entity():
            if self.tag("Entity", True):
                return string(self), self.number()

        def trigger():
            self.tag("ScriptTrigger")
            return Record(entity=entity(), event=string(self))

        def condition():
            self.tag("ScriptCondition")
            return Record(entity=entity(), operator=self.number(), prop=string(self), value=string(self))

        def action():
            self.tag("ScriptAction")
            return Record(entity=entity(), operation=string(self), args=self.array(self.text),
                          kill=self.boolean(), blocking=self.boolean())

        return Record(name=string(self), timeout=self.duration(), triggers=self.array(trigger, "List"),
                      conditions=self.array(condition, "List"), actions=self.array(action, "List"),
                      flags=self.unpack("6?"))

    def trile_instance(self):
        self.tag("TrileInstance")
        tile = Record(position=self.unpack("3f"), id=self.integer(), phi=take(self, 1)[0])
        if self.boolean() and self.tag("InstanceActorSettings", True):
            tile.settings = Record(contained=self.number(), text=self.text(), sequence=self.array(self.boolean),
                                   sample=self.text(), alternate=self.text(), volume=self.number())
        tile.overlap = self.array(self.trile_instance, "List")
        return tile

    def art_instance(self):
        self.tag("ArtObjectInstance")
        art = Record(name=string(self), position=self.unpack("3f"), rotation=self.unpack("4f"),
                     scale=self.unpack("3f"))
        if self.tag("ArtObjectActorSettings", True):
            art.inactive = self.boolean()
            art.contained = self.number()
            art.group = self.number()
            art.spin = self.number()
            art.spin_params = self.unpack("2f?3f")
            art.vibration = self.array(self.integer)
            art.code = self.array(self.integer)
            art.segment = self.segment()
            art.next_node = self.number()
            art.destination = self.text()
            art.map = self.text()
            art.hidden = self.array(self.integer)
            art.wind_back = self.real()
        return art

    def plane(self):
        self.tag("BackgroundPlane")
        return Record(position=self.unpack("3f"), rotation=self.unpack("4f"), scale=self.unpack("3f"),
                      size=self.unpack("3f"), name=string(self), lightmap=self.boolean(),
                      overbright=self.boolean(), color=self.unpack("4B"), animated=self.boolean(),
                      double=self.boolean(), opacity=self.real(), group=self.number(), billboard=self.boolean(),
                      sync=self.boolean(), cross=self.boolean(), unused=self.boolean(), on_top=self.boolean(),
                      fullbright=self.boolean(), pixelated=self.boolean(), repeat_x=self.boolean(),
                      repeat_y=self.boolean(), clamp=self.boolean(), actor=self.number(),
                      attached=self.number(), parallax=self.real())

    def segment(self):
        if not self.tag("PathSegment", True):
            return None
        s = Record(destination=self.unpack("3f"), seconds=self.duration(),
                   before=self.duration(), after=self.duration(), easing=self.unpack("3f"),
                   rotation=self.unpack("4f"), camera=None)
        if self.boolean() and self.tag("CameraNodeData", True):
            s.camera = Record(perspective=self.boolean(), pixels=self.integer(), sound=self.text())
        return s

    def movement(self):
        if self.tag("MovementPath", True):
            return Record(segments=self.array(self.segment, "List"), triggered=self.boolean(),
                          end=self.number(), sound=self.text(), spline=self.boolean(),
                          offset=self.real(), save=self.boolean())

    def group(self):
        self.tag("TrileGroup")
        return Record(tiles=self.array(self.trile_instance, "List"), movement=self.movement(),
                      heavy=self.boolean(), actor=self.number(), geyser=self.unpack("4f"),
                      center=self.unpack("3f"), clockwise=self.boolean(), frequency=self.real(),
                      flags=self.unpack("3?"), delay=self.real(), sound=self.text())

    def map_tree(self):
        def connection():
            self.tag("MapNodeConnection")
            return Record(face=self.number(),node=node(),oversize=self.real())

        def node():
            self.tag("MapNode")
            name=string(self)
            edges=self.array(connection,"List")
            kind=self.number()
            self.tag("WinConditions")
            goal=Record(chests=self.integer(),locked=self.integer(),doors=self.integer(),
                        scripts=self.array(self.integer,"List"),cubes=self.integer(),
                        other=self.integer(),bits=self.integer(),secrets=self.integer())
            return Record(name=name,edges=edges,kind=kind,goal=goal,lesser=self.boolean(),warp=self.boolean())

        self.tag("MapTree")
        result=node()
        self.done()
        return result

    def npc(self):
        self.tag("NpcInstance")

        def action():
            if self.tag("NpcActionContent", True):
                return Record(animation=self.text(), sound=self.text())

        def line():
            self.tag("SpeechLine")
            return self.text(), action()

        return Record(name=string(self), position=self.unpack("3f"), offset=self.unpack("3f"),
                      speed=self.real(), flags=self.unpack("3?"), actor=self.number(),
                      speech=self.array(line, "List"), actions=self.mapping(action))

    def sky(self):
        self.tag("Sky")

        def layer():
            self.tag("SkyLayer")
            return Record(name=string(self), front=self.boolean(), opacity=self.real(), fog=self.real())

        sky = Record(name=string(self), background=string(self), wind=self.real(),
                     density=self.real(), fog=self.real(), layers=self.array(layer, "List"),
                     clouds=self.array(self.text, "List"), shadows=self.text(), stars=self.text(),
                     tint=self.text(), tiling=self.boolean(), scrolling=self.boolean(),
                     spacing=self.unpack("10f"), foliage=self.boolean(), fixed=self.boolean(),
                     offset=self.real())
        self.done()
        return sky

    def level(self):
        self.tag("Level")
        level = Record(name=self.text(), size=self.unpack("3f"))
        level.start = level.face = None
        if self.tag("TrileFace",True):
            self.tag("TrileEmplacement")
            level.start = self.unpack("3i")
            level.face = self.number()
        level.samples = self.text()
        level.flat = self.boolean()
        level.skip_post = self.boolean()
        level.diffuse, level.ambient = self.unpack("2f")
        level.halo = self.text()
        level.flags = self.unpack("3?")
        level.liquid, level.height = self.number(), self.real()
        level.sky, level.tileset = string(self), self.text()
        level.volumes = self.mapping(self.volume)
        level.scripts = self.mapping(self.script)
        level.song = self.text()
        level.fade = self.unpack("2i")
        level.triles = self.mapping(self.trile_instance, lambda: self.unpack("3i"))
        level.arts = self.mapping(self.art_instance)
        level.planes = self.mapping(self.plane)
        level.groups = self.mapping(self.group)
        level.npcs = self.mapping(self.npc)
        level.paths = self.mapping(self.movement)
        level.weather = self.unpack("3?")
        level.muted = self.array(self.text, "List")

        def track():
            self.tag("AmbienceTrack")
            return self.text(), self.unpack("4?")

        level.ambience = self.array(track, "List")
        level.node, level.quantum = self.number(), self.boolean()
        self.done()
        return level

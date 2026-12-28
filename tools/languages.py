"""Build a seekable language bank from the player's own FEZ resources."""
import re
import struct
import unicodedata
import zlib
from types import SimpleNamespace

from dialogue import HEX, wrap, paginate, encode_line
from fez_content import Content, check
from presentation import CREDITS, TOKENS, keycaps, resources
from support import schema

# Keep indices in sync with source/language.hpp. These are the port's own
# settings. Translated game strings come from the selected installation.
SETTINGS = {
    "en": ("English", "WORLD SCALE", "ORIGINAL", "ORIG.", "IN FRONT OF SCREEN", "BEHIND SCREEN",
           "TEXT SIZE", "ANAGLYPH  ON", "ANAGLYPH  OFF"),
    "ru": ("Русский", "МАСШТАБ МИРА", "ОРИГИНАЛЬНЫЙ", "ОРИГ.", "ПЕРЕД ЭКРАНОМ", "ЗА ЭКРАНОМ",
           "РАЗМЕР ТЕКСТА", "АНАГЛИФ  ВКЛ", "АНАГЛИФ  ВЫКЛ"),
    "fr": ("Français", "ÉCHELLE", "D'ORIGINE", "ORIG.", "DEVANT L'ÉCRAN", "DERRIÈRE L'ÉCRAN",
           "TAILLE DU TEXTE", "ANAGLYPHE  OUI", "ANAGLYPHE  NON"),
    "it": ("Italiano", "SCALA", "ORIGINALE", "ORIG.", "DAVANTI ALLO SCHERMO", "DIETRO LO SCHERMO",
           "DIMENSIONE TESTO", "ANAGLIFO  SÌ", "ANAGLIFO  NO"),
    "de": ("Deutsch", "WELTGRÖSSE", "ORIGINAL", "ORIG.", "VOR DEM BILDSCHIRM", "HINTER DEM BILDSCHIRM",
           "TEXTGRÖSSE", "ANAGLYPH  EIN", "ANAGLYPH  AUS"),
    "es": ("Español", "ESCALA", "ORIGINAL", "ORIG.", "DELANTE DE LA PANTALLA", "DETRÁS DE LA PANTALLA",
           "TAMAÑO DEL TEXTO", "ANAGLIFO  SÍ", "ANAGLIFO  NO"),
    "pt": ("Português", "ESCALA", "ORIGINAL", "ORIG.", "À FRENTE DA TELA", "ATRÁS DA TELA",
           "TAMANHO DO TEXTO", "ANÁGLIFO  SIM", "ANÁGLIFO  NÃO"),
    "ja": ("日本語", "ワールドズーム", "オリジナル", "元", "画面の手前", "画面の後ろ",
           "テキストサイズ", "アナグリフ  オン", "アナグリフ  オフ"),
    "ko": ("한국어", "세계 확대", "원본", "원본", "화면 앞", "화면 뒤",
           "글자 크기", "ANAGLYPH  ON", "ANAGLYPH  OFF"),
    "zh": ("中文", "世界縮放", "原始", "原始", "螢幕前方", "螢幕後方",
           "文字大小", "ANAGLYPH  開", "ANAGLYPH  關"),
}
ASIAN = {"ja": "japanese", "ko": "korean", "zh": "chinese"}
LABELS = re.findall(r"(TEXT|TIP|GAME)\((\w+)\)", schema("labels.inc"))
INDEX = struct.Struct("<4sIII11I")
HEADER = struct.Struct("<6I")
actors=dict(zip('Призрак Ксавьер Точка Мэр Зои Табличка Зу Сова Гексаэдр Жительница Учительница Старик Гизер Исаак'.split(),
                'Ghost Xavier Dot Mayor Zoe Sign Zu Owl Hexahedron Villager Teacher Oldy Geezer Izaac'.split()))
actors['Письмо Гизера']="Geezer's letter"


def compact(g, scale):
    # The original CJK fonts have a 50-pixel em. Integrate the coverage of
    # their strokes at LCD resolution, keeping small punctuation on its baseline.
    def size(n): return max(1,round(n*scale))
    w,h=size(g.width),size(g.height)
    rows=[]
    for y in range(h):
        bits=0
        for x in range(w):
            ink=0
            x0,x1=x*g.width,(x+1)*g.width
            y0,y1=y*g.height,(y+1)*g.height
            for j in range(y0//h,(y1+h-1)//h):
                dy=min(y1,(j+1)*h)-max(y0,j*h)
                for i in range(x0//w,(x1+w-1)//w):
                    if (g.rows[j]>>i)&1:
                        ink+=dy*(min(x1,(i+1)*w)-max(x0,i*w))
            if ink*100>=g.width*g.height*39: bits|=1<<x
        rows.append(bits)
    return SimpleNamespace(ch=g.ch,left=0,top=round(scale*(g.top-7))+8,width=w,height=h,
                           advance=w+1,rows=rows)

def length(t,metrics):
    return sum(metrics[c].advance for c in t)

def linebreak(s,metrics,width,cjk=False):
    if not cjk: return wrap(s,metrics,width)
    out=[]
    for part in s.splitlines():
        p=' '.join(part.split())
        while p:
            advance=0
            end=0
            for ch in p:
                advance+=metrics[ch].advance
                if advance>width: break
                end+=1
            if end<len(p):
                # Respect Korean and Latin word boundaries and East Asian punctuation.
                sep=p.rfind(' ',0,end+1)
                if sep>=end*.6 and (ord(p[end])<256 or 0xac00<=ord(p[end])<=0xd7af): end=sep
                while end>1 and (p[end] in '、。！？」』，．：)）.,!?' or p[end-1] in '「『（('): end-=1
            check(end>0,('line too small',p))
            out.append(p[:end].rstrip())
            p=p[end:].lstrip()
    return out

def strings(tag,table,font):
    cjk=tag in ASIAN
    labels=dict(table['statictext'])
    if tag=='ru': labels['CorruptedFileNo']='Нет, выбрать другую ячейку'
    if tag=='zh': labels.setdefault('CorruptedFileNo','不，選擇其他存檔位置')
    if tag=="fr" and any("А" <= c <= "я" for c in labels["MapLegendBits"]):
        labels["MapLegendBits"]="FRAGMENTS"
    game=table['gametext']
    name,*custom=SETTINGS[tag]
    language=labels["Language"].replace("{0}",name)
    check(length(language,font)<=330,language)
    payload=b"".join(encode_line(t,48) for t in (language,*custom))
    for label in custom:
        check(set(label)<=set(font),(tag,label,set(label)-set(font)))
    for kind,key in LABELS:
        raw=labels[key] if kind=='TEXT' else game[('TUTO_' if kind=='TIP' else '')+key]
        if key=="ROTATE_INSTRUCTIONS":
            # Some editions list both pairs of shoulder buttons. On 3DS
            # rotation uses L/R and there is no second pair to advertise.
            if "{LT}" in raw and "{RB}" in raw:
                raw=re.sub(r"\{RT\}[^{}]*\{LB\}[^{}]*\{RB\}", "{RT}", raw)
            raw=raw.replace("{LB}","L").replace("{RB}","R")
        s=keycaps(raw).strip()
        if key=='FPVIEW_INSTRUCTIONS':
            s=s.replace(chr(0xe000+TOKENS.index('LS')),chr(0xe001))
        check(set(s)<=set(font),(tag,key,set(s)-set(font)))
        if kind != "TEXT":
            check("{" not in s and "}" not in s, f"Unmapped button in {tag}/{key}")
        if key=='GEEZER_LETTER':
            s='\n'.join('\n'.join(linebreak(row,font,120 if cjk else 148,cjk)) for row in s.split('\n'))
            check(sum((17 if cjk else 13) if row else 9 for row in s.split('\n'))<=184,(tag,key,s))
        elif kind=='TIP' or key.endswith('_INSTRUCTIONS'):
            s='\n'.join(linebreak(s,font,312 if cjk else 628,cjk))
            check(s.count('\n')<4,(tag,key,s))
        elif key in ('SaveIndicator','StartNewGameTextLine','ReturnToArcadeTextLine','BackToMainMenuTextLine',
                     'CorruptedFile','SaveClearWarning','SaveCopyWarning','SaveChangeWarning'):
            s='\n'.join(linebreak(s,font,354,cjk))
        else:
            s=' '.join(s.split())
            if key in ('SaveCopySourceTitle','SaveCopyDestTitle','SaveClearTitle','SaveManagementTitle') and length(s,font)>360:
                s='\n'.join(linebreak(s,font,354,cjk))
        check(s and len(s)<160,(tag,key,len(s),s))
        payload+=encode_line(s,160)
    return payload

def pages(tag,table,fonts,events,english):
    output=[]
    for event,(group,who,focus,key) in enumerate(events):
        name=who if tag=='ru' else actors[who]
        zu=bool(group&0x4000) or key.startswith('HEX_')
        # Zu is a substitution alphabet with ASCII code points. Preserve the
        # alien script for alphabets that have no matching Zu characters.
        src=table['gametext'][key]
        if zu:
            if tag in ASIAN: src=english[key]
            src=''.join(c for c in unicodedata.normalize('NFD',src) if not unicodedata.combining(c))
            src=src.replace('¿','').replace('¡','').replace('ß','SS').replace('…','...')
        for token,keycap in (('RT','R'),('LT','L'),('LB','ZL'),('RB','ZR'),('BACK','SELECT'),('X','X'),('Y','Y'),('A','A')):
            src=src.replace('{'+token+'}',keycap)
        font=fonts[zu]
        check(not(set(src)-set(font)-{'\r','\n'}),(tag,key,set(src)-set(font)))
        if key=='GEEZER_LETTER':
            chunks=[[src.splitlines()[0]]]
        elif key.startswith('HEX_'):
            lines=src.splitlines()
            chunks=[]
            for j,n in enumerate(HEX[key[-1]]):
                if j==len(HEX[key[-1]])-1: n=len(lines)
                rows=lines[:n]
                if any(length(row,font)>322 for row in rows):
                    rows=wrap(' '.join(rows),font,322)
                lines=lines[n:]
                check(rows,(tag,key,rows))
                chunks.extend(rows[i:i+4] for i in range(0,len(rows),4))
        elif zu or tag in ASIAN:
            lines=linebreak(src,font,322,not zu)
            chunks=[lines[i:i+4] for i in range(0,len(lines),4)]
        else:
            chunks=paginate(src,font)
        check(chunks,(tag,key))
        for j,rows in enumerate(chunks):
            check(0<len(rows)<=4 and all(0<length(row,font)<=322 and len(row)<48 for row in rows),(tag,key,rows))
            blob=struct.pack('<4I',event,group,focus if not j else focus&255,len(rows))
            blob+=encode_line(name,24)
            blob+=b''.join(encode_line(t,48) for t in rows+['']*(4-len(rows)))
            output.append(blob)
    check(len(output)<=384,tag)
    return output


def glyph_table(glyphs):
    data = bytearray()
    for ch, g in sorted(glyphs.items()):
        check(g.width<=32 and g.height<=18 and 0<=g.advance<=32, f"Bad glyph metrics for {ch!r}")
        data.extend(struct.pack("<HbbBBBx18I",ord(ch),g.left,g.top,g.width,g.height,
                                g.advance,*(g.rows+[0]*(18-g.height))))
    return data


def language_tables(content):
    result = {}
    for key in ("statictext", "gametext", "creditstext"):
        for tag, values in resources(content,key,all_languages=True).items():
            result.setdefault(tag, {})[key] = values
    # Some localizations replace the unnamed table instead of adding a tag.
    primary = "ru" if any("А" <= c <= "я" for c in result[""]["statictext"]["Language"]) else "en"
    result[primary] = result.pop("")
    return primary, result


def western_font(latin):
    """Some Cyrillic sheets replace accented Latin glyphs and add side bearings."""
    font = {g.ch:g for g in latin.glyphs}
    if "Я" not in font:
        return font
    for ch,g in list(font.items()):
        if ord(ch)<256 and g.left==1 and g.advance==g.width+3:
            font[ch] = SimpleNamespace(**{**vars(g),"left":0,"advance":g.advance-2})
    # Compose missing accents on the same two-pixel grid as the local face.
    marks = {"\u0300":(3,12), "\u0301":(12,3), "\u0302":(12,51),
             "\u0303":(204,51), "\u0308":(51,)}
    for ch in "ÀÁÂÃÄÈÊÌÍÎÑÒÓÔÕÖÙÚÛÜàáâãäèêìíîñòóôõöùúûü":
        if ch in font:
            continue
        base,accent = unicodedata.normalize("NFD", ch)
        g = font[base]
        rows = g.rows[4:] if base=="i" else g.rows
        mark = marks[accent]
        width = max(g.width,max(mark).bit_length())
        head = [bits << ((width-max(mark).bit_length())//2) for bits in mark for _ in range(2)]
        body = [bits << ((width-g.width)//2) for bits in rows]
        rows = head + [0,0] + body
        font[ch] = SimpleNamespace(ch=ch,left=0,top=g.top+g.height-len(rows),width=width,
                                   height=len(rows),advance=width+1,rows=rows)
    if "¿" not in font:
        g = font["?"]
        rows = [int(f"{row:0{g.width}b}"[::-1],2) for row in reversed(g.rows)]
        font["¿"] = SimpleNamespace(**{**vars(g),"ch":"¿","rows":rows})
    return font


def pack(index, tag, table, fallback, latin, symbols, asian, events):
    font = {g.ch:g for g in latin.glyphs} if tag=="ru" else western_font(latin)
    small = {}
    if asian:
        # Sampling every other pixel works for the double-stroked Latin font.
        # Integrate the CJK ink separately at both reading sizes instead.
        for g in asian.glyphs:
            if g.ch not in font:
                font[g.ch] = compact(g, .28)
                small[g.ch] = compact(g, .20)
    check(len(font)<=1024 and len(small)<=1024, "Too many glyphs in "+tag)
    metrics = dict(font)
    metrics.update({chr(0xe000+i):SimpleNamespace(advance=17) for i in range(len(TOKENS))})
    text = strings(tag, table, metrics)
    speech = pages(tag, table, [metrics,symbols], events, fallback["gametext"])
    credits = []
    for key in CREDITS:
        raw = table.get("creditstext",{}).get(key) or fallback["creditstext"][key]
        for i,line in enumerate(wrap(raw,font,366)):
            title = i==0 and not key.endswith("Credits")
            credits.append(struct.pack("<I",title)+encode_line(line,80))
    check(0<len(credits)<=256, "Too many credit lines")
    body = text + glyph_table(font) + glyph_table(small) + b"".join(credits+speech)
    return HEADER.pack(index,len(font),len(small),len(credits),len(speech),zlib.crc32(body)) + body


def prepare(content, extra_language=None):
    """Validate both folders before starting the expensive scene conversion."""
    primary, tables = language_tables(content)
    fonts = {primary:content.open("fonts/latin small").font()}
    if extra_language:
        extra = Content(extra_language)
        other, translations = language_tables(extra)
        check(other != primary, "Both installations have the same default language. "
              "Select English and Russian copies or clear the optional field.")
        # Prefer the original multilingual tables when both editions are
        # present. Localized copies may replace individual labels in-place.
        if other=="en":
            tables = {**translations,primary:tables[primary]}
        else:
            tables[other] = translations[other]
        fonts[other] = extra.open("fonts/latin small").font()
    return primary, tables, fonts


def build(content, prepared, zu, events, output, progress=lambda message: None):
    primary, tables, fonts = prepared
    fallback = tables.get("en",tables[primary])
    symbols = {g.ch:g for g in zu.glyphs}
    offsets = []
    available = []
    with (output/"languages.bin").open("wb") as file:
        file.write(bytes(INDEX.size))
        for index,tag in enumerate(SETTINGS):
            offsets.append(file.tell())
            if tag not in tables:
                continue
            asian = content.open("fonts/"+ASIAN[tag]+" small").font() if tag in ASIAN else None
            latin = fonts.get(tag,fonts.get("en",fonts[primary]))
            file.write(pack(index,tag,tables[tag],fallback,latin,symbols,asian,events))
            available.append(tag)
        offsets.append(file.tell())
        file.seek(0)
        default = list(SETTINGS).index(primary)
        check(0<len(events)<=384, "Unexpected number of dialogue events")
        index = INDEX.pack(b"FZL2",default,len(events),0,*offsets)
        file.write(INDEX.pack(b"FZL2",default,len(events),zlib.crc32(index),*offsets))
    progress("Languages: "+", ".join(available))

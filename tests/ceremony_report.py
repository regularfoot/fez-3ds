"""Join local, phase-labelled Mac framebuffers with a diagnostic FEZ replay."""
import argparse
import csv
import json
from pathlib import Path
import statistics
import zlib

from biome_report import png


# Stage names come from the reference log. Wall-clock time includes menu
# pauses and is deliberately never used to line up the two captures.
PHASES = {
    3: ("ZoomOut","Подъём"), 5: ("Beam","Луч"),
    6: ("MatrixSpin","Поток символов"), 8: ("Disappear","Исчезновение"),
    9: ("FezBeamGrow","Световой столб"), 10: ("FezComeDown","Спуск фески"),
    11: ("Beamsplode","Вспышка"), 12: ("Yay","Новая сила"),
    13: ("WaitSpin","Первые повороты"), 14: ("HexaExplode","Распад Гексаэдра"),
}
LABELS = {
    "hat-contact":"Касание головы", "matrix-trails":"Следы звёзд",
    "matrix-peak":"Поле символов", "matrix-end":"Возвращение",
    "beam-start":"Начало луча", "beam-lift":"Подъём Гомеса",
    "beam":"В луче", "matrix-start":"Появление символов",
    "matrix":"Вращение", "arrive":"На площадке", "rise":"Подъём",
    "flash":"Касание и свет", "burst":"Феска на голове",
    "rays":"Лучи", "award":"Затухание", "yay":"Прыжок",
    "bits":"Фрагменты", "broken":"Осколки", "glitch":"Помехи",
    "shatter":"Разрушение", "first-turn":"Первая смена грани",
    "turning":"Вращение", "hexa-up":"Подъём куба", "hexa-down":"Спуск куба",
    "facing":"Новая грань", "spin":"Ускорение", "spin-light":"Пик яркости",
    "prompt":"Подсказка",
}
INTRO = [
    ("polytron","Polytron","Polytron"), ("trapdoor","Trapdoor","Trapdoor"),
    ("trixel","Trixel Engine","TrixelEngine"), ("notice","Индикатор сохранения","SaveIndicator"),
]
ORDER = ["Заставки","Первый логотип","Гексаэдр","Феска","Повороты и распад","После перезагрузки"]


def read_mac(folder):
    with (folder/"pc.tsv").open(encoding="utf-8-sig") as src:
        rows=list(csv.DictReader(src, delimiter="\t"))
    for row in rows:
        number=int(row["frame"])
        row["path"]=folder/f"pc-{number}.deflate"
        clock=row["time"].strip() or "0"
        seconds=0.
        for part in clock.lstrip("-").split(":"):
            seconds=seconds*60+float(part)
        row["seconds"]=-seconds if clock.startswith("-") else seconds
    return rows


def read_marks(folder):
    labels=(folder/"fez-run.bin.txt").read_text().splitlines()
    with (folder/"fez-trace.csv").open() as src:
        events={r["event"]:r for r in csv.DictReader(src)}
    if "stable" not in events or len(set(labels))!=len(labels):
        raise ValueError(f"Incomplete or ambiguous replay at {folder}")
    return {name:events[f"stop-{i:03}"] for i,name in enumerate(labels,1)}


def brightness(raw,stride):
    # The green channel is twice as important here. This measures a
    # whole-frame trend, not structural similarity or perceived fidelity.
    return round((sum(raw[::stride])+2*sum(raw[1::stride])+sum(raw[2::stride]))
                 *stride/(4*len(raw)),1)


def logo_frame(folder,run,k):
    found=list(folder.glob(f"fez-logo-{run}-{k:03}-?.raw"))
    if len(found)!=1:
        raise ValueError(f"Expected a single logo sample at {folder}, {run}, {k}")
    return found[0]


def render(args):
    a=args.trajectory
    out=args.out
    out.mkdir(exist_ok=True,parents=True)
    (out/"motion").mkdir(exist_ok=True)
    frames=[]
    current=read_marks(a)
    if args.before:
        previous=read_marks(args.before)
        if (a/"fez-run.bin").read_bytes()!=(args.before/"fez-run.bin").read_bytes():
            raise ValueError("The controller tapes differ")
        if list(current)!=list(previous):
            raise ValueError("The two builds do not have the same checkpoints")
        for label,row in current.items():
            for key in ("frame","act","level","screen"):
                if row[key]!=previous[label][key]:
                    raise ValueError(f"Different {key} at {label}")
    if bool(args.before)!=bool(args.before_titles):
        raise ValueError("Supply both previous capture folders or neither")
    mac=read_mac(args.mac)
    intro=read_mac(args.intro)
    reboot=read_mac(args.reboot)

    def store(name,raw,lcd):
        dest=Path("motion")/f"{len(frames):03}-{name}.png"
        w,h=(400,240) if lcd else (960,540)
        (out/dest).write_bytes(png(raw,w,h,lcd))
        return dest.as_posix()

    def shot(path,prefix,mac_lum):
        left=path.read_bytes()
        right=path.with_name(path.stem+"-right.raw").read_bytes()
        return dict(left=store(prefix+"l",left,True),
                    right=store(prefix+"r",right,True) if right!=left else "",
                    lum=[mac_lum,brightness(left,3),brightness(right,3)])

    def add(group,tag,ds,seq,get_time,target,where,note="",old=None,tolerance=.001):
        available=[row for row in seq if row["path"].is_file()]
        if not available:
            raise ValueError(f"No Mac captures for {tag}")
        src=min(available,key=lambda row:abs(get_time(row)-target))
        pt=get_time(src)
        if abs(pt-target)>tolerance:
            raise ValueError(f"No match for {tag} within {tolerance}s: {pt} vs {target}")
        raw=zlib.decompress(src["path"].read_bytes(),-15)
        name=store("mac",raw,False)
        lum=brightness(raw,4)
        frame=dict(group=group,tag=tag,mac=name,phase=src["phase"],mp=int(src["frame"]),
                   dp=where,original=round(pt,4),time=round(target,4),
                   delta=round(abs(pt-target)*1000),note=note,**shot(ds,"",lum))
        if args.before:
            before=old or args.before/ds.name
            if ds.read_bytes()==before.read_bytes() and (
                    ds.with_name(ds.stem+"-right.raw").read_bytes()==
                    before.with_name(before.stem+"-right.raw").read_bytes()):
                frame["old"]={k:frame[k] for k in ("left","right","lum")}
            else:
                frame["old"]=shot(before,"old-",lum)
        frames.append(frame)

    for label,caption,stage in INTRO:
        ds=current[label]
        seq=[r for r in intro if r["phase"].startswith("intro-"+stage+"-")]
        start=min(int(row["frame"]) for row in seq)
        add(ORDER[0],caption,a/f"fez-{ds['event']}.raw",seq,
            lambda r:(int(r["frame"])-start)*.017,float(ds["screenTime"]),
            int(ds["frame"]),tolerance=.12)

    for run,tape in enumerate((intro,reboot)):
        seq=[r for r in tape if r["data"].startswith("logo:") and
             len(r["data"].split(":"))>=4 and float(r["data"].split(":")[3])>0]
        for k in range(84,349,12):
            ds=logo_frame(args.titles,run,k)
            old=logo_frame(args.before_titles,run,k) if args.before else None
            note=("Цветовые помехи случайны. Сравните масштаб и положение контура."
                  if run else "Первое приближение логотипа.")
            add(ORDER[5 if run else 1],"Логотип · "+str(k//12-6),ds,seq,
                lambda r:float(r["data"].split(":")[3]),.017*(k-77),k,note,old,.04)

    for label,ds in current.items():
        act=int(ds["act"])
        if act not in PHASES:
            continue
        stage,caption=PHASES[act]
        seq=[r for r in mac if r["phase"]=="hex-"+stage]
        note=""
        if act==13:
            note="Четыре нажатия поворота синхронизированы с появлением управления."
        if act==14:
            note="Положение отдельных осколков и полос помех меняется между запусками."
        if act==10 and label.startswith("hat-") and label!="hat-contact":
            caption="Феска · "+str(int(label.split("-")[1])+1)
        group=ORDER[2 if act<=9 else 3 if act<=12 else 4]
        add(group,LABELS.get(label,caption),a/f"fez-{ds['event']}.raw",seq,
            lambda r:r["seconds"],float(ds["actTime"]),int(ds["frame"]),note)

    # In the Mac intro the star flight and the zoom share the Warp clock.
    seq=[r for r in reboot if r["phase"]=="intro-Warp-Wait"]
    for tag,label,offset in (("reboot-flight","Полёт сквозь звёзды",0),
                             ("reboot-zoom","Возвращение в комнату",7.548)):
        ds=current[tag]
        add(ORDER[5],label,a/f"fez-{ds['event']}.raw",seq,lambda r:r["seconds"],
            float(ds["screenTime"])+offset,int(ds["frame"]),
            "Звёзды генерируются заново в каждом запуске.",tolerance=.15)

    frames.sort(key=lambda f:ORDER.index(f["group"]))
    for group in ORDER:
        rows=[f for f in frames if f["group"]==group]
        print(group,len(rows),"frames, max offset",max(f["delta"] for f in rows),
              "ms, mean brightness gap",
              round(statistics.mean(abs(f["lum"][0]-f["lum"][1]) for f in rows),2))
    cfg=dict(current=args.label,before=args.baseline if args.before else "",
             rooms=(out/"index.html").is_file(),screens=(out/"screens.html").is_file())

    cfg["endLink"]=(out/"endings.html").is_file()
    return write_report(out,frames,cfg)


def write_report(out,frames,cfg):
    if not frames:
        raise ValueError("No matching frames")
    def embed(data):
        return json.dumps(data,ensure_ascii=False,separators=(",",":")).replace("<","\\u003c")

    template=Path(__file__).with_suffix(".html").read_text(encoding="utf-8")
    page=template.replace("/*CONFIG*/",embed(cfg)).replace("/*STEPS*/",embed(frames))
    filename="endings" if cfg.get("ending") else "ceremony"
    index="endings.json" if cfg.get("ending") else "phases.json"
    (out/index).write_text(json.dumps(frames,ensure_ascii=False,indent=1),encoding="utf-8")
    (out/(filename+".html")).write_text(page,encoding="utf-8")
    return frames


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trajectory",type=Path,help="Diagnostic cutscenes sdmc folder")
    for option in ("titles","mac","intro","reboot","out"):
        parser.add_argument("--"+option,type=Path,required=True)
    parser.add_argument("--before",type=Path)
    parser.add_argument("--before-titles",type=Path)
    parser.add_argument("--baseline",default="До изменений")
    parser.add_argument("--label",default="3DS")
    render(parser.parse_args())


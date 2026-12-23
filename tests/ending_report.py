"""Join the two ending trajectories with independent local Mac captures."""
import argparse
from collections import defaultdict
import csv
from pathlib import Path
import zlib

from biome_report import png
from ceremony_report import brightness, read_mac, write_report
from check_scenes import endings


BUILD = (
    ("ZoomInNega", "Негатив"), ("FlickerIn", "Проявление куба"),
    ("SpinFill", "Сборка"), ("MotorStart1", "Первый запуск"),
    ("MotorStart2", "Второй запуск"), ("MotorStart3", "Перегрузка"),
    ("Crash", "Сбой"), ("SmoothStart", "Разгон"), ("ShineReboot", "Вспышка"),
)
FILM = (
    ("", "Панорама деревни"), ("Pixelizer-Zooming", "Пикселизация"),
    ("FezGrid-Wait", "Пауза"), ("FezGrid-RotateZoom", "Разворот"),
    ("FezGrid-GridFadeAlign", "Красная сетка"), ("FezGrid-CubeRise", "Подъём куба"),
    ("Fractal-RotateReveal", "Фрактал"), ("Fractal-RainbowZoom", "Приближение"),
    ("Fractal-AxisReveal", "Оси"), ("Fractal-AxisZoom", "Поворот осей"),
    ("AxisDna-AxisZoom", "Спираль"), ("AxisDna-StrandZoom", "Приближение к нити"),
    ("TetraordialOoze-Zoom", "Фигуры"), ("VibratingMembrane-GridFadeAlign", "Мембрана"),
    ("VibratingMembrane-PanDown", "Движение вниз"), ("VibratingMembrane-Rotate", "Вращение"),
    ("VibratingMembrane-CubeReveal", "Появление куба"),
    ("VibratingMembrane-ZoomOnCube", "Переход внутрь куба"),
    ("DrumSolo-ZoomOut", "Ударная установка"), ("DrumSolo-DrumSolo", "Барабанное соло"),
    ("DrumSolo-JumpUp", "Прыжок"), ("DrumSolo-FezSplash", "Логотип"),
    ("ZoomOut-Zooming", "Отдаление"), ("MulticoloredSpace-Zooming", "Цветные кубы"),
    ("DotsAplenty-Zooming", "Поле точек"), ("WhiteNoise-Wait", "Телешум"),
    ("WhiteNoise-TVOff", "Выключение"),
)
GATE = {1:"Кольца",2:"Портал",4:"Пирамида"}


def label(branch,stage,film):
    if stage in GATE:
        return "Врата",f"gate-{stage}",GATE[stage]
    if 5<=stage<=13:
        phase,caption=BUILD[stage-5]
        return "Гексаэдр","build-"+phase,caption
    if stage==15:
        phase,caption=FILM[film]
        if not film:
            phase="Pixelizer-Wait" if branch==32 else "ZoomOut-Wait"
        return "Финал",phase,caption
    return None


def timeline(clock,sd):
    with clock.open() as src:
        times=list(csv.DictReader(src))
    with (sd/"fez-trace.csv").open() as src:
        rows=list(csv.DictReader(src))
    expected=endings(rows)
    if len(times)!=expected or any(int(r["frame"])!=k for k,r in enumerate(times)):
        raise ValueError(f"Incorrect host timeline length or frame order in {clock}")
    for row in rows:
        tag=row["event"]
        if not tag.startswith(("end32-","end64-")):
            continue
        take,k,stage,film,screen=tag.split("-")
        branch=int(take[3:])
        k=int(k)
        wanted=branch,int(row["level"]),int(stage),int(film),int(screen)
        if k<=0:
            raise ValueError("No previous transfer")
        # The event belongs to the current draw. The .raw contains the last
        # complete LCD transfer. Never use an offset across a scene boundary.
        for shot in (times[k],times[k-1]):
            actual=tuple(int(shot[n]) for n in ("branch","level","stage","film","screen"))
            if actual!=wanted:
                raise ValueError(f"Timing mismatch at {tag}: {actual} vs {wanted}")
        desc=label(branch,int(stage),int(film))
        if desc:
            yield branch,k-1,tag,float(times[k-1]["seconds"]),desc


def reference(gate,movie):
    groups=defaultdict(list)
    for path in (gate,movie):
        last=None
        for row in read_mac(path):
            phase=row["phase"]
            k=int(row["frame"])
            if last!=phase:
                first=k
                last=phase
            if (path==gate)!=phase.startswith("gate-") or not row["path"].is_file():
                continue
            elapsed=row["seconds"] if phase.startswith(("gate-","build-")) else (k-first)*.017
            groups[phase].append((elapsed,k,row["path"]))
    return groups

def render(args):
    targets=list(timeline(args.clock,args.sd))
    prior=defaultdict(list)
    if args.before_clock and not args.before:
        raise ValueError("--before-clock requires --before")
    if args.before:
        old_targets=list(timeline(args.before_clock or args.clock,args.before))
        if not args.before_clock and targets!=old_targets:
            raise ValueError("For a changed timeline specify the baseline's --before-clock")
        for branch,k,tag,target,(_,phase,_) in old_targets:
            prior[branch,phase].append((target,k,tag))
    sources={32:reference(*args.mac32),64:reference(*args.mac64)}
    frames=[]
    out=args.out
    (out/"end").mkdir(parents=True,exist_ok=True)
    found=set()
    skipped=[]
    for branch,k,tag,target,(group,phase,caption) in targets:
        matches=sources[branch][phase]
        if not matches:
            raise ValueError(f"No Mac reference for {branch}, {phase}")
        pt,mp,src=min(matches,key=lambda r:abs(r[0]-target))
        delta=abs(pt-target)
        if delta>.0171:
            # At the two final transitions the original has already switched
            # components. Do not silently substitute a different phase.
            if phase in ("build-Crash","WhiteNoise-TVOff") and target>pt:
                skipped.append(tag)
                continue
            raise ValueError(f"{tag}: {phase}, need {target:.3f}s, got {pt:.3f}s")
        found.add((branch,phase))
        raw=zlib.decompress(src.read_bytes(),-15)
        lum=brightness(raw,4)
        number=len(frames)
        def store(key,data,lcd):
            file=Path("end")/f"{number:03}-{key}.png"
            w,h=(400,240) if lcd else (1280,720)
            (out/file).write_bytes(png(data,w,h,lcd))
            return file.as_posix()
        def lcd_frame(data,key):
            l=brightness(data,3)
            return dict(left=store(key,data,True),right="",lum=[lum,l,l])
        snap=f"fez-{tag}.raw"
        ds=(args.sd/snap).read_bytes()
        note=""
        if phase in ("Pixelizer-Wait","ZoomOut-Wait") and target==0:
            note="В начале выхода из двери затемнение на Mac может перекрывать панораму."
        elif phase.startswith("build-"):
            note="Положение помех и мигание отдельных ячеек зависят от запуска."
        elif phase in ("WhiteNoise-Wait","WhiteNoise-TVOff","DotsAplenty-Zooming"):
            note="Рисунок шума и цвета отдельных точек меняются от запуска к запуску."
        f=dict(group=f"{branch} · {group}",phase=phase,tag=caption,
               original=round(pt,4),time=round(target,4),delta=round(delta*1000),
               dp=k,mp=mp,note=note,mac=store("mac",raw,False),**lcd_frame(ds,"ds"))
        if args.before:
            # A longer shot can shift every remaining frame number.
            # Never carry a raw image into the next phase or label the
            # old image with the new time. Keep the same Mac reference.
            candidates=prior[branch,phase]
            if candidates:
                sec,index,old_tag=min(candidates,key=lambda v:abs(v[0]-target))
                if abs(sec-target)<=.4251:
                    old=(args.before/f"fez-{old_tag}.raw").read_bytes()
                    base=lcd_frame(old,"prior") if ds!=old else {key:f[key] for key in ("left","right","lum")}
                    f["old"]=dict(base,time=round(sec,4),dp=index,delta=round(abs(pt-sec)*1000))
        frames.append(f)
    if found!={(b,desc[1]) for b,_,_,_,desc in targets}:
        raise ValueError("Missing complete phases")
    print(f"{len(frames)} pairs, {len(found)} phases, max offset {max(f['delta'] for f in frames)} ms")
    if skipped:
        print("Skipped at phase changes:",", ".join(skipped))
    scope=(f"Сопоставлено {len(frames)} пар из {len(targets)} контрольных моментов врат, "
           "сборки и финальных роликов. Кадры на стыках без совпадения в пределах одного "
           "такта пропускаются. Заставки перезапуска, путь от кровати до двери и титры "
           "в выборку не входят. Для 3DS записан только левый глаз.")
    cfg=dict(ending=True,scope=scope,current=args.label,before=args.baseline if args.before else "",
             marks=["Пирамида","Сборка","Пикселизация","Барабанное соло","Цветные кубы","Поле точек"],
             first="Кольца",intro=(out/"ceremony.html").is_file(),
             rooms=(out/"index.html").is_file(),screens=(out/"screens.html").is_file())
    return write_report(out,frames,cfg)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sd",type=Path)
    parser.add_argument("--clock",type=Path,required=True)
    for count in ("32","64"):
        parser.add_argument("--mac"+count,type=Path,required=True,nargs=2,metavar=("GATE","MOVIE"))
    parser.add_argument("--out",type=Path,required=True)
    parser.add_argument("--label",default="3DS")
    parser.add_argument("--before",type=Path)
    parser.add_argument("--before-clock",type=Path)
    parser.add_argument("--baseline",default="До изменений")
    render(parser.parse_args())

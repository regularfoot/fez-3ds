"""Add chapter markers to a full FEZ controller recording."""
import csv
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


prologue = (
    (None,0,"Заставки"),
    ("fez",1.3,"FEZ и выбор ячейки"),
    ("field",3.1,"Поле пикселей и комната Гомеса"),
    ("enter",.6,"Первый выход и доставка почты"),
    ("letter-greeting",1.5,"Письмо Гизера"),
    ("roof",2.4,"Подъём по деревне"),
    ("elder-1",1.0,"Разговор на вершине"),
    ("warp-1",.9,"Появление гексаэдра"),
    ("arrive",.5,"Перенос и знаки Зу"),
    ("beam-start",.8,"Луч и письмена"),
    ("hat-0",.5,"Вручение фески"),
    ("prompt",1.0,"Первые повороты"),
    ("shatter",.5,"Раскол и перезагрузка"),
    ("again",2.0,"Возвращение с феской"),
    ("dot-arrives",.6,"Знакомство с Точкой"),
    ("dot-flight-13",2.4,"Полёт к двери под деревней"),
    ("world",.5,"Свободный поворот и возвращение домой"),
)

expedition = (
    (None,0,"Выход в деревню и первый осколок"),
    ("hidden-floor",1.0,"Скрытая опора и поворот на лиане"),
    ("abandoned-b",1.0,"Дома деревни"),
    ("islands",1.0,"Сборка первого куба"),
    ("inventory",.8,"Инвентарь"),
    ("chest-closed",.6,"Сундук и ключ"),
    ("turn-key-prompt",1.0,"Запертая дверь и карта сокровищ"),
    ("one-cube-glow",1.0,"Дверь за один куб"),
    ("tower",.6,"Большая башня и карта мира"),
    ("ferry",1.0,"Движущаяся платформа"),
    ("second-cube",1.0,"Второй куб и Ядро памяти"),
    ("cube-front",.8,"Куб инвентаря и карта сокровищ"),
    ("world-map",.6,"Карта и вращение"),
    ("nature_hub-flyover",1.2,"Переход на природный остров"),
    ("dive",.8,"Плавание и выход на берег"),
    ("tower-passage-closed",1.0,"Закрытый проход к башне"),
)


four = prologue + (
    ("first-bit",3,"Первый осколок"),
) + expedition[1:-1] + (
    ("forest-high",3,"Осколки в природной зоне"),
    ("arch-in",1,"Арка и подвижная платформа"),
    ("walls-in",1,"Две стены и тоннель"),
    ("third-last-bit",2,"Сборка третьего куба"),
    ("wall-summit",1,"Вершина и четвёртый куб"),
    ("gate-rising",.6,"Возвращение через портал"),
    ("lights-four",2,"Дверь на четыре куба"),
    ("village-wall",.6,"Деревня на стене и обратный путь"),
)


def chapters(folder):
    labels=(folder/'fez-run.bin.txt').read_text().splitlines()
    with (folder/'fez-trace.csv').open() as f:
        events=list(csv.DictReader(f))
    assert events[-1]['event']=='stable'
    times={labels[int(r['event'][5:])-1]:int(r['frame'])*17
           for r in events if r['event'].startswith('stop-')}
    data=(folder/'fez-run.bin').read_bytes()
    magic,size=struct.unpack_from('<4sI',data)
    assert magic in (b'FZK3',b'FZK1') and len(data)==8+4*size
    cues=four if "through-again" in times else prologue if magic==b'FZK3' else expedition
    # Older saved replays mark the spiral but not the entry and pan.
    if "dot-spiral" in times and "dot-arrives" not in times:
        times["dot-arrives"]=max(0,times["dot-spiral"]-3200)
        cues=tuple(row for row in cues if row[0]!="dot-flight-13")
    ticks=[times[key]-round(lead*1000) if key else 0 for key,lead,name in cues]
    duration=size*17
    yield ';FFMETADATA1'
    for (_,_,name),a,b in zip(cues,ticks,ticks[1:]+[duration]):
        assert 0<=a<b<=duration
        yield f'[CHAPTER]\nTIMEBASE=1/1000\nSTART={a}\nEND={b}\ntitle={name}'


def remux(folder,source,output):
    assert source.resolve()!=output.resolve()
    data="\n".join(chapters(folder))+"\n"
    with tempfile.TemporaryDirectory() as work:
        meta=Path(work)/'fez.ffmeta'
        meta.write_text(data,encoding="utf-8")
        subprocess.run(["ffmpeg","-v","error","-nostdin","-y","-i",source,
                        "-f","ffmetadata","-i",meta,"-map","0:v:0","-map","0:a:0",
                        "-map_chapters","1","-c","copy","-movflags","+faststart",output],check=True)
    print(output,data.count("[CHAPTER]"),"chapters")


if __name__=="__main__":
    remux(*map(Path,sys.argv[1:]))

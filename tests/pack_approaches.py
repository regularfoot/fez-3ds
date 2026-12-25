"""Compile only the checked-in controller tapes into the Physics build."""
from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]
levels = {name: symbol for symbol, name in re.findall(
    r"LEVEL\((\w+),\s*(\w+),", (root / "source/levels.inc").read_text())}
rows = []
buttons = []
rooms = []
for line in (root / "tests/approaches.txt").read_text().splitlines():
    parts = line.partition("#")[0].split()
    if not parts:
        continue
    name, entry, goal, *moves = parts
    if not moves or not re.fullmatch("[di][0-9]+", goal):
        raise ValueError(line)
    entry, *via = entry.split(">")
    if via and via[-1] != name:
        raise ValueError("route must return to " + name)
    rows.append((levels[name], int(entry), goal[0], int(goal[1:]), len(buttons), len(moves),
                 len(rooms), len(via)))
    rooms.extend(levels[scene] for scene in via)
    for move in moves:
        mask, ticks = map(int, move.split(":"))
        if not (0 <= mask < 4096 and 1 <= ticks <= 3600):
            raise ValueError(move)
        buttons.append((mask, ticks))

print("static constexpr struct { unsigned short mask,ticks; } moves[]={")
for move in buttons:
    print("{%d,%d}," % move)
print("};")
print("static constexpr unsigned viaRooms[]={" + ",".join(rooms + ["LocationCount"]) + "};")
print("static constexpr struct { unsigned level,entry; char goal; unsigned index,first,count,via,steps; } routes[]={")
for row in rows:
    print("{%s,%d,'%s',%d,%d,%d,%d,%d}," % row)
print("};")

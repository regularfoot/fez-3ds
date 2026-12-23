"""Re-register compact Old 3DS LCD captures against two local Mac recordings."""
import argparse
import json
from pathlib import Path
from check_biomes import NAMES, reference, decode, registration, read
from check_lcd import sample, schedule, grid_rgb


def mac_grid(ref, row):
    reg = registration(row, ref)
    image, width, height = decode(ref)
    # Match physical block size. The ending uses the full horizontal field
    # instead of matching height, leaving 7.5 extra LCD lines on either side.
    scale = height * float(ref[2][13]) / (2 * float(row['pixels']))
    if not reg['comparable']:
        if not (ref[1]['level'] == 'VILLAGEVILLE_3D_END_64' and
                abs(400 * scale - width) < .1 and reg['angle'] < .5 and
                reg['camera'] <= 1.5 and reg['player'] <= 1.5 and
                not reg['cutscene'] and not reg['hidden']):
            raise ValueError(f'Unmatched recording {ref[0]}')
    xs = [int(width/2+(x-199.5)*scale) for x in range(400)]
    ys = [int(height/2+(y-119.5)*scale) for y in range(240)]
    pixels = bytearray()
    for y in ys:
        for x in xs:
            off = 4*(max(0,min(height-1,y))*width+x)
            pixels.extend(image[off:off+3][::-1])
    lcd = b''.join(pixels[i:i+3] for x in range(400) for i in range(3*(239*400+x),-1,-1200))
    return grid_rgb(lcd), scale


def gap(a, b, scale, height):
    # Discard tiles outside the shared field, and the temporary Mac HUD.
    valid = [3*(40*y+x) for y in range(24) for x in range(40)
             if (abs(10*y+5-120)+5)*scale <= height/2+.001 and (x>=5 or y>=10)]
    return round(sum(abs(a[k+c]-b[k+c]) for k in valid for c in range(3))/(3*len(valid)),2)


def review(run, azahar, mac, repeat):
    labels = {s['label'] for s in json.loads((run/'lcd.json').read_text())['samples'] if s['review']}
    sd = run/'sdmc'
    rows = read(sd)
    with (sd/'fez-lcd.bin').open('rb') as f:
        for row, (idx, hour, tick, label, _) in zip(rows,schedule(sd,'biomes-mono')):
            device,_ = sample(f,idx,hour,tick,0,False)
            if label not in labels:
                continue
            name = NAMES[idx]
            emulator = grid_rgb((azahar/f'fez-{label}.raw').read_bytes())
            ref = reference(mac/name)[hour]
            second = reference(repeat/name)[hour]
            first,zoom = mac_grid(ref,row)
            other,z2 = mac_grid(second,row)
            assert abs(z2-zoom)<.001 and ref[2][14:16]==second[2][14:16]
            height = int(ref[2][15])
            yield dict(name=name,hour=hour,frame=ref[0].stem,scale=round(zoom,4),
                       hardware_mac=gap(device,first,zoom,height),
                       azahar_mac=gap(emulator,first,zoom,height),
                       hardware_azahar=gap(device,emulator,zoom,height),
                       mac_repeat=gap(first,other,zoom,height))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('run','azahar','mac','repeat'):
        parser.add_argument(key,type=Path)
    print(json.dumps(list(review(**vars(parser.parse_args()))),indent=2))

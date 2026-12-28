"""Build a private, offline contact sheet using local FEZ captures only."""
import argparse
import base64
import json
from pathlib import Path
import struct
import zlib

from check_biomes import HOURS, check_picture, compare, decode, read, reference
from levels import ROWS


def png(raw,w,h,lcd=False):
    """Lossless framebuffer transport. LCD rows are BGR and column-major."""
    def chunk(tag,body):
        return struct.pack('>I',len(body))+tag+body+struct.pack('>I',zlib.crc32(tag+body))
    if len(raw)!=w*h*(3 if lcd else 4):
        raise ValueError(f'Unexpected framebuffer length for {w}x{h}')
    # The Mac backbuffer contains final RGB. Its fourth channel can hold a
    # blend factor (e.g. 166 during the flash), not display transparency.
    # Exposing it as PNG alpha would composite the capture a second time.
    if not lcd:
        rgb=bytearray(w*h*3)
        for i in range(3):
            rgb[i::3]=raw[i::4]
    data=bytearray()
    for y in range(h):
        data.append(0)
        if lcd:
            row=bytearray(w*3)
            for i in range(3):
                row[i::3]=raw[(h-y)*3-1-i::3*h]
            data.extend(row)
        else:
            data.extend(rgb[y*w*3:(y+1)*w*3])
    head=struct.pack('>2I5B',w,h,8,2,0,0,0)
    return (b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',head)+chunk(b'IDAT',zlib.compress(data,3))
            +chunk(b'IEND',b''))


def data_uri(image):
    return 'data:image/png;base64,'+base64.b64encode(image).decode('ascii')


def group(tables,original,repeat,extra,late,i):
    _,_,name,title=ROWS[i]
    frames=reference(original/name)
    second=reference(repeat/name) if repeat else None
    deferred=reference(late/name) if late and (late/name).is_dir() else None
    other=reference(extra/name) if extra and (extra/name).is_dir() else None
    scene=dict(i=i,name=name,title=title,shots=[])
    images=[]
    for j,hour in enumerate(HOURS):
        ref=frames[hour]
        photo,w,h=decode(ref)
        pic={'mac':data_uri(png(photo,w,h))}
        entry=dict(hour=hour)
        if second:
            pic['repeat']=data_uri(png(*decode(second[hour])))
        if deferred:
            pic['deferred']=data_uri(png(*decode(deferred[hour])))
        if other:
            pic['world']=data_uri(png(*decode(other[hour])))
        for key,(path,rows) in tables.items():
            raw=(path/f'fez-biome-{i:03}-{hour:02}.raw').read_bytes()
            check_picture(raw,400,240,True,name=='HEX_REBUILD')
            row=rows[4*i+j]
            peer=second[hour] if second and key=='now' else None
            deferred_view=key=='late' and deferred
            marks=[]
            info=compare(row,raw,deferred[hour] if deferred_view else ref,peer,marks)
            if info.get('repeatMatched'):
                entry['marks']=marks
            if second and not deferred_view:
                sample=compare(row,raw,second[hour])
                if sample['comparable']:
                    info['repeatScore']=sample['gap']
            if 'tick' in row:
                info.update(tick=int(row['tick']),speech=bool(int(row['speech'])))
            if other and not deferred_view:
                landscape=compare(row,raw,other[hour])
                if landscape['comparable']:
                    info['worldGap']=landscape['gap']
                info['pcSpeech']=other[hour][2][16:17]==['True']
            entry[key]=info
            pic[key]=data_uri(png(raw,400,240,True))
        scene['shots'].append(entry)
        images.append(pic)
    return scene,images


def navigation(page,ceremony):
    link='<a href="ceremony.html" style="margin-left:0">Заставки и феска</a>'
    return page.replace('<!--CEREMONY-->',link if ceremony else '')


def screen_report(out,ui,mono,stereo,ceremony=False):
    from check_views import SCALE_CHOICES, SCALE_ZOOMS, scale_check
    # Keep the optional UI report local. Everything comes from the user's two test runs.
    def picture(path,name,width=400):
        return data_uri(png((path/(name+'.raw')).read_bytes(),width,240,True))
    controls={n:picture(ui,n) for n in ('boot-0','boot-46','boot-100',*(f'scale-{k}' for k in SCALE_CHOICES))}
    for key in ('fez-before-map','fez-region'):
        controls[key]=picture(ui,key,320)
    sources=[(mono,'')]
    if stereo:
        sources.extend([(stereo,''),(stereo,'-right')])
    for folder,right in ((mono,False),(stereo,True)):
        if not folder:
            continue
        if (folder/'fez-scale-002-4-014-right.raw').exists()!=right:
            raise ValueError(f'Unexpected stereo mode: {folder}')
        scale_check(folder)
    images={}
    for scene in SCALE_ZOOMS:
        for frame in ((14,) if scene==2 else (14,52,94,113,141)):
            for step in SCALE_CHOICES:
                stem=f'fez-scale-{scene:03}-{step}-{frame:03}'
                images[f'{scene}-{step}-{frame}']=[picture(path,stem+eye) for path,eye in sources]
    payload=json.dumps(dict(ui=controls,pics=images,zooms=SCALE_ZOOMS),separators=(',',':'))
    page=Path(__file__).with_name('screens.html').read_text(encoding='utf-8')
    (out/'screens.html').write_text(navigation(page,ceremony).replace('/*IMAGES*/',payload),encoding='utf-8')


def render(args):
    out=args.out
    if out.exists() and any(out.iterdir()):
        raise ValueError(f'Use an empty output folder: {out}')
    if args.repeat and args.repeat.resolve()==args.mac.resolve():
        raise ValueError('Use an independent capture as --repeat')
    if args.stereo and not args.screens:
        raise ValueError('Use --stereo with --screens')
    tables={key:(path,read(path)) for key,path in
            [('now',args.sd),('old',args.before),('late',args.late)] if path}
    (out/'scenes').mkdir(parents=True,exist_ok=True)
    scenes=[]
    for i in range(len(ROWS)):
        scene,images=group(tables,args.mac,args.repeat,args.world,args.late_mac,i)
        scenes.append(scene)
        payload=json.dumps(images,separators=(',',':'))
        (out/'scenes'/f'{i}.js').write_text(f'gallery({i},{payload});\n',encoding='utf-8')
    results=dict(scenes=scenes,now=args.label,old=args.baseline,late=bool(args.late),
                 before=bool(args.before),repeat=bool(args.repeat),world=bool(args.world))
    (out/'results.json').write_text(json.dumps(results,ensure_ascii=False,indent=1)+'\n',encoding='utf-8')
    index=Path(__file__).with_suffix('.html').read_text(encoding='utf-8')
    if args.screens:
        screen_report(out,*args.screens,args.stereo,args.ceremony)
        link='<a href="screens.html" style="margin-left:0">Масштаб и экраны</a>'
        index=index.replace('<!--SCREENS-->',link)
    data=json.dumps(results,ensure_ascii=False,separators=(',',':')).replace('<',r'\u003c')
    (out/'index.html').write_text(navigation(index,args.ceremony).replace('/*RESULTS*/',data),encoding='utf-8')
    print(f'{len(scenes)} levels, {sum(len(s["shots"]) for s in scenes)} comparisons in {out}')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('sd',type=Path)
    parser.add_argument('--mac',required=True,type=Path)
    parser.add_argument('--out',required=True,type=Path)
    parser.add_argument('--before',type=Path,help='Earlier run of biomes-mono')
    parser.add_argument('--late',type=Path,help='Additional run of biomes-late-mono')
    parser.add_argument('--repeat',type=Path,help='Independent second set of Mac captures')
    parser.add_argument('--late-mac',type=Path,help='Optional Mac angles matched to the slower pass')
    parser.add_argument('--world',type=Path,help='Optional Mac captures with the HUD hidden')
    parser.add_argument('--screens',nargs=2,type=Path,metavar=('UI','MONO'),
                        help='Local FEZ_LCD output folder and scale-check-mono captures')
    parser.add_argument('--stereo',type=Path,help='Optional scale-check stereo captures')
    parser.add_argument('--ceremony',action='store_true',help='Link to ceremony_report.py output in the same folder')
    parser.add_argument('--label',default='3DS')
    parser.add_argument('--baseline',default='До правок')
    render(parser.parse_args())


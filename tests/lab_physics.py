"""Run a FEZ Physics 3DSX on 3DS Test Lab's temporary Azahar profile."""
import argparse
import os
from pathlib import Path
import shutil
import sys
import tempfile

def verify_stills(measurements):
    stills=[dict(token.split('=',1) for token in line.split()) for line in measurements
            if line.startswith('still=')]
    names={row['still'] for row in stills}
    if len(names)!=21 or len(stills)!=21 or not {'lighthouse_spin','watertower_secret'}<=names:
        raise ValueError('incomplete stationary view checks')
    for row in stills:
        reads={'lighthouse_spin':192,'watertower_secret':384}.get(row['still'],32)
        if int(row['reads'])!=reads or int(row['changed']):
            raise ValueError(f'LCD changed with frozen simulation: {row}')
        if row['still'] in ('big_owl','pyramid','watertower_secret') and row['pixels']!='16':
            raise ValueError(f'incorrect handheld zoom: {row}')
        if row['still']=='watertower_secret' and (row['left']==row['right'] or
                any(row.get(field)!='0' for field in ('changedLeft','changedRight','missingLeft','missingRight'))):
            raise ValueError(f'owl stereo check failed: {row}')
    print('OK: 21 stationary views, 1184 eye samples, owl stereo and pyramid scale')

def verify(sd):
    physics=(sd/'fez-physics.log').read_text()
    if not physics.endswith('physics failed=0\n') or 'scenes=156 ' not in physics:
        raise ValueError('incomplete physics checks or failed checks')
    expected=[s.partition('#')[0].split() for s in Path(__file__).with_name('approaches.txt').read_text().splitlines()]
    ticks=sum(int(run.split(':')[1]) for row in expected for run in row[3:])
    if f'routes={sum(bool(row) for row in expected)} ticks={ticks} diverged=0\n' not in physics:
        raise ValueError('incomplete controller replay')
    measurements=(sd/'fez-render.log').read_text().partition('\nFEZ-OTHER ')[0].splitlines()
    if any(line.startswith('riftInset=') for line in measurements):
        verify_stills(measurements)
    trials=[dict(token.split('=',1) for token in line.split()) for line in measurements
            if line.startswith('fps=')]
    groups=[('rails',1,0),('rails',2,0),('waterfall',2,1),('rails',2,1)]
    if not any(row.startswith('holeFrames=') and 'holeClipped=0' in row for row in measurements):
        raise ValueError('missing or clipped rift geometry')
    cache=next((dict(token.split('=',1) for token in line.split()) for line in measurements
                if line.startswith('atlasSlots=')),None)
    if not cache or (int(cache['atlasSlots']) and not int(cache['atlasHits'])):
        raise ValueError('missing atlas statistics or no cache hit on return to rails')
    adaptive='adaptive=1' in measurements[0].split()
    anaglyph1x='anaglyph1x=1' in measurements[0].split()
    modes=['no-holes','full-screen','bounded','red-cyan','adaptive' if adaptive else 'restored']
    if len(trials)!=len(groups)*len(modes):
        raise ValueError(f'only {len(trials)} complete trials')
    if (sd/'fez-trials.log').read_text().splitlines()!=measurements[1:1+len(trials)*2]:
        raise ValueError('incremental trial log differs from final measurements')
    for index,row in enumerate(trials):
        scene,eyes,turn=groups[index//5]
        mode=modes[index%5]
        color=eyes==2 and mode=='red-cyan'
        stereo=eyes==2 and not color
        print(index,row['scene'],row['mode'],row['fps'],row['peakVolumes'],row['peakQuads'])
        samples=[int(row[k]) for k in ('x1','x2','x4')]
        fixed=0 if color and anaglyph1x else 2
        if min(samples)<0 or sum(samples)!=120 or (mode!='adaptive' and samples[fixed]!=120):
            raise ValueError(f'wrong sampling counts in trial {index}: {samples}')
        if color or mode=='adaptive': print('  x1/x2/x4',*samples)
        if (int(row['trial'])!=index or int(row['composed'])!=120*color or
                (row['scene'],int(row['eyes']),int(row['turn']))!=(scene,eyes,turn) or
                row['mode']!=mode or int(row['stereo'])!=120*stereo or
                int(row['holeFrames'])!=120*(index%5!=0) or
                (int(row['peakVolumes'])<8 if index%5 else int(row['peakVolumes'])!=0)
                or int(row['elapsed'])<=0):
            raise ValueError(f'wrong display mode or missing effects in trial {index}')
    if '99999,stable,' not in (sd/'fez-trace.csv').read_text():
        raise ValueError('missing stable exit or changed linear heap')

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('lab',type=Path)
    parser.add_argument('binary',type=Path)
    parser.add_argument('data',type=Path)
    parser.add_argument('report',type=Path)
    parser.add_argument('--app',type=Path,default=Path('/Applications/Azahar.app'))
    args=parser.parse_args()
    sys.path.insert(0,str(args.lab.resolve()))
    import azahar
    from ports import fez
    output=args.report.resolve()
    output.mkdir(parents=True,exist_ok=False)
    dsp=Path(os.environ.get('DSP_FIRM',Path.home()/'Library/Application Support/Azahar/sdmc/3ds/dspfirm.cdc'))
    with tempfile.TemporaryDirectory(prefix='physics-check-') as tmp:
        run=Path(tmp).resolve()
        sd=run/'sdmc'
        game=run/'physics.3dsx'
        shutil.copyfile(args.binary,game)
        folder='fez123' if b'sdmc:/3ds/fez123/data' in game.read_bytes() else 'fez'
        shutil.copytree(args.data,sd/'3ds'/folder/'data',ignore=shutil.ignore_patterns('._*'))
        shutil.copyfile(dsp,sd/'3ds/dspfirm.cdc')
        (sd/'fez-test.cfg').write_text('physics\n')
        try:
            azahar.run(args.app.resolve(),game,run,fez.done,300)
            verify(sd)
        finally:
            for file in [*run.glob('*.log'),*run.glob('*.txt'),*sd.glob('fez-*.log'),
                         *sd.glob('fez-*.txt'),sd/'fez-trace.csv']:
                if file.is_file():
                    shutil.copyfile(file,output/file.name)
if __name__=='__main__':
    main()

"""Compare fixed-load MCP captures, excluding startup and transition samples."""
import argparse,json
from statistics import median
from PIL import Image, ImageChops, ImageStat
from build import OUT

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--sync',choices=['indexed','batched','triple'])
    parser.add_argument('--present',choices=['default','immediate','legacy'],default='immediate')
    args=parser.parse_args()
    suffix='' if args.present=='legacy' else '-'+args.present
    modes = [m for m in ('baseline','indexed','batched','triple') if (OUT/f'benchmark-{m}{suffix}.json').is_file()]
    if args.sync:
        modes=['default','immediate']
    elif 'indexed' not in modes or 'batched' not in modes:
        raise ValueError('Run indexed and batched first')
    def label(name):
        return f'{args.sync}-{name}' if args.sync else name+suffix
    runs = {m:json.loads((OUT/f'benchmark-{label(m)}.json').read_text()) for m in modes}
    if args.present!='legacy' or args.sync:
        for name,run in runs.items():
            if run['requested']!=(name if args.sync else args.present):
                raise ValueError('Unexpected presentation request')
            if run['build']['benchmark']!=(args.sync or name):
                raise ValueError('Unexpected scene variant')
            if not run['before']['ok'] or not run['after']['ok'] or run['after']['ticks']<=run['before']['ticks']:
                raise ValueError('Native bridge did not advance')
        if len({r['emulator_sha256'] for r in runs.values()})!=1:
            raise ValueError('Different emulator binaries')
    if args.sync:
        if len({r['build']['sha256'] for r in runs.values()})!=1:
            raise ValueError('Both runs must use identical binaries')
        if runs['immediate']['presentation']!='Immediate' or runs['default']['presentation']=='Immediate':
            raise ValueError('No controlled change of presentation')
    elif len({r['presentation'] for r in runs.values()}) != 1:
        raise ValueError('Presentation mode changed')
    reference='default' if args.sync else 'indexed'
    report = {'presentation':{m:r['presentation'] for m,r in runs.items()}, 'physical_vita':False, 'cases':[]}
    for i, expected in enumerate((9680,50460,100920,201840,392000)):
        case = {'expected':expected}
        for mode, run in runs.items():
            # Only five complete one-second windows inside the seven-second stage.
            rows = [r for r in run['samples'] if 2+i*7 <= r['sample'] <= 6+i*7]
            if [row['sample'] for row in rows]!=list(range(2+i*7,7+i*7)):raise ValueError('Incomplete window')
            keys = ('fps','draw_calls','triangles','mesh_bytes','render_ms','fence_ms',
                    'submit_ms','swap_ms','material_hits','uniform_peak','worst_ms')
            result = {k:median(r[k] for r in rows) for k in keys if k in rows[0]}
            result['complete'] = all(r['triangles']==expected and not any(r.get(k) for k in
                ('resource_errors','feature_errors','frame_errors','uniform_overflows')) for r in rows)
            if mode!='baseline' and not result['complete']:raise ValueError('Incomplete optimized frame')
            if args.sync:
                if any(row['draw_calls']!=rows[0]['draw_calls'] for row in rows):
                    raise ValueError('Draw count varied inside measurement')
                by_id={r['sample']:r for r in run['samples']}
                for row in rows:
                    previous=by_id[row['sample']-1]
                    elapsed=(row['time_us']-previous['time_us'])/1e6
                    if elapsed<=0 or abs((row['waits']-previous['waits'])/elapsed-row['fps'])>row['fps']*.02:
                        raise ValueError('Frame fence count and FPS disagree')
                if run['samples'][-1]['retired']!=run['samples'][-1]['reclaimed']:
                    raise ValueError('Retired resource backlog')
            def pixels(name):
                with Image.open(OUT/f'benchmark-{label(name)}-{4+i*7}.png') as img:
                    if img.size!=(960,544):raise ValueError('Unexpected framebuffer dimensions')
                    return img.convert('RGB')
            img=pixels(mode)
            diff=ImageChops.difference(img,pixels(reference))
            result['mean_abs_delta']=sum(ImageStat.Stat(diff).mean)/3
            result['uncovered']=dict((color,n) for n,color in img.getcolors(img.width*img.height)).get((17,17,17),0)
            if result['complete'] and (result['uncovered'] or result['mean_abs_delta']>0.1):
                raise ValueError((mode,expected,result))
            case[mode]=result
            print(expected,mode,result)
        if args.sync:
            if case['default']['draw_calls']!=case['immediate']['draw_calls']:
                raise ValueError('Draw count changed')
            case['speedup']=round(case['immediate']['fps']/case['default']['fps'],2)
        report['cases'].append(case)
    target=f'benchmark-sync-{args.sync}.json' if args.sync else f'benchmark-summary{suffix}.json'
    (OUT/target).write_text(json.dumps(report,indent=2))
if __name__=='__main__':main()

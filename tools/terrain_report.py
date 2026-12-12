"""Verify the motion run independently from the fixed-load benchmark."""
import json
from statistics import median
from PIL import Image
from build import OUT

def main():
    run=json.loads((OUT/'benchmark-terrain-immediate.json').read_text())
    rows=run['samples']
    if run['presentation']!='Immediate' or run['build']['benchmark']!='terrain':
        raise ValueError('Wrong benchmark or presentation')
    if [r['sample'] for r in rows]!=list(range(1,36)) or run['after']['ticks']<=run['before']['ticks']:
        raise ValueError('Telemetry did not advance for the entire route')
    for r in rows:
        t=r['terrain']
        if (any(r[k] for k in ('frame_errors','resource_errors','stream_errors','feature_errors','uniform_overflows'))
                or t['errors'] or t['gaps'] or t['misses'] or t['pending']>4 or not r['draw_calls']
                or t['hd']+t['lod']+t['slod']!=49 or min(t['hd'],t['lod'],t['slod'])<1
                or t['mesh']>768*1024 or t['texture']>256*1024 or r['stream_used']>384*1024):
            raise ValueError(r)
    for a,b in zip(rows,rows[1:]):
        if b['terrain']['queries']<=a['terrain']['queries'] or b['waits']<=a['waits']:
            raise ValueError('Movement stopped')
    end=rows[-1]['terrain']
    if not end['evictions'] or end['loads']<=rows[0]['terrain']['loads']:
        raise ValueError('Missing transitions')
    frames=set()
    for sample in (4,11,18,25,32):
        with Image.open(OUT/f'benchmark-terrain-immediate-{sample}.png') as img:
            rgb=img.convert('RGB')
            if rgb.size!=(960,544) or (17,17,17) in rgb.getdata():
                raise ValueError('Framebuffer size or missing terrain at '+str(sample))
            frames.add(rgb.tobytes())
    if len(frames)<3:raise ValueError('Static camera')
    stable=rows[1:]
    report=dict(seconds=35,viewport=[960,544],physical_vita=False,procedural=True,
        fps_median=median(r['fps'] for r in stable),fps_min_window=min(r['fps'] for r in stable),
        worst_ms=max(r['worst_ms'] for r in stable),update_ms=median(r['update_ms'] for r in stable),
        mesh_peak_sampled=max(r['terrain']['mesh'] for r in rows),
        texture_peak_sampled=max(r['terrain']['texture'] for r in rows),
        stream_peak_sampled=max(r['stream_used'] for r in rows),
        draws=[min(r['draw_calls'] for r in rows),max(r['draw_calls'] for r in rows)],
        final=end,captures=5,background_pixels=0)
    (OUT/'terrain-summary.json').write_text(json.dumps(report,indent=2))
    print(report)

if __name__=='__main__':main()

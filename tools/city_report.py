"""Validate the native bridge city route and save its compact measurements."""
import json
from statistics import median
from PIL import Image
from build import OUT
# 256x256 RGBA atlas with its mip chain (rows padded to 8 px), page rounded.
ATLAS_BYTES=352256

def main():
    run=json.loads((OUT/'benchmark-city-immediate.json').read_text())
    rows=run['samples']
    if (run['presentation']!='Immediate' or run['build']['benchmark']!='city'
        or run['after']['ticks']<=run['before']['ticks']
        or [s['sample'] for s in rows]!=list(range(1,36))):
        raise ValueError('Missing or invalid city run')
    previous=0
    for s in rows:
        c=s['city']
        if (any(s[k] for k in ('frame_errors','resource_errors','stream_errors','feature_errors','uniform_overflows'))
            or c['errors'] or c['missing'] or c['blocked'] or c['pending']>4
            or c['hd']+c['lod']+c['slod']!=c['pages'] or not s['draw_calls']
            or c['peak_mesh']>12*1024*1024 or c['peak_texture']>2*1024*1024
            or s['stream_used']>2*1024*1024 or c['mesh']!=s['mesh_bytes']
            or c['texture']!=c['atlases']*ATLAS_BYTES):
            raise ValueError(('Budget or streaming failure',s))
        if s['sample']>1:
            if (c['steps']<=previous or c['steps']!=5*c['walls'] or c['ceilings']!=2*c['walls']
                or c['contacts']!=3*c['walls'] or not min(c['hd'],c['lod'],c['slod'])):
                raise ValueError(('Collision or movement failure',s))
        previous=c['steps']
    last=rows[-1]['city']
    if (not last['evictions'] or not last['swaps'] or not last['hits']
        or last['atlas_loads']<=last['atlases'] or last['pages']!=49 or last['atlas_loads']+last['hits']!=last['pages']+last['evictions']):
        raise ValueError(('Missing transitions or atlas releases',last))
    frames=set()
    for sample in (4,11,18,25,32):
        with Image.open(OUT/f'benchmark-city-immediate-{sample}.png') as img:
            rgb=img.convert('RGB')
            if rgb.size!=(960,544) or (17,17,17) in rgb.getdata():
                raise ValueError(('Uncovered framebuffer',sample))
            frames.add(rgb.tobytes())
    if len(frames)!=5:raise ValueError('Repeated framebuffer')
    stable=rows[1:]
    report=dict(seconds=35,physical_vita=False,procedural=True,viewport=[960,544],catalog_pages=4096,
                presentation=run['presentation'],vpk_sha256=run['build']['sha256'],
                fps_median=round(median(s['fps'] for s in stable),2),min_window_fps=min(s['fps'] for s in stable),
                worst_ms=max(s['worst_ms'] for s in stable),update_ms=median(s['update_ms'] for s in stable),
                draws=[min(s['draw_calls'] for s in stable),max(s['draw_calls'] for s in stable)],
                triangles=[min(s['triangles'] for s in stable),max(s['triangles'] for s in stable)],
                final=last,released_atlases=last['atlas_loads']-last['atlases'],
                captures=len(frames),uncovered=0)
    (OUT/'city-summary.json').write_text(json.dumps(report,indent=2))
    print(report)
if __name__=='__main__':main()

"""Validate and summarize the procedural world-scale benchmark."""
import json
from build import OUT

PHASES=[(n,order,instanced,1) for n in (256,512,1000) for order in (0,1) for instanced in (0,1,2)]+[(1000,0,0,0),(1000,0,1,0)]

def validate(rows):
    events=[r for r in rows if 'event' in r]
    if [e['event'] for e in events]!=['boot','ready']:raise RuntimeError('Unexpected load events: '+str(events))
    rows=[r for r in rows if 'phase' in r]
    if [(r['objects'],r['order'],r['instanced'],r['mipmaps']) for r in rows]!=PHASES:raise RuntimeError('Incomplete scale phases')
    if any(r['errors'] or r['frames']<20 for r in rows):raise RuntimeError('Scale phase errors or too few frames')
    for n in (256,512,1000):
        visible={round(r['visible']) for r in rows if r['objects']==n}
        if max(visible)-min(visible)>max(2,max(visible)//50):raise RuntimeError('Phases drew different object sets')

def summarize(report,path=None):
    rows=[r for r in report['scale'] if 'phase' in r]
    events=[r for r in report['scale'] if 'event' in r]
    lines=['# FiveEngine world scale (Vita3K, not physical Vita)','',
           f"Presentation: {report['presentation']}; package {report['build']['sha256'][:12]}; emulator {report['emulator_sha256'][:12]}",'',
           'Load events: '+', '.join(f"{e['event']} (free user {e['free_user']>>20} MiB, cdram {e['free_cdram']>>20} MiB)" for e in events),'',
           '| Objects | Order | Meshes | Mips | Prep us | Wait us | Submit us | Frame us | FPS | Visible | Draw calls | Material changes |',
           '| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |']
    for r in rows:
        fps=1e6/r['frame_us'] if r['frame_us'] else 0
        lines.append(f"| {r['objects']} | {'state' if r['order'] else 'distance'} | {('individual','instanced','single')[r['instanced']]} | {'on' if r['mipmaps'] else 'off'} | "
                     f"{r['prep_us']:.1f} | {r['wait_us']:.1f} | {r['submit_us']:.1f} | {r['frame_us']:.1f} | {fps:.0f} | "
                     f"{r['visible']:.1f} | {r['draw_calls']:.1f} | {r['material_changes']:.1f} |")
    text='\n'.join(lines)+'\n'
    (path or OUT/'benchmark-scale-summary.md').write_text(text,encoding='utf-8')
    print(text)

if __name__=='__main__':
    summarize(json.loads((OUT/'benchmark-scale-immediate.json').read_text()))

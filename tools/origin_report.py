"""Validate and summarize the floating-origin city route."""
import json
from build import OUT

def validate(rows,samples):
    events=[r['event'] for r in rows]
    if 'failed' in events:raise RuntimeError('Route failed: '+str([r for r in rows if r['event']=='failed']))
    if events[0]!='start' or 'done' not in events:raise RuntimeError('Incomplete origin route')
    done=next(r for r in rows if r['event']=='done')
    rebases=[r for r in rows if r['event']=='rebase']
    ticks=[r for r in rows if r['event']=='tick']
    if done['rebases']<5 or len(rebases)!=done['rebases']:raise RuntimeError('Too few rebases')
    if done['max_jump']>.01 or done['route_error']>.01 or abs(done['abs_x']-25020)>.01:raise RuntimeError('Absolute drift')
    if any(r['slot_changes'] or r['evictions'] or not r['moved'] for r in rebases):raise RuntimeError('Rebase disturbed streaming')
    if any(t['missing'] or t['errors'] for t in ticks):raise RuntimeError('City streaming errors')
    if any(abs(t['local_x'])>1024+120 for t in ticks):raise RuntimeError('Local coordinates grew past the threshold')
    if any(s['resource_errors'] or s['stream_errors'] or s['feature_errors'] for s in samples):raise RuntimeError('Runtime errors')

def summarize(report,path=None):
    rows=report['origin'];done=next(r for r in rows if r['event']=='done')
    start=rows[0];rebases=[r for r in rows if r['event']=='rebase'];ticks=[r for r in rows if r['event']=='tick']
    lines=['# FiveEngine floating origin route (Vita3K, not physical Vita)','',
        f"Start origin ({start['origin_x']:.0f}, {start['origin_z']:.0f}); route to x {done['abs_x']:.3f} m.",
        f"Rebases {done['rebases']}; max absolute object jump {done['max_jump']*1000:.3f} mm; max route error {done['route_error']*1000:.3f} mm.",
        f"Max |local x| {max(abs(t['local_x']) for t in ticks):.1f} m; city reads {ticks[-1]['reads']}, evictions {ticks[-1]['evictions']}, missing 0.",'',
        '| Rebase | Shift x | Origin x | Objects moved | Pages | Jump mm | Slot changes | Evictions |','| --- | --- | --- | --- | --- | --- | --- | --- |']
    for r in rebases:
        lines.append(f"| {r['n']} | {r['shift_x']:.0f} | {r['origin_x']:.0f} | {r['moved']} | {r['pages']} | {r['max_jump']*1000:.3f} | {r['slot_changes']} | {r['evictions']} |")
    text='\n'.join(lines)+'\n'
    (path or OUT/'benchmark-origin-summary.md').write_text(text,encoding='utf-8')
    print(text)

if __name__=='__main__':
    run=json.loads((OUT/'benchmark-origin-immediate.json').read_text())
    validate(run['origin'],run['samples']);summarize(run)

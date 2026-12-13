"""Compare full one-second windows inside each leg of the placement test."""
import json
from statistics import median
from build import OUT

NAMES=['stationary','walk5','drive60','drive180','drive360','rotation','flight','jump','endurance']
TIMES=[0,7,16,26,36,50,58,70,82,162]

def summarize(run):
    source=json.loads((OUT/'district-dynamic-input.json').read_text())
    rows,samples=run['district'],run['samples']
    if (not run['immediate'] or run['external_demo_sha256']!=source['sha256']
        or run['after']['ticks']<=run['before']['ticks'] or len(rows)!=len(samples)
        or len(rows)<165 or rows[-1]['t']<162):
        raise ValueError(('Invalid route or build',len(rows),len(samples)))
    records=source['layers']['records']
    last=rows[-1]
    result=dict(build=run['build']['sha256'],component=source['sha256'],windows=len(rows),stages={},
                counters={k:last[k] for k in ('reads','drops','active','loads','swaps','evictions','uploads',
                'hits','misses','jump_frames','jumps','jump_us','settle_us','skin_total','skipped','waiting')})
    errors=[]
    for i,(r,s) in enumerate(zip(rows,samples),1):
        if (s['sample']!=i or abs(s['fps']-r['fps'])>.02 or not r['parallel'] or r['mask']!=31
            or any(s[k] for k in ('stream_errors','frame_errors','resource_errors','feature_errors','uniform_overflows'))
            or any(r[k] for k in ('layer_errors','worker_errors','errors','skipped','misses'))
            or r['reads']-r['drops']!=r['active'] or r['skin_total']!=s['skin_draws']
            or r['poses']!=r['drawn'][3] or sum(r['drawn'])!=r['layer_calls']
            or sum(a*b['triangles'] for a,b in zip(r['drawn'],records))!=r['layer_triangles']):
            errors.append(i)
    for stage,(name,start,end) in enumerate(zip(NAMES,TIMES,TIMES[1:])):
        ix=[i for i in range(1,len(rows)) if rows[i-1]['t']>=start and rows[i]['t']<=end and rows[i]['stage']==stage]
        if not ix:raise ValueError(name)
        group=[samples[i] for i in ix]
        stats=dict(windows=len(ix),median_fps=median(s['fps'] for s in group),
                   min_fps=min(s['fps'] for s in group),worst_ms=max(s['worst_ms'] for s in group),
                   over33=sum(rows[i]['over33'] for i in ix))
        for k in ('draw_calls','triangles','mesh_bytes','stream_used'):
            stats[k]=[min(s[k] for s in group),max(s[k] for s in group)]
        for k in ('update_ms','submit_ms','fence_ms'):
            stats[k]=median(s[k] for s in group)
        stats['peak_poses']=max(rows[i]['poses'] for i in ix)
        result['stages'][name]=stats
        print(name,stats['median_fps'],stats['worst_ms'],stats['over33'])
    result['jumps']=[]
    for jump in range(1,4):
        ix=[i for i,r in enumerate(rows) if r['stage']==7 and r['jumps']==jump]
        if not ix or rows[ix[-1]]['waiting']:raise ValueError(('Incomplete jump',jump))
        result['jumps'].append(dict(x=rows[ix[0]]['x'],first_waiting=rows[ix[0]]['waiting'],
                                high_water_ms=rows[ix[-1]]['settle_us']/1000))
    result['loops']=[]
    for begin in range(82,162,20):
        ix=[i for i,r in enumerate(rows) if begin<=r['t']<begin+20]
        i=min(ix,key=lambda i:abs(rows[i]['t']-begin-5))
        item={k:rows[i][k] for k in ('t','x','active','resident','active_textures','texture_bytes','waiting')}
        item.update(mesh_bytes=samples[i]['mesh_bytes'],stream_used=samples[i]['stream_used'],
                    peak_mesh=max(samples[j]['mesh_bytes'] for j in ix))
        result['loops'].append(item)
    result['layer_peaks']=[max(r['drawn'][i] for r in rows) for i in range(5)]
    result['peak_waiting']=max(r['waiting'] for r in rows)
    result.update(errors=errors,over33_all=sum(r['over33'] for r in rows),
                  peak_ms_all=max(s['worst_ms'] for s in samples))
    (OUT/'district-dynamic-summary.json').write_text(json.dumps(result,indent=2))
    if (errors or last['waiting'] or not last['drops'] or not last['swaps'] or last['jumps']!=3
        or not all(max(r['drawn'][k] for r in rows)>0 for k in range(5))):
        raise ValueError(('Check route counters',errors[:5],result['counters']))

if __name__=='__main__':
    summarize(json.loads((OUT/'benchmark-district-immediate-0p-converter-layers-dynamic.json').read_text()))

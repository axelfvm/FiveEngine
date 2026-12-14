"""Join FiveEngine profile windows with same-boot hardware traces, offline."""
import argparse
import importlib.util
import json
import math
from pathlib import Path

def objects(path):
    text=path.read_text(encoding='utf-8-sig')
    try:
        return [json.loads(text)]
    except json.JSONDecodeError:
        return [json.loads(line) for line in text.splitlines() if line.strip()]

def engine_windows(path, session=None):
    rows=[obj.get('profile',obj) for obj in objects(path) if isinstance(obj,dict)]
    rows=[r for r in rows if r.get('schema')==1 and 'session_us' in r]
    if not rows:
        raise ValueError('No FiveEngine profile windows')
    if session is None:
        session=rows[-1]['session_us']
    chosen={}
    for r in rows:
        if r['session_us']!=session:
            continue
        if not (0<r['begin_us']<r['end_us']):
            raise ValueError('Invalid engine time window')
        prev=chosen.get(r['window'])
        if prev is not None and {k:v for k,v in prev.items() if k!='active'}!={k:v for k,v in r.items() if k!='active'}:
            raise ValueError('Conflicting engine records')
        chosen[r['window']]=r
    out=[r for _,r in sorted(chosen.items())]
    if not out or len({r['pid'] for r in out})!=1 or any(a['end_us']>b['begin_us'] for a,b in zip(out,out[1:])):
        raise ValueError('Engine session is missing or ambiguous')
    return out

def overlap(a,b,lo,hi):
    return max(0,min(b,hi)-max(a,lo))

def union(spans):
    merged=[]
    for a,b in sorted(spans):
        if b<=a:
            continue
        if merged and a<=merged[-1][1]:
            merged[-1]=(merged[-1][0],max(merged[-1][1],b))
        else:
            merged.append((a,b))
    return merged

def measure(spans,lo,hi):
    return sum(overlap(a,b,lo,hi) for a,b in spans)

def load_razor(decoder,trace,pid):
    if not isinstance(pid,int) or pid<=0:
        raise ValueError('No valid engine PID')
    if not decoder.is_file() or decoder.name!='rzlv.py':
        raise ValueError('Pass reviewed local psp2-tooling razor/rzlv.py')
    spec=importlib.util.spec_from_file_location('five_razor_external',decoder)
    module=importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    capture=module.read_live(trace)
    if int(capture['metadata']['pid'],0)!=pid:
        raise ValueError('Razor capture PID differs from engine session')
    if not capture.get('pa_config'):
        raise ValueError('Expected Razor PA trace, not a legacy HUD capture')
    summary=module.summarize(capture,pid)
    if not summary['trace_complete'] or any(int(b.get('pa_status','0'),16)&0x80000000 for b in capture['batches']):
        raise ValueError('Razor capture was incomplete or reported loss/errors')
    convert=module.clock_mapper(capture)
    anchors=[(a['kernel_before_us']+a['kernel_after_us'])//2 for a in capture['clocks']]
    if len(anchors)<2 or min(anchors)>=max(anchors):
        raise ValueError('Razor needs advancing PA/kernel anchors')
    windows=union((max(min(anchors),convert(b['start_us'])),min(max(anchors),convert(b['end_us'])))
                  for b in capture['batches'] if 0<b['start_us']<b['end_us'] and b['entry_count']>0)
    if not windows:
        raise ValueError('No verified PA sampling coverage')
    stages={stage:union((convert(j['start_us']),convert(j['end_us']))
                 for j in capture['pa_jobs'] if j['stage']==stage) for stage in ('TA','3D')}
    return windows,stages,union(stages['TA']+stages['3D'])

def metrics_razor(gpu,lo,hi):
    windows,stages,busy=gpu
    if measure(windows,lo,hi)!=hi-lo:
        return None
    ta=measure(stages['TA'],lo,hi);d3=measure(stages['3D'],lo,hi);total=measure(busy,lo,hi)
    return {'source':'Razor PA','scope':'system_wide_TA_or_3D','busy_us':total,
            'busy_pct':round(100*total/(hi-lo),3),'ta_busy_us':ta,'d3_busy_us':d3,
            'ta_d3_overlap_us':ta+d3-total}

def agent_windows(path,pid):
    unique={};watches=set()
    for obj in objects(path):
        if isinstance(obj,dict) and obj.get('watch_id') is not None:
            watches.add(str(obj['watch_id']))
        # The CLI can emit a dropped-sample marker between ordinary JSON rows.
        # A missing window will remain unknown; later intact windows still work.
        if isinstance(obj,dict) and 'dropped_samples' in obj and 'samples' not in obj and 'foreground' not in obj:
            continue
        samples=obj if isinstance(obj,list) else obj.get('samples',[obj])
        for s in samples:
            if s.get('watch_id') is not None:
                watches.add(str(s['watch_id']))
            f=s['foreground']
            if f['pid']!=pid or f['error_code']!=0:
                continue
            lo,hi=int(s['begin_us']),int(s['end_us'])
            if not 0<lo<hi or ((lo,hi) in unique and unique[(lo,hi)]!=s):
                raise ValueError('Invalid or conflicting agent window')
            unique[(lo,hi)]=s
    if len(watches)>1:
        raise ValueError('Pass one vita-agent-use watch at a time')
    ordered=sorted(unique)
    if any(a[1]>b[0] for a,b in zip(ordered,ordered[1:])):
        raise ValueError('Agent windows overlap; pass one capture')
    return [(lo,hi,unique[(lo,hi)]) for lo,hi in ordered]

def metrics_agent(samples,lo,hi):
    values=[0.0]*5;covered=[0]*5
    for a,b,s in samples:
        span=overlap(a,b,lo,hi)
        if not span:
            continue
        cpu=s.get('cpu',{})
        if cpu.get('error_code')==0 and cpu.get('scope')=='system':
            for i in range(4):
                n=cpu.get('percent',{}).get(f'CPU{i}')
                if type(n) in (int,float) and math.isfinite(n) and 0<=n<=100:
                    values[i]+=n*span;covered[i]+=span
        fps=s.get('fps',{});n=fps.get('value')
        if (fps.get('error_code')==0 and fps.get('source')=='framebuffer_submissions'
                and type(n) in (int,float) and math.isfinite(n) and n>=0):
            values[4]+=n*span;covered[4]+=span
    width=hi-lo
    vals=[round(n/width,3) if c==width else None for n,c in zip(values,covered)]
    return {'source':'vita-agent-use','aggregation':'time_weighted_samples',
            'cpu_busy_pct':vals[:4],'framebuffer_submissions_per_second':vals[4]}

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('profile',type=Path)
    p.add_argument('--session-us',type=int)
    p.add_argument('--razor',type=Path)
    p.add_argument('--razor-decoder',type=Path,help='Reviewed local psp2-tooling/razor/rzlv.py; not downloaded')
    p.add_argument('--agent',type=Path,help='vita-agent-use performance watch JSON or paged JSONL')
    p.add_argument('--same-device-boot',action='store_true',help='Confirm recordings share the Vita and boot')
    p.add_argument('--output',type=Path,help='New JSON report (does not overwrite)')
    a=p.parse_args()
    if bool(a.razor)!=bool(a.razor_decoder) or ((a.razor or a.agent) and not a.same_device_boot):
        p.error('External traces require --same-device-boot; Razor also needs its local decoder')
    try:
        windows=engine_windows(a.profile,a.session_us)
        first=windows[0]
        gpu=load_razor(a.razor_decoder,a.razor,first['pid']) if a.razor else None
        agent=agent_windows(a.agent,first['pid']) if a.agent else None
        report={'schema':1,'pid':first['pid'],'session_us':first['session_us'],'windows':[]}
        for w in windows:
            lo,hi=w['begin_us'],w['end_us']
            report['windows'].append({'engine':w,'loop_fps':round(w['frames']*1e6/(hi-lo),3),
                'hardware_gpu':metrics_razor(gpu,lo,hi) if gpu else None,
                'external_cpu':metrics_agent(agent,lo,hi) if agent is not None else None})
        result=json.dumps(report,indent=2,allow_nan=False)+'\n'
        if a.output:
            with a.output.open('x',encoding='utf-8') as f:
                f.write(result)
        else:
            print(result,end='')
    except (OSError,ValueError,TypeError,KeyError,AttributeError) as err:
        p.exit(2,f'{err}\n')

if __name__=='__main__':
    main()

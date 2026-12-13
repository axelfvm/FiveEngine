"""Summarize complete one-second windows from the indexed district run."""
import json
from statistics import median
from build import OUT
from district_suite import CASES,totals

def summarize(run):
    config,_,calls=run.partition('-calls')
    calls,_,palette=calls.partition('-')
    if palette:
        label=palette.split('-')[0]
        mats,tex=map(int,label[1:].split('t'))
        size=int(palette.split('-px')[1].split('-')[0]) if '-px' in palette else 128
        assert size in (64,128,256,512,1024)
        grouped='-grouped' in palette
        switches=0 if tex==1 else mats-1 if grouped else 199
        assert calls=='200' and 1<=tex<=mats<=24 and mats%tex==0
    case=run.partition('-case')[2]
    expected_calls,tris,hits,duration=totals(case) if case else (int(calls or 0),250000,200-mats if palette else 0,20)
    report=json.loads((OUT/f'benchmark-district-immediate-{run}.json').read_text())
    rows=report['district']
    assert report['presentation']=='Immediate' and report['after']['ticks']>report['before']['ticks']
    assert report['build']['benchmark']=='district'
    assert len(rows)==len(report['samples'])==duration+15
    for i,(row,s) in enumerate(zip(rows,report['samples']),1):
        assert s['sample']==i and abs(row['fps']-s['fps'])<.02 and s['draw_calls']>0
        assert not any(s[k] for k in ('uniform_overflows','resource_errors','frame_errors','feature_errors','stream_errors'))
        assert not row['errors'] and not row['misses'] and row['uploads']==3
        assert row['loads']-row['evictions']==sum(row[k] for k in ('hd','lod','slod'))
        assert s['stream_used']<=s['stream_budget'] and row['texture_bytes']<=524288
        assert row['bc']==3 and not row['worker_errors'] and row['frames']>0
        assert row['stress']==int(config[:-1]) and row['parallel']==int(config[-1]=='p')
        if calls:
            assert row['target']==int(calls) and not row['bad'] and row['checked']>0
            if i>1:
                assert row['checked']>rows[i-2]['checked']
                assert s['triangles']==tris and s['draw_calls']==expected_calls
                if palette:
                    assert (row['variants'],row['images'],row['grouped'],row['changes'])==(mats,tex,grouped,switches)
                    assert s['material_hits']==hits
                    if '-px' in palette:
                        assert row['tile_size']==size
        if row['stress']:
            assert row['culled'] and 0<row['panels']<=25
        row.update(s)
    assert rows[-1]['x']==3400 and rows[-1]['swaps']
    # At 50 m/s the 12 s prediction stays inside the active 1 km radius.
    if case=='stream':
        assert not rows[-1]['ahead'] and rows[-1]['loads']>rows[0]['loads']
    else:
        assert rows[-1]['ahead']
    summary={}
    for name,start,end in [('stationary',0,7),('moving',7,7+duration),('stopped',7+duration,20+duration)]:
        group=[r for prev,r in zip(rows,rows[1:]) if prev['t']>=start and r['t']<=end]
        assert group
        fps=[r['fps'] for r in group]
        summary[name]=dict(samples=len(group),median_fps=round(median(fps),2),min_fps=min(fps),max_fps=max(fps),
            worst_ms=max(r['worst_ms'] for r in group),over33=sum(r['over33'] for r in group),
            frames=sum(r['frames'] for r in group),median_ms={k:median(r[k] for r in group) for k in ('update_ms','submit_ms','fence_ms','swap_ms')},
            ranges={k:[min(r[k] for r in group),max(r[k] for r in group)] for k in ('triangles','draw_calls','mesh_bytes','stream_used','culled','panels')},
            median_prepare_us=round(median(r['prep_us']/r['frames'] for r in group),2),
            median_join_us=round(median(r['join_us']/r['frames'] for r in group),2))
    summary['totals']={k:rows[-1][k] for k in ('frame','loads','swaps','evictions','misses','errors','hits','uploads','texture_bytes','ahead')}
    summary['all_over33']=sum(r['over33'] for r in rows)
    summary['all_worst_ms']=max(r['worst_ms'] for r in rows)
    summary['build']=report['build']['sha256']
    summary['emulator']=report['emulator_sha256']
    if calls:
        summary['checked_frames']=rows[-1]['checked']
        summary['bad_frames']=rows[-1]['bad']
    if palette:
        summary['palette']=dict(materials=mats,textures=tex,texture_changes=switches,
                                grouped=grouped,material_hits=200-mats,tile_size=size,bc1_payload_bytes=size*size*tex//2)
    if '-fx' in run:
        name=run.split('-fx')[1].split('-')[0]
        mode=('texture','sun','shadow','normal','lights','combined').index(name)+1
        assert report['build']['effects']
        shadow=mode in (3,6)
        assert all(r['effect']==mode and r['detail']==(mode in (4,6)) and
                   r['local_lights']==(4 if mode in (5,6) else 0) and
                   r['shadow_bytes']==(1048576 if shadow else 0) for r in rows[1:])
        moving=[(a,b) for a,b in zip(rows,rows[1:]) if a['t']>=7 and b['t']<=7+duration]
        def delta(key):
            return sum(b[key]-a[key] for a,b in moving)
        updates,draws=delta('shadow_updates'),delta('shadow_draws')
        assert bool(updates)==shadow and bool(draws)==shadow
        summary['effects']=dict(mode=name,lights=rows[-1]['local_lights'],normal=rows[-1]['detail'],
            moving_shadow_draws=draws,moving_updates=updates,
            updates_per_second=round(updates/sum(b['t']-a['t'] for a,b in moving),2),
            calls_per_update=round(draws/updates,2) if updates else 0)
    if case:
        budget,extras,speed=CASES[case]
        assert all((r['budget'],r['extras'],r['speed'])==CASES[case] for r in rows)
        assert all(bool(r['skin_draws'])==bool(extras&2) for r in rows[1:])
        summary['workload']=dict(case=case,map_triangles=budget,speed_mps=speed,actors=16 if extras&2 else 0,
            cards=32 if extras&1 else 0,draws=expected_calls,triangles=tris,
            median_matrix_hits=median(b['matrix_hits'] for a,b in moving),
            moving_skin_draws=delta('skin_draws'),peak_waiting=max(b['waiting'] for a,b in moving))
    return summary

def converter_summary(layer=None):
    source=json.loads((OUT/('district-suite-input.json' if layer else 'district-converter-input.json')).read_text())
    run=json.loads((OUT/('benchmark-district-immediate-0p-converter'+('-layers-'+layer if layer else '')+'.json')).read_text())
    if not (run['build']['demo_stdin'] and run['presentation']=='Immediate'
            and run['external_demo_sha256']==source['sha256'] and run['after']['ticks']>run['before']['ticks']):
        raise ValueError('Mismatched demo or presentation mode')
    rows=run['district']
    samples=run['samples']
    if len(rows)!=35 or len(samples)!=35:
        raise ValueError('Incomplete measurement')
    for i,(row,s) in enumerate(zip(rows,samples),1):
        if (s['sample']!=i or abs(row['fps']-s['fps'])>.02 or
                any(row[k] for k in ('errors','skipped','misses','worker_errors')) or
                any(s[k] for k in ('resource_errors','feature_errors','stream_errors','frame_errors','uniform_overflows'))):
            raise ValueError(f'Invalid sample {i}')
    last=rows[-1]
    if last['waiting'] or last['x']!=3400 or not last['swaps'] or not last['bc'] or last['bc']!=last['uploads']:
        raise ValueError('Incomplete route or missing native uploads')
    pairs={'peak_resident':'map_calls','peak_staged':'surface_slots','peak_textures':'transition_textures',
           'peak_payload':'transition_texture_bytes'}
    peaks={k:dict(observed=last[k],estimated=source['report']['peaks'][v]['value']) for k,v in pairs.items()}
    peaks['peak_slot']=dict(observed=last['peak_slot'],estimated=16)
    summary=dict(component=source['sha256'],build=run['build']['sha256'],presentation=run['presentation'],
                 peaks=peaks,totals={k:last[k] for k in ('frame','loads','evictions','swaps','hits','uploads','misses','errors','skipped')})
    for name,start,end in [('stationary',0,7),('moving',7,27),('stopped',27,40)]:
        group=[samples[i] for i in range(1,len(rows)) if rows[i-1]['t']>=start and rows[i]['t']<=end]
        summary[name]=dict(median_fps=median(r['fps'] for r in group),min_fps=min(r['fps'] for r in group),
            worst_ms=max(r['worst_ms'] for r in group),
            ranges={k:[min(s[k] for s in group),max(s[k] for s in group)] for k in ('triangles','draw_calls')})
    summary['exceeded']=[k for k,v in peaks.items() if v['observed']>v['estimated']]
    if layer:
        m=summary['moving']
        moving=[i for i in range(1,len(rows)) if rows[i-1]['t']>=7 and rows[i]['t']<=27]
        m.update(over33=sum(rows[i]['over33'] for i in moving),
                 layer_calls=last['layer_calls'],layer_triangles=last['layer_triangles'],
                 skin_draws=samples[-1]['skin_draws']//last['frame'],windows=len(moving))
        for k in ('update_ms','render_ms','submit_ms','fence_ms','swap_ms','mesh_bytes'):
            m[k]=median(samples[i][k] for i in moving)
        summary['emulator']=run['emulator_sha256']
        return summary
    (OUT/'district-converter-summary.json').write_text(json.dumps(summary,indent=2)+'\n')
    print(summary)


if __name__=='__main__':
    import sys
    if sys.argv[1:]==['--converter']:
        converter_summary()
        sys.exit(0)
    sweep=sys.argv[1:]==['--calls']
    runs=[f'250p-calls{n}' for n in (50,100,200,500,1000)] if sweep else sys.argv[1:] or ['0p','100p','250p','500p','250s']
    palettes=sys.argv[1:]==['--materials']
    if palettes:
        runs=['250p-calls200-'+case for case in ('m1t1','m8t1','m24t1','m24t8','m24t24','m24t24-grouped','m1t1-repeat')]
    sizes=sys.argv[1:]==['--texture-sizes']
    if sizes:
        runs=[f'250p-calls200-m24t24-px{size}' for size in (64,128,256,512,1024,'128-repeat','1024-repeat')]
    effects=sys.argv[1:]==['--effects']
    if effects:
        runs=['250p-calls200-m24t24-px256-fx'+mode for mode in
              ('texture','sun','shadow','normal','lights','combined','sun-repeat')]
    suite=sys.argv[1:]==['--suite']
    if suite:
        runs=['250p-calls200-m24t24-px256-fxcombined-case'+case for case in CASES]
    results={run:summarize(run) for run in runs}
    for run,s in results.items():
        m=s['moving']
        print(run, 'stationary',s['stationary']['median_fps'],'moving',m['median_fps'],
              'min',m['min_fps'],'worst',m['worst_ms'],'prep',m['median_prepare_us'],
              'join',m['median_join_us'],'ranges',m['ranges'],'over33',s['all_over33'])
    if suite or effects or sizes or palettes or sweep or not sys.argv[1:]:
        assert len({(s['build'],s['emulator']) for s in results.values()})==1
        filename='draw-calls-summary.json' if sweep else 'district-stress-summary.json'
        if palettes:filename='materials-summary.json'
        if sizes:
            filename='texture-sizes-summary.json'
            assert all(s['moving']['samples']==19 for s in results.values())
        if effects:
            from PIL import Image,ImageChops,ImageStat
            filename='effects-summary.json'
            for shot in (4,32):
                def frame(run):
                    with Image.open(OUT/f'benchmark-district-immediate-{run}-{shot}.png') as picture:
                        assert picture.size==(960,544)
                        return picture.convert('RGB')
                base=frame(runs[1])
                for run,result in results.items():
                    diff=ImageChops.difference(base,frame(run))
                    delta=sum(ImageStat.Stat(diff).mean)/3
                    result['effects'][f'delta_rgb_vs_sun_{shot}']=round(delta,5)
                    if result['effects']['mode']!='sun' and not delta:
                        raise ValueError(f'No visual change: {run} at {shot}')
        if suite:
            filename='district-suite-summary.json'
            lines=['# FiveEngine | Distrito sintético no Vita3K','',
                   '960 × 544, Vulkan Immediate, 1 km, percurso de 2 km, iluminação combinada. '
                   'Os valores de FPS são medianas das janelas completas de um segundo. '
                   'O mínimo é a menor média de um segundo em movimento. O pior quadro também é do trecho em movimento.',
                   '', '| Caso | m/s | Triângulos | Chamadas | Matrizes reutilizadas | FPS parado | FPS em movimento | Mínimo | Pior quadro (ms) | Quadros acima de 33 ms em movimento |',
                   '|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|']
            for run,s in results.items():
                w=s['workload']
                m=s['moving']
                lines.append(f"| [{w['case']}](benchmark-district-immediate-{run}.json) | {w['speed_mps']} | {w['triangles']} | {w['draws']} | {w['median_matrix_hits']} | "
                             f"{s['stationary']['median_fps']} | {m['median_fps']} | {m['min_fps']} | {m['worst_ms']} | {m['over33']} |")
            lines.extend(['','As sombras usam um passe extra. A carga do mapa cresce pela subdivisão de coberturas. As faixas mais densas exigem mais matrizes distintas. '
                          'Alpha adiciona 16 recortes e 16 superfícies translúcidas. Skin adiciona 16 figuras articuladas. '
                          'Full reúne ambos com 500 mil triângulos de mapa. Stream percorre a mesma rota na metade da velocidade.',
                          '', 'Amostra procedural sem dados de jogo. Os resultados não estimam o FPS do hardware físico.'])
            (OUT/'district-suite-summary.md').write_text('\n'.join(lines)+'\n',encoding='utf-8')
        (OUT/filename).write_text(json.dumps(results,indent=2)+'\n')

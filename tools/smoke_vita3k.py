"""Run the standalone sample in a private native-bridge Vita3K profile."""
import argparse,json,os,subprocess,time,uuid,zipfile,struct,zlib
from urllib.request import urlopen
from pathlib import Path
from build import ROOT,OUT,PACKAGE

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--exe',type=Path,required=True)
    parser.add_argument('--firmware',type=Path,required=True,help='Existing Vita3K profile with installed vs0/os0 firmware')
    parser.add_argument('--project',action='store_true',help='Validate the file-driven scene example instead of render diagnostics')
    parser.add_argument('--benchmark',choices=['indexed','batched','triple','terrain','city','district','scale','origin'])
    parser.add_argument('--present',choices=['default','immediate'])
    parser.add_argument('--stress',type=int,choices=[0,100,250,500],default=0)
    parser.add_argument('--calls',type=int,choices=[50,100,200,500,1000])
    parser.add_argument('--palette',nargs=2,type=int,metavar=('MATERIALS','TEXTURES'))
    effects=('texture','sun','shadow','normal','lights','combined')
    from district_suite import CASES,totals
    parser.add_argument('--case',choices=CASES)
    parser.add_argument('--effect',choices=effects)
    parser.add_argument('--tile-size',type=int,choices=(64,128,256,512,1024))
    parser.add_argument('--grouped',action='store_true')
    parser.add_argument('--repeat',action='store_true')
    parser.add_argument('--serial',action='store_true')
    from layer_suite import MASKS
    parser.add_argument('--layer',choices=[*MASKS,'dynamic'])
    args=parser.parse_args();exe=args.exe.resolve();firmware=args.firmware.resolve()
    dynamic=args.layer=='dynamic'
    mask=31 if dynamic else MASKS.get(args.layer,0)
    if args.layer and args.benchmark!='district':parser.error('Layer suite requires district')
    if args.calls and (args.benchmark!='district' or args.stress!=250 or args.serial):
        parser.error('Call comparison requires --benchmark district --stress 250 and parallel preparation')
    mats,tex=args.palette or (0,0)
    effect=effects.index(args.effect)+1 if args.effect else 0
    if args.case and (effect!=6 or args.repeat):parser.error('Suite requires combined effects')
    budget,extras,speed=CASES.get(args.case,(250000,0,100))
    draws,tris,hits,duration=totals(args.case) if args.case else (args.calls,250000,200-mats,20)
    if dynamic:duration=155
    if args.benchmark=='scale':duration=102
    if args.benchmark=='origin':duration=85
    if effect and args.tile_size!=256:parser.error('Effects require --tile-size 256')
    if args.tile_size and ((mats,tex)!=(24,24) or args.grouped):
        parser.error('Resolution sweep requires --palette 24 24 without grouping')
    if args.palette or args.grouped or args.repeat:
        if args.calls!=200 or not 1<=tex<=mats<=24 or mats%tex:
            parser.error('Use --calls 200 and --palette M T with 1 <= T <= M <= 24 and T dividing M')
    if args.present and not args.benchmark:parser.error('--present requires a benchmark')
    if args.benchmark and not args.present:args.present='immediate'
    label=f'{args.benchmark}-{args.present}' if args.present else args.benchmark
    if args.benchmark=='district':
        label+='-'+str(args.stress)+('s' if args.serial else 'p')
    if args.calls:label+=f'-calls{args.calls}'
    if mats:
        size=f'-px{args.tile_size}' if args.tile_size else ''
        if effect:size+='-fx'+args.effect
        if args.case:size+='-case'+args.case
        label+=f'-m{mats}t{tex}'+size+('-grouped' if args.grouped else '')+('-repeat' if args.repeat else '')
    if args.benchmark:
        import hashlib
        if args.present=='immediate' and b'VITA3K_MCP_PRESENT_IMMEDIATE' not in exe.read_bytes():
            raise ValueError('This executable lacks Immediate support. Run tools/link_mcp.py on the prepared Release build or use --present default for a control.')
        build=json.loads((OUT/'build-report.json').read_text())
        if build.get('demo_stdin'):
            if args.stress or args.serial or args.present!='immediate':raise ValueError('Use unmodified demo settings')
            label+='-converter'
            suite='#define DISTRICT_LAYERS ' in (OUT/'district_buildings.h').read_text()
            if dynamic!=('#define DISTRICT_DYNAMIC ' in (OUT/'district_buildings.h').read_text()):raise ValueError('Check dynamic build')
            if suite!=bool(args.layer):raise ValueError('Check synthetic layer build')
        if args.layer:
            if not build.get('demo_stdin'):raise ValueError('Expected converter build')
            label+='-layers-'+args.layer
        if bool(effect)!=build.get('effects',False):raise ValueError('Check --effects build flag')
        if args.project or build.get('benchmark')!=args.benchmark or hashlib.sha256(PACKAGE.read_bytes()).hexdigest()!=build['sha256']:
            raise ValueError('Build the requested benchmark first')
    folder=OUT/('district-profile' if args.benchmark=='district' else 'smoke');pref=folder/'pref';mail=folder/'mail'
    if args.benchmark=='district' and folder.exists():raise FileExistsError(folder)
    for name in ('vs0','os0','sa0'):
        source=firmware/name;destination=pref/name
        if not source.is_dir():raise ValueError('Firmware directory missing: '+str(source))
        destination.parent.mkdir(parents=True,exist_ok=True)
        if not destination.exists():destination.symlink_to(source,target_is_directory=True)
        if destination.resolve()!=source.resolve():raise ValueError('Unexpected firmware link')
    (pref/'ux0/user/00').mkdir(parents=True,exist_ok=True);mail.mkdir(parents=True,exist_ok=True)
    with zipfile.ZipFile(PACKAGE) as package:
        for name in package.namelist():
            target=pref/'ux0/app/FIVEN0001'/name
            if not target.resolve().is_relative_to((pref/'ux0/app/FIVEN0001').resolve()):raise ValueError('Invalid package path')
            target.parent.mkdir(parents=True,exist_ok=True)
            if args.benchmark=='district' and name.endswith('.f5x'):
                target.hardlink_to(OUT/name)
            else:target.write_bytes(package.read(name))
    if args.benchmark=='district' and build.get('demo_stdin'):
        marker=json.loads((OUT/'manifest.json').read_bytes())
        name=marker['tasks']['city']['files']['component']
        if Path(name).name!=name or not name.endswith('.f5x') or (OUT/name).is_symlink():
            raise ValueError('Invalid demo asset path')
        digest=hashlib.sha256((OUT/name).read_bytes()).hexdigest()
        if name!='f5_'+digest+'.f5x' or (OUT/'manifest.json').read_bytes()!=(pref/'ux0/app/FIVEN0001/manifest.json').read_bytes():
            raise ValueError('Demo package mismatch')
        (pref/'ux0/app/FIVEN0001'/name).hardlink_to(OUT/name)
    if args.benchmark=='district':
        control=pref/'ux0/data/fiveengine/route.txt'
        control.parent.mkdir(parents=True,exist_ok=True)
        control.write_text(f'{args.stress} {int(not args.serial)} {args.calls or 0} {mats} {tex} {int(args.grouped)} {args.tile_size or 128} {effect} {budget} {extras} {speed} {mask}')
    if args.project:
        installed=pref/'ux0/app/FIVEN0001';manifest=(installed/'project.f5p').read_bytes();count=struct.unpack_from('<I',manifest,16)[0];offset=struct.unpack_from('<I',manifest,44)[0]
        for i in range(count):
            row=manifest[offset+i*112:offset+(i+1)*112]
            if struct.unpack_from('<I',row)[0]==zlib.crc32(b'scene:unread'):
                relative=row[16:].split(b'\0',1)[0].decode('ascii');target=(installed/relative).resolve()
                assert target.is_relative_to(installed.resolve())
                data=bytearray(target.read_bytes());data[-1]^=1;target.write_bytes(data);break
        else:raise ValueError('Missing corruption-test scene')
    import yaml
    config=folder/'config.yml'
    config.write_text(yaml.safe_dump({'pref-path':str(pref.resolve())+os.sep,'backend-renderer':'Vulkan',
        'log-level':2,'archive-log':False,'audio-volume':0,'show-live-area-screen':False,
        'boot-apps-full-screen':False,'discord-rich-presence':False}))
    env=dict(os.environ,VITA3K_MCP_DIR=str(mail.resolve()),PATH=str(exe.parent)+os.pathsep+os.environ['PATH'])
    env.pop('VITA3K_MCP_PRESENT_IMMEDIATE',None)
    if exe.parent==OUT/'mcp-probe':
        dll_root=(exe.parent/'plugins').resolve().parent
        env['PATH']=str(dll_root)+os.pathsep+env['PATH']
    if args.benchmark and args.present!='default':
        env['VITA3K_MCP_PRESENT_IMMEDIATE']='1'
    def command(op,arg='',timeout=10,observe=None):
        key=uuid.uuid4().hex;request=mail/(key+'.req');response=mail/(key+'.json')
        pending=mail/(key+'.pending');pending.write_text(f'{op} {int((time.time()+timeout)*1000)} {arg}\n');pending.replace(request)
        if observe:observe()
        deadline=time.monotonic()+timeout
        while not response.exists():
            if process.poll() is not None:raise RuntimeError('Emulator exited; inspect process.log')
            if time.monotonic()>deadline:raise TimeoutError(op)
            time.sleep(.05)
        result=json.loads(response.read_text());assert result.get('ok'),result
        return result,mail/(key+'.png')
    with (folder/'process.log').open('wb') as log:
        process=subprocess.Popen([str(exe),'--frontend','sdl','-c',str(config.resolve()),'-f','-r','FIVEN0001'],
            cwd=folder,env=env,stdout=log,stderr=subprocess.STDOUT,creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))
        try:
            if args.benchmark:
                samples={};deadline=time.monotonic()+45+duration
                while time.monotonic()<deadline:
                    if process.poll() is not None:raise RuntimeError('Stopped')
                    try:
                        with urlopen('http://127.0.0.1:31338/status',timeout=1) as reply:r=json.load(reply)
                    except (OSError,ValueError):
                        time.sleep(.2);continue
                    if r.get('sample') and r['sample'] not in samples:
                        samples[r['sample']]=r
                        print(r['sample'],r['triangles'],r['fps'],r['resource_errors'],flush=True)
                        if len(samples)==1:before,_=command('status')
                        captures=(5,12,21,31,43,54,64,73,77,81,92,112,132,152,168) if dynamic else (4,11,18,25,12+duration)
                        if r['sample'] in captures:
                            _,pic=command('screenshot')
                            pic.replace(OUT/f"benchmark-{label}-{r['sample']}.png")
                        if r['sample']>=15+duration:break
                    time.sleep(.18)
                if not samples:raise RuntimeError('No valid telemetry on port 31338')
                after,_=command('status')
                native=(folder/'process.log').read_text(errors='replace')
                mode=next((line.split('Present mode: ')[1].strip() for line in native.splitlines() if 'Present mode: ' in line),'unknown')
                immediate=mode=='Immediate'
                if any('Present mode: ' in line and line.split('Present mode: ')[1].strip()!=mode for line in native.splitlines()):
                    raise RuntimeError('Presentation changed during measurement')
                print('Presentation',mode,flush=True)
                report=dict(before=before,after=after,presentation=mode,requested=args.present,
                            emulator_sha256=hashlib.sha256(exe.read_bytes()).hexdigest(),immediate=immediate,samples=list(samples.values()),
                            build=json.loads((OUT/'build-report.json').read_text()))
                if args.present=='immediate' and mode!='Immediate':raise RuntimeError('Immediate mode unavailable')
                if args.benchmark=='origin':
                    rows=(pref/'ux0/data/fiveengine/origin.jsonl').read_text().splitlines()
                    report['origin']=[json.loads(line) for line in rows]
                    (OUT/f'benchmark-{label}.json').write_text(json.dumps(report,indent=2))
                    from origin_report import validate,summarize
                    validate(report['origin'],report['samples'])
                    summarize(report)
                    return
                if args.benchmark=='scale':
                    rows=(pref/'ux0/data/fiveengine/scale.jsonl').read_text().splitlines()
                    report['scale']=[json.loads(line) for line in rows]
                    from scale_report import validate,summarize
                    validate(report['scale'])
                    (OUT/f'benchmark-{label}.json').write_text(json.dumps(report,indent=2))
                    summarize(report)
                    return
                if args.benchmark=='district':
                    rows=pref/'ux0/data/fiveengine/district.jsonl'
                    report['district']=[json.loads(line) for line in rows.read_text().splitlines()]
                    if dynamic:
                        report.update(external_demo_sha256=digest,layer=args.layer)
                        (OUT/f'benchmark-{label}.json').write_text(json.dumps(report,indent=2))
                        from dynamic_report import summarize
                        summarize(report)
                        return
                    if any(row['errors'] or row['misses'] or row['worker_errors'] or row['stress']!=args.stress or row['parallel']!=int(not args.serial) for row in report['district']) or report['district'][-1]['t']<7+duration:
                        raise RuntimeError('Incomplete district route')
                    if build.get('demo_stdin'):
                        report['external_demo_sha256']=digest
                        rows=report['district']
                        if args.layer:
                            meta=json.loads((OUT/'district-suite-input.json').read_text())
                            active=[p for p in meta['layers']['records'] if p['bit']&mask]
                            calls=sum(p['count'] for p in active)
                            tris=sum(p['count']*p['triangles'] for p in active)
                            skin=sum(p['count'] for p in active if p['bones'])
                            if digest!=meta['sha256'] or any((r['mask'],r['layer_calls'],r['layer_triangles'],r['layer_errors'])
                                    !=(mask,calls,tris,0) for r in rows[1:]):
                                raise RuntimeError('Layer submission mismatch')
                            if any(s['feature_errors'] or s['resource_errors'] or s['skin_draws']!=skin*r['frame']
                                   for s,r in zip(report['samples'],rows)):
                                raise RuntimeError('Resource or skin draw mismatch')
                            report['layer']=args.layer
                        if (max(r['resident'] for r in rows)<=64 or max(r['largest'] for r in rows)<=8 or
                                max(r['active_textures'] for r in rows)<=32 or any(r['skipped'] for r in rows)
                                or not rows[-1]['swaps'] or rows[-1]['waiting'] or rows[-1]['x']!=3400):
                            raise RuntimeError('Insufficient converter demo coverage')
                    if args.case and any((r['budget'],r['extras'],r['speed'])!=(budget,extras,speed) for r in report['district']):
                        raise RuntimeError('Wrong suite configuration')
                    if effect:
                        shadows=effect in (3,6)
                        if any(r['effect']!=effect or r['detail']!=(effect in (4,6)) for r in report['district']):
                            raise RuntimeError('Unexpected shader mode')
                        if any(s['local_lights']!=(4 if effect in (5,6) else 0) or
                               s['shadow_bytes']!=(1048576 if shadows else 0) or bool(s['shadow_draws'])!=shadows
                               or s['feature_errors'] or s['resource_errors'] for s in report['samples'][1:]):
                            raise RuntimeError('Unexpected lighting counters')
                    if mats:
                        if any(r['tile_size']!=(args.tile_size or 128) for r in report['district']):
                            raise RuntimeError('Unexpected texture dimensions')
                        expected=0 if tex==1 else mats-1 if args.grouped else 199
                        if any((r['variants'],r['images'],r['grouped'],r['changes'])!=(mats,tex,int(args.grouped),expected)
                               for r in report['district'][1:]) or any(s['material_hits']!=hits for s in report['samples'][1:]):
                            raise RuntimeError('Incorrect material or texture load')
                    if args.calls:
                        if any(row['target']!=args.calls or row['bad'] for row in report['district']):
                            raise RuntimeError('Incorrect per-frame draw budget')
                        if any(row['draw_calls']!=draws or row['triangles']!=tris for row in report['samples'][1:]):
                            raise RuntimeError('Incorrect telemetry totals')
                if mode=='unknown' or len(samples)<33 or (args.benchmark!='district' and max(r['fps'] for r in samples.values())<=60):raise RuntimeError('Check presentation mode or missing samples')
                (OUT/f'benchmark-{label}.json').write_text(json.dumps(report,indent=2))
                return
            time.sleep(8)
            before,_=command('status');_,picture=command('screenshot')
            if args.project:
                def content():
                    with urlopen('http://127.0.0.1:31338/status',timeout=3) as reply:r=json.load(reply)
                    for key in ('resource_errors','audio_dropped','audio_underruns','hdr_errors','feature_errors'):assert r[key]==0,(key,r)
                    return r
                initial=content();assert initial['projects']==1 and initial['scenes_ready']==1 and initial['content_errors']==0 and initial['content_mesh_bytes']==8192 and initial['content_texture_bytes']==4096 and initial['content_audio_bytes']==9600,initial
                assert initial['logic_actors']==4 and initial['logic_behaviors']==5 and initial['logic_timers']==1 and initial['logic_events_delivered']>0 and initial['logic_callbacks']>0 and initial['logic_events_dropped']==0 and initial['logic_init_failures']==0 and initial['scene_colliders']==2,initial
                command('input','16 0 0 0 0 0 120');time.sleep(1.3);hidden=content()
                assert hidden['draw_calls']==initial['draw_calls']-1 and hidden['scene_colliders']==1 and hidden['content_mesh_bytes']==8192 and hidden['logic_actors']==4,hidden
                command('input','16 0 0 0 0 0 120');time.sleep(1.3);shown=content()
                assert shown['draw_calls']==initial['draw_calls'] and shown['scene_colliders']==2 and shown['logic_callbacks']>initial['logic_callbacks'] and shown['logic_events_delivered']>initial['logic_events_delivered'],shown
                command('input','16384 0 0 0 0 0 120');time.sleep(1.5);switched=content();_,changed=command('screenshot')
                assert switched['scenes']==1 and switched['scenes_ready']==1 and switched['content_mesh_bytes']==initial['content_mesh_bytes'] and switched['voices']==1,switched
                from PIL import Image,ImageChops,ImageStat
                with Image.open(picture) as a,Image.open(changed) as b:visual_delta=sum(ImageStat.Stat(ImageChops.difference(a.convert('RGB'),b.convert('RGB'))).mean)/3
                assert visual_delta>3,visual_delta
                command('input','8192 0 0 0 0 0 120');time.sleep(1.3);cancelled=content();assert cancelled['scenes']==1 and cancelled['scenes_loading']==0,cancelled
                command('input','512 0 0 0 0 0 120');time.sleep(1.5);failed=content()
                assert failed['content_errors']==1 and failed['content_last_error']==3 and failed['stream_errors']==1 and failed['scenes_ready']==1 and failed['scenes']==1 and failed['mesh_bytes']==initial['mesh_bytes'],failed
                command('input','32768 0 0 0 0 0 120');time.sleep(1.5);unloaded=content()
                assert unloaded['projects']==0 and unloaded['scenes']==0 and unloaded['mesh_bytes']==0 and unloaded['content_texture_bytes']==0 and unloaded['content_audio_bytes']==0 and unloaded['stream_budget']==0 and unloaded['logic_actors']==0 and unloaded['logic_behaviors']==0 and unloaded['logic_timers']==0 and unloaded['logic_events_queued']==0,unloaded
                command('input','32768 0 0 0 0 0 120');time.sleep(1.5);reopened=content();assert reopened['scenes_ready']==1 and reopened['mesh_bytes']==initial['mesh_bytes'],reopened
                for _ in range(3):command('input','16384 0 0 0 0 0 120');time.sleep(.5)
                time.sleep(1.2);final=content();assert final['scenes']==1 and final['content_mesh_bytes']==8192 and final['content_texture_bytes']==4096 and final['content_audio_bytes']==9600 and final['voices']==1,final
                report=dict(mode='project',before=before,screenshot=str(picture),scene_image_delta=visual_delta,telemetry=dict(initial=initial,event_hidden=hidden,event_shown=shown,switched=switched,cancelled=cancelled,corrupt_scene=failed,unloaded=unloaded,reopened=reopened,final=final),physical_vita=False)
                (folder/'report.json').write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report));return
            def telemetry():
                with urlopen('http://127.0.0.1:31338/status',timeout=3) as reply:
                    result=json.load(reply)
                assert result.get('sample',0)>0,result
                for key in ('resource_errors','stream_errors','audio_dropped','audio_underruns','hdr_errors','feature_errors'):
                    assert result[key]==0,(key,result)
                assert result['stream_pending']==0,result
                return result
            initial=telemetry();assert initial['hdr_ready']==1 and initial['mesh_bytes']>8192,initial
            assert initial['shadow_updates']>0 and initial['shadow_draws']>0 and initial['skin_draws']>0 and initial['water_draws']>0 and initial['local_lights']==2 and initial['shadow_bytes']==256*256*4,initial
            command('input','0 0 1 0 0 0 500')
            command('input','16384 0 0 0 0 0 120');time.sleep(1.2)
            command('input','4096 0 0 0 0 0 120');time.sleep(1.5)
            hdr_off=telemetry();assert hdr_off['hdr_ready']==0,hdr_off
            command('input','4096 0 0 0 0 0 120');time.sleep(1.5)
            restored=telemetry();assert restored['hdr_ready']==1 and restored['audio_frames']>initial['audio_frames'],restored
            samples=[]
            command('input','8192 0 0 0 0 0 3000',observe=lambda:(time.sleep(1.6),samples.append(telemetry())))
            unloaded=samples[0];assert unloaded['mesh_bytes']==initial['mesh_bytes']-4096,unloaded
            time.sleep(2);reloaded=telemetry();assert reloaded['mesh_bytes']==initial['mesh_bytes'],reloaded
            command('input','32768 0 0 0 0 0 120');time.sleep(1.5)
            disabled=telemetry();assert disabled['shadow_bytes']==0 and disabled['local_lights']==0,disabled
            time.sleep(1.2);disabled_again=telemetry();assert disabled_again['water_draws']==disabled['water_draws'] and disabled_again['shadow_updates']==disabled['shadow_updates'] and disabled_again['skin_draws']>disabled['skin_draws'],disabled_again
            command('input','32768 0 0 0 0 0 120');time.sleep(1.5)
            enabled=telemetry();assert enabled['shadow_bytes']==256*256*4 and enabled['local_lights']==2 and enabled['water_draws']>disabled['water_draws'],enabled
            # Freeze procedural time and use LDR for deterministic pixel comparisons.
            command('input','1 0 0 0 0 0 120');command('input','4096 0 0 0 0 0 120');time.sleep(.3)
            _,shadow_on=command('screenshot')
            command('input','512 0 0 0 0 0 120');time.sleep(.3);_,shadow_off=command('screenshot')
            command('input','64 0 0 0 0 0 120');time.sleep(.3);_,cpu_skin=command('screenshot')
            command('input','256 0 0 0 0 0 120');time.sleep(.3);_,night=command('screenshot')
            from PIL import Image,ImageChops,ImageStat
            def difference(a,b):
                with Image.open(a) as first,Image.open(b) as second:
                    delta=ImageChops.difference(first.convert('RGB'),second.convert('RGB'))
                    return sum(ImageStat.Stat(delta).mean)/3
            visual=dict(shadows_mean_delta=difference(shadow_on,shadow_off),skin_cpu_gpu_mean_error=difference(shadow_off,cpu_skin),climate_mean_delta=difference(cpu_skin,night))
            assert visual['shadows_mean_delta']>.01,visual
            assert visual['skin_cpu_gpu_mean_error']<.15,visual
            assert visual['climate_mean_delta']>1,visual
            command('input','256 0 0 0 0 0 120');time.sleep(.2);_,lights_on=command('screenshot')
            command('input','16 0 0 0 0 0 120');time.sleep(.2);_,lights_off=command('screenshot')
            visual['local_lights_mean_delta']=difference(lights_on,lights_off);assert visual['local_lights_mean_delta']>.1,visual
            command('input','32 0 0 0 0 0 120');time.sleep(.2);_,waves=command('screenshot')
            visual['water_waves_mean_delta']=difference(lights_off,waves);assert visual['water_waves_mean_delta']>.01,visual
            command('input','16 0 0 0 0 0 120');command('input','64 0 0 0 0 0 120');command('input','512 0 0 0 0 0 120');command('input','4096 0 0 0 0 0 120');time.sleep(1.3)
            final=telemetry();assert final['hdr_ready']==1 and final['shadow_bytes']>0,final
            after,_=command('status')
            report=dict(before=before,after=after,screenshot=str(picture),captures=dict(shadow_on=str(shadow_on),shadow_off=str(shadow_off),cpu_skin=str(cpu_skin),night=str(night),lights_on=str(lights_on),lights_off=str(lights_off),waves=str(waves)),visual_comparison=visual,telemetry=dict(initial=initial,hdr_off=hdr_off,restored=restored,unloaded=unloaded,reloaded=reloaded,features_disabled=disabled_again,features_enabled=enabled,final=final),external_game_data=False,physical_vita=False)
            (folder/'report.json').write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))
        finally:
            if process.poll() is None:
                try:command('stop',timeout=5);process.wait(timeout=8)
                except Exception:process.terminate();process.wait(timeout=5)

if __name__=='__main__':main()

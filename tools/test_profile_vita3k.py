
"""Verify the native profiler against the FXAA sample in isolated Vita3K."""
from pathlib import Path, PurePosixPath
import argparse, hashlib, json, os, subprocess, sys, tempfile, time, uuid, zipfile
import yaml
import build

def rows(path):
    if not path.exists():
        return []
    out = []
    for line in path.read_text(encoding='utf-8').splitlines():
        try:
            out.append(json.loads(line))
        except ValueError:
            pass  # reader may catch the last append in flight
    return out

def run(exe, firmware):
    out=build.ROOT/'build'
    out.mkdir(exist_ok=True)
    report=out/'profile-validation'
    report.mkdir(exist_ok=True)
    (report/'validation.json').unlink(missing_ok=True)
    with tempfile.TemporaryDirectory(dir=out,prefix='profile-test-') as folder:
        work=Path(folder)
        compile_dir=work/'compile'
        build.OUT=compile_dir;build.PACKAGE=compile_dir/'sample.vpk'
        sys.argv=['build.py','--benchmark','fxaa']
        build.main()
        pkg=build.PACKAGE
        pref=work/'pref';mail=work/'mail';mail.mkdir()
        app=pref/'ux0/app/FIVEN0001';app.mkdir(parents=True)
        with zipfile.ZipFile(pkg) as z:
            assert all(not PurePosixPath(p).is_absolute() and '..' not in PurePosixPath(p).parts for p in z.namelist())
            z.extractall(app)
        for folder_name in ('vs0','os0','sa0'):
            src=firmware/folder_name
            assert src.is_dir()
            for f in src.rglob('*'):
                if f.is_file():
                    dest=pref/folder_name/f.relative_to(src)
                    dest.parent.mkdir(parents=True,exist_ok=True);os.link(f,dest)
        data=pref/'ux0/data/five_fxaa';data.mkdir(parents=True)
        (data/'five-profile.flag').touch()
        cfg=work/'config.yml'
        cfg.write_text(yaml.safe_dump({'pref-path':str(pref)+os.sep,'backend-renderer':'Vulkan','show-live-area-screen':False,
            'boot-apps-full-screen':False,'archive-log':False,'discord-rich-presence':False,'audio-volume':0,
            'modules-mode':2,'v-sync':False}),encoding='utf-8')
        env=dict(os.environ,VITA3K_MCP_DIR=str(mail),VITA3K_MCP_PRESENT_IMMEDIATE='1',
                 PATH=str(exe.parent)+os.pathsep+os.environ['PATH'])
        log=report/'vita3k.log';profile=data/'profile.jsonl'
        with log.open('wb') as stream:
            proc=subprocess.Popen([str(exe),'--frontend','sdl','-c',str(cfg),'-f','-r','FIVEN0001'],
                cwd=work,env=env,stdout=stream,stderr=subprocess.STDOUT,creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))
        def wait(fn,timeout=40):
            end=time.monotonic()+timeout
            while time.monotonic()<end:
                if proc.poll() is not None:
                    raise RuntimeError('Vita3K exited early; see the retained process log')
                got=fn()
                if got:
                    return got
                time.sleep(.1)
            raise TimeoutError(rows(profile)[-5:])
        try:
            direct=wait(lambda:next((r for r in rows(profile) if r['window']==2),None))
            key=uuid.uuid4().hex
            rq=mail/(key+'.pending')
            rq.write_text(f'input {int((time.time()+12)*1000)} 16 16 0 0 0 0 120\n',encoding='ascii')
            rq.replace(mail/(key+'.req'))
            ack=wait(lambda:(mail/(key+'.json')).exists(),12)
            assert json.loads((mail/(key+'.json')).read_text())['ok']
            fxaa=wait(lambda:next((r for r in rows(profile) if r['window']>=5 and r['post_wait_mean_us']>0),None))
            wait(lambda:any(r['active']==0 for r in rows(profile)))
            records=[json.loads(line) for line in profile.read_text(encoding='utf-8').splitlines()]
            assert [r['window'] for r in records]==list(range(1,len(records)+1))
            assert all(r['active']==1 for r in records[:-1]) and records[-1]['active']==0
            assert records[-1]['end_us']-direct['session_us']>=30000000
            assert direct['post_wait_mean_us']==0 and fxaa['post_wait_mean_us']>0
            assert all(x['schema']==1 and x['frames']>0 and x['session_us']==direct['session_us'] for x in records)
            assert all(x['begin_us']<x['end_us'] and x['frame_max_us']>=x['frame_p95_upper_us']>0 for x in records)
            assert all(p['end_us']==q['begin_us'] for p,q in zip(records,records[1:]))
            assert all(x['gpu_busy_pct'] is None and x['cpu_busy_pct']==[None]*4 and x['cpu_valid_mask']==0 for x in records)
            assert all(x['resource_errors']==0 for x in records)
            (report/'profile.jsonl').write_bytes(profile.read_bytes())
            info={'target':'Vita3K','hardware_tested':False,
                  'package_sha256':hashlib.sha256(pkg.read_bytes()).hexdigest(),
                  'windows':len(records),'direct':direct,'fxaa':fxaa}
            (report/'validation.json').write_text(json.dumps(info,indent=2)+'\n',encoding='utf-8')
            print('PASS: runtime profiler; native CPU/GPU missing remain null; FXAA wait is visible as CPU wall time')
        finally:
            if proc.poll() is None:
                proc.terminate();proc.wait(timeout=15)

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--emulator',type=Path,required=True)
    parser.add_argument('--firmware',type=Path,required=True)
    args=parser.parse_args();run(args.emulator.resolve(),args.firmware.resolve())

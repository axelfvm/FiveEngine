"""Exercise actual packaged FXAA through the Vita3K native screenshot/input bridge."""
import argparse, hashlib, json, os, shutil, subprocess, sys, tempfile, time, uuid, zipfile
from pathlib import Path, PurePosixPath

import yaml
from PIL import Image, ImageChops

ROOT=Path(__file__).resolve().parents[1]
BUILD=ROOT/'build'
REPORT=BUILD/'fxaa-validation'

def sha(path):
    with path.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()

def validate(pkg,exe,fw,work):
    pref=work/'pref';mail=work/'mail';mail.mkdir()
    app=pref/'ux0/app/FIVEN0001';app.mkdir(parents=True)
    with zipfile.ZipFile(pkg) as z:
        for item in z.infolist():
            name=PurePosixPath(item.filename)
            assert not name.is_absolute() and '..' not in name.parts
            z.extract(item,app)
    for name in ('vs0','os0','sa0'):
        source=fw/name
        assert source.is_dir(),source
        for file in source.rglob('*'):
            if file.is_file():
                target=pref/name/file.relative_to(source);target.parent.mkdir(parents=True,exist_ok=True)
                os.link(file,target)
    data=pref/'ux0/data/five_fxaa';data.mkdir(parents=True)
    history=data/'metrics.jsonl'
    conf=work/'config.yml'
    conf.write_text(yaml.safe_dump({'pref-path':str(pref)+os.sep,'backend-renderer':'Vulkan','show-live-area-screen':False,
                                   'boot-apps-full-screen':False,'archive-log':False,'discord-rich-presence':False,'audio-volume':0,
                                   'modules-mode':2,'v-sync':False}),encoding='utf-8')
    env=dict(os.environ,VITA3K_MCP_DIR=str(mail),VITA3K_MCP_PRESENT_IMMEDIATE='1',PATH=str(exe.parent)+os.pathsep+os.environ['PATH'])
    processlog=work/'vita3k.log'
    with processlog.open('wb') as log:
        proc=subprocess.Popen([str(exe),'--frontend','sdl','-c',str(conf),'-f','-r','FIVEN0001'],cwd=work,env=env,stdout=log,stderr=subprocess.STDOUT,creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))

    def rows():
        all_rows=[]
        if history.exists():
            for line in history.read_text(encoding='utf-8').splitlines():
                try:all_rows.append(json.loads(line))
                except ValueError:pass
        return all_rows
    def wait(predicate,seconds=30):
        till=time.monotonic()+seconds
        while time.monotonic()<till:
            if proc.poll() is not None:raise RuntimeError('Vita3K ended before validation')
            found=next((r for r in reversed(rows()) if predicate(r)),None)
            if found is not None:return found
            time.sleep(.12)
        raise TimeoutError(rows()[-5:])
    def command(operation,args='',seconds=12):
        key=uuid.uuid4().hex
        req=mail/(key+'.req');tmp=mail/(key+'.pending');response=mail/(key+'.json')
        tmp.write_text(f'{operation} {int((time.time()+seconds)*1000)} {args}\n',encoding='ascii');tmp.replace(req)
        till=time.monotonic()+seconds
        while not response.exists() and time.monotonic()<till:time.sleep(.03)
        if not response.exists():raise TimeoutError(operation)
        reply=json.loads(response.read_bytes());assert reply.get('ok'),reply
        return mail/(key+'.png')
    def picture(name):
        p=command('screenshot')
        with Image.open(p) as im:
            assert im.size==(960,544)
            rgb=im.convert('RGB')
        shutil.copyfile(p,REPORT/(name+'.png'))
        return rgb
    def button(value):
        command('input',f'{value} {value} 0 0 0 0 120')
    def crop(im):return im.crop((20,460,156,513))
    def differences(a,b):
        d=ImageChops.difference(a,b)
        return sum((r,g,b)!=(0,0,0) for r,g,b in d.getdata())
    try:
        states={}
        states['direct']=wait(lambda r:r['mode']==0 and r['copy']==r['fxaa']==0)
        direct=picture('01-direct')
        button(32)
        states['copy']=wait(lambda r:r['mode']==1 and r['copy']>1)
        copy=picture('02-copy')
        button(16)
        states['fxaa']=wait(lambda r:r['mode']==2 and r['fxaa']>1)
        fxaa=picture('03-fxaa')
        button(128)
        states['direct_again']=wait(lambda r:r['mode']==0 and r['tick']>states['fxaa']['tick'])
        restored=picture('04-direct-again')
        button(64)
        states['hdr']=wait(lambda r:r['mode']==0 and r['hdr']==1 and r['copy']>states['direct_again']['copy']+1)
        hdr=picture('05-hdr-copy')
        button(16)
        states['hdr_fxaa']=wait(lambda r:r['mode']==2 and r['hdr']==1 and r['fxaa']>states['hdr']['fxaa']+1)
        hdr_fxaa=picture('06-hdr-fxaa')
        button(64)
        states['ldr_again']=wait(lambda r:r['mode']==2 and r['hdr']==0 and r['fxaa']>states['hdr_fxaa']['fxaa']+1)
        ldr_again=picture('07-ldr-fxaa-again')
        assert all(not(r['errors'] or r['resources'] or r['fallback']) for r in rows()),rows()[-6:]
        diff={'direct_copy':differences(direct,copy),'ldr_fxaa_changed':differences(copy,fxaa),
              'direct_roundtrip':differences(direct,restored),'ldr_fxaa_roundtrip':differences(fxaa,ldr_again),
              'overlay_changed':max(differences(crop(direct),crop(p)) for p in (copy,fxaa,restored,hdr,hdr_fxaa,ldr_again)),
              'ldr_overlay_outline_changed':differences(direct.crop((13,450,164,518)),fxaa.crop((13,450,164,518))),
              'flat_background_changed':differences(copy.crop((8,8,110,70)),fxaa.crop((8,8,110,70)))}
        assert diff['direct_copy']==diff['direct_roundtrip']==diff['ldr_fxaa_roundtrip']==diff['overlay_changed']==diff['ldr_overlay_outline_changed']==diff['flat_background_changed']==0,diff
        assert 100<diff['ldr_fxaa_changed']<10000,diff
        info={'verified':True,'hardware_tested':False,'package_sha256':sha(pkg),'emulator_sha256':sha(exe),'states':states,'image_differences':diff,'scope':'procedural engine sample'}
        (REPORT/'validation.json').write_text(json.dumps(info,indent=2)+'\n',encoding='utf-8')
        print(json.dumps(info,ensure_ascii=False))
    finally:
        if proc.poll() is None:proc.terminate();proc.wait(timeout=15)
        shutil.copyfile(processlog,REPORT/'vita3k.log')
        if history.exists():shutil.copyfile(history,REPORT/'metrics.jsonl')

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--emulator',type=Path,required=True);p.add_argument('--firmware',type=Path,required=True)
    args=p.parse_args();exe=args.emulator.resolve();fw=args.firmware.resolve()
    if not exe.is_file() or not fw.is_dir():p.error('Pass an available Vita3K executable and firmware profile')
    BUILD.mkdir(exist_ok=True);REPORT.mkdir(exist_ok=True)
    (REPORT/'validation.json').unlink(missing_ok=True)
    with tempfile.TemporaryDirectory(dir=BUILD,prefix='fxaa-test-') as name:
        root=Path(name);work=root/'test';work.mkdir()
        argsfile=root/'compile'
        import build as sdk
        sdk.OUT=argsfile;sdk.PACKAGE=argsfile/'sample.vpk'
        os.chdir(ROOT);sys.argv=['build.py','--benchmark','fxaa'];sdk.main()
        validate(sdk.PACKAGE,exe,fw,work)

if __name__=='__main__':main()

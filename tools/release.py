"""One-command release: test, build in release mode, verify, optionally smoke
in Vita3K, move the package to dist/ and clean temporaries.

  python -B tools/release.py --benchmark scale
  python -B tools/release.py --project examples/file_game/project.json
  python -B tools/release.py --benchmark scale --smoke --exe <Vita3K.exe> --firmware <profile>

The package becomes dist/<name>-<version>.vpk with a matching .json report.
Previous releases of the same name are removed, so dist/ keeps one per app.
"""
import argparse,hashlib,json,shutil,struct,subprocess,sys,zipfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
BUILD=ROOT/'build';DIST=ROOT/'dist'

def step(title,*command):
    print('==',title,flush=True)
    subprocess.run([sys.executable,'-B',*map(str,command)],cwd=ROOT,check=True)

def sfo_values(data):
    key_table,data_table,count=struct.unpack_from('<III',data,8);values={}
    for i in range(count):
        key_offset,fmt,length,_,data_offset=struct.unpack_from('<HHIII',data,20+16*i)
        key=data[key_table+key_offset:data.index(b'\0',key_table+key_offset)].decode()
        raw=data[data_table+data_offset:data_table+data_offset+length]
        values[key]=struct.unpack('<I',raw)[0] if fmt==0x404 else raw.rstrip(b'\0').decode()
    return values

def main():
    parser=argparse.ArgumentParser(description=__doc__,formatter_class=argparse.RawDescriptionHelpFormatter)
    target=parser.add_mutually_exclusive_group()
    target.add_argument('--benchmark',choices=['indexed','batched','triple','terrain','city','district','scale','origin'])
    target.add_argument('--project',type=Path)
    parser.add_argument('--smoke',action='store_true',help='Run the Vita3K smoke for a benchmark before publishing')
    parser.add_argument('--exe',type=Path);parser.add_argument('--firmware',type=Path)
    parser.add_argument('--allow-dirty',action='store_true',help='Accept uncommitted changes (version gets -dirty)')
    args=parser.parse_args()
    if args.smoke and (not args.benchmark or not args.exe or not args.firmware):
        parser.error('--smoke needs --benchmark, --exe and --firmware')
    dirty=subprocess.run(['git','status','--porcelain','--untracked-files=no'],cwd=ROOT,capture_output=True,text=True).stdout.strip()
    if dirty and not args.allow_dirty:
        sys.exit('Uncommitted changes: commit first or pass --allow-dirty')
    step('ARM tests','tools/check.py')
    step('Shader hashes','tools/build_shaders.py','--check')
    build=['tools/build.py','--release']
    if args.benchmark:build+=['--benchmark',args.benchmark]
    if args.project:build+=['--project',args.project]
    step('Release build',*build)
    report=json.loads((BUILD/'build-report.json').read_text())
    package=Path(report['vpk'])
    if report.get('config')!='release' or hashlib.sha256(package.read_bytes()).hexdigest()!=report['sha256']:
        sys.exit('Build report does not match a release package')
    with zipfile.ZipFile(package) as archive:
        if archive.testzip() is not None:sys.exit('Corrupt package')
        sfo=sfo_values(archive.read('sce_sys/param.sfo'))
        if not archive.read('eboot.bin').startswith(b'SCE\0'):sys.exit('Unsigned eboot')
    if args.smoke:
        step('Vita3K smoke','tools/smoke_vita3k.py','--benchmark',args.benchmark,'--exe',args.exe,'--firmware',args.firmware)
    name=''.join(c if c.isalnum() else '-' for c in sfo['TITLE']).strip('-')
    DIST.mkdir(exist_ok=True)
    for old in DIST.glob(name+'-*.vpk'):old.unlink();old.with_suffix('.json').unlink(missing_ok=True)
    final=DIST/f"{name}-{report['version']}.vpk"
    shutil.move(str(package),final)
    summary=dict(report,vpk=str(final),title=sfo['TITLE'],title_id=sfo['TITLE_ID'],app_version=sfo['APP_VER'],
                 attribute2=sfo.get('ATTRIBUTE2'),smoke=args.smoke,bytes=final.stat().st_size)
    final.with_suffix('.json').write_text(json.dumps(summary,indent=2)+'\n')
    step('Clean temporaries','tools/clean_validation.py')
    print(json.dumps(summary,indent=2))

if __name__=='__main__':main()

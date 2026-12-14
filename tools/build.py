"""Build only FiveEngine and its procedural sample. No game installation needed."""
from pathlib import Path
import hashlib
import json
import os
import subprocess
import zipfile
import struct
import argparse

ROOT = Path(__file__).resolve().parents[1]
SDK = Path(os.environ.get('VITASDK', ROOT.parent / 'Tools/vitasdk'))
OUT = ROOT / 'build'
PACKAGE = OUT / 'sandbox.vpk'  # Disposable validation package, never a release copy.
SOURCES = ['src/five_math.c','src/five_animation.c','src/five_world.c','src/five_navigation.c','src/five_mixer.c','src/vita/five_vita.c','src/vita/frame_buffers.c','src/vita/five_hdr.c','src/vita/five_audio.c','src/vita/five_stream.c','src/vita/five_debug.c','src/vita/five_assets.c','src/vita/five_profile.c','src/five_profile_math.c']
WRAPS = ['vita2d_pool_malloc','vita2d_pool_memalign','vita2d_pool_reset',
         'vita2d_pool_free_space','vita2d_start_drawing','sceGxmEndScene']

def run(name, *args):
    env = dict(os.environ, VITASDK=str(SDK), PATH=str(SDK/'bin')+os.pathsep+os.environ['PATH'])
    suffix = '.exe' if os.name == 'nt' else ''
    subprocess.run([str(SDK/'bin'/(name+suffix)), *map(str,args)], cwd=ROOT, env=env, check=True)

def packaged_version(sfo):
    keys, data, count = struct.unpack_from('<III', sfo, 8)
    for i in range(count):
        key, _, length, _, offset = struct.unpack_from('<HHIII', sfo, 20 + 16*i)
        if sfo.startswith(b'APP_VER\0', keys + key):
            return sfo[data+offset:data+offset+length].rstrip(b'\0').decode('ascii')
    raise ValueError('Missing APP_VER in packaged param.sfo')

def effects_program():
    # Keep the normal engine shader archive independent of the diagnostic build.
    folder=OUT/'shaders'
    folder.mkdir(exist_ok=True)
    source=(ROOT/'shaders/surface_f.cg').read_text()
    anchor=' float3 n=normalize(normal);'
    assert source.count(anchor)==1 and 'c.rgb*controls.y' in source
    source='uniform sampler2D detailTex:TEXUNIT2;\n'+source.replace(anchor,(ROOT/'examples/district_effects.cg').read_text())
    cg=folder/'district_f.cg'
    cg.write_text(source.replace('c.rgb*controls.y','c.rgb*max(controls.y,0)'))
    program=folder/'district_f.gxp'
    from build_shaders import CG_COMPILER
    if not CG_COMPILER or not CG_COMPILER.is_file():raise FileNotFoundError('Place psp2cgc.exe in tools/cg or set FIVE_CG_COMPILER')
    subprocess.run([str(CG_COMPILER),'-profile','sce_fp_psp2','-bestprecision','-o',str(program),str(cg)],check=True)
    raw=program.read_bytes()
    assert raw.startswith(b'GXP\0')
    (folder/'district_f.h').write_text('static const unsigned char district_f[] __attribute__((aligned(16)))={'+','.join(map(str,raw))+'};\n')

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--project',type=Path,help='Authored JSON project with an application entry')
    parser.add_argument('--benchmark',choices=['indexed','batched','triple','terrain','city','district','scale','origin','fxaa'],nargs='?',const='indexed')
    parser.add_argument('--demo-stdin',action='store_true',help='Read a framed DEMO1 district from stdin')
    parser.add_argument('--effects',action='store_true')
    parser.add_argument('--standard-memory',action='store_true',help='Do not request the expanded application memory budget')
    parser.add_argument('--release',action='store_true',help='Release build: no debug stamp by default, no debug symbols')
    args=parser.parse_args()
    if args.demo_stdin and (args.benchmark!='district' or args.effects):parser.error('Use --benchmark district without effects')
    if args.effects and args.benchmark!='district':parser.error('--effects requires district')
    if args.benchmark and args.project:parser.error('Choose a single sample')
    from build_shaders import verify
    from import_obj import convert
    verify()
    if not (SDK/'arm-vita-eabi/include/vita2d.h').is_file():
        raise SystemExit('Set VITASDK to a VitaSDK installation containing libvita2d.')
    OUT.mkdir(exist_ok=True)
    entry=ROOT/'examples/sandbox.c';title='FiveEngine Sandbox';title_id='FIVEN0001';app_version='00.02';package_assets={};app_flags=[]
    if args.benchmark=='district':
        from district_fixture import generate
        entry=ROOT/'examples/district.c';app_flags=['-I'+str(OUT)]
        title='FiveEngine District'
        if args.effects:
            effects_program()
            app_flags+=['-DFIVE_DISTRICT_EFFECTS','-Isrc','-I'+str(OUT/'shaders'),'src/vita/five_vita.c']
        if args.demo_stdin:
            import sys
            from district_fixture import receive
            app_flags.append("-DDISTRICT_EXTERNAL")
            package_assets=receive(OUT,sys.stdin.buffer)
        else:
            package_assets=generate(OUT)
    elif args.benchmark=='origin':
        from city_fixture import generate
        entry=ROOT/'examples/origin.c'
        title='FiveEngine Origin'
        package_assets={'city.bin':generate(OUT/'city.bin')}
    elif args.benchmark=='city':
        from city_fixture import generate
        entry=ROOT/'examples/city.c'
        title='FiveEngine City'
        package_assets={'city.bin':generate(OUT/'city.bin')}
    elif args.benchmark=='terrain':
        from terrain_fixture import generate
        entry=ROOT/'examples/terrain.c'
        title='FiveEngine Terrain'
        package_assets={'terrain.bin':generate(OUT/'terrain.bin')}
    elif args.benchmark=='fxaa':
        entry=ROOT/'examples/fxaa.c'
        title='FiveEngine FXAA test'
    elif args.benchmark=='scale':
        entry=ROOT/'examples/scale.c'
        title='FiveEngine Scale'
        package_assets={}
    elif args.benchmark:
        entry=ROOT/'examples/benchmark.c'
        title='FiveEngine Benchmark'
        if args.benchmark in ('batched','triple'):app_flags=['-DFIVE_BATCHED']
    elif args.project:
        from cook_project import cook
        cooked,project=cook(args.project,OUT/'content');application=project.get('application',{})
        base=args.project.resolve().parent;entry=(base/application.get('entry','main.c')).resolve()
        if not entry.is_relative_to(base) or not entry.is_file():raise ValueError('Application entry must be inside the project directory')
        title=application.get('title','FiveEngine Project');title_id=application.get('title_id','FIVEN0001');app_version=application.get('version','00.01')
        app_flags=['-DFIVE_PROJECT_FPS='+str(project.get('fps',60))]
        import re
        if not re.fullmatch(r'[A-Z0-9]{9}',title_id) or not re.fullmatch(r'\d{2}\.\d{2}',app_version):raise ValueError('Invalid title id/version')
        package_assets={name:OUT/'content'/name for name in cooked['files']}
    else:
        plane=OUT/'plane.f5m';plane.write_bytes(convert(ROOT/'examples/plane.obj'))
        assert plane.stat().st_size==156,'Update sample cell descriptor after changing geometry'
        package_assets={'models/plane.f5m':plane}
    package_assets.update({'licenses/FiveEngine.txt':ROOT/'LICENSE','licenses/libvita2d.txt':ROOT/'licenses/libvita2d.txt'})
    # Build identity: commit plus -dirty for uncommitted sources; debug or release.
    def git(*a):
        r=subprocess.run(['git',*a],cwd=ROOT,capture_output=True,text=True)
        return r.stdout.strip() if r.returncode==0 else ''
    version=(git('rev-parse','--short','HEAD') or 'dev')+('-dirty' if git('status','--porcelain','--untracked-files=no') else '')
    build_flags=['-DFIVE_BUILD_VERSION="'+version+'"','-DFIVE_BUILD_RELEASE='+('1' if args.release else '0')]
    if not args.release:build_flags.append('-g')
    objects=[]
    sources=SOURCES+['src/vita/draw_worker.c','src/five_jobs.c','src/five_mipmap.c','src/vita/five_jobs_vita.c','src/five_bundle.c','src/vita/bundle_io.c','src/five_city.c','src/five_terrain.c','src/vita/five_cells.c','src/five_environment.c','src/five_content.c','src/vita/five_project.c','src/vita/project_io.c','src/five_behavior.c','src/five_standard_behaviors.c']
    for source in sources:
        obj=OUT/(Path(source).stem+'.o')
        run('arm-vita-eabi-gcc','-std=c11','-O2','-ffunction-sections','-fdata-sections',*build_flags,
            '-Iinclude','-Isrc',*(['-DFIVE_FRAME_SLOTS=3'] if args.benchmark=='triple' else []),'-c',source,'-o',obj)
        objects.append(obj)
    library=OUT/'libfive.a'
    # Replace the archive so removed source objects cannot survive a rebuild.
    if library.exists(): library.unlink()
    run('arm-vita-eabi-ar','rcs',library,*objects)
    elf=OUT/'sandbox.elf';velf=OUT/'sandbox.velf';eboot=OUT/'eboot.bin';sfo=OUT/'param.sfo'
    libraries=['vita2d','SceGxm_stub','SceDisplay_stub','SceCtrl_stub','SceSysmodule_stub',
               'SceNet_stub','SceAudio_stub','SceCommonDialog_stub','SceAppMgr_stub','SceIofilemgr_stub','ScePgf_stub','ScePvf_stub','png16','jpeg','z','m']
    run('arm-vita-eabi-gcc','-O2','-Wl,-q','-Wl,--gc-sections','-Iinclude',*build_flags,
        *app_flags,entry,library,*['-Wl,--wrap='+w for w in WRAPS],
        *['-l'+name for name in libraries],'-o',elf)
    run('vita-elf-create',elf,velf)
    run('vita-make-fself',velf,eboot)
    # ATTRIBUTE2=12 requests the expanded application memory budget.
    extended=not args.standard_memory and (not args.project or bool(application.get('extended_memory',True)))
    memory_flags=['-d','ATTRIBUTE2=12'] if extended else []
    run('vita-mksfoex','-s','TITLE_ID='+title_id,'-s','APP_VER='+app_version,'-s','STITLE=FiveEngine',*memory_flags,title,sfo)
    # Independent sample geometry. Applications may instead select an external root.
    target=PACKAGE
    asset_args=[]
    for name,path in sorted(package_assets.items()):asset_args+=['-a',str(path)+'='+name]
    run('vita-pack-vpk','-s',sfo,'-b',eboot,*asset_args,target)
    with zipfile.ZipFile(target) as archive:
        actual=packaged_version(archive.read('sce_sys/param.sfo'))
        if actual!=app_version:raise ValueError(f'Packaged APP_VER {actual!r} differs from {app_version!r}')
        assert archive.testzip() is None
        assert set(archive.namelist())=={'eboot.bin','sce_sys/param.sfo',*package_assets}
    report=dict(vpk=str(target),sha256=hashlib.sha256(target.read_bytes()).hexdigest(),
                external_data_required=args.demo_stdin,hardware_tested=False,title_id=title_id,project=bool(args.project),benchmark=args.benchmark,effects=args.effects,demo_stdin=args.demo_stdin,extended_memory=extended,config='release' if args.release else 'debug',version=version,app_version=app_version)
    (OUT/'build-report.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report))

if __name__=='__main__': main()

"""Build only FiveEngine and its procedural sample. No game installation needed."""
from pathlib import Path
import hashlib
import json
import os
import subprocess
import zipfile

ROOT = Path(__file__).resolve().parents[1]
SDK = Path(os.environ.get('VITASDK', ROOT.parent / 'Tools/vitasdk'))
OUT = ROOT / 'build'
PACKAGE = OUT / 'sandbox.vpk'  # Disposable validation package, never a release copy.
SOURCES = ['src/five_math.c','src/five_animation.c','src/five_world.c','src/five_navigation.c','src/five_mixer.c','src/vita/five_vita.c','src/vita/frame_buffers.c','src/vita/five_hdr.c','src/vita/five_audio.c','src/vita/five_stream.c','src/vita/five_debug.c','src/vita/five_assets.c']
WRAPS = ['vita2d_pool_malloc','vita2d_pool_memalign','vita2d_pool_reset',
         'vita2d_pool_free_space','vita2d_start_drawing','sceGxmEndScene']

def run(name, *args):
    env = dict(os.environ, VITASDK=str(SDK), PATH=str(SDK/'bin')+os.pathsep+os.environ['PATH'])
    suffix = '.exe' if os.name == 'nt' else ''
    subprocess.run([str(SDK/'bin'/(name+suffix)), *map(str,args)], cwd=ROOT, env=env, check=True)

def main():
    from build_shaders import verify
    from import_obj import convert
    verify()
    if not (SDK/'arm-vita-eabi/include/vita2d.h').is_file():
        raise SystemExit('Set VITASDK to a VitaSDK installation containing libvita2d.')
    OUT.mkdir(exist_ok=True)
    plane=OUT/'plane.f5m';plane.write_bytes(convert(ROOT/'examples/plane.obj'))
    assert plane.stat().st_size==156,'Update sample cell descriptor after changing geometry'
    objects=[]
    sources=SOURCES+['src/vita/five_cells.c','src/five_environment.c']
    for source in sources:
        obj=OUT/(Path(source).stem+'.o')
        run('arm-vita-eabi-gcc','-std=c11','-O2','-ffunction-sections','-fdata-sections',
            '-Iinclude','-Isrc','-c',source,'-o',obj)
        objects.append(obj)
    library=OUT/'libfive.a'
    # Replace the archive so removed source objects cannot survive a rebuild.
    if library.exists(): library.unlink()
    run('arm-vita-eabi-ar','rcs',library,*objects)
    elf=OUT/'sandbox.elf';velf=OUT/'sandbox.velf';eboot=OUT/'eboot.bin';sfo=OUT/'param.sfo'
    libraries=['vita2d','SceGxm_stub','SceDisplay_stub','SceCtrl_stub','SceSysmodule_stub',
               'SceNet_stub','SceAudio_stub','SceCommonDialog_stub','SceAppMgr_stub','SceIofilemgr_stub','ScePgf_stub','ScePvf_stub','png16','jpeg','z','m']
    run('arm-vita-eabi-gcc','-O2','-Wl,-q','-Wl,--gc-sections','-Iinclude',
        'examples/sandbox.c',library,*['-Wl,--wrap='+w for w in WRAPS],
        *['-l'+name for name in libraries],'-o',elf)
    run('vita-elf-create',elf,velf)
    run('vita-make-fself',velf,eboot)
    run('vita-mksfoex','-s','TITLE_ID=FIVEN0001','-s','APP_VER=00.02','-s','STITLE=FiveEngine',
        'FiveEngine Sandbox',sfo)
    # Independent sample geometry. Applications may instead select an external root.
    target=PACKAGE
    run('vita-pack-vpk','-s',sfo,'-b',eboot,'-a',str(plane)+'=models/plane.f5m',target)
    with zipfile.ZipFile(target) as archive:
        assert archive.testzip() is None
        assert set(archive.namelist())=={'eboot.bin','sce_sys/param.sfo','models/plane.f5m'}
    report=dict(vpk=str(target),sha256=hashlib.sha256(target.read_bytes()).hexdigest(),
                external_data_required=False,hardware_tested=False)
    (OUT/'build-report.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report))

if __name__=='__main__': main()

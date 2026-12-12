"""Remove disposable validation output; retain the library, reports and one frame.

Run only after closing the sandbox emulator. No content bank is used or removed.
"""
from pathlib import Path
import json,shutil
from build import ROOT,OUT,PACKAGE

def remove_tree(path):
    # Refuse computed targets outside the repository's known build directory.
    if path.is_symlink():raise ValueError('Unexpected top-level link: '+str(path))
    if not path.resolve().is_relative_to(OUT.resolve()) or path.resolve()==OUT.resolve():
        raise ValueError('Refusing cleanup target: '+str(path))
    if path.exists():shutil.rmtree(path)

def main():
    if OUT.is_symlink() or OUT.resolve()!=ROOT.resolve()/'build':
        raise ValueError('Unexpected build directory')
    smoke=OUT/'smoke';report=smoke/'report.json'
    if report.is_file():
        data=json.loads(report.read_text());frame=Path(data['screenshot'])
        project_mode=data.get('mode')=='project';prefix='project-' if project_mode else ''
        if frame.resolve().parent!=(smoke/'mail').resolve():raise ValueError('Unexpected screenshot path')
        if frame.is_file():shutil.copyfile(frame,OUT/(prefix+'validation-frame.png'))
        data['screenshot']=prefix+'validation-frame.png'
        for name,source in data.get('captures',{}).items():
            if name not in {'shadow_on','shadow_off','cpu_skin','night','lights_on','lights_off','waves'}:raise ValueError('Unexpected evidence name')
            source=Path(source)
            if source.resolve().parent!=(smoke/'mail').resolve():raise ValueError('Unexpected evidence path')
            target=OUT/('validation-'+name+'.png');shutil.copyfile(source,target);data['captures'][name]=target.name
        (OUT/(prefix+'smoke-report.json')).write_text(json.dumps(data,indent=2)+'\n')
        log=smoke/'process.log'
        if log.is_file():shutil.copyfile(log,OUT/(prefix+'smoke-process.log'))
    # Unlink firmware references themselves, never their external targets.
    for name in ('vs0','os0','sa0'):
        link=smoke/'pref'/name
        if link.is_symlink():link.unlink()
        elif link.exists():raise ValueError('Expected firmware link, preserving: '+str(link))
    remove_tree(smoke)
    remove_tree(OUT/'shaders')
    remove_tree(OUT/'test-stubs')
    if (OUT/'content/cook-report.json').is_file():shutil.copyfile(OUT/'content/cook-report.json',OUT/'content-report.json')
    remove_tree(OUT/'content')
    for name in ('sandbox.elf','sandbox.velf','eboot.bin','param.sfo','plane.f5m','terrain.bin','city.bin','core-test.elf','core-test.bin','project-test.elf','sandbox.vpk'):
        path=OUT/name
        if path.is_symlink():raise ValueError('Unexpected output link')
        if path.is_file():path.unlink()
    for path in OUT.glob('*.o'):
        if path.is_symlink():raise ValueError('Unexpected object link')
        path.unlink()
    # Retire the sample package produced by the previous builder layout.
    legacy=ROOT/'dist'/'FiveEngine.vpk'
    if legacy.is_symlink() or legacy.parent.is_symlink():raise ValueError('Unexpected old output link')
    if legacy.is_file():legacy.unlink()
    if legacy.parent.is_dir() and not any(legacy.parent.iterdir()):legacy.parent.rmdir()
    build_report=OUT/'build-report.json'
    if build_report.is_file():
        data=json.loads(build_report.read_text());data['temporary_package_removed']=True
        build_report.write_text(json.dumps(data,indent=2)+'\n')
    print('Cleaned disposable sandbox output; retained library, reports and validation frame.')

if __name__=='__main__':main()

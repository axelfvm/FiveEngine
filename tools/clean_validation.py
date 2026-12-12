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

def clean_district(final=False):
    """Only after closing the private emulator. Preserve all measurements."""
    import hashlib
    if OUT.resolve()!=ROOT.resolve()/'build':raise ValueError('Unexpected build root')
    profile=OUT/'district-profile'
    marker=OUT/'manifest.json'
    doc=json.loads(marker.read_bytes())
    if doc['format']!='DEMO1' or set(doc['tasks'])!={'city'}:raise ValueError('Unexpected sample')
    name=doc['tasks']['city']['files']['component']
    if Path(name).name!=name or not name.endswith('.f5x'):raise ValueError('Invalid component name')
    asset=OUT/name
    if asset.is_symlink() or marker.is_symlink() or asset.resolve()!=asset or marker.resolve()!=marker:
        raise ValueError('Unexpected sample link')
    if name!='f5_'+hashlib.sha256(asset.read_bytes()).hexdigest()+'.f5x':
        raise ValueError('Unexpected sample hash')
    if profile.exists():
        pref=profile/'pref'
        app=pref/'ux0/app/FIVEN0001'
        if profile.resolve()!=profile or pref.resolve()!=pref or app.resolve()!=app:
            raise ValueError('Unexpected sandbox link')
        if not (app/name).samefile(asset) or (app/'manifest.json').read_bytes()!=marker.read_bytes():
            raise ValueError('Profile is not the current sample')
        for volume in ('os0','vs0','sa0'):
            link=pref/volume
            if not link.is_symlink():raise ValueError('Expected firmware reference')
            link.unlink()
        if any(p.is_symlink() or p.resolve()!=p for p in profile.rglob('*')):
            raise ValueError('Unexpected reference in profile')
        remove_tree(profile)
    if final:
        header=OUT/'district_buildings.h'
        if header.is_symlink() or not header.read_bytes().startswith(b'static const unsigned short buildings'):
            raise ValueError('Unexpected district header')
        header.unlink()
        asset.unlink()
        marker.unlink()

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

if __name__=='__main__':
    import argparse
    parser=argparse.ArgumentParser()
    parser.add_argument('--district',choices=('profile','final'))
    args=parser.parse_args()
    if args.district:clean_district(args.district=='final')
    else:main()

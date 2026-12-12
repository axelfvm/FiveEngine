"""Link an isolated Windows probe from an existing Release Ninja build."""
from pathlib import Path
import argparse, os, subprocess, shutil
from build import ROOT,OUT

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('ninja_build',type=Path)
    parser.add_argument('--clean',action='store_true')
    args=parser.parse_args()
    build=args.ninja_build.resolve()
    work=OUT/'mcp-probe'
    if OUT.resolve()!=ROOT/'build' or work.resolve()!=OUT/'mcp-probe':
        raise ValueError('Unexpected output path')
    assets=('data','plugins','shaders-builtin','translations')
    if args.clean:
        if not (work/'probe.rsp').is_file():raise ValueError('Missing probe receipt')
        for name in assets:
            p=work/name
            if p.is_symlink() and p.resolve()==(build/'bin'/name).resolve():p.unlink()
            elif p.exists():raise ValueError('Unexpected asset directory')
        shutil.rmtree(work)
        return
    ninja=(build/'build.ninja').read_text(encoding='utf8').splitlines()
    i=next(i for i,s in enumerate(ninja) if s.startswith('build bin\\Vita3K.exe: CXX_EXECUTABLE_LINKER__vita3k_Release '))
    objects=ninja[i].split(' |')[0].split(' ',3)[3]
    fields=dict(line.strip().split(' = ',1) for line in ninja[i+1:i+8] if ' = ' in line)
    manifest=fields['MANIFESTS']
    work.mkdir(exist_ok=False,parents=True)
    rsp=work/'probe.rsp'
    rsp.write_text(objects+'\n'+fields['LINK_LIBRARIES']+'\n')
    exe=work/'Vita3K.exe'
    subprocess.run(['link.exe','/nologo','@'+str(rsp),'/OUT:'+str(exe),'/IMPLIB:'+str(work/'Vita3K.lib'),
        '/MACHINE:X64','/INCREMENTAL:NO','/SUBSYSTEM:WINDOWS','/MANIFEST:EMBED','/MANIFESTINPUT:'+manifest],
        cwd=build,env=dict(os.environ,TEMP=str(work),TMP=str(work)),check=True)
    if b'VITA3K_MCP_PRESENT_IMMEDIATE' not in exe.read_bytes():raise ValueError('Missing MCP presentation support')
    for name in assets:(work/name).symlink_to(build/'bin'/name,target_is_directory=True)
    print(exe)
if __name__=='__main__':main()

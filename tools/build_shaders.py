"""Compile neutral Cg sources with open-shacccg; cache by source/compiler hash."""
from pathlib import Path
import hashlib,json,os,subprocess,re,sys
ROOT=Path(__file__).resolve().parents[1]
COMPILER=Path(os.environ.get('FIVE_SHADER_COMPILER',ROOT.parent/'Tools/source/open-shacc-host/build/openshacccg/openshacccg_compile.exe'))
# Proprietary Cg compiler: FIVE_CG_COMPILER, else the local, Git-ignored tools/cg copy.
LOCAL_CG=ROOT/'tools/cg/psp2cgc.exe'
CG_COMPILER=Path(os.environ['FIVE_CG_COMPILER']) if os.environ.get('FIVE_CG_COMPILER') else (LOCAL_CG if LOCAL_CG.is_file() else None)
def verify():
    manifest=json.loads((ROOT/'src/vita/shaders.json').read_text())
    header=(ROOT/'src/vita/shaders.h').read_text()
    sources={p.stem:p for p in (ROOT/'shaders').glob('*.cg')}
    assert set(manifest)==set(sources),'Shader source list changed; regenerate programs'
    for name,path in sources.items():
        assert hashlib.sha256(path.read_bytes()).hexdigest()==manifest[name]['source'],'Stale shader source: '+name
        match=re.search(r'\b'+re.escape(name)+r'\[\][^{]*\{([^}]+)\}',header)
        assert match,'Missing shader program: '+name
        raw=bytes(int(v,16) for v in re.findall(r'0x([0-9a-fA-F]{2})',match[1]))
        assert raw[:4]==b'GXP\0' and hashlib.sha256(raw).hexdigest()==manifest[name]['program'],'Stale shader program: '+name
    print('PASS: shader source/program hashes ('+str(len(sources))+')')

def main():
    out=ROOT/'build/shaders';out.mkdir(parents=True,exist_ok=True)
    header=['#pragma once'];rows=[]
    previous=json.loads((ROOT/'src/vita/shaders.json').read_text()) if (ROOT/'src/vita/shaders.json').is_file() else {}
    selected=CG_COMPILER or COMPILER
    digest=hashlib.sha256(selected.read_bytes()).hexdigest() if selected.is_file() else None
    for path in sorted((ROOT/'shaders').glob('*.cg')):
        name=path.stem;source=hashlib.sha256(path.read_bytes()).hexdigest();target=out/(name+'.gxp')
        old=previous.get(name,{})
        if not target.is_file() or old.get('source')!=source or old.get('compiler')!=digest:
            if not selected.is_file():raise FileNotFoundError('Place psp2cgc.exe in tools/cg or set FIVE_CG_COMPILER/FIVE_SHADER_COMPILER')
            command=[str(selected),'-profile','sce_vp_psp2' if name.endswith('_v') else 'sce_fp_psp2','-bestprecision','-o',str(target),str(path)] if CG_COMPILER else [str(selected),'--stage','vertex' if name.endswith('_v') else 'fragment',str(path),str(target)]
            result=subprocess.run(command,capture_output=True,text=True)
            if result.returncode:raise RuntimeError(name+': '+result.stdout+result.stderr)
        raw=target.read_bytes();assert raw[:4]==b'GXP\0',name
        header+=['static const unsigned char '+name+'[] __attribute__((aligned(16)))={',','.join('0x%02x'%v for v in raw),'};']
        rows.append((name,dict(source=source,program=hashlib.sha256(raw).hexdigest(),compiler=digest)))
    (ROOT/'src/vita/shaders.h').write_text('\n'.join(header)+'\n')
    (ROOT/'src/vita/shaders.json').write_text(json.dumps(dict(rows),indent=2)+'\n')
    print('Compiled/verified',len(rows),'independent shaders')
if __name__=='__main__':
    if '--check' in sys.argv:verify()
    else:main()

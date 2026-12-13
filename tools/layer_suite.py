import argparse,subprocess,sys
from pathlib import Path

MASKS=dict(control=0,emissive=1,vegetation=2,glass=4,characters=8,dense=16,combined=31,emissive2=1,control2=0)
ROOT=Path(__file__).resolve().parents[1]

def summarize():
    from district_report import converter_summary,OUT
    from PIL import Image,ImageChops
    import json
    results={}
    def frame(key,sample):
        path=OUT/f'benchmark-district-immediate-0p-converter-layers-{key}-{sample}.png'
        with Image.open(path) as img:
            if img.size!=(960,544):raise ValueError(img.size)
            return img.convert('RGB')
    for key in MASKS:
        data=converter_summary(key)
        results[key]=data
        base=results['control']
        if any(base[k]!=data[k] for k in ('emulator','build','component')):
            raise ValueError('Mixed build or sample')
        m=data['moving']
        m['delta_ms']=round(1000/m['median_fps']-1000/base['moving']['median_fps'],4)
        data['changed_pixels']={}
        for sample in (4,32):
            diff=ImageChops.difference(frame(key,sample),frame('control',sample))
            changed=sum(diff.convert('L').histogram()[10:])
            if MASKS[key] and changed<250:raise ValueError((key,sample,changed))
            data['changed_pixels'][sample]=changed
        print(key,m['median_fps'],m['delta_ms'],m['worst_ms'],data['changed_pixels'])
    a,b=results['emissive2']['moving'],results['control2']['moving']
    a['delta_vs_control2_ms']=round(1000/a['median_fps']-1000/b['median_fps'],4)
    (OUT/'district-layers-summary.json').write_text(json.dumps(results,indent=2))

if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--start',choices=MASKS,default='control')
    parser.add_argument('--exe',required=True)
    parser.add_argument('--firmware',required=True)
    args=parser.parse_args()
    for key in list(MASKS)[list(MASKS).index(args.start):]:
        print('Executing',key,flush=True)
        subprocess.run([sys.executable,'-B','tools/smoke_vita3k.py','--benchmark','district',
                        '--exe',args.exe,'--firmware',args.firmware,'--layer',key],check=True,cwd=ROOT)
        subprocess.run([sys.executable,'-B','tools/clean_validation.py','--district','profile'],check=True,cwd=ROOT)
    summarize()

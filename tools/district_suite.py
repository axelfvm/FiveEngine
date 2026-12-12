"""Sequential MCP runs. Use the same built district package for every case."""
from pathlib import Path
import sys,subprocess,argparse
from build import ROOT,OUT

# Map triangles, extra passes (cutout/blend and/or skin), speed in m/s.
CASES={f'geo{n}':(n*1000,0,100) for n in (250,500,750,1000,2000)}
CASES.update(alpha=(250000,1,100),stream=(250000,0,50),skin=(250000,2,100),full=(500000,3,100))
def totals(case):
    budget,extras,speed=CASES[case]
    cards=32 if extras&1 else 0
    actors=16 if extras&2 else 0
    return 200+cards+actors,budget+cards*2+actors*1920,176+(30 if cards else 0),2000//speed

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--exe',required=True)
    parser.add_argument('--firmware',required=True)
    parser.add_argument('--start',choices=CASES,default='geo250')
    args=parser.parse_args()
    def run(script,*params):
        subprocess.run([sys.executable,'-B',str(ROOT/'tools'/script),*params],check=True)
    if (OUT/'district-profile').exists():raise RuntimeError('Existing district profile, verify ownership first')
    for case in list(CASES)[list(CASES).index(args.start):]:
        print('RUN',case,flush=True)
        run('smoke_vita3k.py','--exe',args.exe,'--firmware',args.firmware,'--benchmark','district',
            '--stress','250','--calls','200','--palette','24','24','--tile-size','256','--effect','combined','--case',case)
        run('clean_validation.py','--district','profile')
    run('district_report.py','--suite')
if __name__=='__main__':main()

"""Run real portable core code on ARM and audit the independent source boundary."""
from pathlib import Path
import re,struct,subprocess
from build import ROOT,OUT,run,SDK

def main():
    from unicorn import Uc,UC_ARCH_ARM,UC_MODE_ARM
    from unicorn.arm_const import UC_ARM_REG_SP,UC_ARM_REG_LR,UC_ARM_REG_PC,UC_ARM_REG_R0,UC_ARM_REG_C1_C0_2,UC_ARM_REG_FPEXC
    OUT.mkdir(exist_ok=True)
    roots=['include','src','examples','tools','tests']
    forbidden=re.compile(r'gtav|gta5|prologue|reception|RageEngine|project_paths|\.migration',re.I)
    for folder in roots:
        for file in (ROOT/folder).rglob('*'):
            if not file.is_file() or file.suffix not in {'.c','.h','.inc','.py'} or file.name=='check.py':continue
            assert not forbidden.search(file.read_text()),str(file)
    elf=OUT/'core-test.elf';raw=OUT/'core-test.bin'
    stubs=OUT/'test-stubs'
    for name in ('vita2d.h','psp2/kernel/sysmem.h','psp2/gxm.h'):
        file=stubs/name;file.parent.mkdir(parents=True,exist_ok=True);file.write_text('/* CPU harness: declarations supplied by tests/frames.c. */\n')
    run('arm-vita-eabi-gcc','-O2','-fno-builtin','-std=c11','-nostartfiles','-Wl,-Ttext=0x100000','-Wl,-e,test_main',
        '-Iinclude','-Isrc','-I'+str(stubs),'tests/core.c','tests/frames.c','tests/profile.c','tests/systems.c','tests/environment.c','tests/runtime.c','src/five_math.c','src/five_animation.c','src/five_world.c','src/five_jobs.c','src/five_mipmap.c','src/five_pool.c','src/five_touch.c','src/five_profile_math.c','src/five_navigation.c','src/five_mixer.c','src/five_environment.c','src/vita/five_cells.c','src/five_terrain.c','src/five_city.c','src/five_content.c','-lm','-lc','-o',elf)
    arm=Uc(UC_ARCH_ARM,UC_MODE_ARM);arm.mem_map(0x100000,0x1000000)
    data=elf.read_bytes();ph=struct.unpack_from('<I',data,28)[0];stride,count=struct.unpack_from('<HH',data,42)
    for i in range(count):
        typ,offset,vaddr,_,filesz,memsz,_,_=struct.unpack_from('<8I',data,ph+i*stride)
        if typ==1 and memsz:arm.mem_write(vaddr,data[offset:offset+filesz])
    arm.reg_write(UC_ARM_REG_C1_C0_2,0xf<<20);arm.reg_write(UC_ARM_REG_FPEXC,0x40000000)
    arm.reg_write(UC_ARM_REG_SP,0x1000000);arm.reg_write(UC_ARM_REG_LR,0x10f0000)
    arm.emu_start(struct.unpack_from('<I',data,24)[0],0x10f0000,count=80000000)
    assert arm.reg_read(UC_ARM_REG_PC)==0x10f0000,f'ARM instruction limit reached PC={arm.reg_read(UC_ARM_REG_PC):x}'
    code=arm.reg_read(UC_ARM_REG_R0);assert code==0,f'Core assertion failed at line {code}'
    print('PASS: ARM math, input, paths, skinning/reference normals, GPU arena fences, terrain support and bounded LOD streaming, region CRC, shared atlas, bridge and tunnel collision, culling, handles, LOD, collision, particles, clips, navigation, audio mixing, water derivatives and climate wrap/transitions; independent source audit')
    from check_bundle import check,fixture
    check(*fixture())
    from cook_project import cook
    report,_=cook(ROOT/'examples/file_game/project.json',OUT/'content')
    files={name:(OUT/'content'/name).read_bytes() for name in report['files']}
    import zlib
    project=files['project.f5p'];scene_path=None
    count=struct.unpack_from('<I',project,16)[0];offset=struct.unpack_from('<I',project,44)[0]
    gallery_id=zlib.crc32(b'scene:gallery')
    for i in range(count):
        row=project[offset+i*112:offset+(i+1)*112]
        if struct.unpack_from('<I',row)[0]==gallery_id:scene_path=row[16:].split(b'\0',1)[0].decode('ascii')
    assert scene_path
    lines=['#pragma once']
    for name,data in [('fixture_project',project),('fixture_gallery',files[scene_path])]+[('fixture_'+str(i),data) for i,data in enumerate(files.values())]:
        lines.append('static const unsigned char '+name+'[]={'+','.join(str(v) for v in data)+'};')
    lines+=['static const unsigned fixture_gallery_id='+str(gallery_id)+'u;', 'static const struct {const char *path;const void *data;unsigned bytes;} fixture_files[]={']
    for i,(name,data) in enumerate(files.items()):lines.append('{"'+name+'",fixture_'+str(i)+','+str(len(data))+'},')
    lines+=['};','static const unsigned fixture_count=sizeof fixture_files/sizeof fixture_files[0];']
    (stubs/'test-content-fixture.h').write_text('\n'.join(lines)+'\n')
    elf=OUT/'project-test.elf'
    run('arm-vita-eabi-gcc','-O2','-fno-builtin','-std=c11','-nostartfiles','-Wl,-Ttext=0x100000','-Wl,-e,test_main',
        '-Iinclude','-Isrc','-I'+str(stubs),'tests/project.c','tests/behavior.c','tests/heap.c','tests/runtime.c','src/five_content.c','src/five_behavior.c','src/five_standard_behaviors.c','src/five_math.c','src/five_world.c','src/five_environment.c','src/five_animation.c','src/vita/five_project.c','-lm','-lc','-o',elf)
    arm=Uc(UC_ARCH_ARM,UC_MODE_ARM);arm.mem_map(0x100000,0x1000000);data=elf.read_bytes();ph=struct.unpack_from('<I',data,28)[0];stride,count=struct.unpack_from('<HH',data,42)
    for i in range(count):
        typ,offset,vaddr,_,filesz,memsz,_,_=struct.unpack_from('<8I',data,ph+i*stride)
        if typ==1 and memsz:arm.mem_write(vaddr,data[offset:offset+filesz])
    arm.reg_write(UC_ARM_REG_C1_C0_2,0xf<<20);arm.reg_write(UC_ARM_REG_FPEXC,0x40000000);arm.reg_write(UC_ARM_REG_SP,0x1000000);arm.reg_write(UC_ARM_REG_LR,0x10f0000)
    arm.emu_start(struct.unpack_from('<I',data,24)[0],0x10f0000,count=80000000)
    assert arm.reg_read(UC_ARM_REG_PC)==0x10f0000,'Project ARM instruction limit reached'
    assert arm.reg_read(UC_ARM_REG_R0)==0,'Project assertion line '+str(arm.reg_read(UC_ARM_REG_R0))
    print('PASS: ARM content formats, CRC, references, hierarchy, shared assets, cancellation, rollback, scoped audio and balanced lifetime')
    print('PASS: ARM actor scopes/generations, lifecycle, deferred mutation, event queue budgets, timers, cancellation, fixed-step cap and disabled hierarchy')

if __name__=='__main__':main()

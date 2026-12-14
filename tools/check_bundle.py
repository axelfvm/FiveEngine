"""Exercise the external catalog reader on ARM using procedural in-memory files."""
import hashlib,json,struct,tempfile
from pathlib import Path
from build import run,OUT

def digest(data):
    return hashlib.sha256(data).hexdigest()

def compact(obj):
    return json.dumps(obj,ensure_ascii=False,separators=(',',':')).encode()

def seal(doc):
    doc.pop('catalog_sha256',None)
    doc['catalog_sha256']=digest(compact(doc))
    return compact(doc)+b'\n'

def fixture():
    files={}
    doc=dict(format='DEMO1',publisher='pc-five-direct-1',runtime_ready=False,files={},tasks={})
    def add(task,kind,role,ext,data,**options):
        h=digest(data)
        name=f'f5_{h}.{ext}'
        files[name]=data
        doc['files'][name]=dict(size=len(data),sha256=h)
        doc['tasks'][task]=dict(kind=kind,files={role:name},sha256=h,needs={},**options)
    import zlib
    mesh=struct.pack('<4sIII',b'F5M1',1,3,3)+b''.join(
        struct.pack('<8f',x,0,z,0,1,0,x,z) for x,z in [(0,0),(1,0),(0,1)])+struct.pack('<3H',0,2,1)
    atlas=bytes([255])*256
    ranges=struct.pack('<III',288,len(mesh),zlib.crc32(mesh))*3
    ranges+=struct.pack('<III',288+len(mesh),len(atlas),zlib.crc32(atlas))+bytes(12)
    records=b''
    for key in range(3):
        head=b'F5C1'+struct.pack('<I',key)+ranges+struct.pack('<4I2f',8,0,0,0,0,1)
        records+=head+struct.pack('<I',zlib.crc32(head))
    add('ground','city','city','f5c',records+mesh+atlas,
        grid=dict(origin=[10.0,0,-22],size=2.0,columns=3,rows=1,upload=4194304))
    add('tone','wav','data','f5a',struct.pack('<4sIIIh',b'F5A1',1,1,1,-42))
    add('pool','water','data','bin',struct.pack('<5f3I',0,1,0,2,3,2,2,0)+bytes(96))
    add('lamp','lights','data','bin',struct.pack('<12f',1,2,3,0,0,0,1,1,1,3,1,0))
    # Sloped support and a flat textured triangle, in cell-local coordinates.
    payload=bytearray()
    spans={}
    def binary(data):
        key=digest(data)
        if key not in spans:
            spans[key]=[len(payload),len(data)]
            payload.extend(data)
        return ['bytes',[key]]
    def array(dtype,shape,values):
        code='f' if dtype=='<f4' else 'I'
        return ['array',dtype,shape,binary(struct.pack('<'+code*len(values),*values))]
    def component(obj):
        footer=compact([spans,obj])
        return bytes(payload)+footer+struct.pack('<Q4s',len(footer),b'F5X1')
    empty=['tuple',[]]
    face=['record','Face',[1,0,0,7,'',empty,empty,empty]]
    page=['record','Page',[['bytes',[]],array('<f4',[3,3],[0,3,2,2,5,2,0,3,0]),
        array('<u4',[1,3],[0,1,2]),['tuple',[face]],array('<u4',[1],[0])]]
    support=['map',[[0,page]]]
    add('sample','collision','component','f5x',component(support))
    header=[0]*32
    header[:6]=[0x20534444,124,4111,2,2,8]
    header[19:28]=[32,65,0,32,0xff0000,0xff00,255,0xff000000,4096]
    dds=binary(struct.pack('<32I',*header)+bytes([30,20,10,255])*4)
    key=dds[1][0]
    binding=['record','Binding',['DiffuseSampler','color','tile',empty,key]]
    mat=['record','Material',['surface','default','default.sps',0,255,['tuple',[binding]],empty,'',empty]]
    channels=['map',[
        ['Position',array('<f4',[1,3,3],[0,3,2,2,3,2,0,3,0])],
        ['Normal',array('<f4',[1,3,3],[0,1,0]*3)],
        ['TexCoord0',array('<f4',[1,3,2],[0,0,1,0,0,1])]]]
    tiers=[]
    for tier in range(3):
        packet=['record','Packet',[0,tier,0,mat,channels]]
        tiers.append([['tuple',[tier,0,'surface']],['list',[packet]]])
    textures=['map',[[key,['map',[['dds',dds]]]]]]
    # A second cell has two packets and HD only. The last cell is collision-only.
    hd=tiers[0][1][1][0]
    extra=[[['tuple',[0,0,'surface']],['list',[hd,hd]]]]
    cells=['map',[[0,['map',tiers]],[5,['map',extra]]]]
    prepared=['record','Prepared',[cells,['map',[[0,page],[5,page],[9,page]]],textures,empty]]
    add('tiles','scene','component','f5x',component(prepared))
    # Store each mip separately so the reader must skip unselected ranges.
    for code in (1,3,5):
        header[2]=0xa1007
        header[3:5]=[4,4]
        header[7]=3
        header[20:27]=[4,int.from_bytes(f'DXT{code}'.encode(),'little'),0,0,0,0,0]
        alpha={1:b'',3:b'\xff'*8,5:b'\xff'+bytes(7)}[code]
        blocks=[alpha+struct.pack('<HHI',color,0,0) for color in (0xf800,0x7e0,31)]
        head=struct.pack('<32I',*header)
        parts=[binary(part)[1][0] for part in [head,*blocks]]
        address=digest(head+b''.join(blocks))
        binding[2][-1]=address
        step=len(blocks[0])
        levels=[['record','Level',[4>>i,4>>i,128+i*step,128+(i+1)*step]] for i in range(3)]
        textures=['map',[[address,['map',[['dds',['bytes',parts]],['levels',['list',levels]]]]]]]
        scene=['record','Prepared',[['map',[[0,['map',tiers]]]],support,textures,empty]]
        add('mip'+str(code),'scene','component','f5x',component(scene))
    doc['tasks']['sample']['needs']['ground']=doc['tasks']['ground']['sha256']
    return seal(doc),files

def check(raw,files,source_dir=None):
    from unicorn import Uc,UC_ARCH_ARM,UC_MODE_ARM,UC_HOOK_INTR
    from unicorn.arm_const import (UC_ARM_REG_SP,UC_ARM_REG_LR,UC_ARM_REG_PC,UC_ARM_REG_R0,
        UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_R3,UC_ARM_REG_C1_C0_2,UC_ARM_REG_FPEXC)
    OUT.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=OUT) as tmp:
        elf=Path(tmp)/'bundle.elf'
        run('arm-vita-eabi-gcc','-O2','-fno-builtin','-std=c11','-nostartfiles',
            '-Wl,-Ttext=0x100000','-Wl,-e,probe','-Iinclude','-Isrc','tests/bundle.c','tests/runtime.c',
            '-ffunction-sections','-Wl,--gc-sections','src/five_city.c','src/five_content.c',
            'src/five_world.c','src/five_math.c','src/five_bundle.c','src/five_mipmap.c','src/five_environment.c','-lm','-lc','-o',elf)
        data=elf.read_bytes()
    arm=Uc(UC_ARCH_ARM,UC_MODE_ARM)
    arm.mem_map(0x100000,0x1000000)
    ph=struct.unpack_from('<I',data,28)[0]
    stride,count=struct.unpack_from('<HH',data,42)
    for i in range(count):
        typ,offset,vaddr,_,filesz,memsz,_,_=struct.unpack_from('<8I',data,ph+i*stride)
        if typ==1 and memsz:arm.mem_write(vaddr,data[offset:offset+filesz])
    arm.reg_write(UC_ARM_REG_C1_C0_2,0xf<<20)
    arm.reg_write(UC_ARM_REG_FPEXC,0x40000000)
    doc=json.loads(raw)
    arm.mem_write(0x700000,doc['format'].encode()+b'\0')
    reads=[]
    def read_at(cpu,interrupt,user):
        assert interrupt==2
        offset,dst,size=[cpu.reg_read(reg) for reg in (UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2)]
        stream.seek(offset)
        block=stream.read(size)
        reads.append((offset,size))
        cpu.mem_write(dst,block)
        cpu.reg_write(UC_ARM_REG_R0,len(block))
    arm.hook_add(UC_HOOK_INTR,read_at)
    def probe(manifest,task='',role='',blob=b'',disk=False):
        assert len(manifest)<0x100000 and len(blob)<0x600000
        arm.mem_write(0x800000,manifest)
        if task:arm.mem_write(0x900000,struct.pack('<64s64sI',task.encode(),role.encode(),0xffffffff if disk else len(blob))+blob)
        for reg,value in [(UC_ARM_REG_SP,0x1000000),(UC_ARM_REG_LR,0x10f0000),
                          (UC_ARM_REG_R0,0x800000),(UC_ARM_REG_R1,len(manifest)),
                          (UC_ARM_REG_R2,0x700000),(UC_ARM_REG_R3,0x900000 if task else 0)]:
            arm.reg_write(reg,value)
        arm.emu_start(struct.unpack_from('<I',data,24)[0],0x10f0000,count=80000000)
        assert arm.reg_read(UC_ARM_REG_PC)==0x10f0000,'ARM instruction limit'
        assert arm.reg_read(UC_ARM_REG_R0)==0,(task,role,'tests/bundle.c',arm.reg_read(UC_ARM_REG_R0))
    for task,item in doc['tasks'].items():
        for role,name in item['files'].items():
            if item['kind']=='scene':
                import io
                with ((Path(source_dir)/name).open('rb') if source_dir else io.BytesIO(files[name])) as stream:
                    probe(raw,task,role,disk=True)
                assert reads[0]==(len(files[name])-12,12)
                assert sum(reads[1])==reads[0][0]
                assert all(0<n<len(files[name]) and off+n<=reads[1][0] for off,n in reads[2:])
                print('PASS: indexed scene, footer+trailer',reads[1][1]+12,'bytes,',
                      len(reads)-2,'range requests including cancel and corruption, largest',max(n for _,n in reads[2:]))
                if task in ('mip1','mip3','mip5'):
                    directory,root=json.loads(files[name][reads[1][0]:-12])
                    keys=root[2][2][1][0][1][1][0][1][1]
                    assert all(reads.count(tuple(directory[k]))==1 for k in keys[1:])
                reads.clear()
            probe(raw,task,role,files[name])
    # Re-seal malformed components so semantic checks, not the outer hash, reject them.
    for kind,task,old,new in [('collision','invalid_shape',b'"<u4",[1,3]',b'"<u4",[2,3]'),
                              ('scene','invalid_shader',b'"Material",["surface"',b'"Material",["unknown"')]:
        entry=next(e for e in doc['tasks'].values() if e['kind']==kind)
        blob=files[entry['files']['component']]
        assert old in blob and len(old)==len(new)
        blob=blob.replace(old,new,1)
        h=digest(blob)
        name=f'f5_{h}.f5x'
        bad=dict(format=doc['format'],publisher=doc['publisher'],runtime_ready=False,
                 files={name:dict(size=len(blob),sha256=h)},
                 tasks={task:dict(kind=kind,sha256=h,needs={},files={'component':name})})
        probe(seal(bad),task,'component',blob)
    probe(raw[:-4])
    probe(raw.replace(b'"publisher"',b'"publisheR"',1))
    bad=json.loads(raw)
    first=next(iter(bad['files']))
    bad['files']['../invalid']=bad['files'].pop(first)
    probe(seal(bad))
    bad=json.loads(raw)
    next(iter(bad['tasks'].values()))['needs']={'absent':'0'*64}
    probe(seal(bad))
    start=raw.index(b'"catalog_sha256":"')+len(b'"catalog_sha256":"')
    probe(raw[:start]+(b'1' if raw[start]==48 else b'0')+raw[start+1:])
    print('PASS: ARM external catalog, preview gating, triangle support, opaque surfaces, cell streaming and rollback,',len(doc['tasks']),'tasks,',len(files),'files')

if __name__=='__main__':check(*fixture())

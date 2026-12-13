"""Procedural district with an opaque shared atlas and three detail levels."""
from hashlib import sha256
import json,random,struct,io
from PIL import Image
from array import array

def generate(out):
    data=bytearray()
    spans={}
    def binary(raw):
        key=sha256(raw).hexdigest()
        if key not in spans:
            spans[key]=[len(data),len(raw)]
            data.extend(raw)
        return ['bytes',[key]]
    def channel(v,width):
        return ['array','<f4',[len(v)//(3*width),3,width],binary(v.tobytes())]
    def compact(v):
        return json.dumps(v,separators=(',',':')).encode()
    colors=['303942','bcb9ab','ebd481','699265','c78258','d6c7a8','97b0bd','b9a58d',
            'e1ded0','587785','8d5b47','c7a07f','d4cfbe','6c767e','3d6352','d9b156']
    buildings=[]
    header=[0]*32
    header[:8]=[0x20534444,124,0xa1007,256,256,32768,0,3]
    header[19:28]=[32,4,int.from_bytes(b'DXT1','little'),0,0,0,0,0,0x401008]
    dds=struct.pack('<32I',*header)
    levels=[]
    for size in (256,128,64):
        tile=size//4
        raw=bytearray()
        for y in range(size):
            for x in range(size):
                k=y//tile*4+x//tile
                rgb=bytes.fromhex(colors[k])
                u,v=x%tile*64//tile,y%tile*64//tile
                if 4<=k<12 and 4<=u<60 and 3<=v<60 and u%8<6 and v%8<5:
                    rgb=bytes([46+v//3,76+v//2,99+v//2]) if (u//8+3*(v//8)+k)%9 else bytes.fromhex('f1c57e')
                raw.extend(rgb);raw.append(255)
        encoded=io.BytesIO()
        Image.frombytes('RGBA',(size,size),bytes(raw)).convert('RGB').save(encoded,format='DDS',pixel_format='DXT1')
        raw=encoded.getvalue()[128:]
        assert len(raw)==size*size//2
        levels.append(['record','Level',[size,size,len(dds),len(dds)+len(raw)]])
        dds+=raw
    address=sha256(dds).hexdigest()
    chunks=[binary(dds[k:k+262144])[1][0] for k in range(0,len(dds),262144)]
    textures=['map',[[address,['map',[['dds',['bytes',chunks]],['levels',['list',levels]]]]]]]
    empty=['tuple',[]]
    binding=['record','Binding',['DiffuseSampler','color','district',empty,address]]
    mat=['record','Material',['surface','default','default.sps',0,255,['tuple',[binding]],empty,'',empty]]
    def packet(seed,tier):
        rng=random.Random(seed)
        xyz,norm,uv=(array('f') for _ in range(3))
        def quad(a,b,c,d,n,t):
            u,v=t%4*.25+.009,t//4*.25+.009
            for point,du,dv in ((a,0,1),(b,1,1),(c,1,0),(a,0,1),(c,1,0),(d,0,0)):
                xyz.extend(point);norm.extend(n);uv.extend((u+.232*du,v+.232*dv))
        def top(x,z,w,d,y,t):
            quad((x,y,z+d),(x+w,y,z+d),(x+w,y,z),(x,y,z),(0,1,0),t)
        def box(x,z,w,d,b,h,t,roof):
            top(x,z,w,d,h,roof)
            corners=[(x,z+d),(x+w,z+d),(x+w,z),(x,z)]
            for i,n in enumerate([(0,0,1),(1,0,0),(0,0,-1),(-1,0,0)]):
                a,c=corners[i],corners[(i+1)%4]
                quad((a[0],b,a[1]),(c[0],b,c[1]),(c[0],h,c[1]),(a[0],h,a[1]),n,t)
        top(0,0,400,400,0,0)
        for row in range(5):
            for col in range(5):
                x,z=80*col,80*row
                h=rng.randrange(18,102)
                t=rng.randrange(4,12)
                w,d=rng.randrange(34,52),rng.randrange(34,52)
                if tier==0:buildings.append((seed%13*400+x+15,seed//13*400+z+15,w,d,h))
                if tier<2:
                    top(x+9,z+9,62,62,.12,1)
                    top(x+12,z+12,56,56,.18,3)
                box(x+15,z+15,w,d,0,h,t,12 if t%2 else 13)
                if tier==0:
                    box(x+21,z+22,14,17,h,h+4,13,12)
                    box(x+14,z+14,w+2,d+2,0,5,9,12)
                    for j in range(4):
                        top(x+5+j*20,z+1,10,.65,.05,2)
                        top(x+1,z+5+j*20,.65,10,.05,2)
                    for dx,dz in [(12,12),(65,65),(12,65)]:
                        box(x+dx,z+dz,1,1,0,5,10,10)
                        box(x+dx-2,z+dz-2,5,5,4,10,14,3)
        if len(xyz)//3>9216:raise ValueError('District vertex budget exceeded')
        channels=['map',[['Position',channel(xyz,3)],['Normal',channel(norm,3)],['TexCoord0',channel(uv,2)]]]
        return ['record','Packet',[seed,tier,tier,mat,channels]]
    face=['record','Face',[1,0,0,7,'',empty,empty,empty]]
    page=['record','Page',[['bytes',[]],['array','<f4',[4,3],binary(struct.pack('<12f',0,0,0,400,0,0,400,0,400,0,0,400))],
        ['array','<u4',[2,3],binary(struct.pack('<6I',0,2,1,0,3,2))],['tuple',[face]],['array','<u4',[2],binary(bytes(8))]]]
    cells=[];support=[]
    for key in range(13*7):
        tiers=[[['tuple',[i,0,'surface']],['list',[packet(key,i)]]] for i in range(3)]
        cells.append([key,['map',tiers]]);support.append([key,page])
    obj=['record','Prepared',[['map',cells],['map',support],textures,empty]]
    footer=compact([spans,obj])
    data.extend(footer);data.extend(struct.pack('<Q4s',len(footer),b'F5X1'))
    digest=sha256(data).hexdigest()
    name=f'f5_{digest}.f5x'
    doc=dict(format='DEMO1',publisher='pc-five-direct-1',runtime_ready=False,
             files={name:dict(size=len(data),sha256=digest)},
             tasks=dict(city=dict(kind='scene',needs={},files=dict(component=name),sha256=digest)))
    doc['catalog_sha256']=sha256(compact(doc)).hexdigest()
    print('District',name,len(data),'index',len(footer),flush=True)
    files={name:out/name,'manifest.json':out/'manifest.json'}
    for key,raw in [(name,data),('manifest.json',compact(doc)+b'\n')]:
        path=files[key]
        if path.exists() and path.read_bytes()!=raw:raise FileExistsError(path)
        if not path.exists():path.write_bytes(raw)
    (out/'district_buildings.h').write_text('static const unsigned short buildings[][5]={'+
        ','.join('{%d,%d,%d,%d,%d}'%b for b in buildings)+'};\n')
    return files


def receive(out,stream):
    """Accept only a bounded synthetic district. The asset stays outside the package."""
    info=json.loads(stream.readline(65536))
    size=info['size']
    if (info['format']!='DEMO1' or info['synthetic'] is not True or type(size)!=int
            or not 12<size<=32*1024*1024 or info['report']['ok'] is not True):
        raise ValueError('Invalid demo header')
    raw=stream.read(size)
    digest=sha256(raw).hexdigest()
    if len(raw)!=size or digest!=info['sha256'] or raw[-4:]!=b'F5X1' or stream.read(1):
        raise ValueError('Invalid demo payload')
    n=int.from_bytes(raw[-12:-4],'little')
    if not 0<n<=min(size-12,4*1024*1024):
        raise ValueError('Invalid footer size')
    def tokens(v):
        if isinstance(v,dict):return 1+len(v)+sum(map(tokens,v.values()))
        if isinstance(v,list):return 1+sum(map(tokens,v))
        return 1
    count=tokens(json.loads(raw[-12-n:-12]))
    if count>600000:raise ValueError('Demo token limit')
    name=f'f5_{digest}.f5x'
    doc=dict(format='DEMO1',publisher='pc-five-direct-1',runtime_ready=False,
             files={name:dict(size=size,sha256=digest)},
             tasks=dict(city=dict(kind='scene',needs={},files=dict(component=name),sha256=digest)))
    compact=lambda v:json.dumps(v,separators=(',',':')).encode()
    doc['catalog_sha256']=sha256(compact(doc)).hexdigest()
    header=('static const unsigned short buildings[1][5]={{0}};\n'
            f'#define DISTRICT_TOKENS {count}\n#define DISTRICT_FOOTER {n}\n')
    if 'layers' in info:
        meta=info['layers']
        length=meta['bytes']
        if (type(length)!=int or not 4<length<=min(size-n-12,4194304) or raw[:4]!=b'LAB1'
                or sha256(raw[:length]).hexdigest()!=meta['sha256']
                or json.loads(raw[-12-n:-12])[0].get(meta['sha256'])!=[0,length]):
            raise ValueError('Invalid synthetic layers')
        header+=f'#define DISTRICT_LAYERS {length}\n'
    dynamic='placement_sha256' in info
    if dynamic:
        key=info['placement_sha256']
        if ('layers' not in info or json.loads(raw[-12-n:-12])[0].get(key)!=[length,91*1024]
                or sha256(raw[length:length+91*1024]).hexdigest()!=key):
            raise ValueError('Unexpected placement pages')
        header+='#define DISTRICT_DYNAMIC 1\n'
    files={name:raw,'manifest.json':compact(doc)+b'\n','district_buildings.h':header.encode()}
    for key,value in files.items():
        path=out/key
        if path.is_symlink() or (path.exists() and path.read_bytes()!=value):
            raise FileExistsError(path)
    for key,value in files.items():
        if not (out/key).exists():(out/key).write_bytes(value)
    info.update(index_bytes=n,tokens=count)
    (out/('district-dynamic-input.json' if dynamic else 'district-suite-input.json' if 'layers' in info else 'district-converter-input.json')).write_text(json.dumps(info,indent=2))
    return {'manifest.json':out/'manifest.json'}

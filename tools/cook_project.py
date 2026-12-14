"""Compile an authored JSON project into bounded, versioned Vita content files."""
from pathlib import Path
import argparse,hashlib,json,math,struct,wave,zlib
from import_obj import convert,convert_text
ROOT=Path(__file__).resolve().parents[1]

def ident(text):
    value=zlib.crc32(text.encode('utf-8'))
    if not value:raise ValueError('Reserved zero identifier: '+text)
    return value

def numbers(value,n,label):
    if not isinstance(value,list) or len(value)!=n or any(isinstance(x,bool) or not isinstance(x,(int,float)) or not math.isfinite(x) or abs(x)>1e6 for x in value):raise ValueError('Invalid '+label)
    return [float(x) for x in value]

def scalar(value,label,minimum=None,maximum=None):
    x=numbers([value],1,label)[0]
    if minimum is not None and x<minimum or maximum is not None and x>maximum:raise ValueError('Out of range: '+label)
    return x

def integer(value,label,minimum,maximum):
    if isinstance(value,bool) or not isinstance(value,int) or not minimum<=value<=maximum:raise ValueError('Invalid '+label)
    return value

def name(value,label):
    if not isinstance(value,str) or not value or len(value)>80 or any(c in value for c in '/\\:\0'):raise ValueError('Invalid '+label)
    return value

def fields(value,allowed,label):
    if not isinstance(value,dict):raise ValueError('Expected object: '+label)
    extra=set(value)-set(allowed.split())
    if extra:raise ValueError('Unknown '+label+' fields: '+', '.join(sorted(extra)))

def flag(value,label):
    if not isinstance(value,bool):raise ValueError('Expected boolean: '+label)
    return int(value)

def load_json(path):
    def unique(pairs):
        out={}
        for k,v in pairs:
            if k in out:raise ValueError('Duplicate JSON key: '+k)
            out[k]=v
        return out
    value=json.loads(path.read_text(encoding='utf-8'),object_pairs_hook=unique)
    if not isinstance(value,dict):raise ValueError('Expected JSON object: '+str(path))
    return value

def affine(node):
    if 'matrix' in node:
        m=numbers(node['matrix'],16,'matrix')
    else:
        p=numbers(node.get('position',[0,0,0]),3,'position');s=numbers(node.get('scale',[1,1,1]),3,'scale');r=numbers(node.get('rotation',[0,0,0]),3,'rotation radians')
        if any(abs(x)<1e-6 for x in s):raise ValueError('Singular scale')
        x,y,z=r;cx,sx,cy,sy,cz,sz=math.cos(x),math.sin(x),math.cos(y),math.sin(y),math.cos(z),math.sin(z)
        # Column-major T * Rz * Ry * Rx * S.
        rows=[[cz*cy,cz*sy*sx-sz*cx,cz*sy*cx+sz*sx],[sz*cy,sz*sy*sx+cz*cx,sz*sy*cx-cz*sx],[-sy,cy*sx,cy*cx]]
        m=[rows[row][col]*s[col] if row<3 else 0 for col in range(3) for row in range(4)]+p+[1]
    det=m[0]*(m[5]*m[10]-m[9]*m[6])-m[4]*(m[1]*m[10]-m[9]*m[2])+m[8]*(m[1]*m[6]-m[5]*m[2])
    if [m[3],m[7],m[11],m[15]]!=[0,0,0,1] or abs(det)<1e-8:raise ValueError('Invalid affine transform')
    return m

def matmul(a,b):
    """Column-major 4x4 product a*b."""
    return [sum(a[k*4+r]*b[c*4+k] for k in range(4)) for c in range(4) for r in range(4)]

def bake_static(flat,behavior_nodes,sector,generated,emit_mesh):
    """Merge static nodes per (sector, material, shadow flag) on the PC.
    Vertices go to world space relative to the sector origin; normals use the
    inverse transpose. Original nodes keep hierarchy, ids and colliders but
    lose their mesh. Returns (groups, merged node count, baked node dicts)."""
    worlds=[];dynamic=set()
    for i,n in enumerate(flat):
        parent=n['parent']
        worlds.append(n['matrix'] if parent==0xffffffff else matmul(worlds[parent],n['matrix']))
        if i in behavior_nodes or (parent!=0xffffffff and parent in dynamic):dynamic.add(i)
    groups={}
    for i,n in enumerate(flat):
        if not n.get('static') or not n['mesh'] or i in dynamic or n['lod']>0:continue
        m=worlds[i];data=generated[n['mesh']['path']];nv,ni=struct.unpack_from('<II',data,8)
        vertices=list(struct.iter_unpack('<8f',data[16:16+nv*32]));indices=struct.unpack_from('<'+'H'*ni,data,16+nv*32)
        # Inverse transpose of the upper 3x3 for normals.
        a=[[m[c*4+r] for c in range(3)] for r in range(3)]
        det=a[0][0]*(a[1][1]*a[2][2]-a[1][2]*a[2][1])-a[0][1]*(a[1][0]*a[2][2]-a[1][2]*a[2][0])+a[0][2]*(a[1][0]*a[2][1]-a[1][1]*a[2][0])
        cof=[[(a[(r+1)%3][(c+1)%3]*a[(r+2)%3][(c+2)%3]-a[(r+1)%3][(c+2)%3]*a[(r+2)%3][(c+1)%3])/det for c in range(3)] for r in range(3)]
        out=[]
        for x,y,z,nx,ny,nz,u,v in vertices:
            px=m[0]*x+m[4]*y+m[8]*z+m[12];py=m[1]*x+m[5]*y+m[9]*z+m[13];pz=m[2]*x+m[6]*y+m[10]*z+m[14]
            qx=cof[0][0]*nx+cof[0][1]*ny+cof[0][2]*nz;qy=cof[1][0]*nx+cof[1][1]*ny+cof[1][2]*nz;qz=cof[2][0]*nx+cof[2][1]*ny+cof[2][2]*nz
            length=math.sqrt(qx*qx+qy*qy+qz*qz) or 1.0
            out.append([px,py,pz,qx/length,qy/length,qz/length,u,v])
        cx=(min(o[0] for o in out)+max(o[0] for o in out))/2;cz=(min(o[2] for o in out)+max(o[2] for o in out))/2
        key=(math.floor(cx/sector),math.floor(cz/sector),n['material'],n['flags']&1)
        groups.setdefault(key,[]).append((out,indices))
        n['mesh']=None;n['material']=None
    baked=[];merged=sum(len(v) for v in groups.values())
    for (gx,gz,material,shadow),parts in sorted(groups.items(),key=lambda kv:(kv[0][0],kv[0][1],kv[0][2],kv[0][3])):
        ox,oz=gx*sector,gz*sector;chunks=[[[],[]]]
        for vertices,indices in parts:
            if len(chunks[-1][0])+len(vertices)>65535 or len(chunks[-1][1])+len(indices)>65535:chunks.append([[],[]])
            base=len(chunks[-1][0]);chunks[-1][0].extend(vertices);chunks[-1][1].extend(i+base for i in indices)
        for k,(vertices,indices) in enumerate(chunks):
            local=[[v[0]-ox,v[1],v[2]-oz]+v[3:] for v in vertices]
            data=struct.pack('<4sIII',b'F5M1',1,len(local),len(indices))+b''.join(struct.pack('<8f',*v) for v in local)+struct.pack('<'+'H'*len(indices),*indices)
            label=f'{gx}_{gz}_{material}_{shadow}_{k}'
            rec=emit_mesh(label,data,[min(v[a] for v in local) for a in range(3)]+[max(v[a] for v in local) for a in range(3)])
            baked.append(dict(label=label,mesh=rec,material=material,matrix=[1,0,0,0,0,1,0,0,0,0,1,0,ox,0,oz,1],flags=shadow))
    return len(groups),merged,baked

def cook(project_file,output):
    project_file=Path(project_file).resolve();base=project_file.parent;output=Path(output).resolve()
    if not output.is_relative_to((ROOT/'build').resolve()) or output==(ROOT/'build').resolve():raise ValueError('Use a scoped output directory inside FiveEngine/build')
    project=load_json(project_file);source_hashes={project_file.name:hashlib.sha256(project_file.read_bytes()).hexdigest()}
    fields(project,'version name fps application budgets assets materials prefabs scenes default_scene','project')
    if project.get('version')!=1:raise ValueError('Unsupported project version')
    def source(relative):
        if not isinstance(relative,str) or not relative or '\\' in relative or ':' in relative or '..' in Path(relative).parts:raise ValueError('Invalid source path')
        p=(base/relative).resolve()
        if not p.is_relative_to(base) or not p.is_file():raise ValueError('Source outside project or missing: '+relative)
        source_hashes[p.relative_to(base).as_posix()]=hashlib.sha256(p.read_bytes()).hexdigest()
        return p
    budgets=project.get('budgets',{});fields(budgets,'stream_bytes mesh_bytes texture_bytes audio_bytes','budgets')
    fields(project.get('application',{}),'entry title title_id version','application')
    cpu=integer(budgets.get('stream_bytes',1048576),'stream budget',65536,128*1024*1024)
    mesh_budget=integer(budgets.get('mesh_bytes',16*1024*1024),'mesh budget',4096,128*1024*1024)
    texture_budget=integer(budgets.get('texture_bytes',16*1024*1024),'texture budget',4096,128*1024*1024)
    audio_budget=integer(budgets.get('audio_bytes',4*1024*1024),'audio budget',0,8*1024*1024)
    fps=integer(project.get('fps',60),'fps',30,60)
    if fps not in (30,60):raise ValueError('fps must be 30 or 60')
    generated={};assets={};records=[];dependencies={};ids={}
    def uid(text):
        value=ident(text)
        if value in ids and ids[value]!=text:raise ValueError('Identifier collision: '+text)
        ids[value]=text;return value
    def emit(kind,data,suffix):
        path=kind+'/'+hashlib.sha256(data).hexdigest()[:24]+suffix
        generated[path]=data;return path
    def packed_path(path):
        raw=path.encode('ascii')
        if len(raw)>=96:raise ValueError('Cooked path too long')
        return raw+b'\0'*(96-len(raw))
    prepared={};mesh_groups={};mesh_defaults={}
    for key,entry in sorted(project.get('assets',{}).items()):
        name(key,'asset name');fields(entry,'type source materials','asset');p=source(entry['source']);text=None
        if entry['type']=='mesh' and p.suffix.lower()=='.obj':
            text=p.read_text(encoding='utf-8');tag='default';used=set()
            for line in text.splitlines():
                row=line.partition('#')[0].split()
                if row and row[0]=='usemtl':tag=name(' '.join(row[1:]),'OBJ material')
                if row and row[0]=='f':used.add(tag)
            bindings=entry.get('materials',{})
            if not isinstance(bindings,dict):raise ValueError('Material bindings must be an object')
            if len(used)>1:
                mesh_groups[key]=[]
                for part in sorted(used):
                    tag='default';lines=[]
                    for line in text.splitlines():
                        row=line.partition('#')[0].split()
                        if row and row[0]=='usemtl':tag=' '.join(row[1:])
                        if not row or row[0]!='f' or tag==part:lines.append(line)
                    part_key=key+'#'+part
                    if part_key in prepared or part_key in project['assets']:raise ValueError('Mesh part name collision')
                    prepared[part_key]=(entry,'\n'.join(lines));mesh_groups[key].append(dict(name=part,mesh=part_key,material=bindings.get(part)))
                continue
            if used:mesh_defaults[key]=bindings.get(next(iter(used)))
        elif 'materials' in entry:raise ValueError('Material bindings require an OBJ mesh')
        prepared[key]=(entry,text)
    for key,(entry,obj_text) in sorted(prepared.items()):
        name(key,'asset name');p=source(entry['source']);kind=entry['type'];width=height=0;bounds=None
        if kind=='mesh':
            data=convert_text(obj_text) if obj_text is not None else p.read_bytes()
            if len(data)<16:raise ValueError('Truncated mesh')
            magic,version,nv,ni=struct.unpack_from('<4sIII',data)
            if magic!=b'F5M1' or version!=1 or not 1<=nv<=65535 or not 1<=ni<=65535 or ni%3 or len(data)!=16+nv*32+ni*2:raise ValueError('Invalid F5M1')
            vertices=list(struct.iter_unpack('<8f',data[16:16+nv*32]))
            if not all(math.isfinite(x) for v in vertices for x in v) or max(struct.unpack_from('<'+'H'*ni,data,16+nv*32))>=nv:raise ValueError('Invalid mesh vertex/index')
            bounds=[min(v[k] for v in vertices) for k in range(3)]+[max(v[k] for v in vertices) for k in range(3)]
            cost=(nv*32+ni*2+4095)&~4095;typ=1;suffix='.f5m'
        elif kind=='texture':
            data=p.read_bytes()
            if data[:8]!=b'\x89PNG\r\n\x1a\n':raise ValueError('Texture must be PNG')
            at=8;ended=False
            while at<=len(data)-12:
                n=struct.unpack_from('>I',data,at)[0]
                if n>len(data)-at-12 or zlib.crc32(data[at+4:at+8+n])!=struct.unpack_from('>I',data,at+8+n)[0]:raise ValueError('Invalid PNG chunk')
                if at==8:
                    if data[12:16]!=b'IHDR' or n!=13:raise ValueError('Missing PNG header')
                    width,height=struct.unpack_from('>II',data,16)
                if data[at+4:at+8]==b'IEND':ended=n==0 and at+12==len(data);break
                at+=n+12
            if not ended or not 1<=width<=4096 or not 1<=height<=4096:raise ValueError('Invalid PNG dimensions/trailer')
            cost=(((width+7)&~7)*height*4+4095)&~4095;typ=2;suffix='.png'
        elif kind=='sound':
            with wave.open(str(p),'rb') as wav:
                if wav.getcomptype()!='NONE' or wav.getsampwidth()!=2 or wav.getframerate()!=48000 or wav.getnchannels() not in (1,2):raise ValueError('Use PCM16 WAV at 48kHz')
                frames,channels=wav.getnframes(),wav.getnchannels();pcm=wav.readframes(frames)
            if not 1<=frames<=48000*120 or len(pcm)!=frames*channels*2:raise ValueError('Invalid PCM size')
            data=struct.pack('<4sIII',b'F5A1',1,frames,channels)+pcm;cost=len(pcm);typ=3;suffix='.f5a'
        else:raise ValueError('Unsupported asset type: '+str(kind))
        if len(data)>cpu or cost>{1:mesh_budget,2:texture_budget,3:audio_budget}[typ]:raise ValueError('Asset exceeds project budget: '+key)
        asset_id=uid('asset:'+key);path=emit('assets',data,suffix)
        # Identical payloads share a single canonical asset record/id.
        canonical=next((a for a in assets.values() if a['path']==path and a['type']==typ),None)
        rec=dict(id=asset_id,type=typ,path=path,bytes=len(data),crc=zlib.crc32(data),cost=cost,width=width,height=height,bounds=bounds,alias_of=(canonical.get('alias_of') or canonical['id']) if canonical else 0)
        assets[key]=rec;records.append(rec)
    if len(records)>128:raise ValueError('Asset table exceeds 128')
    def asset_ref(key,kind):
        if key not in assets or assets[key]['type']!=kind:raise ValueError('Missing/wrong asset dependency: '+str(key))
        return assets[key]
    mats=project.get('materials',{});prefabs={k:load_json(source(v)) for k,v in project.get('prefabs',{}).items()}
    scene_records=[]
    for scene_name,scene_path in sorted(project.get('scenes',{}).items()):
        name(scene_name,'scene name');scene=load_json(source(scene_path));flat=[];bindings=[];used_materials=set();used_assets=set()
        fields(scene,'camera environment lights nodes audio static_batch','scene');behavior_nodes=set()
        def visit(original,parent,parent_path,stack=()):
            fields(original,'id prefab position rotation scale matrix mesh material children no_shadow lod_distance collider behaviors static','node')
            node=dict(original);node_name=name(node.get('id'),'node id');prefab=node.get('prefab')
            if prefab:
                if prefab not in prefabs or prefab in stack or len(stack)>=16:raise ValueError('Unknown/cyclic prefab: '+str(prefab))
                template=dict(prefabs[prefab]);template.update({k:v for k,v in node.items() if k not in ('prefab','children','behaviors')})
                template['children']=prefabs[prefab].get('children',[])+node.get('children',[])
                template['behaviors']=prefabs[prefab].get('behaviors',[])+node.get('behaviors',[])
                return visit(template,parent,parent_path,stack+(prefab,))
            if node.get('mesh') in mesh_groups:
                group=dict(node);group.pop('mesh');override=group.pop('material',None)
                if group.get('collider') is True:
                    bounds=[assets[p['mesh']]['bounds'] for p in mesh_groups[node['mesh']]]
                    group['collider']={'min':[min(b[k] for b in bounds) for k in range(3)],'max':[max(b[k+3] for b in bounds) for k in range(3)]}
                children=[]
                for part in mesh_groups[node['mesh']]:
                    children.append(dict(id=part['name'],mesh=part['mesh'],material=override or part['material'],no_shadow=node.get('no_shadow',False),lod_distance=node.get('lod_distance',0)))
                group['children']=children+node.get('children',[])
                return visit(group,parent,parent_path,stack)
            path=parent_path+'/'+node_name if parent_path else node_name
            node_id=uid('node:'+scene_name+':'+path)
            if any(n['id']==node_id for n in flat):raise ValueError('Duplicate node path: '+path)
            if len(flat)>=256:raise ValueError('Scene exceeds 256 nodes')
            mesh=asset_ref(node['mesh'],1) if 'mesh' in node else None;material=node.get('material',mesh_defaults.get(node.get('mesh')))
            if mesh and material not in mats:raise ValueError('Missing material: '+str(material))
            if not mesh and material is not None:raise ValueError('Group cannot reference a material')
            if mesh:used_assets.add(mesh['id']);used_materials.add(material)
            collider=node.get('collider',False)
            if collider is True:
                if not mesh:raise ValueError('Group collider requires explicit bounds')
                collision=mesh['bounds']
            elif collider is False:collision=[0]*6
            else:
                fields(collider,'min max','collider');collision=numbers(collider['min'],3,'collider min')+numbers(collider['max'],3,'collider max')
                if any(collision[k]>collision[k+3] for k in range(3)):raise ValueError('Inverted collider bounds')
            index=len(flat);flat.append(dict(path=path,id=node_id,parent=parent,mesh=mesh,material=material,matrix=affine(node),bounds=collision,flags=flag(node.get('no_shadow',False),'no_shadow')+(2 if collider is not False else 0),lod=scalar(node.get('lod_distance',0),'LOD distance',0),static=flag(node.get('static',False),'static')))
            for b in node.get('behaviors',[]):
                fields(b,'type params events enabled','behavior');kind=name(b.get('type'),'behavior type');params=b.get('params',[])
                if not isinstance(params,list) or len(params)>8:raise ValueError('Behavior expects up to eight float parameters')
                params=numbers(params,len(params),'behavior params');events=b.get('events',[])
                if not isinstance(events,list) or len(events)>4 or any(not isinstance(e,str) or not e for e in events) or len(set(events))!=len(events):raise ValueError('Invalid behavior event filters')
                event_ids=[0xffffffff if e=='*' else uid('event:'+e) for e in events]
                expected={'rotate':3,'oscillate':6,'event_gate':0,'timer_emit':2}
                if kind in expected and len(params)!=expected[kind]:raise ValueError('Invalid parameters for builtin '+kind)
                if kind=='oscillate' and (sum(x*x for x in params[:3])<1e-8 or params[3]<0):raise ValueError('Invalid oscillation')
                if kind=='timer_emit' and (not events or events[0]=='*' or params[0]<0 or params[0]>86400 or not .001<=params[1]<=86400):raise ValueError('Invalid timer')
                if len(bindings)>=256:raise ValueError('Scene exceeds 256 behaviors')
                behavior_nodes.add(index)
                bindings.append(struct.pack('<4I8f4I',index,uid('behavior:'+kind),flag(b.get('enabled',True),'behavior enabled'),len(params),*(params+[0]*(8-len(params))),*(event_ids+[0]*(4-len(event_ids)))))
            if len(stack)>16:raise ValueError('Hierarchy too deep')
            for child in node.get('children',[]):visit(child,index,path,stack)
        for node in scene.get('nodes',[]):visit(node,0xffffffff,'')
        batch_info=None
        if 'static_batch' in scene:
            settings_batch=scene['static_batch'];fields(settings_batch,'sector','static_batch')
            sector=scalar(settings_batch.get('sector',128),'static batch sector',1,100000)
            def emit_mesh(label,data,bounds):
                key='baked:'+scene_name+':'+label;path=emit('assets',data,'.f5m');cost=(len(data)-16+4095)&~4095
                if cost>mesh_budget or len(data)>cpu:raise ValueError('Baked sector mesh exceeds budget: '+key)
                rec=dict(id=uid('asset:'+key),type=1,path=path,bytes=len(data),crc=zlib.crc32(data),cost=cost,width=0,height=0,bounds=bounds,alias_of=0)
                assets[key]=rec;records.append(rec);return rec
            groups,merged,baked=bake_static(flat,behavior_nodes,sector,generated,emit_mesh)
            for b in baked:
                path='__static/'+b['label']
                if len(flat)>=256:raise ValueError('Scene exceeds 256 nodes after static batching')
                flat.append(dict(path=path,id=uid('node:'+scene_name+':'+path),parent=0xffffffff,mesh=b['mesh'],material=b['material'],matrix=b['matrix'],bounds=[0]*6,flags=b['flags'],lod=0,static=1))
            # Source meshes no longer drawn by this scene leave its resident set.
            used_assets={n['mesh']['id'] for n in flat if n['mesh']}
            batch_info=dict(sector=sector,groups=groups,merged_nodes=merged,baked_nodes=len(baked))
        material_data=[]
        for key in sorted(used_materials):
            name(key,'material name');m=mats[key];fields(m,'texture tint emission alpha_cutoff transparent double_sided','material');texture=asset_ref(m['texture'],2) if m.get('texture') else None
            if texture:used_assets.add(texture['id'])
            tint=numbers(m.get('tint',[1,1,1,1]),4,'material tint')
            if min(tint)<0:raise ValueError('Negative tint')
            emission=scalar(m.get('emission',0),'emission',0);cutoff=scalar(m.get('alpha_cutoff',0),'alpha cutoff',0,1)
            flags=flag(m.get('transparent',False),'transparent')+2*flag(m.get('double_sided',False),'double_sided')
            material_data.append(struct.pack('<4I6f6I',uid('material:'+key),texture['id'] if texture else 0,flags,0,*tint,emission,cutoff,*([0]*6)))
        if len(material_data)>64:raise ValueError('Scene exceeds 64 materials')
        node_data=[]
        for n in flat:
            node_data.append(struct.pack('<8I23fI6f2I',n['id'],n['parent'],n['mesh']['id'] if n['mesh'] else 0,uid('material:'+n['material']) if n['material'] else 0,n['flags'],0,0,0,*n['matrix'],*(n['mesh']['bounds'] if n['mesh'] else [0]*6),n['lod'],0,*n['bounds'],0,0))
        camera=scene.get('camera',{});fields(camera,'eye target up fov near far','camera');eye=numbers(camera.get('eye',[0,2,5]),3,'camera eye');target=numbers(camera.get('target',[0,0,0]),3,'camera target');up=numbers(camera.get('up',[0,1,0]),3,'camera up')
        delta=[target[k]-eye[k] for k in range(3)];cross=[delta[1]*up[2]-delta[2]*up[1],delta[2]*up[0]-delta[0]*up[2],delta[0]*up[1]-delta[1]*up[0]]
        if sum(x*x for x in cross)<1e-8:raise ValueError('Degenerate camera')
        near=scalar(camera.get('near',.1),'camera near',.0001);far=scalar(camera.get('far',100),'camera far',near+.0001)
        camera_values=eye+target+up+[scalar(camera.get('fov',1.0472),'fov',.0001,3.14158),near,far]
        env=scene.get('environment',{});fields(env,'hour direction ambient color fog fog_density wind_x wind_z rain temperature exposure_bias','environment');direction=numbers(env.get('direction',[.4,.8,.5]),3,'sun direction');ambient=numbers(env.get('ambient',[.2,.2,.2]),3,'ambient');sun=numbers(env.get('color',[1,.9,.8]),3,'sun RGB');fog=numbers(env.get('fog',[.2,.3,.4]),3,'fog')
        if sum(x*x for x in direction)<1e-8 or min(ambient+sun)<0 or min(fog)<0 or max(fog)>1:raise ValueError('Invalid environment colors/direction')
        climate=[scalar(env.get('hour',12),'hour',0,23.999999)]+direction+ambient+sun+fog+[scalar(env.get('fog_density',0),'fog density',0,10),scalar(env.get('wind_x',0),'wind x'),scalar(env.get('wind_z',0),'wind z'),scalar(env.get('rain',0),'rain',0,1),scalar(env.get('temperature',20),'temperature'),scalar(env.get('exposure_bias',0),'exposure bias',-16,16)]
        lights=scene.get('lights',[])
        if len(lights)>4:raise ValueError('Scene exceeds four lights')
        light_values=[]
        for light in lights:
            fields(light,'position direction color radius intensity cone_cos','light')
            color=numbers(light.get('color',[1,1,1]),3,'light color')
            if min(color)<0:raise ValueError('Negative light color')
            light_values+=numbers(light['position'],3,'light position')+numbers(light.get('direction',[0,0,0]),3,'light direction')+color+[scalar(light.get('radius',5),'light radius',.0001),scalar(light.get('intensity',1),'light intensity',0),scalar(light.get('cone_cos',0),'light cone',-1,.999999)]
        light_values += [0]*(48-len(light_values))
        settings=struct.pack('<79fI',*(camera_values+climate+light_values),len(lights))
        audio=[]
        for a in scene.get('audio',[]):
            fields(a,'asset autoplay loop gain pan','audio');sound=asset_ref(a['asset'],3);used_assets.add(sound['id']);flags=flag(a.get('autoplay',False),'autoplay')+2*flag(a.get('loop',False),'loop')
            audio.append(struct.pack('<IIff4I',sound['id'],flags,scalar(a.get('gain',1),'gain',0,4),scalar(a.get('pan',0),'pan',-1,1),0,0,0,0))
        if len(audio)>32:raise ValueError('Scene exceeds 32 sound references')
        if sum(bool(struct.unpack_from('<I',a,4)[0]&1) for a in audio)>16:raise ValueError('Scene exceeds 16 autoplay voices')
        resident_assets={a['alias_of'] or a['id'] for a in records if a['id'] in used_assets}
        sums={t:sum(a['cost'] for a in records if a['id'] in resident_assets and a['type']==t) for t in (1,2,3)}
        if sums[1]>mesh_budget or sums[2]>texture_budget or sums[3]>audio_budget:raise ValueError('Scene dependency set exceeds budget: '+scene_name)
        mo=384;no=mo+64*len(material_data);ao=no+160*len(node_data);bo=ao+32*len(audio);size=bo+64*len(bindings)
        version=2 if bindings else 1
        extension=[len(bindings),bo,0,0,0,0] if bindings else [0]*6
        data=struct.pack('<4s15I',b'F5S1',version,size,len(node_data),len(material_data),len(audio),64,mo,no,ao,*extension)+settings+b''.join(material_data+node_data+audio+bindings)
        if len(data)>cpu or len(data)>65536:raise ValueError('Scene metadata exceeds budget')
        path=emit('scenes',data,'.f5s');sid=uid('scene:'+scene_name);scene_records.append(struct.pack('<4I',sid,len(data),zlib.crc32(data),0)+packed_path(path));dependencies[scene_name]=dict(id=sid,path=path,bytes=len(data),crc=zlib.crc32(data),nodes=len(flat),behaviors=len(bindings),node_ids={n['path']:n['id'] for n in flat},material_ids={m:uid('material:'+m) for m in sorted(used_materials)},materials=len(material_data),assets=sorted(used_assets),budgets=sums,static_batch=batch_info)
    if not 1<=len(scene_records)<=32 or project.get('default_scene') not in dependencies:raise ValueError('Invalid scene list/default scene')
    if len(records)>128:raise ValueError('Asset table exceeds 128 after static batching')
    asset_data=[struct.pack('<8I',a['id'],a['type'],a['bytes'],a['crc'],a['cost'],a['width'],a['height'],a['alias_of'])+packed_path(a['path']) for a in records]
    total=64+128*len(asset_data)+112*len(scene_records)
    generated['project.f5p']=struct.pack('<4s15I',b'F5P1',1,total,len(asset_data),len(scene_records),dependencies[project['default_scene']]['id'],cpu,mesh_budget,texture_budget,audio_budget,64,64+128*len(asset_data),fps,0,0,0)+b''.join(asset_data+scene_records)
    report=dict(version=1,sources=source_hashes,assets={key:{k:v for k,v in a.items() if k!='bounds'} for key,a in assets.items()},mesh_groups=mesh_groups,scenes=dependencies,files={k:hashlib.sha256(v).hexdigest() for k,v in sorted(generated.items())})
    # Validate everything before the first write; preserve old outputs on authoring errors.
    output.mkdir(parents=True,exist_ok=True)
    if (output/'cook-report.json').is_symlink():raise ValueError('Unexpected report symlink')
    previous=load_json(output/'cook-report.json') if (output/'cook-report.json').is_file() else {}
    for relative,data in generated.items():
        p=output/relative
        if not p.resolve().is_relative_to(output):raise ValueError('Output link escapes scoped directory')
        p.parent.mkdir(parents=True,exist_ok=True)
        if not p.is_file() or p.read_bytes()!=data:
            temporary=p.with_suffix(p.suffix+'.pending')
            if temporary.is_symlink():raise ValueError('Unexpected pending-file link')
            temporary.write_bytes(data);temporary.replace(p)
    for relative in previous.get('files',{}):
        p=(output/relative).resolve()
        if relative not in generated and p.is_relative_to(output) and p.is_file():p.unlink()
    (output/'cook-report.json').write_text(json.dumps(report,indent=2,ensure_ascii=False)+'\n',encoding='utf-8')
    return report,project

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('project',type=Path);p.add_argument('--output',type=Path,default=ROOT/'build/content');a=p.parse_args();report,_=cook(a.project,a.output)
    print('Cooked',len(report['assets']),'asset names,',len(report['scenes']),'scenes into',a.output)
if __name__=='__main__':main()

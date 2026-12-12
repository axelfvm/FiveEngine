"""Convert triangulated/convex OBJ polygons to the portable F5M1 format."""
import argparse,math,struct
from pathlib import Path
def convert(source):
    return convert_text(source.read_text(encoding='utf-8'))

def convert_text(text):
    positions=[];normals=[];uvs=[];vertices=[];indices=[];lookup={}
    def at(values,index):
        i=int(index);i=i-1 if i>0 else len(values)+i
        if i<0 or i>=len(values):raise ValueError('OBJ index outside source array')
        return values[i]
    for line in text.splitlines():
        row=line.partition('#')[0].split()
        if not row:continue
        tag=row[0]
        if tag in ('v','vn','vt'):
            size=2 if tag=='vt' else 3;v=tuple(map(float,row[1:1+size]))
            if len(v)!=size or not all(math.isfinite(x) for x in v):raise ValueError('Invalid OBJ coordinates')
            (positions if tag=='v' else normals if tag=='vn' else uvs).append(v)
        elif tag=='f':
            if len(row)<4:raise ValueError('Degenerate OBJ face')
            face=[]
            for item in row[1:]:
                key=tuple(item.split('/'));p=at(positions,key[0]);uv=at(uvs,key[1]) if len(key)>1 and key[1] else (0,0)
                n=at(normals,key[2]) if len(key)>2 and key[2] else None;face.append((p,uv,n))
            for j in range(1,len(face)-1):
                triangle=(face[0],face[j],face[j+1]);a,b,c=[v[0] for v in triangle]
                e=tuple(b[k]-a[k] for k in range(3));f=tuple(c[k]-a[k] for k in range(3));normal=(e[1]*f[2]-e[2]*f[1],e[2]*f[0]-e[0]*f[2],e[0]*f[1]-e[1]*f[0]);length=math.sqrt(sum(x*x for x in normal))
                if length<1e-10:raise ValueError('Degenerate triangle')
                normal=tuple(x/length for x in normal)
                for p,uv,n in triangle:
                    vertex=p+(n or normal)+(uv[0],1-uv[1])
                    if vertex not in lookup:lookup[vertex]=len(vertices);vertices.append(vertex)
                    indices.append(lookup[vertex])
    if not vertices or len(vertices)>65535 or len(indices)>65535:raise ValueError('Mesh capacity exceeded; split the source mesh')
    return struct.pack('<4sIII',b'F5M1',1,len(vertices),len(indices))+b''.join(struct.pack('<8f',*v) for v in vertices)+struct.pack('<'+'H'*len(indices),*indices)
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('source',type=Path);p.add_argument('output',type=Path);a=p.parse_args();data=convert(a.source)
    a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_bytes(data);print('F5M1:',len(data),'bytes')
if __name__=='__main__':main()

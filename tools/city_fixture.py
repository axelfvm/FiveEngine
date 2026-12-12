"""Original procedural blocks, reusable atlases and paged F5C1 directory."""
import math, random, struct, zlib
from PIL import Image, ImageDraw

def atlas(theme):
    image=Image.new("RGBA",(256,256))
    draw=ImageDraw.Draw(image)
    colors=["#b6d2d4","#e7bf89","#c17354","#85a6b3","#595f68","#bebbb1",
            "#e4dfce","#494f57","#73543b","#35795e","#68964e","#c24f34",
            "#f6cb57","#263f51","#8b9290","#faf1da"]
    schemes=["#22637d","#3c586b","#516680","#28626b"]
    for i,color in enumerate(colors):
        x,y=i%4*64,i//4*64
        draw.rectangle((x,y,x+63,y+63),fill=color)
        if i<4:
            for j in range(2,60,6):
                for k in range(3,60,8):
                    draw.rectangle((x+k,y+j,x+k+5,y+j+3),fill=schemes[theme])
                    draw.line((x+k,y+j,x+k+5,y+j),fill="#75949f")
        if i==7:
            for k in range(4,62,8):
                draw.line((x+k,y+32,x+k+3,y+32),fill="#ece6d1")
            for j in (2,61):draw.line((x+1,y+j,x+62,y+j),fill="#f9d578")
    return image.tobytes()

class Mesh:
    def __init__(self):
        self.v=bytearray()
        self.ix=bytearray()

    def face(self,points,n,col):
        base=len(self.v)//32
        x,y=col%4*64,col//4*64
        for p,(u,v) in zip(points,((2,62),(62,62),(62,2),(2,2))):
            self.v.extend(struct.pack("<8f",*p,*n,(x+u)/256,(y+v)/256))
        self.ix.extend(struct.pack("<6H",base,base+1,base+2,base,base+2,base+3))

    def top(self,x,z,y,w,d,col,rotate=False):
        q=[(x-w/2,y,z-d/2),(x+w/2,y,z-d/2),(x+w/2,y,z+d/2),(x-w/2,y,z+d/2)]
        self.face(q[1:]+q[:1] if rotate else q,(0,1,0),col)

    def box(self,x,z,y,w,d,h,col,roof=None,bottom=False):
        a,b=x-w/2,x+w/2
        c,e=z-d/2,z+d/2
        t=y+h
        for front,sign in ((c,-1),(e,1)):
            self.face([(a,y,front),(b,y,front),(b,t,front),(a,t,front)],(0,0,sign),col)
        for side,sign in ((a,-1),(b,1)):
            self.face([(side,y,c),(side,y,e),(side,t,e),(side,t,c)],(sign,0,0),col)
        self.top(x,z,t,w,d,col if roof is None else roof)
        if bottom:self.top(x,z,y,w,d,4)

    def crown(self,x,z,y,width,height,col):
        for i in range(6):
            a=i*math.pi/3
            b=a+math.pi/3
            p=lambda angle,r,up:(x+r*math.cos(angle),y+up,z+r*math.sin(angle))
            self.face([p(a,width,0),p(b,width,0),p(b,width*.27,height),p(a,width*.27,height)],
                      (math.cos(a+.52),.4,math.sin(a+.52)),col)
        self.top(x,z,y+height,width*.36,width*.36,col)

    def binary(self):
        nv,ni=len(self.v)//32,len(self.ix)//2
        assert nv<=65535 and ni<=65535
        return struct.pack("<4sIII",b"F5M1",1,nv,ni)+self.v+self.ix

def block(seed,level):
    rng=random.Random(seed)
    m=Mesh()
    boxes=[]
    def solid(x,z,y,w,d,h,col,roof=None,bottom=False):
        m.box(x,z,y,w,d,h,col,roof,bottom)
        boxes.append((x-w/2,y,z-d/2,x+w/2,y+h,z+d/2))
    # A small recessed lip under each tile edge covers raster rounding
    # between independent model transforms without overlapping the road plane.
    m.top(200,200,0,400,400,4)
    for edge in (0,400):
        m.top(edge,200,-.04,.25,400.25,4)
        m.top(200,edge,-.04,400.25,.25,4)
    for i in range(1,4):
        m.top(200,100*i,.025,400,18,7)
        m.top(100*i,200,.055,18,400,7,True)
    for x in range(50,400,100):
        for z in range(50,400,100):
            m.top(x,z,.11,80,80,5)
            for sign in (-1,1):
                bx=x+17*sign
                h=rng.choice([14,19,25,36,42,57,72,96])*(1 if seed%3 else .68)
                depth=rng.choice([32,42,52])
                color=rng.randrange(4)
                solid(bx,z,0,28,depth,h,color,6)
                if level<2:
                    m.box(bx,z,h,15,12,2,14)
                    m.box(bx,z+depth/2+.6,2,18,1.5,1,11 if sign==1 else 13)
                if not level:
                    m.box(bx,z,h+2,6,5,1.8,4)
                    m.box(bx,z+depth/2+.2,.12,5,.6,2,13)
                    m.box(bx,z-depth/2-.2,.12,5,.6,2,13)
            for sign in (-1,1):
                tx,tz=x+sign*28,z+sign*34
                if not level:
                    m.box(tx,tz,0,.95,.95,4,8)
                    m.crown(tx,tz,3,4,6,9)
                    m.crown(tx,tz,6,3.2,5,10)
                elif level==1:m.box(tx,tz,1,5,5,8,9)
                else:m.top(tx,tz,.14,8,8,9)
                boxes.append((tx-.5,0,tz-.5,tx+.5,4,tz+.5))
            if level<2:
                m.box(x+38,z+36,0,.5,.5,8,13)
                m.box(x+38,z+36,8,2,1,1,12)
                m.box(x-37,z-21,0,2,4,1.4,11)
            boxes.extend([(x+37.75,0,z+35.75,x+38.25,8,z+36.25),
                          (x-38,0,z-23,x-36,1.4,z-19)])
    # Raised longitudinal road with clear passage underneath.
    solid(200,200,9,22,400,2,14,4,True)
    m.top(200,200,11.04,21,400,7,True)
    for k in (40,140,260,360):solid(200,k,0,7,5,9,14)
    for x in (189.4,210.6):solid(x,200,11,.75,400,1.25,6)
    # Enclosed transversal tunnel through a block.
    solid(100,200,6,54,30,2,14,6,True)
    for z in (187,213):solid(100,z,0,54,4,6,5)
    solid(100,200,8,45,26,18,seed%4,6)
    assert len(boxes)<=128
    return m.binary(),b"".join(struct.pack("<6f",*b) for b in boxes)

def generate(path):
    if path.is_symlink():raise ValueError("Unexpected fixture link")
    with path.open("wb") as f:
        def write(data):
            record=(f.tell(),len(data),zlib.crc32(data))
            f.write(data)
            return record
        f.seek(96*64*64)
        atlases=[write(atlas(i)) for i in range(4)]
        variants=[]
        for seed in range(12):
            meshes=[]
            for level in range(3):
                mesh,boxes=block(seed,level)
                meshes.extend(write(mesh))
            variants.append((meshes,write(boxes)))
        f.seek(0)
        for key in range(64*64):
            x,z=key%64,key//64
            meshes,boxes=variants[(x*5+z*7)%12]
            head=struct.pack("<4sI19I2f",b"F5C1",key,*meshes,*atlases[(x//4)%4],*boxes,256,33,32,32,0,105)
            f.write(head+struct.pack("<I",zlib.crc32(head)))
    return path

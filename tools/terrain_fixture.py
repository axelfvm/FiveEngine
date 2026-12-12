"""Small deterministic terrain library for the standalone motion test."""
from math import sin, cos, pi
import struct, zlib

def generate(path):
    if path.is_symlink():
        raise ValueError("Unexpected fixture link")
    count=16
    directory=bytearray(count*32)
    with path.open("wb") as out:
        out.write(directory)
        for variant in range(count):
            for j in range(33):
                for i in range(33):
                    h=height(i/32,j/32,variant)
                    out.write(struct.pack("<f",h))
        for variant in range(count):
            for level,n in enumerate((32,16)):
                buf=bytearray(struct.pack("<4sIII",b"F5M1",1,(n+1)**2,n*n*6))
                for j in range(n+1):
                    for i in range(n+1):
                        u,v=i/n,j/n
                        dx=height(u+.001,v,variant)-height(u-.001,v,variant)
                        dz=height(u,v+.001,variant)-height(u,v-.001,variant)
                        buf.extend(struct.pack("<8f",400*u,height(u,v,variant),400*v,-dx,.8,-dz,u,v))
                for j in range(n):
                    for i in range(n):
                        a=j*(n+1)+i
                        b=a+n+1
                        buf.extend(struct.pack("<6H",a,b,a+1,b,b+1,a+1))
                size=len(buf)
                side=2*n
                for j in range(side):
                    for i in range(side):
                        u,v=(i+.5)/side,(j+.5)/side
                        h=height(u,v,variant)
                        shade=int(14*sin(31*u+variant)*cos(31*v)+h)
                        buf.extend(bytes((92+shade,131+shade,65+shade//2,255)))
                struct.pack_into("<4I",directory,32*variant+16*level,out.tell(),size,side,zlib.crc32(buf))
                out.write(buf)
        out.seek(0)
        out.write(directory)
    return path

def height(u,v,variant):
    return sin(pi*u)*sin(pi*v)*(15+12*sin(2*pi*u+variant)*cos(2*pi*v+variant*.35))

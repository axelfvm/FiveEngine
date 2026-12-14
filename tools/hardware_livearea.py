"""LiveArea assets and install-time checks for the hardware diagnostic."""
from pathlib import Path
from xml.etree import ElementTree
import struct

ROOT = Path(__file__).resolve().parents[1] / 'examples' / 'hardware'
LIVE = 'sce_sys/livearea/contents/'
SIZES = {
    'sce_sys/icon0.png': (128,128),
    'sce_sys/pic0.png': (960,544),
    LIVE+'bg.png': (840,500),
    LIVE+'startup.png': (280,158),
}

def assets():
    return {name: ROOT/name for name in (*SIZES, LIVE+'template.xml')}

def verify(archive, title_id, title):
    names = archive.namelist()
    if names != ['sce_sys/param.sfo','eboot.bin',*assets(),'licenses/FiveEngine.txt','licenses/libvita2d.txt','city.bin']:
        raise ValueError('Unexpected hardware package layout')
    for name in names:
        entry=archive.getinfo(name)
        expected=(0,0) if name=='sce_sys/icon0.png' else (8,2)
        if (entry.compress_type,entry.flag_bits)!=expected:
            raise ValueError('Unexpected hardware ZIP encoding: '+name)
    for name,size in SIZES.items():
        png=archive.read(name)
        if png[:8]!=b'\x89PNG\r\n\x1a\n' or struct.unpack_from('>IIBB',png,16)!=(*size,8,3):
            raise ValueError('Invalid indexed LiveArea image: '+name)
    xml=ElementTree.fromstring(archive.read(LIVE+'template.xml'))
    if xml.findtext('livearea-background/image')!='bg.png' or xml.findtext('gate/startup-image')!='startup.png':
        raise ValueError('Invalid LiveArea image references')
    sfo=archive.read('sce_sys/param.sfo')
    keys,data,count=struct.unpack_from('<III',sfo,8)
    fields={}
    for i in range(count):
        k,_,length,_,v=struct.unpack_from('<HHIII',sfo,20+16*i)
        fields[sfo[keys+k:].split(b'\0',1)[0]]=sfo[data+v:data+v+length]
    for key,value in [(b'TITLE_ID',title_id),(b'TITLE',title),(b'STITLE',title)]:
        if fields[key]!=value.encode()+b'\0':
            raise ValueError('Invalid hardware identity')

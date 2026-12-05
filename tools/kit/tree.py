import struct, sys
from img import Img
NAMES = {1:'Struct',2:'String',3:'Extension',6:'Texture',7:'Material',8:'MaterialList',0xE:'FrameList',0xF:'Geometry',0x10:'Clump',0x14:'Atomic',0x15:'TextureNative',0x16:'TexDictionary',0x1A:'GeometryList',0x50E:'BinMesh',0x116:'Skin',0x120:'MatFX',0x253F2FE:'FrameName',0x253F2F8:'2dfx',0x253F2F9:'NightCols',0x253F2FC:'SAReflMat',0x253F2F6:'SASpecMat',0x253F2F3:'Pipeline',0x253F2FD:'Breakable',0x253F2FA:'Collision', 0x11F:'Right2Parent',0x510:'NativeData', 0x253F2F2:'?'}
CONTAINERS = {3,6,7,8,0xE,0xF,0x10,0x14,0x16,0x1A,0x15}
def dump(b, o, end, depth):
    while o + 12 <= end:
        t, s, v = struct.unpack_from('<III', b, o)
        extra = ''
        if t == 2: extra = repr(b[o+12:o+12+s].split(b'\0')[0])
        if t == 0x253F2FE: extra = repr(b[o+12:o+12+s])
        print('  '*depth + f"{NAMES.get(t, hex(t))} size={s} ver={v:#x} {extra}")
        if t in CONTAINERS and s > 12:
            # struct child first
            dump(b, o+12, o+12+s, depth+1)
        o += 12 + s
img = Img(sys.argv[1])
b = img.read(sys.argv[2])
t, s, v = struct.unpack_from('<III', b, 0)
dump(b, 0, 12 + s, 0)

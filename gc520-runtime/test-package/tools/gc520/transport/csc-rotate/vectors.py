# SPDX-License-Identifier: MIT
"""Independent fixed CSC packet and joint-format fixture, CPU only."""
import hashlib,zlib
STATES=[(0x380c,8),
 (0x1208,0),(0x1218,0),(0x121c,0),(0x1220,0),(0x1224,0),(0x126c,0),(0x1278,0),(0x127c,0),(0x1280,0),
 (0x12b4,0),(0x12b8,0),(0x12bc,0),(0x12c4,0),(0x12c8,0),(0x12cc,0),(0x12d0,0),(0x12d4,0),(0x12d8,0),
 (0x1204,64),(0x120c,0x11000000),(0x1210,0),(0x1214,0x00200010),(0x1200,0),(0x1228,0),
 (0x1284,0),(0x1288,64),(0x12980,64),(0x129a0,64),(0x122c,64),(0x1230,16),(0x1234,0x2006),(0x125c,0x0030cccc),
 (0x1260,0),(0x1264,0x00200010),(0x1268,255),(0x1270,0),(0x1274,0),(0x12c0,0),(0x12e8,0xffffffff),(0x12ec,0xffffffff),
 (0x1208,32),(0x12b8,16),(0x12b4,32),(0x12bc,4),(0x12d8,0)]
WORDS=[v for reg,value in STATES for v in (0x08010000|(reg>>2),value)]+[0x20000100,0,0,0x00200010]+[0x08010001,0]*3+[0x08010e03,8]
assert len(WORDS)==104

def data():
    source=bytearray([0x5a])*4096;target=bytearray([0xa5])*4096
    seed=0x43435234
    def nxt():
        nonlocal seed
        seed=(seed^(seed<<13))&0xffffffff;seed^=seed>>17;seed=(seed^(seed<<5))&0xffffffff
        return seed&255
    for cy in range(8):
        for cx in range(16):
            source[2048+cy*64+2*cx:2050+cy*64+2*cx]=bytes((nxt(),nxt()))
            for dy in range(2):
                for dx in range(2):source[256+(2*cy+dy)*64+2*cx+dx]=nxt()
    for i,(Y,U,V)in enumerate([(81,90,240),(145,54,34),(41,240,110),(210,16,146)]):
        cx,cy=(15 if i%2 else 0),(7 if i//2 else 0)
        source[2048+cy*64+2*cx:2050+cy*64+2*cx]=bytes((U,V))
        for dy in range(2):
            for dx in range(2):source[256+(2*cy+dy)*64+2*cx+dx]=Y
    # Forward source->destination transform, independent of C inverse lookup.
    for sy in range(16):
        for sx in range(32):
            uv=2048+(sy//2)*64+2*(sx//2);c=max(16,min(235,source[256+sy*64+sx]))-16;d=max(16,min(240,source[uv]))-128;e=max(16,min(240,source[uv+1]))-128
            rgb=[max(0,min(255,(n+128)//256))for n in(298*c+410*e,298*c-101*d-209*e,298*c+519*d)]
            dx,dy=sy,31-sx;at=64+dy*64+4*dx;target[at:at+4]=bytes((*rgb[::-1],255))
    return bytes(source),bytes(target)
if __name__=='__main__':
    from pathlib import Path
    Path(__file__).with_name('golden.h').write_text('/* SPDX-License-Identifier: MIT */\n/* Independent literal golden from vectors.py. */\nstatic const uint32_t golden[]={\n'+''.join(' '+','.join('0x%08xu'%v for v in WORDS[i:i+6])+',\n'for i in range(0,len(WORDS),6))+'};\n')

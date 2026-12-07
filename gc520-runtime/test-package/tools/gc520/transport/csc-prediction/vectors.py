# SPDX-License-Identifier: MIT
"""Independent fixed CSC packet and consensus fixture, CPU only."""
import hashlib,zlib
EDGE=[(16,16),(16,240),(240,16),(240,240),(17,239),(239,17),(127,128),(128,127),(128,128),(129,128),(128,129),(64,192),(192,64),(96,160),(160,96),(128,128)]
STRESS=[(0,0),(0,255),(255,0),(255,255),(1,254),(254,1),(15,240),(240,15),(16,239),(239,16),(127,129),(129,127),(0,128),(128,0),(255,128),(128,255)]
STATES=[(0x380c,8),
 (0x1208,0),(0x1218,0),(0x121c,0),(0x1220,0),(0x1224,0),(0x126c,0),(0x1278,0),(0x127c,0),(0x1280,0),
 (0x12b4,0),(0x12b8,0),(0x12bc,0),(0x12c4,0),(0x12c8,0),(0x12cc,0),(0x12d0,0),(0x12d4,0),(0x12d8,0),
 (0x1204,64),(0x120c,0x11000000),(0x1210,0),(0x1214,0x00080020),(0x1200,0),(0x1228,0),
 (0x1284,0),(0x1288,64),(0x12980,64),(0x129a0,64),(0x122c,128),(0x1230,32),(0x1234,0x2006),(0x125c,0x0030cccc),
 (0x1260,0),(0x1264,0x00080020),(0x1268,255),(0x1270,0),(0x1274,0),(0x12c0,0),(0x12e8,0xffffffff),(0x12ec,0xffffffff),
 (0x1208,32),(0x12b8,8),(0x12b4,8),(0x12bc,0),(0x12d8,0)]
WORDS=[v for reg,value in STATES for v in (0x08010000|(reg>>2),value)]+[0x20000100,0,0,0x00080020]+[0x08010001,0]*3+[0x08010e03,8]
assert len(WORDS)==104

def data():
    source=bytearray([0x5a])*4096;target=bytearray([0xa5])*4096
    seed=0x43534337
    def nextval():
        nonlocal seed
        seed=(seed^(seed<<13))&0xffffffff;seed^=seed>>17;seed=(seed^(seed<<5))&0xffffffff
        return seed
    for cy in range(4):
        for cx in range(16):
            if cy<2:
                u,v=16+nextval()%225,16+nextval()%225
                if cy==1 and cx==0:u=v=128
            else:u,v=EDGE[cx]if cy==2 else STRESS[cx]
            source[1024+cy*64+2*cx:1026+cy*64+2*cx]=bytes((u,v))
            for dy in range(2):
                for dx in range(2):
                    code=2*dy+dx
                    yy=16+nextval()%220 if cy<2 else(16,17,234,235)[(code+cx)%4]if cy==2 else(0,1,15,16,235,236,254,255)[(code+cx*3)%8]
                    source[256+(2*cy+dy)*64+2*cx+dx]=yy
    for y in range(8):
        for x in range(32):
            c=source[256+y*64+x]-16;uv=1024+(y//2)*64+2*(x//2);d,e=source[uv]-128,source[uv+1]-128
            rgb=[max(0,min(255,(n+128)//256))for n in(298*c+410*e,298*c-101*d-209*e,298*c+519*d)]
            at=64+y*128+x*4;target[at:at+4]=bytes((*rgb[::-1],255))
    return bytes(source),bytes(target)
if __name__=='__main__':
    from pathlib import Path
    Path(__file__).with_name('golden.h').write_text('/* SPDX-License-Identifier: MIT */\n/* Independent literal golden from vectors.py. */\nstatic const uint32_t golden[]={\n'+''.join(' '+','.join('0x%08xu'%v for v in WORDS[i:i+6])+',\n'for i in range(0,len(WORDS),6))+'};\n')

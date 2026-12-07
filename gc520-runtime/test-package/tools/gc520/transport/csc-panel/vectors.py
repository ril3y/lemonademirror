# SPDX-License-Identifier: MIT
"""Independent literal packet contract and Python forward fixture, host-only."""
from pathlib import Path
import hashlib,zlib
W,H=1080,1920
SIZE=8298496
STATES=[(0x380c,8),
 (0x1208,0),(0x1218,0),(0x121c,0),(0x1220,0),(0x1224,0),(0x126c,0),(0x1278,0),(0x127c,0),(0x1280,0),
 (0x12b4,0),(0x12b8,0),(0x12bc,0),(0x12c4,0),(0x12c8,0),(0x12cc,0),(0x12d0,0),(0x12d4,0),(0x12d8,0),
 (0x1204,1088),(0x120c,0x11000000),(0x1210,0),(0x1214,(1080<<16)|1920),
 (0x1200,0),(0x1228,0),(0x1284,0),(0x1288,1088),(0x12980,1088),(0x129a0,1088),(0x122c,7680),(0x1230,1920),(0x1234,0x2006),(0x125c,0x0030cccc),
 (0x1260,0),(0x1264,(1080<<16)|1920),(0x1268,255),(0x1270,0),(0x1274,0),(0x12c0,0),
 (0x12e8,0xffffffff),(0x12ec,0xffffffff),(0x1208,1080),(0x12b8,1920),(0x12b4,1080),(0x12bc,4),(0x12d8,0)]
WORDS=[v for reg,value in STATES for v in (0x08010000|(reg>>2),value)]
for x in range(0,1920,16):
    WORDS += [0x08010484,x,0x08010485,(1080<<16)|16,0x20000100,0,x,(1080<<16)|(x+16)]+[0x08010001,0]*3
WORDS += [0x08010e03,8]
assert len(WORDS)==1774

PITCH,YOFF,UVOFF=1088,256,2093056
CORNERS=[(81,90,240),(145,54,34),(41,240,110),(210,16,146)]
def corner(cx,cy):return (int(cx!=0)+2*int(cy!=0))if cx in(0,W//2-1)and cy in(0,H//2-1)else 4
def data():
    src=bytearray([0x5a])*SIZE
    for y in range(H):
        for x in range(W):
            k=corner(x//2,y//2);src[YOFF+y*PITCH+x]=CORNERS[k][0]if k<4 else(13*x+7*y+17*(x>>3)+19*(y>>2))&255
    for cy in range(H//2):
        for cx in range(W//2):
            k=corner(cx,cy);u,v=CORNERS[k][1:]if k<4 else((29*cx+17*cy+3*(cx>>4)+11)&255,(11*cx+31*cy+5*(cy>>4)+23)&255)
            at=UVOFF+cy*PITCH+cx*2;src[at]=u;src[at+1]=v
    cytable=[298*(max(16,min(235,y))-16)for y in range(256)];dtable=[max(16,min(240,u))-128 for u in range(256)]
    dst=bytearray([0xa5])*SIZE
    for sy in range(H):
        for sx in range(W):
            uv=UVOFF+(sy//2)*PITCH+(sx//2)*2;c=cytable[src[YOFF+sy*PITCH+sx]];d,e=dtable[src[uv]],dtable[src[uv+1]]
            r=max(0,min(255,(c+410*e+128)//256));g=max(0,min(255,(c-101*d-209*e+128)//256));b=max(0,min(255,(c+519*d+128)//256))
            at=64+(W-1-sx)*H*4+sy*4;dst[at:at+4]=bytes((b,g,r,255))
    return bytes(src),bytes(dst)

if __name__=='__main__':
    p=Path(__file__).with_name('golden.h')
    p.write_text('/* SPDX-License-Identifier: MIT */\n/* Independent literal packet golden from vectors.py. */\nstatic const uint32_t golden[]={\n'+''.join(' '+','.join('0x%08xu'%v for v in WORDS[i:i+6])+',\n'for i in range(0,len(WORDS),6))+'};\n')

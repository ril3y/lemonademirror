# SPDX-License-Identifier: MIT
"""Independent literal packet contract and Python forward fixture, host-only."""
from pathlib import Path
import hashlib,zlib
W,H=1080,1920
SIZE=8298496
STATES=[(0x380c,8),
 (0x1208,0),(0x1218,0),(0x121c,0),(0x1220,0),(0x1224,0),(0x126c,0),(0x1278,0),(0x127c,0),(0x1280,0),
 (0x12b4,0),(0x12b8,0),(0x12bc,0),(0x12c4,0),(0x12c8,0),(0x12cc,0),(0x12d0,0),(0x12d4,0),(0x12d8,0),
 (0x1204,4320),(0x120c,0x06000000),(0x1210,0),(0x1214,(1080<<16)|1920),
 (0x1200,0),(0x1228,0),(0x122c,7680),(0x1230,1920),(0x1234,0x2006),(0x125c,0x0030cccc),
 (0x1260,0),(0x1264,(1080<<16)|1920),(0x1268,255),(0x1270,0),(0x1274,0),(0x12c0,0),
 (0x12e8,0xffffffff),(0x12ec,0xffffffff),(0x1208,1080),(0x12b8,1920),(0x12b4,1080),(0x12bc,4)]
WORDS=[v for reg,value in STATES for v in (0x08010000|(reg>>2),value)]
for x in range(0,1920,16):
    WORDS += [0x08010484,x,0x08010485,(1080<<16)|16,0x20000100,0,x,(1080<<16)|(x+16)]+[0x08010001,0]*3
WORDS += [0x08010e03,8]
assert len(WORDS)==1764

def data():
    src=bytearray([0x5a])*SIZE
    for y in range(H):
        for x in range(W):
            a=64+y*W*4+x*4;src[a:a+4]=bytes((x&255,y&255,(x>>8)|((y>>8)<<3),255))
    for(x,y),v in zip(((0,0),(W-1,0),(0,H-1),(W-1,H-1)),(0xff0000ff,0xff00ff00,0xffff0000,0xffffff00)):
        a=64+y*W*4+x*4;src[a:a+4]=v.to_bytes(4,'little')
    dst=bytearray([0xa5])*SIZE
    for y in range(H):
        for x in range(W):
            a=64+y*W*4+x*4;b=64+(W-1-x)*H*4+y*4;dst[b:b+4]=src[a:a+4]
    return bytes(src),bytes(dst)

if __name__=='__main__':
    p=Path(__file__).with_name('golden.h')
    p.write_text('/* SPDX-License-Identifier: MIT */\n/* Independent literal packet golden from vectors.py. */\nstatic const uint32_t golden[]={\n'+''.join(' '+','.join('0x%08xu'%v for v in WORDS[i:i+6])+',\n'for i in range(0,len(WORDS),6))+'};\n')

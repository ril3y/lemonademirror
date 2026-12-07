# SPDX-License-Identifier: MIT
"""Independent fixed CSC packet and consensus fixture, CPU only."""
import hashlib,zlib
SWEEP=[16,32,63,64,95,96,127,128,129,160,191,192,223,224,239,240]
MIXED=[(16,16),(16,240),(240,16),(240,240),(64,192),(192,64),(127,129),(129,127),(64,128),(128,64),(192,128),(128,192),(96,160),(160,96),(128,128),(128,128)]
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
    for cy in range(4):
        for cx in range(16):
            u,v=(SWEEP[cx],128)if cy==0 else(128,SWEEP[cx])if cy==1 else(128,128)if cy==2 else MIXED[cx]
            source[1024+cy*64+2*cx:1026+cy*64+2*cx]=bytes((u,v))
            ys=(32,96,160,224)if cy<2 else tuple((232 if cx==15 else 16+cx*14)+i for i in range(4))if cy==2 else(16,81,145,235)
            for dy in range(2):
                for dx in range(2):source[256+(2*cy+dy)*64+2*cx+dx]=ys[2*dy+dx]
    for y in range(8):
        for x in range(32):
            c=source[256+y*64+x]-16;uv=1024+(y//2)*64+2*(x//2);d,e=source[uv]-128,source[uv+1]-128
            rgb=[max(0,min(255,(n+128)//256))for n in(298*c+409*e,298*c-100*d-208*e,298*c+516*d)]
            at=64+y*128+x*4;target[at:at+4]=bytes((*rgb[::-1],255))
    return bytes(source),bytes(target)
if __name__=='__main__':
    from pathlib import Path
    Path(__file__).with_name('golden.h').write_text('/* SPDX-License-Identifier: MIT */\n/* Independent literal golden from vectors.py. */\nstatic const uint32_t golden[]={\n'+''.join(' '+','.join('0x%08xu'%v for v in WORDS[i:i+6])+',\n'for i in range(0,len(WORDS),6))+'};\n')

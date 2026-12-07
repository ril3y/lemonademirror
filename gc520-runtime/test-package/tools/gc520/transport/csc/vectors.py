# SPDX-License-Identifier: MIT
"""Independent fixed CSC packet and consensus fixture, CPU only."""
import hashlib,zlib
YS=[16,17,22,23,28,29,34,35,41,47,53,54,59,60,65,66,71,72,77,78,84,90,96,102,108,114,115,120,121,126,127,133,139,145,151,152,157,158,163,164,169,170,176,182,183,188,189,194,195,200,201,206,207,212,213,218,219,224,225,230,231]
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
    for y in range(8):
        for x in range(32):source[256+y*64+x]=YS[(x+5*y)%len(YS)]
    for y in range(4):
        for x in range(16):source[1024+y*64+2*x:1026+y*64+2*x]=bytes((64,192))
    for y in range(8):
        for x in range(32):
            c=source[256+y*64+x]-16;d,e=64-128,192-128
            rgb=[max(0,min(255,(n+128)//256))for n in(298*c+409*e,298*c-100*d-208*e,298*c+516*d)]
            at=64+y*128+x*4;target[at:at+4]=bytes((*rgb[::-1],255))
    return bytes(source),bytes(target)
if __name__=='__main__':
    from pathlib import Path
    Path(__file__).with_name('golden.h').write_text('/* SPDX-License-Identifier: MIT */\n/* Independent literal golden from vectors.py. */\nstatic const uint32_t golden[]={\n'+''.join(' '+','.join('0x%08xu'%v for v in WORDS[i:i+6])+',\n'for i in range(0,len(WORDS),6))+'};\n')

# SPDX-License-Identifier: MIT
"""Independent forward pixel and literal register specification, CPU data only."""
import hashlib,zlib

def vectors():
    source=bytearray([0x5a]*4096);initial=bytes([0xa5]*4096)
    for y in range(16):
        for x in range(8):
            at=64+y*32+x*4
            source[at:at+4]=bytes(((11*x+7*y)&255,(17*y+3*x)&255,(29*x+13*y)&255,255))
    for(x,y),c in zip(((0,0),(7,0),(0,15),(7,15)),(0xff0000ff,0xff00ff00,0xffff0000,0xffffff00)):
        at=64+y*32+x*4;source[at:at+4]=c.to_bytes(4,'little')
    expected=bytearray(initial);clockwise=bytearray(initial)
    for y in range(16):
        for x in range(8):
            at=64+y*32+x*4
            # Forward scatter independent of the M0 inverse CPU reference.
            out=64+(7-x)*64+y*4;expected[out:out+4]=source[at:at+4]
            out=64+x*64+(15-y)*4;clockwise[out:out+4]=source[at:at+4]
    return dict(source=bytes(source),initial=initial,expected=bytes(expected),clockwise=bytes(clockwise))

# Ordered literal register/value contract; address words remain zero for kernel
# relocations. This file never assembles/submits a device job.
STATES=[(0x380c,8),
 (0x1208,0),(0x1218,0),(0x121c,0),(0x1220,0),(0x1224,0),(0x126c,0),(0x1278,0),
 (0x127c,0),(0x1280,0),(0x12b4,0),(0x12b8,0),(0x12bc,0),(0x12c4,0),(0x12c8,0),
 (0x12cc,0),(0x12d0,0),(0x12d4,0),(0x12d8,0),
 (0x1204,32),(0x120c,0x06000000),(0x1210,0),(0x1214,0x00080010),
 (0x1200,0),(0x1228,0),(0x122c,64),(0x1230,16),(0x1234,0x2006),
 (0x125c,0x0030cccc),(0x1260,0),(0x1264,0x00080010),(0x1268,255),
 (0x1270,0),(0x1274,0),(0x12c0,0),(0x12e8,0xffffffff),(0x12ec,0xffffffff),
 (0x1208,8),(0x12b8,16),(0x12b4,8),(0x12bc,4)]
WORDS=[v for a,b in STATES for v in(0x08010000|(a>>2),b)]+[0x20000100,0,0,0x00080010]+[0x08010001,0]*3+[0x08010e03,8]
assert len(WORDS)==94
RELOCS=[dict(word_index=2*23+1,access=1,id=2,offset=64),dict(word_index=2*24+1,access=3,id=1,offset=64)]

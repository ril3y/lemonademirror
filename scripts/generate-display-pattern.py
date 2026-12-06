#!/usr/bin/env python3
"""Generate exact-pixel PNG edge rulers offline; never open a display/device."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import zlib

FONT = {
    '0': ('111','101','101','101','111'), '1': ('010','110','010','010','111'),
    '2': ('111','001','111','100','111'), '3': ('111','001','111','001','111'),
    '4': ('101','101','111','001','001'), '5': ('111','100','111','001','111'),
    '6': ('111','100','111','101','111'), '7': ('111','001','010','010','010'),
    '8': ('111','101','111','101','111'), '9': ('111','101','111','001','111'),
    'T': ('111','010','010','010','010'), 'L': ('100','100','100','100','111'),
    'R': ('110','101','110','101','101'), 'B': ('110','101','110','101','110'),
}
RINGS = {0: (255,255,255), 1: (255,0,0), 2: (0,255,0), 4: (0,100,255),
         8: (255,255,0), 16: (0,255,255), 32: (255,0,255)}


def pixels(width, height):
    data = bytearray(bytes((20,20,20)) * width * height)
    def point(x, y, color):
        if 0 <= x < width and 0 <= y < height:
            offset = (y * width + x) * 3
            data[offset:offset+3] = bytes(color)
    def text(x, y, value):
        for char in str(value):
            for row, bits in enumerate(FONT[char]):
                for col, bit in enumerate(bits):
                    if bit == '1':
                        for dy in range(2):
                            for dx in range(2): point(x+col*2+dx, y+row*2+dy, (255,255,255))
            x += 8
    for x in range(64, width-64, 64):
        for y in range(height): point(x, y, (55,55,55))
        text(x+2, 44, x)
    for y in range(64, height-64, 64):
        for x in range(width): point(x, y, (55,55,55))
        text(44, y+2, y)
    for inset, color in RINGS.items():
        for x in range(inset, width-inset):
            point(x, inset, color); point(x, height-1-inset, color)
        for y in range(inset, height-inset):
            point(inset, y, color); point(width-1-inset, y, color)
    # Separate 1px rulers at each edge's midpoint, depth labels supplied in JSON.
    for depth in range(64):
        color = (255,255,255) if depth % 2 == 0 else (0,0,0)
        for delta in range(-16, 17):
            point(width//2+delta, depth, color)
            point(width//2+delta, height-1-depth, color)
            point(depth, height//2+delta, color)
            point(width-1-depth, height//2+delta, color)
    for x,y,label in ((80,80,'TL'),(width-100,80,'TR'),
                      (width-100,height-100,'BR'),(80,height-100,'BL')):
        text(x,y,label)
    for d in range(-20,21):
        point(width//2+d,height//2,(255,255,255))
        point(width//2,height//2+d,(255,255,255))
    return data


def png(width, height):
    rgb = pixels(width,height)
    def chunk(kind, data):
        return struct.pack('>I',len(data))+kind+data+struct.pack('>I',zlib.crc32(kind+data))
    rows = b''.join(b'\0'+rgb[y*width*3:(y+1)*width*3] for y in range(height))
    return b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',width,height,8,2,0,0,0))+chunk(b'IDAT',zlib.compress(rows,9))+chunk(b'IEND',b'')


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output',type=Path,required=True)
    args=parser.parse_args()
    args.output.mkdir(parents=True,exist_ok=False)
    manifest={'scope':'offline exact-pixel rulers; no display action',
              'rings_inset_pixels':{str(k):list(v)for k,v in RINGS.items()},
              'rulers':'each edge midpoint, depth0..63, alternating1px white/black',
              'grid_pitch_pixels':64,'files':{}}
    for name,width,height in (('native-landscape',1920,1080),('portrait',1080,1920)):
        body=png(width,height); filename=name+'.png'
        (args.output/filename).write_bytes(body)
        manifest['files'][filename]={'width':width,'height':height,'sha256':hashlib.sha256(body).hexdigest()}
    (args.output/'patterns.json').write_text(json.dumps(manifest,indent=2)+'\n')
    print(json.dumps(manifest,indent=2))


if __name__=='__main__': main()

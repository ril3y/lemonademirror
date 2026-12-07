# SPDX-License-Identifier: MIT
"""Independent Python fixture construction/equations; no target execution."""
import hashlib
import json
import struct
import zlib


def fixtures():
    source = bytearray([0x5a] * 4096)
    initial = bytearray([0xa5] * 4096)
    alphas = (0, 1, 127, 128, 254, 255)
    for y in range(6):
        for x in range(8):
            a, d = alphas[(x+y) % 6], alphas[(2*x+y+2) % 6]
            offset = 64+y*32+x*4
            struct.pack_into('<I', source, offset, a << 24 | a*x//7 << 16 | a//3 << 8 | a//2)
            struct.pack_into('<I', initial, offset, d << 24 | d//4 << 16 | d//2 << 8 | d)
    output = []
    for kind in (1, 2, 3):
        target = bytearray(initial)
        for y in range(1, 5):
            for x in range(3, 6):
                offset = 64+y*32+x*4
                src_offset = 64+y*32+(x-1)*4
                if kind == 1:
                    struct.pack_into('<I', target, offset, 0xff335577)
                elif kind == 2:
                    target[offset:offset+4] = source[src_offset:src_offset+4]
                else:
                    a = source[src_offset+3]
                    for channel in range(4):
                        target[offset+channel] = min(255, source[src_offset+channel] +
                                                    (target[offset+channel]*(255-a)+127)//255)
        output.append({'case': kind,
                       'source_crc32': zlib.crc32(source),
                       'initial_crc32': zlib.crc32(initial),
                       'expected_crc32': zlib.crc32(target),
                       'source_sha256': hashlib.sha256(source).hexdigest(),
                       'initial_sha256': hashlib.sha256(initial).hexdigest(),
                       'expected_sha256': hashlib.sha256(target).hexdigest()})
    return output


if __name__ == '__main__':
    print(json.dumps({'scope': 'host fixture identities, not GPU proof', 'bo_bytes': 4096,
                      'fixtures': fixtures()}, indent=2, sort_keys=True))

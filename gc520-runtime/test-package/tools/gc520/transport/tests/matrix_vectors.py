# SPDX-License-Identifier: MIT
"""Independent host construction; portable round255, NOT a GPU prediction."""
def matrix_vectors(alpha_matrix=False):
    source=bytearray([0x5a]*4096);initial=bytearray([0xa5]*4096)
    for n in range(768):
        a=(2,64,128)[n//256]if alpha_matrix else n%256
        d=n%256 if alpha_matrix else(86,254,255)[n//256];o=64+n*4
        source[o:o+4]=bytes((a//2,a//3,a*5//7,a))
        initial[o:o+4]=bytes((d,d//2,d//4,d))
    expected=bytearray(initial)
    for n in range(768):
        o=64+n*4;inverse=255-source[o+3]
        for c in range(4):expected[o+c]=min(255,source[o+c]+(initial[o+c]*inverse+127)//255)
    return {'source':bytes(source),'initial':bytes(initial),'expected':bytes(expected)}

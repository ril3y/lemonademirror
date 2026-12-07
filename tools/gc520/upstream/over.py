# SPDX-License-Identifier: MIT
"""Integer CPU model of the measured GC520 0x5341 OVER rule; no GPU I/O.

AR24 on the measured little-endian host is byte ordered B, G, R, A.
This is a test oracle for that measured state, not a generic graphics API rule.
"""


def over_bgra(source, destination):
    """Return the modeled source-over pixel at global opacity 255.

    Inputs must be four 8-bit premultiplied channels. Output channels remain
    independent: do not clamp RGB to the modeled alpha. Such a clamp would
    erase an as-yet-unmeasured prediction of the rule.
    """
    for pixel in (source, destination):
        if len(pixel) != 4 or any(type(x) is not int or not 0 <= x <= 255 for x in pixel):
            raise ValueError("Expected four integer channels in [0,255]")
        if any(x > pixel[3] for x in pixel[:3]):
            raise ValueError("Expected premultiplied input")
    source_alpha = source[3] + (source[3] >> 7)
    destination_alpha = destination[3] + (destination[3] >> 7)
    inverse = 256 - source_alpha
    rgb = tuple(min(255, source[c] + ((destination[c] * inverse) >> 8)) for c in range(3))
    q = source_alpha + ((destination_alpha * inverse) >> 8)
    alpha = min(255, q - int(q >= 128))
    return rgb + (alpha,)

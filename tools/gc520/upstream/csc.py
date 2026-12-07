# SPDX-License-Identifier: MIT
"""Measured GC520 0x5341 NV12 601-state integer model; CPU only.

This does not replace a generic BT.601 reference or any driver oracle.
Coefficient, clamp and rounding behavior are scoped to the recorded state.
"""


def measured_601_bgra(y, u, v):
    """Convert one 8-bit YUV triplet using the empirically validated model."""
    if any(type(value) is not int or not 0 <= value <= 255 for value in (y, u, v)):
        raise ValueError("Expected integer Y, U and V in [0,255]")
    c = min(235, max(16, y)) - 16
    d = min(240, max(16, u)) - 128
    e = min(240, max(16, v)) - 128
    clip = lambda value: min(255, max(0, (value + 128) >> 8))
    return (clip(298 * c + 519 * d),
            clip(298 * c - 101 * d - 209 * e),
            clip(298 * c + 410 * e), 255)

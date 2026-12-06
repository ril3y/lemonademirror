#!/usr/bin/env python3
"""Normalize generated generic metadata only; never accept a raw device."""
import argparse
from datetime import datetime, timezone
import os
from pathlib import Path
import stat
import struct


def shadow_dates(root, epoch):
    for name in ('shadow', 'shadow-'):
        path = root / 'etc' / name
        if not path.exists():
            continue
        if path.is_symlink() or not path.is_file():
            raise ValueError('shadow metadata must be a regular image file')
        lines = []
        for line in path.read_text().splitlines():
            fields = line.split(':')
            if len(fields) != 9:
                raise ValueError('malformed image shadow metadata')
            if fields[2].isdigit():
                fields[2] = str(epoch // 86400)
            lines.append(':'.join(fields))
        path.write_text('\n'.join(lines) + '\n')


def fat16_dates(path, epoch):
    """Normalize FAT16 root entry dates, preserving slots, clusters and contents."""
    stamp = datetime.fromtimestamp(epoch, timezone.utc)
    if not 1980 <= stamp.year <= 2107:
        raise ValueError('epoch outside FAT date range')
    date = ((stamp.year - 1980) << 9) | (stamp.month << 5) | stamp.day
    time = (stamp.hour << 11) | (stamp.minute << 5) | (stamp.second // 2)
    fd = os.open(path, os.O_RDWR | os.O_NOFOLLOW)
    try:
        info = os.fstat(fd)
        if not stat.S_ISREG(info.st_mode):
            raise ValueError('FAT input must be a regular image file')
        bpb = os.pread(fd, 512, 0)
        if len(bpb) != 512 or bpb[510:512] != b'\x55\xaa':
            raise ValueError('invalid FAT boot sector')
        sector = struct.unpack_from('<H', bpb, 11)[0]
        reserved = struct.unpack_from('<H', bpb, 14)[0]
        count = bpb[16]
        entries = struct.unpack_from('<H', bpb, 17)[0]
        fat_sectors = struct.unpack_from('<H', bpb, 22)[0]
        offset = (reserved + count * fat_sectors) * sector
        length = entries * 32
        if sector != 512 or not reserved or not count or not fat_sectors or not entries or length > 1024**2 or offset + length > info.st_size:
            raise ValueError('unsupported/unbounded FAT16 root directory')
        data = bytearray(os.pread(fd, length, offset))
        if len(data) != length:
            raise ValueError('short FAT root read')
        for pos in range(0, length, 32):
            if data[pos] == 0:
                break
            if data[pos] == 0xe5 or data[pos + 11] == 0x0f:
                continue
            if data[pos + 11] & 0x10:
                raise ValueError('generic boot root unexpectedly contains a directory')
            data[pos + 13] = 0
            struct.pack_into('<HHH', data, pos + 14, time, date, date)
            struct.pack_into('<HH', data, pos + 22, time, date)
        if os.pwrite(fd, data, offset) != len(data):
            raise ValueError('short FAT timestamp write')
        os.fsync(fd)
    finally:
        os.close(fd)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', type=Path)
    parser.add_argument('--boot-image', type=Path)
    parser.add_argument('--epoch', type=int, required=True)
    args = parser.parse_args()
    if args.root:
        shadow_dates(args.root, args.epoch)
    if args.boot_image:
        fat16_dates(args.boot_image, args.epoch)


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, struct.error) as error:
        raise SystemExit('REFUSED: ' + str(error))

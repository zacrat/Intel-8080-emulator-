#!/usr/bin/env python3
"""Build an 8" SSSD (IBM 3740) CP/M 2.2 disk image and copy files onto it.

usage: mkdisk.py OUTPUT.DSK FILE [FILE ...]

Geometry matches the DPB in BIOS.c: 77 tracks x 26 sectors x 128 bytes, 2 system
tracks, 1K blocks, 64 directory entries, skew-6 sector translation.
"""
import os
import sys

TRACKS, SPT, SECSIZE = 77, 26, 128
OFF = 2                      # reserved system tracks
BLOCK = 1024
DSM = 242                    # highest block number
DIR_ENTRIES = 64
XLT = [1, 7, 13, 19, 25, 5, 11, 17, 23, 3, 9, 15, 21,
       2, 8, 14, 20, 26, 6, 12, 18, 24, 4, 10, 16, 22]


def sector_offset(logical):
    """File offset of the Nth logical sector after the system tracks."""
    track = OFF + logical // SPT
    physical = XLT[logical % SPT]
    return (track * SPT + physical - 1) * SECSIZE


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    out, files = sys.argv[1], sys.argv[2:]

    image = bytearray([0xE5] * (TRACKS * SPT * SECSIZE))

    def write_block(n, data):
        data = data.ljust(BLOCK, b"\x1a")
        for i in range(BLOCK // SECSIZE):
            off = sector_offset(n * (BLOCK // SECSIZE) + i)
            image[off:off + SECSIZE] = data[i * SECSIZE:(i + 1) * SECSIZE]

    entries = []
    next_block = 2           # blocks 0 and 1 hold the directory (AL0 = 0xC0)
    for path in files:
        name, _, ext = os.path.basename(path).upper().partition(".")
        if len(name) > 8 or len(ext) > 3:
            sys.exit(f"{path}: name must fit 8.3")
        with open(path, "rb") as f:
            data = f.read()
        data = data.ljust(-(-len(data) // SECSIZE) * SECSIZE, b"\x1a")
        nblocks = max(1, -(-len(data) // BLOCK))
        if next_block + nblocks > DSM + 1:
            sys.exit(f"{path}: disk full")

        blocks = list(range(next_block, next_block + nblocks))
        for i, b in enumerate(blocks):
            write_block(b, data[i * BLOCK:(i + 1) * BLOCK])
        next_block += nblocks

        # one directory entry (extent) covers 16 blocks / 128 records
        for ex, start in enumerate(range(0, nblocks, 16)):
            chunk = blocks[start:start + 16]
            records = min(128, (len(data) - start * BLOCK) // SECSIZE)
            entry = bytearray(32)
            entry[0] = 0
            entry[1:9] = name.ljust(8).encode("ascii")
            entry[9:12] = ext.ljust(3).encode("ascii")
            entry[12] = ex
            entry[15] = records
            entry[16:16 + len(chunk)] = bytes(chunk)
            entries.append(bytes(entry))

    if len(entries) > DIR_ENTRIES:
        sys.exit("directory full")
    directory = b"".join(entries).ljust(DIR_ENTRIES * 32, b"\xe5")
    write_block(0, directory[:BLOCK])
    write_block(1, directory[BLOCK:])

    with open(out, "wb") as f:
        f.write(image)
    print(f"wrote {out}: {len(files)} files, {next_block - 2} of {DSM - 1} data blocks used")


main()

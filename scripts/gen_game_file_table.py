#!/usr/bin/env python3
"""Prints the table of src/dt_game_files.cpp from a folder the game was unpacked to: gen_game_file_table.py <folder>

The game's own data files under media/x360 (not the songs): name, size, checksum of the first 64 bytes, checksum of all.
"""
import os
import sys


def checksum(data):
    h = len(data)
    for i in range(0, len(data), 8):
        h = ((h ^ int.from_bytes(data[i:i + 8], "little")) * 0x9E3779B97F4A7C15) & 0xFFFFFFFFFFFFFFFF
        h ^= h >> 32
    return h


def main():
    top = os.path.join(sys.argv[1], "media", "x360")
    for folder, _, names in sorted(os.walk(top)):
        for name in sorted(names):
            if name.lower().endswith(".adx"):
                continue
            path = os.path.join(folder, name)
            with open(path, "rb") as f:
                data = f.read()
            rel = os.path.relpath(path, sys.argv[1]).replace(os.sep, "/")
            print('    {"%s", %d, 0x%016Xull, 0x%016Xull},' % (rel, len(data), checksum(data[:64]), checksum(data)))


main()

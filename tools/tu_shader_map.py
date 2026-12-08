#!/usr/bin/env python3
"""tasm-nx (2026-12-09): the title update's program carries the disc's 245 shaders compiled again. Their microcode and
everything else is the same; only the compile time in the container differs (bytes 36..39), which changes the hash the
renderer knows a shader by. This writes the table from the update's hash to the disc's, so that the shader cache, the
pipeline list and the variant cache made for the disc's program stay valid.

  python tools/renut_shader_dump.py --image <disc image> --out out/tu/shaders_disc
  python tools/renut_shader_dump.py --image <update image> --out out/tu/shaders
  python tools/tu_shader_map.py out/tu/shaders_disc out/tu/shaders app/src/renut_engine/gpu/render/tu2_shader_hashes.inc
"""
import os
import sys


def load(folder):
    out = {}
    for f in sorted(os.listdir(folder)):
        data = open(os.path.join(folder, f), "rb").read()
        key = (f[:2], data[:36] + data[40:])
        if key in out:
            sys.exit(f"two shaders with the same contents: {f}")
        out[key] = int(f[3:19], 16)
    return out


disc, update = load(sys.argv[1]), load(sys.argv[2])
if disc.keys() != update.keys():
    sys.exit(f"{len(update.keys() - disc.keys())} shaders of the update have no equal on the disc")
rows = sorted((update[k], disc[k]) for k in update)
with open(sys.argv[3], "w", newline="\n") as f:
    f.write("// Made by tools/tu_shader_map.py: {title update 2's hash, the disc's hash}, sorted.\n")
    for a, b in rows:
        f.write(f"{{0x{a:016X}ull, 0x{b:016X}ull}},\n")
print(len(rows), "shaders")

"""Read fitting references from the user's supported ROM; never changes it."""

import hashlib, struct
from pathlib import Path
import numpy as np

ROM_SHA1 = "bbb6666f5014a473747ee4145f036d9fb25d7348"
MAP = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 14, 15, 0, 11, 12, 13]
PARENTS = [-1, 0, 1, 2, 0, 4, 5, 0, 7, 8, 7, 10, 11, 7, 13, 14]
NAMES = [
    "root",
    "thigh.R",
    "shin.R",
    "foot.R",
    "thigh.L",
    "shin.L",
    "foot.L",
    "torso",
    "neck",
    "head",
    "upper_arm.R",
    "forearm.R",
    "weapon_socket",
    "upper_arm.L",
    "forearm.L",
    "hand.L",
]
PARTS = {
    1: 0xDC20,
    2: 0xDDD8,
    3: 0xDEC8,
    4: 0xE098,
    5: 0xE210,
    6: 0xE2E8,
    7: 0xE688,
    8: 0xE868,
    10: 0xF388,
    11: 0xF588,
    13: 0xEF18,
    14: 0xF058,
    15: 0xF190,
}


def load(path):
    r = Path(path).read_bytes()
    if hashlib.sha1(r).hexdigest() != ROM_SHA1:
        raise ValueError("Requires the supported USA NBHE ROM (see README).")
    bind = [np.zeros(3)]
    for j in range(1, 16):
        addr = 0x186498 + (MAP[j] - 1) * 16 if MAP[j] else 0x3C6E0 + (j - 1) * 16
        bind.append(np.array(struct.unpack_from(">hhh", r, addr), dtype=float))
    # The fitting rig uses the native captive pivots. The borrowed ship head
    # is positioned independently at the coordinate of its source-study adapter.
    world = [np.zeros(3)]
    for i in range(1, 16):
        world.append(world[PARENTS[i]] + bind[i])
    tris = []

    def walk(base, off, joint, shift=(0, 0, 0)):
        cache = {}
        col = (250, 176, 115, 255)
        texture = False
        for p in range(off, off + 8192, 8):
            a, b = struct.unpack_from(">II", r, base + p)
            op = a >> 24
            if op == 0xB8:
                break
            if op == 0xFA:
                col = tuple((b >> s) & 255 for s in [24, 16, 8, 0])
            if op == 0xBB:
                texture = bool(a & 1)
            if op == 4:
                n = (a >> 10) & 63
                start = (a >> 17) & 127
                for k in range(n):
                    pos = struct.unpack_from(">hhh", r, base + (b & 0xFFFFFF) + 16 * k)
                    uv = struct.unpack_from(
                        ">hh", r, base + (b & 0xFFFFFF) + 16 * k + 8
                    )
                    cache[start + k] = (
                        np.array(pos, dtype=float) + shift + world[joint],
                        uv,
                    )
            if op in (0xB1, 0xBF):
                for word in [a & 0xFFFFFF, b] if op == 0xB1 else [b]:
                    ids = [((word >> s) & 255) // 2 for s in [16, 8, 0]]
                    v = [cache[k][0].tolist() for k in ids]
                    mat = (
                        "face"
                        if texture
                        else (
                            "hair"
                            if col[0] in (162, 232) and col[2] == 255
                            else "band"
                            if col == (0, 22, 124, 255)
                            else "red"
                            if col == (255, 0, 0, 255)
                            else "gold"
                            if col[0] == 255 and col[1] == 221
                            else "skin"
                        )
                    )
                    tris.append(
                        {
                            "p": v,
                            "uv": [cache[k][1] for k in ids],
                            "mat": mat,
                            "joint": joint,
                        }
                    )

    for j, off in PARTS.items():
        walk(0x8E4090, off, j)
    head_shift = np.array([4.0, 27.0, 5.0]) - bind[9]
    walk(0x791C20, 0x10120, 9, head_shift)
    walk(0x791C20, 0xFDC8, 9, head_shift + [0, -11, -15])
    return {
        "triangles": tris,
        "bind": [x.tolist() for x in bind],
        "world": [x.tolist() for x in world],
        "parents": PARENTS,
        "names": NAMES,
    }

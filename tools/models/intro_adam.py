"""Read the USA opening movie's Adam, in the playable character's bind space.

The frontend actor table (data_65570.c, actor zero) selects the root and
skeleton. Its segment 4 is the intro_models bank loaded by loader.c 127E8.
The root's matrix pushes and pops give the parentage, independent of the
gameplay hierarchy. Only the movie's permanently modelled weapon is omitted.
"""

import hashlib
import struct
from pathlib import Path


ROM_SHA1 = "bbb6666f5014a473747ee4145f036d9fb25d7348"
ACTOR = 0x65570
BANK = 0x43A340
BANK_END = 0x4EBF80
FRONTEND_VRAM_DELTA = 0x8002FB50
PLAYABLE_BIND = 0x3C6E0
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
# The movie uses direct RGBA16 16x16 maps, including three orange finishes.
TILES = {
    0x0400E3A0: "gold",
    0x0400E5A0: "suit",
    0x0400E7A0: "gold",
    0x0400E9A0: "gold",
    0x0400EBA0: "visor",
    0x0400EDA0: "prop",
}
FLATS = {
    0xFF8B5E: "skin",
    0x000A11: "dark",
    0xFFD100: "gold",
    0xFF3D00: "gold",
    0xB12B00: "gold",
    0x1A1A1A: "prop",
    0x555555: "prop",
    0xFF0000: "prop",
}


def address(pointer):
    if pointer >> 24 != 4 or (pointer & 0xFFFFFF) >= BANK_END - BANK:
        raise ValueError(f"Invalid movie bank pointer {pointer:#010x}")
    return BANK + (pointer & 0xFFFFFF)


def commands(rom, pointer):
    for index in range(address(pointer), BANK_END, 8):
        high, low = struct.unpack_from(">II", rom, index)
        if high >> 24 == 0xB8:
            return
        yield high, low
    raise ValueError(f"Unterminated movie display list {pointer:#010x}")


def read_part(rom, display_list, joint, world):
    vertices = {}
    texture_enabled = False
    texture = None
    color = 0xFFFFFF
    for high, low in commands(rom, display_list):
        op = high >> 24
        if op == 0xFD:
            texture = low
        elif op == 0xBB:
            texture_enabled = bool(high & 1)
        elif op == 0xFA:
            color = low >> 8
        elif op == 0x04:
            start, count = (high >> 17) & 127, (high >> 10) & 63
            for i in range(count):
                offset = address(low) + 16 * i
                x, y, z, _, u, v, nx, ny, nz, _ = struct.unpack_from(
                    ">hhhHhhbbbB", rom, offset
                )
                vertices[start + i] = (
                    [x + world[0], y + world[1], z + world[2]],
                    [u, v],
                    [nx, ny, nz],
                )
        elif op in (0xBF, 0xB1):
            material = TILES[texture] if texture_enabled else FLATS[color]
            for word in [high & 0xFFFFFF, low] if op == 0xB1 else [low]:
                indices = [((word >> shift) & 255) // 2 for shift in (16, 8, 0)]
                points, uv, normals = zip(*(vertices[k] for k in indices))
                yield {
                    "p": list(points),
                    "uv": list(uv),
                    "n": list(normals),
                    "joint": joint,
                    "mat": material,
                    "tile": texture if texture_enabled else None,
                    "color": color,
                    "display_list": display_list,
                }
        elif op not in (0xE7, 0xE8, 0xE6, 0xFC, 0xF5, 0xF3, 0xF2, 0xB6, 0xB7):
            raise ValueError(
                f"Unexpected opcode {op:#x} in movie mesh {display_list:#x}"
            )


def load(path):
    """Return body triangles in N64 units, absolute bind positions and local joint offsets."""
    rom = Path(path).read_bytes()
    if hashlib.sha1(rom).hexdigest() != ROM_SHA1:
        raise ValueError(
            "Adam extraction requires the supported USA Body Harvest ROM (NBHE)."
        )
    root, bind_vram = struct.unpack_from(">II", rom, ACTOR)
    bind_address = bind_vram - FRONTEND_VRAM_DELTA
    count = rom[ACTOR + 0x19]
    if count != len(NAMES) or root != 0x04011A18:
        raise ValueError("Unexpected opening movie actor")
    size = 16 * (count - 1)
    if (
        rom[bind_address : bind_address + size]
        != rom[PLAYABLE_BIND : PLAYABLE_BIND + size]
    ):
        raise ValueError("Opening and playable Adam's joint records differ")
    bind = [[0, 0, 0]] + [
        list(struct.unpack_from(">hhh", rom, bind_address + 16 * i))
        for i in range(count - 1)
    ]
    stack = [0]
    parents, world, parts = [-1], [[0, 0, 0]], {}
    for high, low in commands(rom, root):
        if high == 0x01040040 and low >> 24 == 7 and not (low & 63):
            joint = (low & 0xFFFFFF) // 64 + 1
            if joint != len(parents):
                raise ValueError("Unexpected movie joint order")
            parent = stack[-1]
            parents.append(parent)
            world.append([v + d for v, d in zip(world[parent], bind[joint])])
            stack.append(joint)
        elif high == 0xBD000000:
            stack.pop()
        elif high == 0x06000000:
            parts[stack[-1]] = low
        else:
            raise ValueError(f"Unexpected opening movie root command {high:#010x}")
    if stack != [0] or list(parts) != list(range(count)):
        raise ValueError("Incomplete movie joint traversal")
    triangles = [
        t
        for joint, dl in parts.items()
        for t in read_part(rom, dl, joint, world[joint])
    ]
    # Joint 12 begins with the orange glove. Its subsequent five vertex loads
    # form the permanently attached movie gun (grey flats and the weapon map).
    prop = [t for t in triangles if t["mat"] == "prop"]
    if len(prop) != 32 or any(t["joint"] != 12 for t in prop):
        raise ValueError("Unexpected cinematic prop geometry")
    return {
        "triangles": [t for t in triangles if t["mat"] != "prop"],
        "world": world,
        "bind": bind,
        "parents": parents,
        "names": NAMES,
        "movie_root": root,
        "movie_actor_rom": ACTOR,
        "movie_bind_rom": bind_address,
        "movie_part_lists": parts,
        "movie_prop_triangles": len(prop),
    }

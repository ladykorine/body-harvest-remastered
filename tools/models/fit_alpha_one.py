"""Fit the articulated HD uniform to the original, baked Alpha One chair pose."""

import hashlib
import struct

import numpy as np

from source_model import ROM_SHA1
from n64_fit import HEAD_DROP, SHOULDER_RISE


NAMES = (
    "pelvis",
    "right thigh",
    "right shin",
    "right boot",
    "left thigh",
    "left shin",
    "left boot",
    "torso",
    "neck",
    "head",
    "right upper arm",
    "right forearm",
    "right glove",
    "left upper arm",
    "left forearm",
    "left glove",
)


def axes(direction):
    long = direction / np.linalg.norm(direction)
    side = np.array([1.0, 0.0, 0.0])
    side -= side.dot(long) * long
    side /= np.linalg.norm(side)
    return np.array([side, long, np.cross(side, long)])


def segment(rest, posed, thickness):
    # A stretch along the limb only, with independent cross-sectional fit.
    scales = np.diag(
        [thickness, np.linalg.norm(posed) / np.linalg.norm(rest), thickness]
    )
    return axes(rest).T @ scales @ axes(posed)


def seat_bind(rom, rig):
    if hashlib.sha1(rom).hexdigest() != ROM_SHA1:
        raise ValueError("The Alpha One fit requires the supported USA ROM")
    bones = np.array(rig["world"])
    # Alpha One actor table entry at ROM 186588, skin at segment 05:012750.
    # Forearm, wrist, head, rear lock and raised boot use five moving matrices.
    rest = np.array(
        [struct.unpack_from(">hhh", rom, 0x185358 + 16 * i) for i in range(5)], float
    )
    elbow, wrist, head, _, ankle = rest
    head = head - [0.0, HEAD_DROP, 0.0]
    wrist = elbow + wrist
    # Static pivots are the centers of the N64 limb sections, measured in the
    # same chair space as the animated attachments. The raised knee and dropped
    # right boot are baked into separate red islands in the body display list.
    target = np.array(
        [
            [4, 138, -68],
            [-10, 134, -64],
            [-30, 137, 4],
            [-42, 85, 15],
            [15, 136, -63],
            [25, 178, -5],
            ankle,
            [4, 152, -75],
            [3, 199, -80],
            head,
            [-20, 197, -82],
            elbow,
            wrist,
            [28, 195, -82],
            [39, 163, -70],
            [53, 160, -39],
        ],
        float,
    )
    target[[10, 13], 1] += SHOULDER_RISE
    transforms = np.tile(np.eye(4), (16, 1, 1))
    transforms[:, 3, :3] = target
    # Original pelvis, chest front/back, shoulder width, and exposed neck.
    transforms[0, :3, :3] = np.diag([1.08, 1.16, 1.22])
    transforms[7, :3, :3] = [[1.22, 0, 0], [0, 1.01, -0.105], [0, 0.12, 1.35]]
    transforms[8, :3, :3] = segment(bones[9] - bones[8], head - target[8], 1.14)
    for j, thickness in [
        (1, 1.20),
        (2, 1.28),
        (4, 1.25),
        (5, 1.28),
        (10, 1.22),
        (11, 1.25),
        (13, 1.23),
        (14, 1.24),
    ]:
        transforms[j, :3, :3] = segment(
            bones[j + 1] - bones[j], target[j + 1] - target[j], thickness
        )
    # Toe direction and glove tips are set from the ROM boot and hand shells.
    for j, tip, destination, thickness in [
        (3, [0, -9, 20], [-48, 76, 34], 1.20),
        (6, [0, -9, 20], [41, 160, 60], 1.20),
        (12, [0, -11, -6], [-43, 157, -19], 1.25),
        (15, [0, -17, 0], [59, 156, -20], 1.23),
    ]:
        transforms[j, :3, :3] = segment(
            np.array(tip), np.array(destination) - target[j], thickness
        )
    return transforms


def adam_seat_bind(rom, rig):
    if hashlib.sha1(rom).hexdigest() != ROM_SHA1:
        raise ValueError("The Alpha One fit requires the supported USA ROM")
    bones = np.array(rig["world"])
    native = np.array(
        [struct.unpack_from(">hhh", rom, 0x185358 + 16 * i) for i in range(5)]
    )
    # The gray armrest tops are at y=152..154. The elbows sit toward the
    # back, the wrists over their front edges, and the fingers drape forward.
    # Both feet land below the console, allowing space for Adam's boot shells.
    target = np.array(
        [
            [4, 140, -65],
            [-10, 134, -63],
            [-22, 139, 1],
            [-27, 82, 6],
            [22, 134, -63],
            [32, 145, 0],
            [38, 82, 8],
            [4, 151, -65],
            [4, 201, -68],
            [4, 216, -67],
            [-22, 194, -68],
            [-44, 163, -63],
            [-47, 159, -24],
            [30, 193, -68],
            [56, 163, -62],
            [55, 159, -27],
        ],
        float,
    )
    transforms = np.tile(np.eye(4), (16, 1, 1))
    transforms[:, 3, :3] = target
    transforms[7, :3, :3] = [[1, 0, 0], [0, 1, -0.055], [0, 0.055, 1]]
    for j in (1, 2, 4, 5, 8, 10, 11, 13, 14):
        transforms[j, :3, :3] = segment(
            bones[j + 1] - bones[j], target[j + 1] - target[j], 1
        )
    for j, forward in [
        (3, [-0.10, 0, 1]),
        (6, [0.12, -0.035, 1]),
        (12, [0.055, -0.10, 1]),
        (15, [-0.075, -0.12, 1]),
    ]:
        rest_tip = np.array([0, 0, 1]) if j in (3, 6) else np.array([0, -1, 0])
        transforms[j, :3, :3] = segment(rest_tip, forward / np.linalg.norm(forward), 1)
    # The native hand matrix is relative to its forearm. Recenter each
    # animation on Adam's joint before composing, including that child offset.
    delta = np.zeros((5, 3))
    delta[[0, 1, 2, 4]] = [
        target[11],
        target[12] - target[11],
        target[9],
        target[6],
    ] - native[[0, 1, 2, 4]]
    return transforms, delta


def write_header(transforms, path, adam_delta=None):
    # Driven joints use their native attachment as origin. The runtime composes
    # these calibrations with the original NPC animation matrices each frame.
    transforms = transforms.copy()
    transforms[[6, 9, 11, 12], 3, :3] = 0
    lines = [
        "// Generated by tools/models/fit_alpha_one.py.",
        "#pragma once",
        '#include "bh/hd_models.h"',
        "namespace bh::daisy::alpha_one {",
        "inline constexpr std::array<models::Matrix,16> "
        + ("seated" if adam_delta is None else "adam_seated")
        + " = {{",
    ]
    for name, mat in zip(NAMES, transforms):
        fmt = lambda v: (
            f"{v:.7f}".rstrip("0").rstrip(".") if abs(v) > 0.00000005 else "0"
        )
        fields = [fmt(v) for v in mat.flat]
        lines.append(
            "    {"
            + ",".join(v + "f" if "." in v else v for v in fields)
            + "}, // "
            + name
        )
    lines.append("}};")
    if adam_delta is None:
        # The driven head origin comes from the ROM. Apply the drop in
        # chair space so a turning head keeps its new height throughout.
        lines.append(
            f"inline constexpr float seated_head_offset_y = {-HEAD_DROP:.1f}f;"
        )
    else:
        lines.append(
            "inline constexpr std::array<models::Vec3,5> adam_attachment_delta = {{"
        )
        lines.extend(
            "    {" + ",".join(str(int(v)) for v in row) + "}," for row in adam_delta
        )
        lines.append("}};")
    path.write_text("\n".join(lines + ["}"]) + "\n")

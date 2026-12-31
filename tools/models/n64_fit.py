"""Fit the HD costume patterns to the USA Daisy body in native bind space."""

import numpy as np


HEAD_DROP = 6.0  # Relative to the N64-proportioned HD fit, in native units.
SHOULDER_RISE = 2.0


def costume_pivots(native):
    # Body channels use the captive's original bind table. The player has an
    # additional wrist, in the middle of the captive's modelled right glove.
    world = np.array(native["world"], dtype=float)
    world[12] = [-32.0, -8.0, 17.0]
    return world


def fit_rig(native, pivots):
    # Only change the three pivots moved by the costume fitting. In particular,
    # keep the elbow and wrist anchors for the game's weapon animation.
    world = pivots.copy()
    world[9, 1] -= HEAD_DROP
    world[[10, 13], 1] += SHOULDER_RISE
    parents = native["parents"]
    bind = [world[0]] + [p - world[parents[j]] for j, p in enumerate(world[1:], 1)]
    return dict(native, world=world.tolist(), bind=np.asarray(bind).tolist())


# Dressing-pattern heights and the ROM torso sections they correspond to. The
# N64 profile carries the fullest part of the chest lower, has a tapered
# waist and a fuller back. The neck base retains its position on that torso.
# Shorten the neck downwards from its jaw end.
# old height, new height, width scale, depth scale, front/back offset
TRUNK = np.array(
    [
        [-16, -16, 0.98, 1.14, -3.0],
        [-8, -8, 0.98, 1.14, -3.0],
        [6, 7, 0.90, 1.10, -1.8],
        [24, 22, 0.86, 1.08, 1.45],
        [36, 30, 0.93, 1.02, 0.1],
        [47, 39, 1.00, 1.22, -3.3],
        [55, 51, 0.98, 1.10, -6.0],
        [64, 61, 0.86, 0.88, -6.0],
        [68, 66, 0.90, 1.02, -3.5],
        [71, 74 - HEAD_DROP, 1.00, 1.00, 0.0],
    ],
    dtype=float,
)


def torso(p):
    y = p[1]
    height, width, depth, offset = (
        np.interp(y, TRUNK[:, 0], col) for col in TRUNK[:, 1:].T
    )
    return np.array([p[0] * width, height, p[2] * depth + offset])


def limb(p, old, new, joints, widths, depths):
    # Sample corresponding points on the two bone chains at the same
    # fractional distance down the limb. Tissue keeps its radial offset.
    a, b = old[joints], new[joints]
    y = p[1]

    def along(values):
        return np.interp(y, a[:, 1], values)

    x = along(b[:, 0]) + (p[0] - along(a[:, 0])) * along(widths)
    z = along(b[:, 2]) + (p[2] - along(a[:, 2])) * along(depths)
    height = y + along(b[:, 1] - a[:, 1])
    return np.array([x, height, z])


def fit_costume(mesh, drafted, new, ship=False, gloves=None):
    old = np.asarray(drafted["world"])
    for i, coords in enumerate(mesh.v):
        p = np.asarray(coords, dtype=float)
        influences = mesh.weights[i]
        j = max(influences, key=influences.get)
        y = p[1]
        if j == 9 and len(influences) == 1:
            # The skull, bob, face and antenna translate together from the
            # pre-revision jaw height. This also keeps the hairline intact.
            fitted = p + [0.0, 3.0 - HEAD_DROP, 0.0]
        elif 1 <= j <= 6:
            chain = [3, 2, 1] if j <= 3 else [6, 5, 4]
            fitted = limb(p, old, new, chain, [1.01, 1.00, 1.00], [1.15, 1.10, 1.15])
            # The pelvis splits into joined thigh loops. Fade the limb
            # centerline into the common root at the shared crotch seam.
            t = np.clip((-y - 8) / 13, 0, 1)
            fitted = (1 - t) * torso(p) + t * fitted
        elif (
            gloves
            and i < mesh.body_vertex_count
            and (12 in influences or 15 in influences)
        ):
            # The field gloves are authored around their pivots, including
            # the wrist blend rings. Retarget their origin with the held prop.
            glove = gloves[-1 if 12 in influences else 1]
            fitted = p + glove.wrist - glove.pattern_origin
        elif j >= 10 or 10 in influences or 13 in influences or (j == 7 and y > 39):
            chain = [12, 11, 10] if p[0] < 0 else [15, 14, 13]
            arm = limb(p, old, new, chain, [1.0, 0.95, 0.95], [1.0, 1.0, 1.04])
            # Blend the garment into the narrower shoulder socket.
            inner = np.interp(y, [39, 53], [20.0, 11.0])
            t = np.clip((abs(p[0]) - inner) / (25.0 - inner), 0, 1)
            fitted = (1 - t) * torso(p) + t * arm
        else:
            fitted = torso(p)
        mesh.v[i] = fitted.tolist()
        if ship and j == 11 and y < 0:
            # Alpha One plays the original right-hand animation on a separate
            # channel. Support the palm at the wrist and let its fingers type.
            wrist = float(np.clip(-y / 8.0, 0, 1))
            mesh.weights[i] = {11: 1 - wrist, 12: wrist} if wrist < 1 else {12: 1.0}
            mesh.j[i] = max(mesh.weights[i], key=mesh.weights[i].get)


def lift_shoulders(mesh):
    # Raise the deltoid and its fitted layers together. The transition ends
    # above the bust on the inside and above the elbow on the outside.
    for i, (x, y, z) in enumerate(mesh.v):
        if abs(x) <= 9 or y <= 32 or 9 in mesh.weights[i]:
            continue
        outer = np.clip((abs(x) - 16.0) / 7.0, 0.0, 1.0)
        start, end = 54.5 - 22.5 * outer, 61.0 - 15.0 * outer
        height = np.clip((y - start) / (end - start), 0.0, 1.0)
        height *= height * (3.0 - 2.0 * height)
        span = np.clip((abs(x) - 9.0) / 7.0, 0.0, 1.0)
        mesh.v[i][1] += SHOULDER_RISE * height * span

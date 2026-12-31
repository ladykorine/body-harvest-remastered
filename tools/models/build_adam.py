#!/usr/bin/env python3
"""Build the playable Adam from the opening movie's body, recovered from a USA ROM."""

from collections import defaultdict
import math

import numpy as np
from mesh_shapes import Geometry, unit

from build_model import final_model


def cutscene_underlay(mesh, source, seated):
    """Tessellate the actual movie facets with tangent-plane interpolation.

    Use the movie's shared vertex normals on soft parts. Hard equipment keeps its
    original break lines. The visor and two facial facets get their own grids.
    """
    native = source["triangles"]
    groups = defaultdict(list)
    for face in native:
        groups[(face["joint"], face["mat"])].append(face)

    for (j, mat), faces in groups.items():
        if seated and j in (12, 15):
            continue
        if (j == 9 and mat in ("skin", "visor")) or (
            j in (8, 10, 11, 13, 14) and mat == "skin"
        ):
            continue
        target = {"gold": "armor", "suit": "suit", "skin": "skin", "dark": "suit"}[mat]
        if j in (12, 15):
            target = "glove"
        if j == 8:
            target = "gasket"
        smooth = mat in ("suit", "skin") or j in (9, 12, 15)
        divisions = (2 if j in (1, 4, 12, 15) else 3) if smooth else 1
        seed_normals = defaultdict(list)
        for face in faces:
            for point, normal in zip(face["p"], face["n"]):
                seed_normals[tuple(point)].append(unit(np.array(normal, float)))
        normals = {p: unit(np.mean(nn, axis=0)) for p, nn in seed_normals.items()}
        vertices, texcoords, triangles, index = [], [], [], {}

        def shaped(p):
            x, y, z = p
            # Fit the articulated outer plates over the cutscene breastplate
            # and greaves. The movie's wrists and all bone pivots stay in place.
            if mat == "gold" and j in (7, 10, 13) and z > 0:
                z = z * 0.77 + (max(0, 38 - y) * 0.13 if j == 7 else 0)
            if mat == "gold" and j in (2, 5) and z > 0:
                z *= 0.73
            return x, y, z

        for face_index, face in enumerate(faces):
            pts = np.array(face["p"], float)
            n = np.array([normals[tuple(p)] for p in face["p"]])
            axis = np.argmax(np.abs(np.cross(pts[1] - pts[0], pts[2] - pts[0])))
            local = {}
            for a in range(divisions + 1):
                for b in range(divisions - a + 1):
                    weights = np.array([divisions - a - b, a, b], float) / divisions
                    p = weights @ pts
                    if smooth:
                        distance = np.einsum("ij,ij->i", p - pts, n)
                        # PN-style rounding, limited to protect the native mechanical clearances.
                        correction = weights @ (n * distance[:, None])
                        p -= correction * min(
                            0.56, 3 / max(np.linalg.norm(correction), 1e-6)
                        )
                    x, y, z = shaped(p)
                    # Angular UV projection follows the tilted native limb so the
                    # padded suit and arm grain always run down its length.
                    pivot = np.asarray(source["world"][j])
                    if j in (1, 2, 4, 5, 10, 11, 13, 14):
                        end = np.asarray(source["world"][j + 1])
                        t = np.clip((y - pivot[1]) / (end[1] - pivot[1]), 0, 1)
                        pivot = pivot + (end - pivot) * t
                    du = (math.atan2(x - pivot[0], z - pivot[2]) / (2 * math.pi)) % 1
                    if target in ("skin", "suit", "glove", "gasket") or j == 9:
                        uv = (du, (101 - y) / 37 if j == 9 else -y / 65)
                    else:
                        axis1, axis2 = [k for k in range(3) if k != axis]
                        uv = (p[axis1] / 30, -p[axis2] / 30)
                    key = (
                        tuple(np.round([x, y, z], 5)),
                        axis if not smooth else 0,
                        face_index if not smooth else 0,
                    )
                    if key not in index:
                        index[key] = len(vertices)
                        vertices.append((x, y, z))
                        texcoords.append(uv)
                    local[a, b] = index[key]
            for a in range(divisions):
                for b in range(divisions - a):
                    triangles.append((local[a, b], local[a + 1, b], local[a, b + 1]))
                    if a + b + 1 < divisions:
                        triangles.append(
                            (local[a + 1, b], local[a + 1, b + 1], local[a, b + 1])
                        )
        # Duplicate vertices only on the wrap seam, to avoid interpolating from
        # the right edge across the center of a patterned suit or skin tile.
        if target in ("skin", "suit", "glove", "gasket") or j == 9:
            seam = {}
            for i, tri in enumerate(triangles):
                us = [texcoords[k][0] for k in tri]
                if max(us) - min(us) < 0.5:
                    continue
                new = []
                for k in tri:
                    if texcoords[k][0] < 0.5:
                        if k not in seam:
                            seam[k] = len(vertices)
                            vertices.append(vertices[k])
                            u, v = texcoords[k]
                            texcoords.append((u + 1, v))
                        k = seam[k]
                    new.append(k)
                triangles[i] = new
        start = len(mesh.f)
        start_vertex = len(mesh.v)
        mesh.surface(vertices, triangles, target, j, texcoords)
        if mat == "gold" and j in (10, 13):
            for k in range(start_vertex, len(mesh.v)):
                t = np.clip((abs(mesh.v[k][0]) - 16) / 43, 0, 1)
                amount = float(0.08 + 0.20 * t)
                mesh.weights[k] = {7: 1 - amount, j: amount}
        if j == 0 and mat == "gold":
            for i in range(start, len(mesh.f)):
                if np.mean([mesh.v[k][2] for k in mesh.f[i]]) < 9:
                    mesh.m[i] = "suit"


def arm_surface(mesh, source, upper, lower, hand):
    """Retopologize the movie's bare arms through measured horizontal slices."""
    native = [
        np.array(t["p"], float)
        for t in source["triangles"]
        if t["joint"] in (upper, lower) and t["mat"] == "skin"
    ]
    side = -1 if upper == 10 else 1
    wrist_y = source["world"][hand][1]
    elbow_y = source["world"][lower][1]

    def bounds(y):
        section = []
        for face in native:
            for a, b in zip(face, np.roll(face, -1, axis=0)):
                if min(a[1], b[1]) <= y < max(a[1], b[1]):
                    section.append(a + (b - a) * (y - a[1]) / (b[1] - a[1]))
        if not section:
            raise ValueError(f"Missing movie arm section at {y}")
        pts = np.array(section)
        return (pts.min(0) + pts.max(0)) * 0.5, (pts.max(0) - pts.min(0)) * 0.5

    rows = []
    weights = []
    levels = [
        55,
        49,
        43,
        37,
        30,
        23,
        elbow_y + 2,
        elbow_y - 2,
        10,
        5,
        -2,
        -10,
        -16,
        wrist_y,
    ]
    for y in levels:
        center, radius = bounds(np.clip(y, wrist_y + 4, 54))
        if y == wrist_y:
            center = np.array(source["world"][hand], float)
            radius = np.array([4.75, 0, 4.0])
        # The movie's joint rings end in a few isolated tip vertices. Preserve
        # their centerline and taper to a minimum anatomical section there.
        if y < 1:
            t = np.clip((1 - y) / (1 - wrist_y), 0, 1)
            wrist = np.array(source["world"][hand])
            center = center * (1 - 0.65 * t) + wrist * 0.65 * t
        x, _, z = center
        rx = max(radius[0], 4.65)
        rz = max(radius[2], 3.9)
        ring = []
        for k in range(11):
            a = k * 2 * math.pi / 11
            sn, cs = math.sin(a), math.cos(a)
            # Biceps/arcuate triceps and the braided twist of the forearm.
            muscle = 1 + 0.075 * math.exp(-(((y - 35) / 10) ** 2)) * max(0, cs) * max(
                0, -sn * side
            )
            muscle += (
                0.08
                * math.exp(-(((y - 37) / 14) ** 2))
                * max(-cs, 0)
                * max(sn * side, 0)
            )
            rotation = side * 0.29 * max(0, 1 - abs(y - 3) / 23)
            xx = rx * sn * muscle
            zz = rz * cs * muscle
            ring.append(
                (
                    x + xx * math.cos(rotation) + zz * math.sin(rotation),
                    y,
                    z + zz * math.cos(rotation) - xx * math.sin(rotation),
                )
            )
        rows.append(ring)
        if y >= elbow_y + 7:
            w = {upper: 1.0}
        elif y > elbow_y - 7:
            uw = (y - elbow_y + 7) / 14
            w = {upper: uw, lower: 1 - uw}
        elif y > wrist_y + 5:
            w = {lower: 1.0}
        else:
            hw = 0.64 * max(0, 1 - (y - wrist_y) / 5)
            w = {hand: hw, lower: 1 - hw}
        weights.append(w)
    start = len(mesh.v)
    mesh.loft(rows, "skin", upper, caps=False, vtiles=1.38)
    for i in range(start, len(mesh.v)):
        w = weights[(i - start) // 12]
        mesh.weights[i] = w
        mesh.j[i] = max(w, key=w.get)


def helmet(mesh, source):
    j = 9
    native = source["triangles"]
    face_pts = np.unique(
        [p for t in native if t["joint"] == j and t["mat"] == "skin" for p in t["p"]],
        axis=0,
    )
    visor_pts = np.unique(
        [p for t in native if t["joint"] == j and t["mat"] == "visor" for p in t["p"]],
        axis=0,
    )
    chin = face_pts[face_pts[:, 1] == min(face_pts[:, 1])].mean(0)
    brow = face_pts[face_pts[:, 1] == max(face_pts[:, 1])].mean(0)
    # Expand the original two jaw facets into a curved cheek, lips, chin and
    # nasal plane. V follows the landmarks in the authored lower-face texture.
    cols = np.linspace(-1, 1, 11)
    rows = [0, 0.12, 0.23, 0.29, 0.36, 0.44, 0.53, 0.6, 0.7, 0.83, 0.94, 1]
    pts = []
    uv = []
    tris = []
    for r, t in enumerate(rows):
        y = 83.1 + (chin[1] - 83.1) * t
        width = np.interp(t, [0, 0.3, 0.58, 0.83, 1], [10.6, 10.7, 10.0, 8.0, 5.3])
        z = np.interp(y, [chin[1], brow[1]], [chin[2], brow[2]])
        for k, u in enumerate(cols):
            cheek = 1.9 * math.exp(
                -(((abs(u) - 0.56) / 0.23) ** 2) - ((t - 0.25) / 0.27) ** 2
            )
            nose = 3.1 * math.exp(-((u / 0.24) ** 2) - ((t - 0.25) / 0.18) ** 2)
            lip = 0.8 * math.exp(-((u / 0.44) ** 2) - ((t - 0.54) / 0.12) ** 2)
            chin_round = 1.2 * math.exp(-((u / 0.52) ** 2) - ((t - 0.80) / 0.16) ** 2)
            pts.append(
                (
                    chin[0] + width * u,
                    y + abs(u) ** 2 * (1.1 + 1.7 * t),
                    z + 1.4 - 5.2 * abs(u) ** 2 + cheek + nose + lip + chin_round,
                )
            )
            uv.append((0.5 + u * 0.49, t))
            if r and k:
                i = r * len(cols) + k
                tris.extend(
                    [
                        (i - len(cols) - 1, i - 1, i),
                        (i - len(cols) - 1, i, i - len(cols)),
                    ]
                )
    mesh.surface(pts, tris, "face", j, uv)
    # Lift the movie lens's lower edge to expose the nose, jaw and mouth as
    # in the artwork. Keep its center bulge and swept temple attachment.
    side_extent = max(abs(visor_pts[:, 0]))
    front_z = max(visor_pts[:, 2])

    def lens(u, v, offset=0):
        a = abs(u)
        x = u * (side_extent + 1.1 * v - 0.9 * a * a)
        top = 93.2 - 4.5 * a**2.7
        bottom = 81.9 + 3.0 * a * a
        z = (
            front_z
            + 1.4
            - 4.1 * a * a
            - 14.0 * a**4.7
            + 1.05 * math.sin(v * math.pi) * (1 - 0.4 * a)
        )
        return np.array((x, top + (bottom - top) * v, z + offset))

    def grid(us, vs):
        p = []
        uv = []
        f = []
        for v in vs:
            for u in us:
                p.append(lens(u, v))
                uv.append((0.5 + 0.49 * u, 0.025 + 0.95 * v))
        for r in range(len(vs) - 1):
            for k in range(len(us) - 1):
                i = r * len(us) + k
                f.extend(
                    ((i, i + len(us), i + len(us) + 1), (i, i + len(us) + 1, i + 1))
                )
        mesh.surface(p, f, "visor", j, uv)

    us = np.linspace(-1, 1, 17)
    grid(us, [0, 0.20, 0.5, 0.80, 1])
    for v, r, mat in [(0, 0.83, "gasket"), (1, 0.58, "steel")]:
        rim = [lens(u, v, -0.13) for u in np.linspace(-1, 1, 11)]
        mesh.tube(rim, [r] * len(rim), mat, j, 5)
    # Crown crest is a pressed ridge following the original helmet from its
    # brow back to the nape. Side hinges and cheek guards pivot with the head.
    mesh.loft(
        [
            [[x, y + dy, z] for x, dy in [(-2.0, 0), (-1.3, 0.8), (1.3, 0.8), (2, 0)]]
            for y, z in [(94.2, 21), (101.5, 11), (99.3, -8), (96, -15), (86, -21)]
        ],
        "gold",
        j,
        sharp=True,
    )
    for s in (-1, 1):
        mesh.tube(
            [(s * 12.7, 85.4, 9.5), (s * 15.6, 85.4, 9.5), (s * 16.1, 85.4, 9.5)],
            [4.7, 4.9, 4.2],
            "gasket",
            j,
            10,
        )
        mesh.tube(
            [(s * 15.8, 85.4, 9.5), (s * 16.7, 85.4, 9.5)], [3.35, 2.85], "steel", j, 10
        )
        mesh.tube(
            [(s * 16.6, 85.4, 9.5), (s * 17.0, 85.4, 9.5)], [1.45, 1.3], "gold", j, 6
        )
        mesh.panel(
            [
                (s * 13, 84, 8),
                (s * 12.5, 82, 16),
                (s * 8.7, 72, 23),
                (s * 5.8, 67, 22.2),
                (s * 8.3, 66.7, 16),
                (s * 11.9, 71, 1.5),
            ],
            (s, 0, 0.17),
            2,
            "armor",
            j,
            0.7,
            "gold",
        )
        for k in range(3):
            mesh.rectangle(
                (s * (12.55 - k * 0.52), 78.0 - k * 0.55, 10.3 + k * 2.1),
                (0, 0.15, 0.51),
                (s * 0.24, 1.2, -0.38),
                "gasket",
                j,
                (s, 0, 0.2),
                0.15,
                0.16,
            )


def shoulder(mesh, s, j, src):
    # Section stations come from the triangulated inner and outer movie mantle:
    # sweep each articulated armor band transversely between its two edges.
    pts = np.unique(
        [
            p
            for t in src["triangles"]
            if t["joint"] == j and t["mat"] == "gold"
            for p in t["p"]
        ],
        axis=0,
    )
    start, end = np.min(np.abs(pts[:, 0])), np.max(np.abs(pts[:, 0]))

    def contour(x, bump):
        t = (x - start) / (end - start)

        def lerp(a, b):
            return (1 - t) * a + t * b

        return [
            [s * x, lerp(a, b) + yoff + bump, lerp(c, d) + zoff]
            for a, b, c, d, yoff, zoff in [
                (38, 48, 30, 20, 0, 0),
                (39, 50, 30, 20, 0, 2.0),
                (62, 58, 25.0, 20, 1, 2.5),
                (72, 66, 9, 8, 1.8, 1.0),
                (75, 70, -4, -4, 1.7, 0),
                (66, 62, -16, -16, 0.8, -1.3),
                (48, 51, -20, -19, 0, -0.5),
                (47, 50, -17, -16, 0, 0),
                (66, 61, -2, -2, 0, 0),
            ]
        ]

    def fit(start_vertex, amount):
        # The mantle hangs from the harness. Its rigid leaves tilt by
        # progressively greater amounts toward the upper arm while aiming.
        for k in range(start_vertex, len(mesh.v)):
            mesh.weights[k] = {7: 1 - amount, j: amount}

    for a, b, bump in [
        (start - 0.4, start + 17.0, 1.3),
        (start + 16.9, end - 12.7, 2.9),
        (end - 13.0, end + 0.8, 1.0),
    ]:
        start_vertex = len(mesh.v)
        mesh.loft(
            [
                contour(a, bump - 0.85),
                contour(a + 0.95, bump),
                contour(b - 0.85, bump),
                contour(b, bump - 0.85),
            ],
            "armor",
            j,
            sharp=True,
        )
        fit(start_vertex, 0.08 + 0.20 * ((a + b) * 0.5 - start) / (end - start))
    start_vertex = len(mesh.v)
    # Machinery lining and hinge on the forward, inner plane.
    y, z = 56.4, 29.3
    x = start + 4.7
    mesh.tube([(s * x, y, z), (s * x, y + 0.5, z + 2.2)], [3.05, 3.25], "gasket", j, 10)
    mesh.tube(
        [(s * x, y + 0.38, z + 2.0), (s * x, y + 0.5, z + 2.75)],
        [1.8, 1.5],
        "steel",
        j,
        8,
    )
    # Narrow top handle stands off the crown, visible from the gameplay camera.
    mesh.tube(
        [
            (s * (start + 6), 72.0, 8),
            (s * (start + 6), 77.4, 6),
            (s * (start + 6.8), 79.5, 2),
            (s * (start + 7.4), 78.5, -8),
            (s * (start + 8), 73.1, -12.6),
        ],
        [1.4, 1.35, 1.4, 1.35, 1.5],
        "gasket",
        j,
        6,
    )
    fit(start_vertex, 0.12)


def cuirass(mesh, src):
    j = 7
    chest = np.unique(
        [
            p
            for t in src["triangles"]
            if t["joint"] == j and t["mat"] == "gold"
            for p in t["p"]
        ],
        axis=0,
    )
    front = chest[chest[:, 2] == max(chest[:, 2])]
    cx = front[:, 0].mean()
    # Raised cuirass centered at the cutscene plate's forwardmost ridge.
    mesh.panel(
        [
            (cx - 15.6, 40, 30.9),
            (cx - 14.8, 35, 31.3),
            (cx - 6.4, 6.2, 20.1),
            (cx + 5.6, 6.2, 20.2),
            (cx + 14.8, 35, 31.3),
            (cx + 15.6, 40, 30.9),
        ],
        (0, -0.48, 0.88),
        2.0,
        "armor",
        j,
        1.0,
        "gold",
    )
    mesh.panel(
        [
            (-13.8, 59, 19),
            (13.8, 59, 19),
            (15.7, 43, 28.1),
            (12.9, 40.6, 30),
            (-12.9, 40.6, 30),
            (-15.7, 43, 28.1),
        ],
        (0, 0.47, 0.88),
        2,
        "suit",
        j,
        0.75,
        "gasket",
    )
    for y, z, half, mat in [
        (59.5, 20.8, 17.2, "gasket"),
        (49.2, 26.6, 15.5, "steel"),
        (42.3, 30.0, 15.3, "gasket"),
        (39.6, 31.5, 15.0, "gold"),
    ]:
        mesh.rectangle(
            (0, y, z), (half, 0, 0), (0, 1, -0.4), mat, j, (0, 0.30, 1), 1.6, 0.55
        )
    mesh.rings(
        [
            (0, 62.0, 2.4, 12, 10.5),
            (0, 64.9, 3.0, 10.4, 9.8),
            (0, 70.4, 4.6, 9.3, 9.6),
            (0, 73.6, 5.5, 8.4, 9),
        ],
        "gasket",
        8,
        sides=10,
        power=0.9,
        caps=False,
    )
    # The movie's rear wedge becomes a vented pack. The central spine projects
    # farther than the fan housings just as it does in the original cutscene.
    for s in (-1, 1):
        mesh.panel(
            [
                (s * 9.0, 62, -35.8),
                (s * 18.8, 62, -35.8),
                (s * 18.5, 43, -26.5),
                (s * 14.9, 37, -23.8),
                (s * 9.0, 40, -25.3),
            ],
            (0, -0.42, -0.91),
            1.7,
            "gasket",
            j,
            0.55,
        )
        for k in range(3):
            mesh.rectangle(
                (s * 13.9, 57.2 - 4.2 * k, -34.6 + 2.0 * k),
                (4.9, -s * 0.8, s * 0.32),
                (0, 0.59, -0.25),
                "steel",
                j,
                (0, -0.4, -0.92),
                0.6,
                0.22,
            )
    mesh.panel(
        [
            (-5.0, 69, -40.7),
            (5.0, 69, -40.7),
            (5.2, 41, -30.8),
            (3.5, 36, -28.7),
            (-3.5, 36, -28.7),
            (-5.2, 41, -30.8),
        ],
        (0, -0.36, -1),
        1.2,
        "gold",
        j,
        0.65,
    )


def belt(mesh):
    j = 0
    mesh.rings(
        [
            (0, 7, -0.1, 22.9, 19.8),
            (0, 5, 0.1, 24.1, 20.2),
            (0, -1, 0.4, 24.1, 20.5),
            (0, -2.4, 0.4, 23.8, 20.0),
        ],
        "glove",
        j,
        sides=12,
        power=0.74,
    )
    mesh.panel(
        [
            (-7.2, 5.4, 20.5),
            (6.9, 5.4, 20.5),
            (8.1, 3.6, 20.5),
            (6.5, -1.8, 21.1),
            (-6.5, -1.8, 21.1),
            (-8.1, 0, 21.1),
        ],
        (0, 0, 1),
        2,
        "gold",
        j,
        0.8,
    )
    mesh.rectangle(
        (0, 1.7, 21.55), (4, 0, 0), (0, 1.3, 0), "steel", j, (0, 0, 1), 0.46, 0.28
    )
    mesh.panel(
        [
            (-5.0, -1.7, 20.5),
            (4.6, -1.7, 20.5),
            (3.5, -17.8, 17.7),
            (0, -23, 16),
            (-3.2, -20.5, 16.8),
        ],
        (0, 0, 1),
        1.8,
        "armor",
        j,
        0.55,
    )
    for s in (-1, 1):
        mesh.rectangle(
            (s * 18.4, 2, 14.1),
            (s * 2.8, 0, -3.8),
            (0, 4.6, 0),
            "gold",
            j,
            (s * 0.76, 0, 0.65),
            2,
            0.64,
        )
        mesh.panel(
            [
                (s * 19.8, 2.6, 9.8),
                (s * 23.1, 1, -2.8),
                (s * 31, -31, -7.0),
                (s * 30.0, -36, -1),
                (s * 27.5, -33.5, 5.8),
            ],
            (s * 0.82, 0.17, 0.26),
            2,
            "armor",
            1 if s < 0 else 4,
            0.78,
            "gold",
        )

    # Three spare cartridges on the left thigh, tipped with recessed titanium.
    # Their bank follows the native thigh independently of the waist buckle.
    for x, y, z in [(32.2, -27, 5.4), (32.9, -28.1, -0.3), (32.1, -29.2, -6.0)]:
        start = len(mesh.f)
        mesh.tube(
            [(x, y - 4.5, z), (x + 0.5, y + 3.2, z), (x + 0.45, y + 4.1, z)],
            [2.15, 2.4, 1.95],
            "gasket",
            4,
            6,
        )
        for i in range(start + 12, start + 24):
            mesh.m[i] = "glove"
        for i in range(start + 28, len(mesh.f)):
            mesh.m[i] = "steel"


def greave(mesh, s, j, foot, src):
    # Fit the deep black openings between the rails of the movie's orange shin.
    native = np.unique(
        [
            p
            for t in src["triangles"]
            if t["joint"] == j and t["mat"] == "gold"
            for p in t["p"]
        ],
        axis=0,
    )
    high = native[native[:, 1] == max(native[:, 1])]
    low = native[native[:, 1] == min(native[:, 1])]
    x0 = high[:, 0].mean()
    x1 = low[:, 0].mean()
    y0 = high[0, 1]
    z0 = high[:, 2].mean()

    def x(y):
        return x0 + (x1 - x0) * min(max((y - y0) / (-134 - y0), 0), 1)

    def panel(coords, mat, normal=(0, 0.15, 1), depth=2, bevel=0.7, rim=None):
        points = [(x(y) + xx, y, z) for xx, y, z in coords]
        mesh.panel(points, normal, depth, mat, j, bevel, rim)

    y0 = float(y0)
    panel(
        [
            (-13.5, y0 - 2, z0 + 1),
            (13.5, y0 - 2, z0 + 1),
            (11.5, -129, 17),
            (7, -135.5, 15),
            (-7, -135.5, 15),
            (-11.5, -129, 17),
        ],
        "gasket",
        depth=3,
    )
    for q in (-1, 1):
        panel(
            [
                (q * 14.7, y0 + 1, z0 + 3.7),
                (q * 9.4, y0 - 1, z0 + 5.7),
                (q * 8.6, -99, 21.7),
                (q * 7.4, -124, 22.2),
                (q * 9.7, -132, 18.5),
                (q * 12.6, -126, 16.9),
            ],
            "armor",
            (q * 0.34, 0.1, 1),
            3.8,
            0.66,
            "gold",
        )
    # Stepped upper lip, crossing lower brace, and movable ankle cuff.
    for y, hh, ww, zz in [
        (y0 - 0.8, 3, 14.5, z0 + 4.1),
        (-104.8, 3.2, 11.6, 22.5),
        (-123.0, 3.85, 11.0, 23),
    ]:
        panel(
            [
                (-ww, y + hh, zz),
                (ww, y + hh, zz),
                (ww - 1, y - hh, zz + 1.2),
                (-ww + 1, y - hh, zz + 1.2),
            ],
            "armor",
            (0, 0.19, 1),
            3,
            0.8,
            "gold",
        )
    mesh.panel(
        [
            (x(-91) - 10, -91, -17.9),
            (x(-91) + 10, -91, -17.9),
            (x(-122) + 6, -122, -18.7),
            (x(-124) - 5, -124, -18.8),
        ],
        (0, 0, -1),
        1.5,
        "gasket",
        j,
        0.45,
    )
    mesh.rectangle(
        (x(-107), -107, -18.9), (8, 0, 0), (0, 2.3, 0), "armor", j, (0, 0, -1), 1, 0.5
    )
    ankle = x(-132) + s * 11.4
    mesh.tube(
        [(ankle, -132, 4.5), (ankle + s * 2.4, -132, 4.5)], [6.25, 5.3], "gold", j, 9
    )
    mesh.tube(
        [(ankle + s * 2.3, -132, 4.5), (ankle + s * 2.7, -132, 4.5)],
        [2.6, 2.1],
        "steel",
        j,
        8,
    )
    foot_pts = np.unique(
        [p for t in src["triangles"] if t["joint"] == foot for p in t["p"]], axis=0
    )
    cx = foot_pts[:, 0].mean()
    bottom = foot_pts[:, 1].min()
    toe = foot_pts[:, 2].max()
    shoe = [
        [-10, -16],
        [-12, -7],
        [-12, 18],
        [-9, 32],
        [-6.8, toe + 1],
        [6.8, toe + 1],
        [9, 32],
        [12, 18],
        [12, -7],
        [10, -16],
    ]
    mesh.loft(
        [
            [[cx + dx * k, bottom + dy, z] for dx, z in shoe]
            for k, dy in [(0.96, -0.45), (1.0, 0.1), (1.02, 2.55)]
        ],
        "gasket",
        foot,
        sharp=True,
    )
    mesh.panel(
        [
            (cx - 9, bottom + 10, 22),
            (cx + 9, bottom + 10, 22),
            (cx + 8, bottom + 4.0, toe - 1),
            (cx + 6, bottom + 2.9, toe + 1),
            (cx - 6, bottom + 2.9, toe + 1),
            (cx - 8, bottom + 4, toe - 1),
        ],
        (0, 0.86, 0.38),
        2.0,
        "armor",
        foot,
        0.65,
        "gold",
    )


def resting_glove(mesh, wrist, side, joint):
    # Palm faces the armrest. Wrist stays broad enough to overlap the native
    # skin ring and the shared cuff. The four separated fingers bend gently at
    # different distances over the end of the support; the thumb is opposed.
    def point(x, length, height):
        return wrist + [x * side, -length, height]

    palm = []
    for length, width, depth in [(-3.8, 4.8, 3.8), (3.7, 6.1, 3.6), (9.1, 6.5, 2.7)]:
        palm.append(
            [
                point(width * x, length, depth * z)
                for x, z in [
                    (-1, 0),
                    (-0.75, 0.84),
                    (0.71, 1),
                    (1, 0.1),
                    (0.78, -0.76),
                    (-0.70, -0.85),
                ]
            ]
        )
    mesh.loft(palm, "glove", joint)
    for x, length, drop, radius in [
        (-4.5, 10.2, 2.6, 1.52),
        (-1.5, 11.0, 3.1, 1.60),
        (1.6, 10.0, 3.4, 1.52),
        (4.6, 7.6, 3.0, 1.30),
    ]:
        mesh.tube(
            [
                point(x, 7.9, -0.2),
                point(x * 1.08, 9 + length * 0.54, -0.6),
                point(x * 1.15, 9 + length, -drop),
            ],
            [radius, radius * 0.96, radius * 0.57],
            "glove",
            joint,
            5,
        )
    mesh.tube(
        [point(-4.2, 2.2, -0.5), point(-7.5, 6.2, -1), point(-8, 10.7, -3.7)],
        [2.35, 2.0, 1.25],
        "glove",
        joint,
        5,
    )


def gauntlet(mesh, s, j, forearm, src, seated):
    w = np.array(src["world"][j], float)
    # Main gold glove remains the subdivided opening-cinematic glove. The
    # wrist splint and dark grooves separate it from the bare forearm.
    back = np.array(src["world"][forearm]) - w
    back = unit(back)
    loc = lambda p: w + np.array(p)
    mesh.tube(
        [w + back * 4, w + back * 5.1, w + back * 8.2],
        [6.2, 6.75, 6.0],
        "glove",
        forearm,
        8,
    )
    if seated:
        resting_glove(mesh, w, s, j)
        return
    # Low domed knuckle strip with a ridge for each curled finger.
    mesh.panel(
        [
            loc((s * 1.8, -2, 2)),
            loc((s * 4.5, -2.8, 6.1)),
            loc((s * 4.8, -5.6, 12)),
            loc((s * 3.5, -8.2, 12.5)),
            loc((s * 1.0, -7.4, 3.1)),
        ],
        (s, 0.1, 0.1),
        1.4,
        "armor",
        j,
        0.55,
        "gold",
    )
    for k in range(3):
        y = -4.4 - 2.0 * k
        mesh.tube(
            [
                loc((s * 3.9, y, 8.2)),
                loc((s * 3.2, y - 1.7, 12.3)),
                loc((s * 1.5, y - 1.9, 14.0)),
            ],
            [0.36, 0.48, 0.38],
            "glove",
            j,
            5,
        )


def build(source, seated=False):
    mesh = Geometry()
    sections = {}

    def mark(name):
        sections[name] = len(mesh.f) - sum(sections.values())

    cutscene_underlay(mesh, source, seated)
    for joints in [(10, 11, 12), (13, 14, 15)]:
        arm_surface(mesh, source, *joints)
    mesh.body_vertex_count = len(mesh.v)
    mesh.body_face_count = len(mesh.f)
    mark("openingBody")
    helmet(mesh, source)
    mark("helmetAndFace")
    shoulder(mesh, -1, 10, source)
    shoulder(mesh, 1, 13, source)
    mark("shoulderArmor")
    cuirass(mesh, source)
    mark("cuirassAndBackpack")
    belt(mesh)
    mark("beltAndHipArmor")
    for s, j, foot in [(-1, 2, 3), (1, 5, 6)]:
        greave(mesh, s, j, foot, source)
    mark("greavesAndBoots")
    for s, j, forearm in [(-1, 12, 11), (1, 15, 14)]:
        gauntlet(mesh, s, j, forearm, source, seated)
    mark("gauntlets")
    name = (
        "Adam 5000 • Alpha One companion"
        if seated
        else "Adam 5000 • Playable field armor"
    )
    model = final_model(mesh, source, name)
    for a, b in mesh.normal_seams:
        mean = unit(np.asarray(model["normals"][a]) + model["normals"][b]).tolist()
        model["normals"][a] = model["normals"][b] = mean
    model["triangleBreakdown"] = sections
    model["export"] = {
        "nativeRig": "Adam",
        "revision": "Adam 5000",
        "skinName": "Adam_native_player_16",
        "generator": "Body Harvest HD • Adam authoring pipeline",
        "clamp": ["face", "visor"],
        "surface": {
            mat: {"metallicFactor": m, "roughnessFactor": r}
            for mat, m, r in [
                ("visor", 0.46, 0.24),
                ("armor", 0.29, 0.47),
                ("gold", 0.46, 0.37),
                ("steel", 0.65, 0.42),
                ("skin", 0, 0.83),
                ("face", 0, 0.79),
            ]
        },
    }
    return model

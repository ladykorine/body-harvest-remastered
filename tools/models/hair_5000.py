"""Daisy's layered bob in native bind coordinates, before the shared head offset."""

import math

import numpy as np

HEAD = 9


def _unit(v):
    return v / np.linalg.norm(v)


def _cap(mesh):
    """An irregular underlayer closes the head under the separated locks."""
    n = 24
    top = [-1.1, 108.7, -0.1]
    vertices, faces = [top], []
    for j in range(1, 6):
        t = j / 5
        for k in range(n):
            a = 2 * math.pi * k / n
            raw_angle = math.acos(math.cos(a))
            # A recessed scalloped hairline frames the narrow headband opening.
            hem = np.interp(
                raw_angle,
                [0, 0.60, 1.0, 1.5, 2.1, math.pi],
                [98.0, 97.1, 90.3, 84.5, 83.7, 83.2],
            )
            if j == 5:
                hem += 0.65 * math.sin(5 * a + 0.8) + 0.4 * math.cos(7 * a)
            spread = math.sin(1.62 * t)
            x = -1.1 * (1 - t) + 12.4 * spread * math.sin(a)
            z = -0.1 + (14.95 if math.cos(a) > 0 else 12.1) * spread * math.cos(a)
            # The front edge follows the forehead rather than retracting up
            # the scalp; longer side and nape underlayers fall more vertically.
            y = 108.7 - (108.7 - hem) * (1 - math.cos(t * math.pi / 2))
            vertices.append([x, y, z])
    for k in range(n):
        faces.append([0, 1 + k, 1 + (k + 1) % n])
    for j in range(4):
        for k in range(n):
            a = 1 + j * n + k
            b = 1 + j * n + (k + 1) % n
            faces.extend([[a, a + n, b + n], [a, b + n, b]])
    start = len(mesh.v)
    mesh.add(vertices, faces, "hair", HEAD)
    mesh.custom_uvs[start] = [5.5 / 6, 0.02]
    for j in range(5):
        for k in range(n):
            # The burgundy underlayer falls into shadow beneath the separate
            # locks. A continuous coordinate avoids bright stripes at the part.
            a = 2 * math.pi * k / n
            mesh.custom_uvs[start + 1 + j * n + k] = [
                (5.5 + 0.43 * math.sin(a)) / 6,
                0.12 + 0.21 * j,
            ]


def _lock(mesh, centers, widths, thickness, slot, ridge_shift=0.0, smooth=()):
    """Closed lenticular cross-sections with a raised spine and a single tip."""
    pts = np.asarray(centers, dtype=float)
    widths = np.asarray(widths, dtype=float)
    # An extra spline sample on the crown-to-temple bends removes the corner
    # in profile while retaining the flattened facets of the broad lock.
    for i in sorted(smooth, reverse=True):
        a, b, c, d = (
            pts[max(0, i - 1)],
            pts[i],
            pts[i + 1],
            pts[min(i + 2, len(pts) - 1)],
        )
        midpoint = (9 * (b + c) - a - d) / 16
        pts = np.insert(pts, i + 1, midpoint, axis=0)
        widths = np.insert(widths, i + 1, (widths[i] + widths[i + 1]) / 2)
    verts, uv, faces = [], [], []
    lengths = np.r_[0.0, np.cumsum(np.linalg.norm(pts[1:] - pts[:-1], axis=1))]
    travel = lengths / lengths[-1]
    for i, (p, width) in enumerate(zip(pts[:-1], widths)):
        tangent = _unit(pts[i + 1] - pts[max(0, i - 1)])
        normal = np.array([p[0] / 13.2, max(0.0, p[1] - 94.5) / 13.4, p[2] / 14.4])
        across = _unit(np.cross(tangent, normal))
        normal = _unit(np.cross(across, tangent))
        depth = thickness * min(1.0, width / 2)
        # The outer spine catches light and tapers independently from width.
        verts.extend(
            [
                p - across * width,
                p + across * (width * ridge_shift) + normal * depth,
                p + across * width,
                p - normal * (0.7 * depth),
            ]
        )
        for u in [0.055, 0.5 + 0.23 * ridge_shift, 0.945, 0.52]:
            uv.append([(slot + u) / 6, 0.012 + 0.974 * travel[i]])
    tip = len(verts)
    verts.append(pts[-1])
    uv.append([(slot + 0.54) / 6, 0.985])
    # This parameterization winds the outer ridge away from the head.
    faces.extend([[0, 1, 2], [0, 2, 3]])
    for i in range(len(widths) - 1):
        for j in range(4):
            a = 4 * i + j
            b = 4 * i + (j + 1) % 4
            faces.extend([[a, a + 4, b + 4], [a, b + 4, b]])
    ring = tip - 4
    for k in range(4):
        faces.append([ring + k, tip, ring + (k + 1) % 4])
    start = len(mesh.v)
    mesh.add(verts, [face[::-1] for face in faces], "hair", HEAD)
    mesh.custom_uvs.update((start + i, coord) for i, coord in enumerate(uv))


def _curtain(mesh, side):
    # Seven guides on each half follow the part over the crown, splay just
    # beyond the cheek, and turn back in near the jaw or nape.
    guides = [  # angle, tip height, breadth, swatch, sweep around ear
        (0.93, 77.4, 3.05, 2, -0.07),
        (1.14, 83.8, 3.0, 1, 0.06),
        (1.49, 75.35, 3.52, 0, -0.15),
        (1.82, 79.5, 3.45, 3, -0.19),
        (2.17, 74.4, 3.64, 4, -0.16),
        (2.55, 82.1, 3.38, 0, 0.055),
        (2.84, 76.6, 3.72, 3, 0.12),
    ]
    for k, (a, tip, width, slot, turn) in enumerate(guides):
        asym = side * (0.52 if k % 2 else -0.42)
        a += asym * 0.10
        sn, cs = math.sin(a), math.cos(a)
        sweep = turn + (0.035 * side)
        # Alternate an outer and an inner tier. Their planes overlap in a
        # consistent order instead of cutting across each other at a bend.
        tier = (0.50, -0.82, 0.62, -0.66, 0.53, -0.75, -0.25)[k]

        # Neighbouring locks share a crown sweep then split and curl around
        # the ear at different heights. Only their ridges emerge near the
        # crown, where broad exposed root cross-sections look mechanical.
        def arc(angle, rx, y, rz):
            return [side * rx * math.sin(angle), y, rz * math.cos(angle)]

        centers = [
            [1.0 + side * (1.2 + 0.6 * sn), 107.35 + 0.24 * sn, 2.4 + 4.1 * cs],
            arc(a - 0.12, 7.7, 105.4 + 0.6 * cs, 9.05),
            arc(a - 0.075, 12.55 + 0.63 * tier, 100.65 + 0.7 * cs, 13.9 + 0.63 * tier),
            arc(a + 0.040, 14.3 + tier, 92.3 + 0.6 * cs, 15.1 + tier),
            arc(
                a + 0.52 * sweep,
                14.2 + tier + 0.55 * math.sin(2 * k),
                85.2 + asym,
                14.7 + tier,
            ),
            arc(
                a + sweep,
                13.55 + 0.6 * tier + 1.5 * math.sin(k * 2 + 0.7),
                tip + asym,
                13.9 + 0.6 * tier,
            ),
        ]
        _lock(
            mesh,
            centers,
            [width * 0.18, width * 0.76, width, width * 0.90, width * 0.61],
            0.91,
            (slot + (1 if side < 0 else 0)) % 6,
            ridge_shift=side * 0.25,
            smooth=(2,),
        )


def hair(mesh, field_armor=False):
    """Create the shared chin-length hair and bind every lock to the head."""
    if not hasattr(mesh, "custom_uvs"):
        mesh.custom_uvs = {}
    _cap(mesh)
    for side in (-1, 1):
        _curtain(mesh, side)
    # The sweeping left-hand bangs step down across one brow. The broader
    # opposing lock splits away from the part to reveal the black headband.
    forelocks = [
        (
            [
                (0.8, 108.8, 3.0),
                (-3.5, 107.8, 7.6),
                (-7.4, 103.1, 12.9),
                (-10.5, 96.1, 12.3),
                (-12.1, 87.9, 11.0),
                (-13.9, 79.6, 9.2),
            ],
            [1.0, 2.55, 2.77, 2.6, 1.7],
            1,
            0.24,
        ),
        (
            [
                (2.5, 109.0, 2.8),
                (-1.4, 108.2, 9.4),
                (-4.9, 103.9, 14.2),
                (-7.7, 98.6, 15.2),
                (-9.5, 93.0, 14.0),
                (-10.4, 86.1, 11.8),
            ],
            [1.25, 2.65, 2.86, 2.63, 1.8],
            4,
            -0.18,
        ),
        (
            [
                (2.2, 109.65, 3.9),
                (1.9, 108.3, 9.6),
                (-0.1, 105.0, 14.4),
                (-2.9, 100.1, 16.6),
                (-5.2, 96.3, 16.35),
                (-7.2, 91.0, 15.6),
            ],
            [1.18, 2.50, 2.72, 2.44, 1.7],
            0,
            0.22,
        ),
        (
            [
                (1.1, 109.65, 3.6),
                (1.1, 108.5, 10.1),
                (1.8, 105.0, 14.7),
                (0.85, 100.6, 16.95),
                (-0.8, 97.2, 16.8),
                (-3.0, 93.0, 16.6),
            ],
            [1.04, 1.82, 2.03, 1.91, 1.33],
            2,
            0.35,
        ),
        (
            [
                (2.9, 109.6, 2.8),
                (5.0, 108.25, 8.4),
                (7.0, 103.7, 13.3),
                (8.8, 97.0, 14.6),
                (10.9, 89.0, 12.4),
                (11.55, 78.1, 10.35),
            ],
            [1.03, 2.4, 2.75, 2.54, 1.82],
            1,
            -0.22,
        ),
        (
            [
                (2.65, 109.0, 1.35),
                (6.7, 107.3, 5.96),
                (10.25, 103.4, 10.3),
                (12.7, 96.6, 10.4),
                (13.45, 88.2, 10.1),
                (12.5, 75.5, 9.3),
            ],
            [0.91, 2.3, 2.76, 2.66, 1.9],
            3,
            0.26,
        ),
    ]
    for i, (points, widths, slot, shift) in enumerate(forelocks):
        # The guide roots sink into the cap below an overlapping part ridge.
        points[0] = (points[0][0], points[0][1] - 0.85, points[0][2])
        widths[0] *= 0.52
        _lock(
            mesh,
            points,
            widths,
            1.12,
            slot,
            shift,
            smooth=(1, 2) if i in (2, 4) else (2,),
        )
    # A short raised lock curves over the part, then slips down between the
    # fringe roots. It breaks the crown line like the small concept-art tuft.
    _lock(
        mesh,
        [
            (-2.5, 107.25, -4.4),
            (-1.0, 108.65, -1.0),
            (1.15, 109.28, 2.15),
            (2.9, 108.68, 5.7),
            (4.4, 107.1, 8.3),
        ],
        [0.7, 1.18, 1.38, 1.05],
        0.81,
        2,
        -0.28,
    )
    # Narrow accents sit between the larger clumps, breaking up the outer
    # silhouette in three-quarter and rear views just as the concept does.
    accents = [
        (
            [
                (-6.5, 106.3, 4.6),
                (-10.0, 102.8, 9.7),
                (-12.4, 97.4, 11),
                (-14.7, 86.3, 9.0),
                (-15.6, 79.4, 7.3),
            ],
            [1.2, 1.75, 1.56, 1.1],
            4,
        ),
        (
            [
                (6.7, 106.6, 4.8),
                (10.7, 102.6, 8.5),
                (13.6, 96.3, 9.7),
                (15.6, 87.1, 6.8),
                (16.1, 78.2, 5.2),
            ],
            [1.15, 1.62, 1.55, 0.93],
            2,
        ),
        (
            [
                (-3.6, 106.5, -5.3),
                (-7.9, 101.6, -10.5),
                (-10.1, 94.4, -11.4),
                (-11.7, 84.0, -10.1),
                (-12.1, 77.0, -8.2),
            ],
            [1.23, 2.0, 1.75, 1.12],
            2,
        ),
        (
            [
                (3.7, 106.5, -5.8),
                (8.3, 101.3, -10.4),
                (11.4, 93.5, -10.9),
                (12.2, 84.2, -10.1),
                (11.25, 76.8, -9.0),
            ],
            [1.2, 1.92, 1.86, 1.11],
            1,
        ),
    ]
    for points, widths, slot in accents:
        _lock(mesh, points, widths, 0.75, slot, 0.18)
    # The contoured nape retains a small tapered tuft, below the back layers.
    # It stays close to the spine as the head turns past the pauldrons.
    _lock(
        mesh,
        [
            (0.6, 101, -8.0),
            (2.1, 95, -13.5),
            (2.6, 87, -14.5),
            (2.2, 80, -14.0),
            (1.2, 74.0, -11.4),
            (0.3, 70.3, -8.9),
        ],
        [1.6, 2.7, 2.7, 2.25, 1.35],
        1.0,
        3,
    )

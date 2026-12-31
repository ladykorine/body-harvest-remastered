"""Revision 4: articulated low-poly anatomy, shared by both Daisy outfits."""

import math, copy
from collections import defaultdict, deque
import numpy as np
from source_model import PARENTS


class Body:
    def __init__(self):
        self.v = []
        self.f = []
        self.m = []
        self.w = []
        self.region = []

    def vertex(self, p, w):
        self.v.append(list(map(float, p)))
        self.w.append(w)
        return len(self.v) - 1

    def tri(self, a, b, c, region):
        self.f.append([a, b, c])
        self.region.append(region)

    def ring(self, points, weights):
        return [
            self.vertex(p, weights if isinstance(weights, dict) else weights[i])
            for i, p in enumerate(points)
        ]

    def bridge(self, a, b, region):
        # Zip loops of unequal resolution without introducing split edges.
        i = j = 0
        while i < len(a) or j < len(b):
            ta = (i + 1) / len(a) if i < len(a) else 2
            tb = (j + 1) / len(b) if j < len(b) else 2
            if abs(ta - tb) < 1e-8:
                self.tri(a[i % len(a)], b[j % len(b)], b[(j + 1) % len(b)], region)
                self.tri(
                    a[i % len(a)], b[(j + 1) % len(b)], a[(i + 1) % len(a)], region
                )
                i += 1
                j += 1
            elif ta < tb:
                self.tri(a[i % len(a)], b[j % len(b)], a[(i + 1) % len(a)], region)
                i += 1
            else:
                self.tri(a[i % len(a)], b[j % len(b)], b[(j + 1) % len(b)], region)
                j += 1

    def cap(self, ring, region):
        for k in range(1, len(ring) - 1):
            self.tri(ring[0], ring[k], ring[k + 1], region)

    def orient(self):
        edges = defaultdict(list)
        for i, t in enumerate(self.f):
            for a, b in zip(t, t[1:] + t[:1]):
                edges[tuple(sorted((a, b)))].append((i, a, b))
        assert all(len(v) == 2 for v in edges.values()), {
            k: len(v) for k, v in edges.items() if len(v) != 2
        }
        todo = deque([0])
        flips = {0: False}
        while todo:
            i = todo.popleft()
            t = self.f[i]
            for a, b in zip(t, t[1:] + t[:1]):
                for k, c, d in edges[tuple(sorted((a, b)))]:
                    if k == i:
                        continue
                    want = flips[i] ^ (a == c)
                    if k in flips:
                        assert flips[k] == want, "Nonorientable surface"
                    else:
                        flips[k] = want
                        todo.append(k)
        assert len(flips) == len(self.f), "Body has disconnected components"
        for i, flip in flips.items():
            if flip:
                self.f[i].reverse()
        v = np.array(self.v)
        f = np.array(self.f)
        volume = (
            np.sum(np.einsum("ij,ij->i", v[f[:, 0]], np.cross(v[f[:, 1]], v[f[:, 2]])))
            / 6
        )
        if volume < 0:
            for t in self.f:
                t.reverse()


def pattern_rig(native):
    """Skeleton in which the existing HD garment patterns were designed."""
    result = copy.deepcopy(native)
    world = [
        [0, 0, 0],
        [-12, -5, 0],
        [-13, -64, 0],
        [-13, -122, 0],
        [12, -5, 0],
        [13, -64, 0],
        [13, -122, 0],
        [0, 20, 0],
        [0, 66, -2],
        [0, 80, -1],
        [-22, 60, 0],
        [-30, 29, 0],
        [-34, -6, 7],
        [22, 60, 0],
        [30, 29, 0],
        [34, 0, 1],
    ]
    for p in world:
        p[0] *= 0.96
    world[9][1] -= 3
    bind = [world[0]] + [
        list(np.array(world[i]) - world[PARENTS[i]]) for i in range(1, 16)
    ]
    result["world"] = world
    result["bind"] = [[float(x) for x in p] for p in bind]
    return result


def make_body(field_gloves=None):
    b = Body()
    b.custom_uvs = {}
    rings = []
    n = 16
    # Pelvis, waist, lower ribcage, bust, shoulders, then trapezius/neck.
    specs = [
        (-8, 20.5, 11.4, 11.5),
        (6, 21.8, 11.8, 12.2),
        (24, 15.0, 9.3, 8.8),
        (36, 17.1, 11.2, 9.6),
        (47, 19.0, 13.5, 9.7),
        (55, 19.6, 11.3, 9.5),
        (64, 18.5, 8.8, 8.8),
        (68, 6.2, 5.8, 5.8),
    ]
    for r, (y, rx, front, back) in enumerate(specs):
        points = []
        weights = []
        for k in range(n):
            a = k * 2 * math.pi / n
            sn, cs = math.sin(a), math.cos(a)
            z = (front if cs >= 0 else back) * cs
            # Subtle paired bust curvature, integrated into the chest surface.
            if r == 4 and cs > 0:
                z += 6.4 * math.exp(-(((abs(sn) - 0.48) / 0.24) ** 2))
            if r == 3 and cs > 0:
                z += 1.7 * math.exp(-(((abs(sn) - 0.48) / 0.26) ** 2))
            if r == 5 and cs > 0:
                z += 1.5 * math.exp(-(((abs(sn) - 0.48) / 0.27) ** 2))
            yy = y
            # A gentle clavicle rise, rather than a straight shoulder-to-neck cone.
            if r == 6:
                yy += 0.8 * max(0, cs) * (1 - abs(sn))
            points.append([rx * sn, yy, z])
            w = {0: 1.0} if y <= -8 else ({0: 0.65, 7: 0.35} if y == 6 else {7: 1.0})
            if r == 7:
                w = {7: 0.45, 8: 0.55}
            if r in (5, 6) and k in [2, 3, 4, 5, 11, 12, 13, 14]:
                j = 13 if k < 8 else 10
                weight = 0.35 if r == 6 else 0.25
                w = {7: 1 - weight, j: weight}
            weights.append(w)
        rings.append(b.ring(points, weights))
        if r:
            for k in range(n):
                # Open one socket on each side between chest and shoulder rings.
                if r == 6 and k in [2, 3, 4, 11, 12, 13]:
                    continue
                a = rings[r - 1][k]
                c = rings[r][k]
                d = rings[r][(k + 1) % n]
                e = rings[r - 1][(k + 1) % n]
                b.tri(a, c, d, "torso")
                b.tri(a, d, e, "torso")
    # A genuine crotch seam branches the pelvis into connected leg loops.
    crotch = b.vertex([0, -13, 0], {0: 1.0})
    for side, thigh, shin, foot in [(1, 4, 5, 6), (-1, 1, 2, 3)]:
        root = (
            [*rings[0][:9], crotch]
            if side == 1
            else [*rings[0][8:], rings[0][0], crotch]
        )
        theta0 = -math.pi / 4 if side == 1 else 3 * math.pi / 4
        # Eight deliberately spaced sides keep the front/side planes symmetric.
        previous = root
        specs = [
            (-21, 12, 10.5, 9.5, -0.5, {thigh: 1.0}),
            (-41, 12.6, 8.5, 7.8, 0.3, {thigh: 1.0}),
            (-64, 13, 5.6, 5.5, 1, {thigh: 0.5, shin: 0.5}),
            (-82, 13.4, 7.1, 6.8, -1.5, {shin: 1.0}),
            (-103, 13.2, 4.8, 4.9, -0.5, {shin: 1.0}),
            (-119, 13, 3.9, 4.2, 0, {shin: 0.55, foot: 0.45}),
            (-127, 13, 5.6, 12, 6, {foot: 1.0}),
            (-134, 13, 5.6, 13, 6, {foot: 1.0}),
        ]
        for y, cx, rx, rz, cz, w in specs:
            theta = [
                theta0 + k * 2 * math.pi / (6 if y <= -127 else 8)
                for k in range(6 if y <= -127 else 8)
            ]
            pts = []
            for a in theta:
                sn, cs = math.sin(a), math.cos(a)
                yy = y
                # Medial calf head sits lower; the knee has a small forward patella plane.
                if y == -82:
                    yy += 2.0 * side * sn
                z = cz + rz * cs
                if y == -64 and cs > 0.5:
                    z += 0.9 * cs
                if y == -41 and cs > 0.5:
                    z += 0.5 * cs
                pts.append([side * cx + rx * sn, yy, z])
            ring = b.ring(pts, w)
            b.bridge(previous, ring, "leg_top" if y == -21 else "leg")
            previous = ring
        b.cap(previous, "sole")
    # Shoulder sockets, rounded upper arms, elbows, forearms and connected hands.
    for side, upper, lower, hand in [(1, 13, 14, 15), (-1, 10, 11, 11)]:
        ix = [2, 3, 4, 5] if side == 1 else [14, 13, 12, 11]
        previous = [rings[6][k] for k in ix] + [rings[5][k] for k in reversed(ix)]
        theta = [math.pi / 4 + k * math.pi / 4 for k in range(8)]
        specs = [
            (53, 25, 6.4, 5.8, {upper: 1.0}),
            (41, 27.8, 5.7, 5.6, {upper: 1.0}),
            (29, 30, 4.3, 4.3, {upper: 0.5, lower: 0.5}),
            (17, 31.6, 5.1, 4.9, {lower: 1.0}),
            (
                0,
                34,
                3.0,
                2.5,
                ({lower: 0.5, hand: 0.5} if hand != lower else {lower: 1.0}),
            ),
            (-8, 34.2, 3.8, 2.5, {hand: 1.0}),
            (-17, 34, 2.9, 1.7, {hand: 1.0}),
        ]
        for y, cx, rx, rz, w in specs:
            if field_gloves and side < 0 and y == 0:
                w = {lower: 0.58, 12: 0.42}
            pts = []
            for a in theta:
                x = side * (cx + rx * math.sin(a))
                z = rz * math.cos(a) + (1 if y < 0 else 0)
                if y == 41:
                    z += 0.65 * max(0, math.cos(a)) - 0.35 * max(0, -math.cos(a))
                if y == 29:
                    z -= 0.8 * max(0, -math.cos(a))
                yy = y + 4.8 * math.sin(a) if y == 53 else y
                if y == 17:
                    yy += 1.4 * math.sin(a)
                if y == -17:
                    yy += 2.3 * abs(math.sin(a))
                if field_gloves and side < 0 and y == 0:
                    z += 2.0
                pts.append([x, yy, z])
            ring = b.ring(pts, w)
            if field_gloves and y == 0:
                b.bridge(previous, ring, "arm")
                field_gloves[side].stitch(b, previous, ring)
                break
            if y == -8:
                # Branch a real thumb from one open palm quad; all edges stay shared.
                for k in range(8):
                    if k == 5:
                        continue
                    a, c, d, e = (
                        previous[k],
                        ring[k],
                        ring[(k + 1) % 8],
                        previous[(k + 1) % 8],
                    )
                    b.tri(a, c, d, "hand")
                    b.tri(a, d, e, "hand")
                opening = [previous[5], previous[6], ring[6], ring[5]]
                base = np.mean([b.v[k] for k in opening], axis=0)
                tip = np.array([side * 28.0, -7.7, 5.4])
                # Keep the cross-section correspondence, with a tapered thumb tip.
                thumb = b.ring(
                    [tip + (np.array(b.v[k]) - base) * 0.42 for k in opening],
                    {hand: 1.0},
                )
                b.bridge(opening, thumb, "hand")
                b.cap(thumb, "hand")
            else:
                b.bridge(
                    previous,
                    ring,
                    "shoulder" if y == 53 else ("arm" if y >= 0 else "hand"),
                )
            previous = ring
        if not field_gloves:
            b.cap(previous, "fingers")
    # Neck to skull is connected. Front chin sits below the nape anatomically.
    # Rotate the neck loop to the same starting point as the face/skull loop.
    angles = [-math.pi / 2 + k * 2 * math.pi / 12 for k in [0, 1, 2, 3, 4, 5, 6, 8, 10]]
    neck = b.ring(
        [[4.9 * math.sin(a), 71, -1 + 5.0 * math.cos(a)] for a in angles],
        {8: 0.5, 9: 0.5},
    )
    top = rings[-1][12:] + rings[-1][:12]
    b.bridge(top, neck, "neck")
    previous = neck
    rows = [
        (76, 5.6, 1, 10.2, 5.5),
        (80, 7.8, 1, 12.4, 8),
        (85, 9.4, 1, 14.2, 10),
        (90, 10.4, 1, 14.0, 11),
        (95, 10.7, 1, 15.3, 11),
        (100, 10.1, 0, 12.8, 10),
    ]
    hidden_collapses = {}
    for r, (y, width, edge, front, rear) in enumerate(rows):
        pts = []
        for k, a in enumerate(angles):
            sn, cs = math.sin(a), math.cos(a)
            yy = y
            if r == 0:
                yy = 74.1 + 3.9 * (abs(sn) ** 1.5) if cs >= 0 else 79
            z = (
                edge + (front - edge) * max(0, cs) ** 0.7
                if cs >= 0
                else edge + rear * cs
            )
            if y == 85 and cs > 0:
                z += 2.2 * math.exp(-((sn / 0.25) ** 2))
            if y == 90 and cs > 0:
                z += 0.5 * math.exp(-((sn / 0.25) ** 2))
            pts.append([width * sn, yy - 3, z])
        ring = b.ring(pts, {9: 1.0})
        if r == 4:
            hidden_collapses[ring[-1]] = ring[-2]
        if r == 5:
            hidden_collapses.update({ring[-1]: ring[-2], ring[-2]: ring[6]})
        for k in range(len(angles)):
            reg = "face" if k < 6 and r <= 4 else ("scalp" if r >= 5 else "head")
            a = previous[k]
            c = ring[k]
            d = ring[(k + 1) % len(angles)]
            e = previous[(k + 1) % len(angles)]
            b.tri(a, c, d, reg)
            b.tri(a, d, e, reg)
        previous = ring
    b.cap(previous, "scalp")

    # Three covered rear-skull vertices fund the front shoulder plate surfaces.
    # The seven facial columns, facial UVs and visible hair are untouched.
    def remap(k):
        while k in hidden_collapses:
            k = hidden_collapses[k]
        return k

    faces = []
    regions = []
    for tri, region in zip(b.f, b.region):
        tri = [remap(k) for k in tri]
        if len(set(tri)) == 3:
            faces.append(tri)
            regions.append(region)
    kept = [i for i in range(len(b.v)) if i not in hidden_collapses]
    indices = {k: i for i, k in enumerate(kept)}
    b.v = [b.v[k] for k in kept]
    b.w = [b.w[k] for k in kept]
    b.f = [[indices[k] for k in tri] for tri in faces]
    b.region = regions
    b.custom_uvs = {indices[i]: uv for i, uv in b.custom_uvs.items() if i in indices}
    # Relax the shoulder fan and pelvic contour without changing connectivity.
    neighbors = [set() for _ in b.v]
    for tri in b.f:
        for a, c in zip(tri, tri[1:] + tri[:1]):
            neighbors[a].add(c)
            neighbors[c].add(a)
    v = np.array(b.v)
    mask = (np.abs(v[:, 0]) > 13) & (v[:, 1] > 49) & (v[:, 1] < 67)
    for _ in range(1):
        out = v.copy()
        for i in np.where(mask)[0]:
            out[i] = 0.8 * v[i] + 0.2 * v[list(neighbors[i])].mean(0)
        v = out
    b.v = v.tolist()
    for p in b.v:
        if p[1] < 69:
            p[0] *= 0.96
    b.orient()
    b.body_vertex_count = len(b.v)
    b.body_face_count = len(b.f)
    return b


def outfit(body, variant):
    b = copy.deepcopy(body)
    for i, (tri, region) in enumerate(zip(b.f, b.region)):
        p = np.array([b.v[k] for k in tri])
        x, y, z = p.mean(0)
        if region == "face":
            mat = "face"
        elif region == "head":
            mat = "cowl"
        elif region == "scalp":
            mat = "hair" if y > 96 else ("band" if z > 0 else "hair")
        elif region == "neck":
            mat = "skin" if variant == "ship" else "collar"
        elif region in ("torso", "shoulder"):
            mat = (
                ("ship_body" if z >= 0 else "ship_back")
                if variant == "ship"
                else ("armor_body" if z >= 0 else "armor_back")
            )
        elif region == "leg_top" and variant == "ship":
            mat = "ship_body" if z >= 0 else "ship_back"
        elif region in ("leg", "leg_top"):
            mat = "ship_leg" if variant == "ship" else "armor_leg"
        elif region == "sole":
            mat = "dark"
        else:
            mat = "ship_arm" if variant == "ship" else "armor_arm"
        b.m.append(mat)
    # Armor is shaped directly into the connected body shell, not floating plates.
    if variant == "armor":
        for i, p in enumerate(b.v):
            if 12 in b.w[i] or 15 in b.w[i]:
                continue
            x, y, z = p
            if 47 < y < 66 and abs(x) > 19:
                b.v[i][0] += math.copysign(0.8, x)
                b.v[i][1] += 0.65
                b.v[i][2] *= 1.06
            if -67 < y < -60 and z > 2:
                b.v[i][2] += 1.1
            if 0 < y < 24 and abs(x) > 26:
                center = math.copysign(32, x)
                b.v[i][0] = center + (x - center) * 1.07
                b.v[i][2] *= 1.07
            # Chest, thigh and shin shells use the existing contour vertices for depth.
            if 35 < y < 56 and 3 < abs(x) < 15 and z > 7:
                b.v[i][2] += 1.25 * math.exp(-(((y - 47) / 11) ** 2))
            if -44 < y < -18 and abs(x) > 18:
                b.v[i][0] += math.copysign(0.65, x)
            if -107 < y < -76 and z > 2:
                b.v[i][2] += 0.65
    b.j = [max(w, key=w.get) for w in b.w]
    return b

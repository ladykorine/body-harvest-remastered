"""Daisy's red ship uniform, fitted against the original 16-channel body."""

import math

import numpy as np


def _mixed_weights(weights, factors):
    result = {}
    for influences, factor in zip(weights, factors):
        for joint, weight in influences.items():
            result[joint] = result.get(joint, 0.0) + weight * factor
    pairs = sorted(result.items(), key=lambda item: -item[1])[:2]
    total = sum(w for _, w in pairs)
    return {j: w / total for j, w in pairs if w > 1e-10}


def _subdivide(body, selected):
    """Split selected edges on both incident faces, including the transition ring."""
    new_points = {}
    for tri, flag in zip(body.f, selected):
        if flag:
            for a, b in zip(tri, tri[1:] + tri[:1]):
                key = tuple(sorted((a, b)))
                if key not in new_points:
                    p = (np.array(body.v[a]) + body.v[b]) * 0.5
                    new_points[key] = body.vertex(
                        p, _mixed_weights([body.w[a], body.w[b]], [0.5, 0.5])
                    )
    faces, regions, materials = [], [], []
    for tri, region, material in zip(body.f, body.region, body.m):
        a, b, c = tri
        split = [
            new_points.get(tuple(sorted(edge))) for edge in [(a, b), (b, c), (c, a)]
        ]
        count = sum(i is not None for i in split)
        if count == 3:
            u, v, w = split
            pieces = [(a, u, w), (b, v, u), (c, w, v), (u, v, w)]
        elif count == 0:
            pieces = [tri]
        else:
            # Rotate the indices so that the common split-edge arrangement is first.
            i = next(k for k in range(3) if (split[k] is None) == (count == 2))
            a, b, c = tri[i:] + tri[:i]
            u, v, w = split[i:] + split[:i]
            pieces = (
                [(a, u, c), (u, b, c)]
                if count == 1
                else [(c, w, v), (w, a, b), (w, b, v)]
            )
        faces.extend(pieces)
        regions.extend([region] * len(pieces))
        materials.extend([material] * len(pieces))
    body.f, body.region, body.m = [list(t) for t in faces], regions, materials


def refine_ship_body(body):
    """Increase contour resolution around the rib cage without moving the face or joints."""
    _subdivide(body, [region == "torso" for region in body.region])
    selected = []
    for tri, region in zip(body.f, body.region):
        x, y, z = np.mean([body.v[i] for i in tri], axis=0)
        selected.append(region == "torso" and z > 4 and 32 < y < 57)
    _subdivide(body, selected)

    # Evaluate the dressed rib cage with a gradual upper slope, gently rounded
    # paired volumes and a continuous transition into the upper abdomen.
    # Blend to the original at the shoulder socket, waist, flanks and back.
    torso = {k for tri, r in zip(body.f, body.region) if r == "torso" for k in tri}
    for k in sorted(torso):
        x, y, z = body.v[k]
        if z <= 0 or not 24 < y < 64:
            continue
        heights = [24, 36, 47, 55, 64]
        radius = 0.96 * np.interp(y, heights, [15, 17.1, 19, 19.6, 18.5])
        rib = np.interp(
            y, [24, 32, 37, 45, 53, 59, 64], [9.3, 10.1, 10.9, 11.4, 10.8, 9.7, 8.8]
        )
        v = min(1.0, abs(x) / radius)
        # The upper surface runs back toward the clavicle and outward toward
        # the axilla; the lower arc flows back toward the lower ribs.
        center_x = 7.15 + 0.105 * (y - 45)
        spread_y = 8.8 if y < 45 else 12.8
        mound = 7.15 * math.exp(
            -(((abs(x) - center_x) / 6.55) ** 2) - ((y - 45) / spread_y) ** 2
        )
        target = rib * math.sqrt(max(0.0, 1.0 - v * v)) + mound
        blend = min(1.0, (y - 24) / 8, (64 - y) / 7, max(0.0, (0.95 - v) / 0.17))
        body.v[k][2] += (target - z) * blend
    body.j = [max(w, key=w.get) for w in body.w]
    body.body_vertex_count = len(body.v)
    body.body_face_count = len(body.f)
    return body


class _FittingSurface:
    """Exact bind-surface intersections and skin weights for garment pattern points."""

    def __init__(self, mesh, materials, side=0):
        count = mesh.body_face_count
        faces = [
            f for f, mat in zip(mesh.f[:count], mesh.m[:count]) if mat in materials
        ]
        if side:
            faces = [tri for tri in faces if side * sum(mesh.v[k][0] for k in tri) > 0]
        self.ids = np.asarray(faces)
        self.points = np.asarray(mesh.v)[self.ids]
        self.weights = mesh.weights
        self.a = self.points[:, 0]
        self.e = self.points[:, 1] - self.a
        self.f = self.points[:, 2] - self.a
        normal = np.cross(self.e, self.f)
        self.normals = normal / np.linalg.norm(normal, axis=1)[:, None]

    def hit(self, origin, direction):
        cross = np.cross(direction, self.f)
        denominator = np.einsum("ij,ij->i", self.e, cross)
        inv = np.divide(
            1.0,
            denominator,
            out=np.zeros_like(denominator),
            where=abs(denominator) > 1e-9,
        )
        offset = origin - self.a
        u = np.einsum("ij,ij->i", offset, cross) * inv
        q = np.cross(offset, self.e)
        v = np.dot(q, direction) * inv
        t = np.einsum("ij,ij->i", self.f, q) * inv
        hits = (
            (abs(denominator) > 1e-9)
            & (u >= -1e-7)
            & (v >= -1e-7)
            & (u + v <= 1.0000001)
            & (t >= 0)
        )
        if not np.any(hits):
            raise ValueError(
                f"Garment pattern misses body at {origin} along {direction}"
            )
        i = np.argmin(np.where(hits, t, np.inf))
        w = _mixed_weights(
            [self.weights[k] for k in self.ids[i]], [1 - u[i] - v[i], u[i], v[i]]
        )
        return origin + direction * t[i], self.normals[i], w


def _append(mesh, rows, materials, close=False):
    """Face each raised panel outward; preserve its fit under blended joint motion."""
    first = len(mesh.v)
    width = len(rows[0])
    for row in rows:
        for p, _, w in row:
            mesh.v.append(p.tolist())
            mesh.weights.append(w)
            mesh.j.append(max(w, key=w.get))
    for r in range(len(rows) if close else len(rows) - 1):
        nxt = (r + 1) % len(rows)
        for lane, mat in enumerate(materials):
            a, b = first + r * width + lane, first + nxt * width + lane
            for tri in [[a, b, b + 1], [a, b + 1, a + 1]]:
                p = np.array([mesh.v[k] for k in tri])
                geometric = np.cross(p[1] - p[0], p[2] - p[0])
                normal = rows[r][lane][1] + rows[nxt][lane + 1][1]
                if geometric @ normal < 0:
                    tri.reverse()
                mesh.f.append(tri)
                mesh.m.append(mat)


def _bezier(start, control, end, steps):
    t = np.linspace(0.0, 1.0, steps + 1)[:, None]
    return (1 - t) ** 2 * np.asarray(start) + 2 * t * (1 - t) * control + t * t * end


def _binding(
    mesh, surface, path, width, thickness, material="ship_binding", back=False
):
    # Parallel rails produce a rolled lip with a slender shaded edge. All four
    # rails are projected independently so they hug the concave parts too.
    n = np.array([0.0, 0.0, 1.0 if back else -1.0])
    rows = []
    for i, pt in enumerate(path):
        tangent = path[min(i + 1, len(path) - 1)] - path[max(0, i - 1)]
        across = np.array([-tangent[1], tangent[0]]) / np.linalg.norm(tangent)
        row = []
        profile = (
            [(-1.0, 0.08), (-0.58, 0.75), (0.32, 1.0), (1.0, 0.10)]
            if width > 0.3
            else [(-1.0, 0.12), (0.0, 1.0), (1.0, 0.12)]
        )
        for lane, lift in profile:
            x, y = pt + across * width * lane
            p, normal, w = surface.hit(np.array([x, y, -90.0 if back else 90.0]), n)
            # Press the curved end of the front neckline against the waist.
            taper = (
                min(1.0, 0.22 + 0.78 * max(0.0, y - 18.0) / 7.0)
                if width > 0.3 and not back
                else 1.0
            )
            row.append((p + normal * ((0.10 + thickness * lift) * taper), normal, w))
        rows.append(row)
    _append(mesh, rows, [material] * (len(rows[0]) - 1))


def _collar(mesh, surface, side, is_boot):
    # Stitch a continuous folded cuff around each boot/glove. The boot opening
    # follows the rising outer thigh edge of the original game costume.
    segments = 16 if is_boot else 12
    angle = np.arange(segments) * 2 * math.pi / segments
    rows = []
    for a in angle:
        d = np.array([math.sin(a), 0.0, math.cos(a)])
        if is_boot:
            cx, cz = side * 12.1, 0.0
            x_est = abs(cx + 8.1 * d[0])
            y = 5.0 - 140.0 * (190.0 - 74.0 * (x_est / 26.0) ** 1.24) / 512.0
            width = 2.25
        else:
            cx, cz = side * 30.5, 0.0
            y = 15.65 + 0.77 * (1.0 - d[2] ** 2)
            width = 1.32
        row = []
        for delta, lift in [
            (0.30, 0.27),
            (0.06, 0.70),
            (-0.35, 0.82),
            (-1.0, 0.58),
            (-1.15, 0.27),
        ]:
            origin = np.array([cx, y + delta * width, cz]) + d * 18.0
            p, normal, w = surface.hit(origin, -d)
            row.append((p + d * (lift + (0.18 if is_boot else 0.09)), normal, w))
        rows.append(row)
    _append(mesh, rows, ["ship_binding"] * 4, close=True)


def _shoulder_strap(mesh, surface, side):
    # A sewn cloth bridge continues the front straps over each shoulder. The
    # outer rails roll down into the shirt; the three central panels follow
    # the clavicle toward the back and keep their interpolated shoulder weights.
    rows = []
    for angle in np.linspace(1.28, -1.30, 13):
        direction = np.array([0.0, math.cos(angle), math.sin(angle)])
        row = []
        for cross, lift in [(-1.0, 0.24), (-0.78, 0.55), (0.78, 0.56), (1.0, 0.24)]:
            x = side * (12.33 + 1.22 * cross)
            origin = np.array([x, 61.5, 0.0]) + direction * 45
            pos, normal, w = surface.hit(origin, -direction)
            row.append((pos + direction * lift, normal, w))
        rows.append(row)
    _append(mesh, rows, ["ship_binding", "ship_satin", "ship_binding"])
    # Low-profile metal sliders around the strap just forward of the shoulder.
    # Open centers show the red strap running through the hardware.
    for a, b in [(1.00, 1.05), (0.77, 0.82)]:
        metal = []
        for angle in (a, b):
            direction = np.array([0.0, math.cos(angle), math.sin(angle)])
            row = []
            for cross, lift in [
                (-1.15, 0.57),
                (-0.97, 0.85),
                (0.97, 0.85),
                (1.15, 0.57),
            ]:
                origin = (
                    np.array([side * (12.33 + 1.22 * cross), 61.5, 0.0])
                    + direction * 45
                )
                pos, normal, w = surface.hit(origin, -direction)
                row.append((pos + direction * lift, normal, w))
            metal.append(row)
        _append(mesh, metal, ["bezel"] * 3)
    for cross in [-1.0, 1.0]:
        metal = []
        for angle in np.linspace(0.77, 1.05, 4):
            direction = np.array([0.0, math.cos(angle), math.sin(angle)])
            row = []
            for edge in [-0.09, 0.09]:
                origin = (
                    np.array([side * (12.33 + 1.22 * (cross + edge)), 61.5, 0.0])
                    + direction * 45
                )
                pos, normal, w = surface.hit(origin, -direction)
                row.append((pos + direction * 0.78, normal, w))
            metal.append(row)
        _append(mesh, metal, ["bezel"])


def add_ship_garment(mesh):
    torso = _FittingSurface(mesh, {"ship_body", "ship_back"})

    # Convert the patterns directly from the ship uniform's original atlas.
    def pattern(p):
        return (np.asarray(p) - [256, 0]) * [54 / 512, -82 / 512] + [0, 70]

    left = np.vstack(
        [
            _bezier([153, 33], [156, 68], [164, 105], 5),
            _bezier([164, 105], [184, 158], [202, 198], 7)[1:],
            _bezier([202, 198], [220, 242], [220, 331], 9)[1:],
        ]
    )
    bottom = _bezier([220, 331], [256, 350], [292, 331], 7)
    right = left[::-1].copy()
    right[:, 0] = 512 - right[:, 0]
    neckline = pattern(np.vstack([left, bottom[1:], right[1:]]))
    _binding(mesh, torso, neckline, 0.48, 0.49)
    for side in (-1, 1):
        # Raised elastic around the leg opening, with the back and front cuts
        # following the same arc around the lateral hip.
        hip = _bezier([0.0, 350.0], [155.0, 390.0], [235.0, 512.0], 27)
        hip = pattern(hip[(hip[:, 0] >= 76) & (hip[:, 0] <= 229)])[::2]
        hip[:, 0] *= side
        for back_side in (False, True):
            _binding(mesh, torso, hip, 0.24, 0.18, back=back_side)
        _shoulder_strap(mesh, torso, side)
        # Dart shaping picked out in the red fabric only.
        dart = _bezier([4.8, 11.6], [12.0, 14.1], [13.9, 23.8], 9)
        dart[:, 0] *= side
        _binding(mesh, torso, dart, 0.18, 0.19)
        bust_seam = _bezier([6.5, 36.0], [13.9, 35.6], [16.6, 47.2], 8)
        bust_seam[:, 0] *= side
        _binding(mesh, torso, bust_seam, 0.19, 0.21)
        # Twins of the subtle tailored princess seams on the back.
        back = np.vstack(
            [
                _bezier([11.5, 62.3], [10.7, 54.4], [9.7, 45.0], 6),
                _bezier([9.7, 45.0], [8.95, 34.0], [9.4, 20.2], 8)[1:],
            ]
        )
        back[:, 0] *= side
        _binding(mesh, torso, back, 0.26, 0.29, back=True)
        arms = _FittingSurface(mesh, {"ship_arm"}, side)
        legs = _FittingSurface(mesh, {"ship_leg"}, side)
        _collar(mesh, arms, side, False)
        _collar(mesh, legs, side, True)

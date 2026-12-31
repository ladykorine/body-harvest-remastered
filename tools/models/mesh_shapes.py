"""Surface tools for Adam's formed armor, machined fittings and flexible panels."""

import math
import numpy as np


def unit(v):
    return v / max(float(np.linalg.norm(v)), 1e-9)


class Geometry:
    def __init__(self):
        self.v, self.f, self.m, self.j, self.weights = [], [], [], [], []
        self.custom_uvs = {}
        self.normal_seams = []

    def surface(self, points, triangles, material, joint, uv, center=None):
        """Add one smoothing group. A center gives closed convex shells outward winding."""
        points = np.asarray(points, dtype=float)
        base = len(self.v)
        self.v.extend(points.tolist())
        self.j.extend([joint] * len(points))
        self.weights.extend([{joint: 1.0} for _ in points])
        self.custom_uvs.update(
            {base + k: [float(u), float(v)] for k, (u, v) in enumerate(uv)}
        )
        for a, b, c in triangles:
            n = np.cross(points[b] - points[a], points[c] - points[a])
            if n @ n < 1e-9:
                continue
            if center is not None and n @ (points[[a, b, c]].mean(axis=0) - center) < 0:
                b, c = c, b
            self.f.append([base + a, base + b, base + c])
            self.m.append(material)

    def panel(self, outline, normal, depth, material, joint, bevel=0.65, rim=None):
        """Convex stamped plate built from a face outline and an offset rim."""
        outline = np.array(outline, dtype=float)
        n = unit(np.array(normal, dtype=float))
        center = outline.mean(0)
        size = np.linalg.norm(outline - center, axis=1)
        inset = (outline - center) * np.minimum(
            0.22, bevel / np.maximum(size[:, None], 0.1)
        )
        inner = outline - inset + n * bevel
        back = outline - n * depth
        count = len(outline)
        axis = unit(outline[1] - outline[0])
        across = unit(np.cross(n, axis))
        uv = lambda pts: [(p @ axis / 25, p @ across / 25) for p in pts]
        triangles = [(0, k, k + 1) for k in range(1, count - 1)]
        self.surface(inner, triangles, material, joint, uv(inner), center - n * depth)
        self.surface(back, triangles, material, joint, uv(back), center + n * bevel)
        for a in range(count):
            b = (a + 1) % count
            for row1, row2, mat in [
                (inner, outline, rim or material),
                (outline, back, material),
            ]:
                pts = np.array([row1[a], row1[b], row2[b], row2[a]])
                self.surface(
                    pts,
                    [(0, 1, 2), (0, 2, 3)],
                    mat,
                    joint,
                    uv(pts),
                    center - n * depth * 0.4,
                )

    def loft(self, rows, material, joint, sharp=False, caps=True, vtiles=1):
        """Bridge corresponding cross-sections with closed circumferential UVs."""
        rows = np.array(rows, float)
        nr, nc, _ = rows.shape
        ctr = rows.mean(axis=(0, 1))

        def strip(subrows, uv):
            nn, ns = len(subrows), len(subrows[0])
            tris = []
            for r in range(nn - 1):
                for c in range(ns - 1):
                    a = r * ns + c
                    tris.extend(((a, a + 1, a + ns + 1), (a, a + ns + 1, a + ns)))
            flat = np.reshape(subrows, (-1, 3))
            centers = rows.mean(axis=1)
            for i, (a, b, c) in enumerate(tris):
                ring = a // ns
                midpoint = (centers[ring] + centers[ring + 1]) * 0.5
                n = np.cross(flat[b] - flat[a], flat[c] - flat[a])
                if n @ (flat[[a, b, c]].mean(axis=0) - midpoint) < 0:
                    tris[i] = (a, c, b)
            self.surface(flat, tris, material, joint, uv)

        if sharp:
            for k in range(nc):
                uv = [(kk, vtiles * r / (nr - 1)) for r in range(nr) for kk in (0, 1)]
                strip(rows[:, [k, (k + 1) % nc], :], uv)
        else:
            pts = np.concatenate((rows, rows[:, :1, :]), axis=1)
            uv = [
                (k / nc, vtiles * r / (nr - 1))
                for r in range(nr)
                for k in range(nc + 1)
            ]
            base = len(self.v)
            strip(pts, uv)
            self.normal_seams.extend(
                (base + r * (nc + 1), base + r * (nc + 1) + nc) for r in range(nr)
            )
        if caps:
            for end in (0, -1):
                ring = rows[end]
                tangent = unit(ring[1] - ring[0])
                cross = unit(np.cross(tangent, ring.mean(0) - ring[0]))
                up = unit(np.cross(tangent, cross))
                uv = [(p @ tangent / 24, p @ up / 24) for p in ring]
                self.surface(
                    ring,
                    [(0, k, k + 1) for k in range(1, nc - 1)],
                    material,
                    joint,
                    uv,
                    ctr,
                )

    def rings(self, specs, mat, j, sides=12, power=1, sharp=False, caps=True, vtiles=1):
        rows = []
        for x, y, z, rx, rz in specs:
            row = []
            for i in range(sides):
                a = 2 * math.pi * i / sides
                s, c = math.sin(a), math.cos(a)
                row.append(
                    [
                        x + rx * math.copysign(abs(s) ** power, s),
                        y,
                        z + rz * math.copysign(abs(c) ** power, c),
                    ]
                )
            rows.append(row)
        self.loft(rows, mat, j, sharp, caps, vtiles)

    def tube(self, points, radii, material, joint, sides=8, sharp=False):
        """Oriented rings on an arbitrary centerline, useful for rims, hoses and pins."""
        points = np.array(points, dtype=float)
        ref = np.array([0.0, 1.0, 0.0])
        if abs(unit(points[-1] - points[0]) @ ref) > 0.82:
            ref = np.array([1.0, 0.0, 0.0])
        rings = []
        for i, (p, r) in enumerate(zip(points, radii)):
            axis = unit(points[min(len(points) - 1, i + 1)] - points[max(i - 1, 0)])
            tx = unit(np.cross(axis, ref))
            ty = unit(np.cross(axis, tx))
            if np.isscalar(r):
                r = (r, r)
            rings.append(
                [
                    p + tx * r[0] * math.cos(a) + ty * r[1] * math.sin(a)
                    for a in np.arange(sides) * (2 * math.pi / sides)
                ]
            )
        self.loft(rings, material, joint, sharp=sharp)

    def rectangle(
        self,
        center,
        horizontal,
        vertical,
        material,
        joint,
        normal,
        depth=1.0,
        bevel=0.5,
    ):
        center, h, v = map(
            lambda p: np.asarray(p, float), (center, horizontal, vertical)
        )
        self.panel(
            [center - h - v, center + h - v, center + h + v, center - h + v],
            normal,
            depth,
            material,
            joint,
            bevel,
        )

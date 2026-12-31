"""Fit the playable Adam glove shells to Daisy's field rig, in native wrist space."""

import numpy as np

from n64_fit import limb


def unit(vector):
    return vector / np.linalg.norm(vector)


def finger_line(point):
    # The four curled fingers are stacked along the stock, sloping down
    # towards their tips. Positive Z is forward in both native wrist frames.
    return point[1] + 0.28 * (point[2] - 8.0)


def knuckle_weight(point, side):
    front = np.clip((point[2] - 3.0) / 4.5, 0.0, 1.0)
    outer = np.clip((side * point[0] + 7.0) / 5.0, 0.0, 1.0)
    return front * outer


def sculpt_knuckles(vertices, faces, side):
    # Cut the existing skin along each fold. Neighbors share the cut vertex,
    # including at the ends of a crease. The thumbs keep their donor shape.
    points = list(vertices)
    for level in (-0.3, -1.9, -3.5, -5.1, -6.7):
        intersections = {}
        refined = []
        for triangle in faces:
            section = {}
            for i, a in enumerate(triangle):
                b = triangle[(i + 1) % 3]
                da, db = finger_line(points[a]) - level, finger_line(points[b]) - level
                if da * db >= 0.0:
                    continue
                t = da / (da - db)
                point = (1.0 - t) * points[a] + t * points[b]
                if min(t, 1.0 - t) < 0.045 or knuckle_weight(point, side) < 0.12:
                    continue
                edge = tuple(sorted((a, b)))
                if edge not in intersections:
                    intersections[edge] = len(points)
                    points.append(point)
                section[i] = intersections[edge]
            if len(section) == 2:
                # a-b is the unsplit edge. The two new points cut off c.
                i = next(i for i in range(3) if i not in section)
                a, b, c = np.roll(triangle, -i)
                bc, ca = section[(i + 1) % 3], section[(i + 2) % 3]
                refined.extend([(c, ca, bc), (a, b, bc), (a, bc, ca)])
            elif section:
                i, mid = next(iter(section.items()))
                a, b, c = np.roll(triangle, -i)
                refined.extend([(a, mid, c), (mid, b, c)])
            else:
                refined.append(triangle)
        faces = refined
    points = np.array(points)
    faces = np.array(faces)
    normals = np.zeros_like(points)
    a, b, c = points[faces].transpose(1, 0, 2)
    for indices in faces.T:
        np.add.at(normals, indices, np.cross(b - a, c - a))
    normals /= np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1.0e-8)
    for i, point in enumerate(points):
        along = finger_line(point)
        creases = sum(np.exp(-(((along - y) / 0.65) ** 2)) for y in (-0.3, -3.5, -6.7))
        pads = sum(np.exp(-(((along - y) / 1.1) ** 2)) for y in (1.3, -1.9, -5.1, -8.3))
        points[i] += (
            normals[i] * knuckle_weight(point, side) * (0.24 * pads - 0.46 * creases)
        )
    return points, faces


class FieldGlove:
    def __init__(self, adam, joint, side, drafted, pivots):
        self.joint = joint
        self.side = side
        self.wrist = pivots[joint]
        # Seat the firing glove against both native stock profiles. The
        # opposite glove retains the donor's relaxed support-hand placement.
        self.grip_offset = np.array([0.0, 0.0, 3.8 if side < 0 else 0.0])
        self.drafted = np.asarray(drafted["world"])
        self.pivots = pivots

        # Take just the cinematic-derived fist surface in its native wrist frame.
        points = (np.asarray(adam["positions"]) - adam["world"][joint]) / adam["scale"]
        faces = np.asarray(adam["triangles"])
        materials = np.asarray(adam["materials"])
        rigid = (np.asarray(adam["skinJoints"])[:, 0] == joint) & (
            np.asarray(adam["skinWeights"])[:, 0] == 1.0
        )
        on_hand = rigid[faces].all(axis=1)
        body = np.arange(len(faces)) < adam["bodyTriangleCount"]
        shell = faces[body & on_hand & (materials == "glove")]

        # Weld the donor's UV seams, then remove its proximal pole so the
        # glove and wrist share an open rim instead of overlapping closed caps.
        vertices, indices = np.unique(
            points[shell].reshape(-1, 3), axis=0, return_inverse=True
        )
        triangles = indices.reshape(-1, 3)
        pole = vertices[:, 1].argmax()
        cap = (triangles == pole).any(axis=1)
        rim = np.setdiff1d(triangles[cap], [pole])
        vertices, self.faces = sculpt_knuckles(vertices, triangles[~cap], side)
        self.origin = vertices[rim].mean(axis=0)
        self.points = vertices
        self.rim = rim
        self.pole = pole

    def fit(self, points):
        # Uniform scaling preserves the inclination of Adam's folded fingers.
        # Center each cuff on the fitted sleeve as it exits the bracer.
        return (points - self.origin) * 0.80 + 4.8 * self.forearm + self.grip_offset

    def leather_uv(self, point):
        # Keep the base leather smooth over the wrist and thumb. The three
        # painted stitches on the finger panel follow the sculpted folds.
        donor = (point - 4.8 * self.forearm - self.grip_offset) / 0.80 + self.origin
        width = 0.45 - 0.17 * knuckle_weight(donor, self.side)
        length = np.clip(0.847 - 0.017 * (finger_line(donor) + 3.5), 0.778, 0.945)
        return [float(width), float(length)]

    def stitch(self, body, forearm, sleeve):
        # Follow the sleeve through the mouth of the red gauntlet. Daisy's
        # forearm surface curves forward from its skeletal elbow-to-wrist line.
        chain = [self.joint, self.joint - 1, self.joint - 2]
        centers = [
            np.mean([body.v[i] for i in ring], axis=0) * [0.96, 1.0, 1.0]
            for ring in (sleeve, forearm)
        ]
        at_wrist, at_forearm = [
            limb(
                p, self.drafted, self.pivots, chain, [1.0, 0.95, 0.95], [1.0, 1.0, 1.04]
            )
            for p in centers
        ]
        mouth = at_wrist + 0.4 * (at_forearm - at_wrist)
        self.forearm = unit(mouth - self.wrist)
        outward = np.array([float(self.side), 0.0, 0.0])
        self.width = unit(outward - self.forearm * (outward @ self.forearm))
        self.front = self.side * np.cross(self.width, self.forearm)
        self.pattern_origin = centers[0] - 10.0 * self.forearm
        points = self.fit(self.points)

        def vertex(local, forearm_weight=0.0):
            position = self.pattern_origin + local
            position[0] /= 0.96  # The common body pattern applies its X scale last.
            weights = {self.joint: 1.0 - forearm_weight}
            if forearm_weight:
                weights[self.joint - 1] = forearm_weight
            idx = body.vertex(position, weights)
            body.custom_uvs[idx] = self.leather_uv(local)
            return idx

        angles = np.pi / 4 + np.arange(8) * np.pi / 4
        wrist = [
            vertex(
                7.3 * self.forearm
                + 0.15 * self.grip_offset
                + 3.25 * np.sin(a) * self.width
                + 2.95 * np.cos(a) * self.front,
                0.48,
            )
            for a in angles
        ]
        body.bridge(sleeve, wrist, "hand")

        indices = {
            i: vertex(point, 0.18 if i in self.rim else 0.0)
            for i, point in enumerate(points)
            if i != self.pole
        }
        for a, b, c in self.faces:
            body.tri(indices[a], indices[b], indices[c], "hand")
        # Walk the rim in the sleeve's angular order, from the same first ray.
        offset = points[self.rim] - points[self.rim].mean(axis=0)
        angles = np.arctan2(offset @ self.width, offset @ self.front)
        order = np.argsort(angles % (2 * np.pi))
        body.bridge(wrist, [indices[self.rim[k]] for k in order], "hand")


def field_gloves(adam, drafted, pivots):
    return {
        side: FieldGlove(adam, joint, side, drafted, pivots)
        for joint, side in [(12, -1), (15, 1)]
    }

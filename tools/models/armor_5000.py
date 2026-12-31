"""Daisy's field equipment, sculpted in native bind-pose units (+Z forward)."""

import math
import numpy as np


class SuitSurface:
    """Fit hardware to the actual suit triangles and interpolate their skin weights."""

    def __init__(self, mesh):
        indices = np.array(mesh.f[: mesh.body_face_count])
        self.materials = np.array(mesh.m[: mesh.body_face_count])
        positions = np.array(mesh.v)[indices]
        self.origin = positions[:, 0]
        self.e1 = positions[:, 1] - self.origin
        self.e2 = positions[:, 2] - self.origin
        self.indices = indices
        self.weights = mesh.weights

    def hit(self, origin, direction, materials):
        direction = np.asarray(direction, dtype=float)
        ray_cross = np.cross(direction, self.e2)
        det = np.einsum("ij,ij->i", self.e1, ray_cross)
        inverse = np.divide(1.0, det, out=np.zeros_like(det), where=np.abs(det) > 1e-8)
        delta = np.asarray(origin) - self.origin
        u = np.einsum("ij,ij->i", delta, ray_cross) * inverse
        cross = np.cross(delta, self.e1)
        v = (cross @ direction) * inverse
        t = np.einsum("ij,ij->i", self.e2, cross) * inverse
        valid = (
            (np.abs(det) > 1e-8)
            & (u >= -1e-7)
            & (v >= -1e-7)
            & (u + v <= 1.0000001)
            & (t > 0)
            & np.isin(self.materials, materials)
        )
        if not valid.any():
            raise ValueError(
                f"Field shell missed {materials} at {origin}, ray {direction}"
            )
        # A limb ray starts inside its sleeve. The nearest exit belongs to this
        # limb even when an opposite limb lies on the same ray.
        i = int(np.argmin(np.where(valid, t, np.inf)))
        totals = {}
        for coeff, k in zip((1 - u[i] - v[i], u[i], v[i]), self.indices[i]):
            for j, w in self.weights[k].items():
                totals[j] = totals.get(j, 0.0) + float(coeff) * w
        pairs = sorted(totals.items(), key=lambda jw: -jw[1])[:2]
        denom = sum(w for _, w in pairs if w > 1e-7)
        skin = {j: w / denom for j, w in pairs if w > 1e-7}
        return np.asarray(origin) + t[i] * direction, direction, skin


def add_loft(mesh, rings, materials, caps, *, reverse=False):
    """Join corresponding loops of (position, weights) and seal both ends."""
    vertices = [p for ring in rings for p, _ in ring]
    weights = [w for ring in rings for _, w in ring]
    sides = len(rings[0])
    triangles, names = [], []

    def face(triangle, material):
        triangles.append(triangle)
        names.append(material)

    if caps[0]:
        for k in range(1, sides - 1):
            face([0, k + 1, k], caps[0])
    for r, material in enumerate(materials):
        for k in range(sides):
            a = r * sides + k
            b = r * sides + (k + 1) % sides
            face([a, b, b + sides], material)
            face([a, b + sides, a + sides], material)
    if caps[1]:
        last = (len(rings) - 1) * sides
        center = np.mean(vertices[last:], axis=0)
        vertices.append(center)
        avg = {
            j: sum(w.get(j, 0.0) for w in weights[last:]) / sides
            for j in set().union(*weights[last:])
        }
        pairs = sorted(avg.items(), key=lambda item: -item[1])[:2]
        weights.append({j: w / sum(x for _, x in pairs) for j, w in pairs})
        for k in range(sides):
            face([last + k, last + (k + 1) % sides, len(vertices) - 1], caps[1])
    # Use signed volume for closed shells so mirrored pieces light identically.
    pos = np.asarray(vertices)
    tri = np.asarray(triangles)
    volume = np.einsum(
        "ij,ij->i", pos[tri[:, 0]], np.cross(pos[tri[:, 1]], pos[tri[:, 2]])
    ).sum()
    if (caps[0] and caps[1] and volume < 0) or reverse:
        triangles = [t[::-1] for t in triangles]
    start = len(mesh.v)
    mesh.add(vertices, triangles, names[0], 7)
    mesh.m[-len(names) :] = names
    mesh.weights[start:] = weights
    mesh.j[start:] = [max(w, key=w.get) for w in weights]


def inset_plate(mesh, sample, outline, heights, materials, *, origin=None, lift=None):
    """Concentric backed rims and a convex center, draped onto the suit."""
    outline = np.asarray(outline, dtype=float)
    center = np.mean(outline, axis=0) if origin is None else np.asarray(origin)
    rings = []
    for fraction, relief in heights:
        ring = []
        for uv in center + fraction * (outline - center):
            p, direction, weights = sample(*uv)
            extra = lift(uv) if lift else 0.0
            ring.append((p + direction * (relief + extra), weights))
        rings.append(ring)
    start = len(mesh.v)
    add_loft(mesh, rings, materials[1:-1], (materials[0], materials[-1]))
    if materials[-1] == "armor_enamel":
        # These solid guards each carry one broad lacquer reflection. Assign it
        # in the plate chart so the reflection curves around the outer limbs.
        uv = np.concatenate(
            [center + scale * (outline - center) for scale, _ in heights]
            + [center[None, :]]
        )
        uv = 0.015 + 0.97 * (uv - outline.min(0)) / (outline.max(0) - outline.min(0))
        uv[:, 1] = 1 - uv[:, 1]
        mesh.custom_uvs.update({start + i: t.tolist() for i, t in enumerate(uv)})


def add_chest(mesh, suit):
    # Outlines come from the paired pearl cradles and red caps in armor_body.
    # Keeping the atlas projection fixes the highlights and rivets to the metal.
    cup = [
        (120, 102),
        (139, 83),
        (164, 76),
        (185, 80),
        (206, 94),
        (227, 122),
        (240, 150),
        (247, 174),
        (246, 194),
        (235, 213),
        (215, 225),
        (193, 229),
        (169, 222),
        (147, 209),
        (128, 189),
        (117, 168),
        (111, 139),
    ]
    red = [
        (122, 100),
        (143, 82),
        (165, 77),
        (186, 81),
        (205, 94),
        (218, 115),
        (226, 136),
        (211, 151),
        (193, 172),
        (178, 190),
        (163, 201),
        (149, 200),
        (138, 192),
        (123, 170),
        (115, 147),
        (114, 124),
    ]

    def cradle_lift(uv):
        offset = (np.asarray(uv) - [177, 152]) / [75, 86]
        return 1.35 + 2.0 * max(0, 1 - np.dot(offset, offset))

    cup = [cup[i] for i in (0, 2, 3, 5, 7, 8, 9, 10, 12, 13, 14, 15, 16)]
    red = [red[i] for i in (0, 2, 3, 4, 6, 7, 9, 10, 12, 13, 14, 15)]
    for side in (-1, 1):

        def surface(u, v):
            x = side * (27 - u * 54 / 512)
            y = 70 - v * 82 / 512
            p, n, w = suit.hit([x, y, 0], [0.0, 0.0, 1.0], ["armor_body"])
            # Round the original low-poly thorax ridge below the hard molding.
            r2 = ((abs(x) - 8.3) / 7.7) ** 2 + ((y - 47) / 10.4) ** 2
            dome = math.sqrt(max(0.0, 1 - r2))
            p[2] += max(0.0, 11.8 + 7.1 * dome - p[2]) * dome**1.8
            return p, n, w

        inset_plate(
            mesh,
            surface,
            cup,
            [(0.99, -0.55), (1, 1.28), (0.94, 1.72), (0.62, 2.55), (0.27, 3.15)],
            ["dark", "dark", "armor_rim", "armor_body", "armor_body", "armor_body"],
        )
        inset_plate(
            mesh,
            surface,
            red,
            [(0.98, -0.6), (1, 0.3), (0.95, 0.78), (0.6, 1.85), (0.24, 2.15)],
            ["dark", "dark", "armor_body", "armor_body", "armor_body", "armor_body"],
            lift=cradle_lift,
        )


def add_pauldrons(mesh, world):
    """Build the lined deltoid shells on the finished, narrower shoulder sockets."""
    suit = SuitSurface(mesh)
    sleeves = ["armor_body", "armor_back", "armor_arm"]
    for side, joint, material in [
        (-1, 10, "armor_pauldron_right"),
        (1, 13, "armor_pauldron"),
    ]:
        pivot = np.asarray(world[joint], dtype=float) + [0.0, -2.0, 0.0]
        large = side < 0
        radii = np.array([12.8, 13.0, 12.5]) if large else np.array([10.7, 11.2, 10.8])
        rings, uvs = [], []
        # A low front and rear skirt surrounds the shoulder. The medial edge
        # climbs toward the clavicle to leave the collar and hair clear.
        sides = 16
        angles = np.arange(sides) * (2 * math.pi / sides)

        def sample(fraction, a):
            outward, front = math.cos(a), math.sin(a)
            edge = 101.0 + 16.0 * outward - 66.0 * max(-outward, 0.0) ** 1.15
            theta = math.radians(edge) * fraction
            d = np.array(
                [
                    side * outward * math.sin(theta),
                    math.cos(theta),
                    front * math.sin(theta),
                ]
            )
            target, _, weights = suit.hit(pivot, d, sleeves)
            length = 1.0 / np.linalg.norm(d / radii)
            # Keep the inner edge close to the mount and allow a deeper
            # turned lip over the front and back of the larger insignia plate.
            minimum = np.linalg.norm(target - pivot) + 2.3
            radius = max(length, minimum)
            return target, d, weights, radius

        # The first contour is a buried seat for the elastomer gasket. Its
        # continuous skirt joins the sleeve to the metal return and crown.
        courses = [
            (1.0, "seat"),
            (1.0, "gasket"),
            (0.98, "rim"),
            (0.94, "enamel"),
            (0.72, "enamel"),
            (0.48, "enamel"),
            (0.23, "enamel"),
        ]
        for fraction, layer in courses:
            ring = []
            for a in angles:
                target, d, weights, radius = sample(fraction, a)
                if layer == "seat":
                    point = target - 0.45 * d
                    if 8 in weights:
                        # The medial lip sits on the clavicle below the neck.
                        weights[7] = weights.get(7, 0.0) + weights.pop(8)
                elif layer == "gasket":
                    point = pivot + (radius - 0.75) * d
                elif layer == "rim":
                    point = pivot + radius * d
                else:
                    point = pivot + (radius + 0.22) * d
                if layer != "seat":
                    # The crown clears the arm as it raises. Its lateral lip
                    # follows the humerus more strongly than its medial edge.
                    # The front of the larger insignia shell also follows the
                    # weapon arm on the two-handed aim.
                    local = point - pivot
                    if large:
                        point = (
                            pivot
                            + local * [1.126, 1.041, 1.110]
                            + [side * 3.006, 1.621, 0.353]
                        )
                        medial = np.clip(-side * (point[0] - pivot[0]) / 8.0, 0.0, 1.0)
                        w = (
                            0.607
                            + 0.284 * side * local[0] / 11.0
                            - 0.100 * local[1] / 12.0
                            + 0.319 * local[2] / 11.0
                        )
                        # Tuck the medial crown under the lowered bob; the
                        # front rim shares the arm motion in the overhead pose.
                        w = (
                            np.clip(w, 0.115, 0.975)
                            - 0.034
                            - 0.128 * (point[2] - pivot[2]) / 11.0
                        )
                        point += [side * (-0.55 + 1.7 * medial), -1.65, 0.60]
                    else:
                        point = (
                            pivot
                            + local * [1.176, 1.216, 1.035]
                            + [side * 3.856, 0.209, 2.222]
                        )
                        w = (
                            0.584
                            + 0.285 * side * local[0] / 11.0
                            - 0.098 * local[1] / 12.0
                            + 0.031 * local[2] / 11.0
                        )
                    w = float(np.clip(w, 0.025, 0.975))
                    weights = {7: 1 - w, joint: w}
                ring.append((point, weights))
                azimuth = (a - 0.88 + math.pi) % (2 * math.pi) - math.pi
                u = 0.5 + 0.68 * math.sin(
                    np.clip(azimuth, -math.pi / 2, math.pi / 2)
                ) * math.sqrt(1 - d[1] ** 2)
                v = 0.46 + (math.acos(d[1]) - 1.12) / 1.7
                uvs.append(np.clip([u, v], 0.012, 0.988).tolist())
            rings.append(ring)
        start = len(mesh.v)
        add_loft(
            mesh,
            rings,
            ["dark", "dark", "armor_rim", material, material, material],
            ("dark", material),
        )
        # The whole emblem occupies the forward/outward face of the larger
        # shell. Its UV chart is independent of the cap's animation.
        uvs.append([0.5, 0.012])
        mesh.custom_uvs.update({start + i: uv for i, uv in enumerate(uvs)})


def add_center_and_belt(mesh):
    # The chamfered bezel and lens are one closed accessory with shared edges.
    rings = []
    for rx, ry, z in [
        (4.15, 5.1, 9.5),
        (4.55, 5.52, 12.6),
        (4.32, 5.30, 14.25),
        (3.28, 4.16, 14.35),
        (2.93, 3.77, 14.62),
        (1.58, 2.08, 15.3),
    ]:
        rings.append(
            [
                ([rx * math.cos(a), 33.5 + ry * math.sin(a), z], {7: 1.0})
                for a in np.arange(12) * 2 * math.pi / 12
            ]
        )
    add_loft(
        mesh,
        rings,
        ["bezel", "bezel", "bezel", "bezel", "reactor"],
        ("bezel", "reactor"),
    )
    mesh.tube(
        [[-8, 96, -6], [-8, 101, -6]], [1.7, 1.4], "cowl", 9, 4, caps=(False, True)
    )
    mesh.tube(
        [[-8, 100, -6], [-9, 119, -6]],
        [0.55, 0.45],
        "antenna",
        9,
        4,
        caps=(False, False),
    )
    mesh.tube(
        [[-8.98, 118.5, -6], [-9.2, 122.5, -6]],
        [0.65, 0.55],
        "signal",
        9,
        4,
        caps=(False, True),
    )
    # Three eight-sided belt contours match the waist and buckle in the atlas.
    rings = []
    for y, depth in [(11.5, 2.0), (14.0, 2.9), (16.5, 2.0)]:
        t = (y - 6) / 18
        rx = (21.8 + (15.0 - 21.8) * t) * 0.96
        front = 11.8 + (9.3 - 11.8) * t
        back = 12.2 + (8.8 - 12.2) * t
        ring = []
        for a in np.arange(8) * math.pi / 4:
            sn, cs = math.sin(a), math.cos(a)
            ring.append(
                (
                    [(rx + depth) * sn, y, ((front if cs >= 0 else back) + depth) * cs],
                    {7: 1.0},
                )
            )
        rings.append(ring)
    first = len(mesh.f)
    add_loft(mesh, rings, ["armor_belt", "armor_belt"], (None, None))
    for i in range(first, len(mesh.f)):
        if np.mean([mesh.v[k][2] for k in mesh.f[i]]) < 0:
            mesh.m[i] = "armor_belt_back"


def limb_sampler(suit, side, arm):
    def sample(angle, y):
        if arm:
            x = (
                np.interp(y, [-2, 17, 29, 41, 53], [34.0, 31.6, 30.0, 27.8, 25.0])
                * 0.96
            )
            z = 0.0
            material = "armor_arm"
        else:
            x = (
                np.interp(
                    y,
                    [-119, -103, -82, -64, -41, -21],
                    [13.0, 13.2, 13.4, 13.0, 12.6, 12.0],
                )
                * 0.96
            )
            z = np.interp(
                y, [-119, -103, -82, -64, -41, -21], [0, -0.5, -1.5, 1, 0.3, -0.5]
            )
            material = "armor_leg"
        a = math.radians(angle)
        return suit.hit(
            [side * x, y, z], [side * math.sin(a), 0.0, math.cos(a)], [material]
        )

    return sample


def add_limb_plates(mesh, suit):
    # Angles are measured from the shin toward the outside of each limb. These
    # curved charts let a plate cross the silhouette and wrap around the side.
    upper = [
        (12, 49),
        (39, 52),
        (78, 52),
        (112, 47),
        (127, 41),
        (114, 36),
        (79, 32),
        (44, 33),
        (23, 38),
        (10, 45),
    ]
    thigh = [
        (27, -23),
        (48, -21.8),
        (81, -21.3),
        (111, -23),
        (119, -30),
        (112, -39),
        (93, -46),
        (65, -50),
        (43, -45),
        (33, -35),
        (24, -28),
    ]
    knee = [
        (-53, -63),
        (-36, -60),
        (0, -58.7),
        (37, -60),
        (57, -63),
        (55, -67),
        (30, -70),
        (0, -72),
        (-31, -70),
        (-52, -67),
    ]
    shin = [
        (-53, -77),
        (-36, -72),
        (-5, -71),
        (36, -74),
        (54, -82),
        (48, -93),
        (22, -104),
        (0, -109),
        (-18, -105),
        (-37, -97),
        (-48, -88),
    ]
    for side in (-1, 1):
        arm = limb_sampler(suit, side, True)
        leg = limb_sampler(suit, side, False)

        def panel(attachment, outline, material, rise, edge):
            levels = [(0.96, -0.15), (1, 1.25), (0.91, 1.48), (0.44, rise + 0.12)]
            inset_plate(
                mesh,
                attachment,
                outline,
                levels,
                ["dark", "dark", edge, material, material],
            )

        panel(arm, upper, "armor_enamel", 1.7, "armor_enamel")
        panel(leg, thigh, "armor_enamel", 2.15, "armor_enamel")
        panel(leg, knee, "armor_leg", 2.0, "armor_rim")
        panel(leg, shin, "armor_leg", 1.35, "armor_enamel")
        # Tapered leather gauntlet with hard flared lip and articulated wrist.
        # The original gauntlet atlas supplies its wrap, rivet and clasp.
        rings = []
        for y, relief in [
            (7.8, -0.25),
            (7.45, 0.86),
            (8.6, 1.25),
            (11.1, 1.20),
            (18.3, 1.58),
            (21.1, 1.88),
            (22.3, 1.75),
            (22.0, -0.15),
        ]:
            ring = []
            for a in np.arange(10) * 36:
                tilted_y = y + 0.045 * y * math.cos(math.radians(a - 35))
                p, n, w = arm(a, tilted_y)
                ring.append((p + n * (relief + (0.8 if relief > 0 else 0)), w))
            rings.append(ring)
        # Inside faces are seated against the sleeve; connect the two inner
        # lips into a tube so the wrist and elbow openings remain real.
        add_cuff(mesh, rings, side)
        ankle = [
            (-70, -114),
            (-46, -112),
            (-8, -113),
            (31, -113),
            (68, -111),
            (87, -113),
            (65, -117),
            (29, -119),
            (-4, -119),
            (-40, -117),
            (-62, -117),
        ]
        inset_plate(
            mesh,
            leg,
            ankle,
            [(1.0, 0.05), (0.94, 0.75), (0.52, 1.1)],
            ["dark", "dark", "armor_rim", "armor_rim"],
        )
        if side > 0:
            for y in [-80, -87, -94, -101]:
                strap = [
                    (-45, y + 1),
                    (-16, y + 0.15),
                    (17, y + 0.45),
                    (48, y + 2.2),
                    (46, y + 0.15),
                    (15, y - 1.8),
                    (-18, y - 2.12),
                    (-43, y - 1.0),
                ]
                inset_plate(
                    mesh,
                    leg,
                    strap,
                    [(1.0, 1.20), (0.88, 2.07)],
                    ["dark", "dark", "armor_enamel"],
                )


def add_cuff(mesh, rings, side):
    first_vertex = len(mesh.v)
    add_loft(
        mesh,
        rings,
        [
            "dark",
            "armor_rim",
            "armor_arm",
            "armor_arm",
            "armor_arm",
            "armor_enamel",
            "dark",
        ],
        (None, None),
        reverse=side < 0,
    )
    n = len(rings[0])
    last = first_vertex + n * (len(rings) - 1)
    for k in range(n):
        j = (k + 1) % n
        faces = [
            [last + k, last + j, first_vertex + j],
            [last + k, first_vertex + j, first_vertex + k],
        ]
        if side < 0:
            faces = [f[::-1] for f in faces]
        mesh.f.extend(faces)
        mesh.m.extend(["dark", "dark"])


def add_armor(mesh):
    suit = SuitSurface(mesh)
    first = len(mesh.v)
    add_chest(mesh, suit)
    chest = range(first, len(mesh.v))
    # Original separation between the undersuit and the two raised shells.
    for i in chest:
        mesh.v[i][2] += 1.1
    add_limb_plates(mesh, suit)
    add_center_and_belt(mesh)
    return chest


def fit_chest_depth(mesh, shells):
    # Compress forward relief in the fitted torso's depth axis. Apply the
    # same deformation to the undersuit and both layers of each guard.
    torso = {
        i
        for face, mat in zip(mesh.f[: mesh.body_face_count], mesh.m)
        if mat == "armor_body"
        for i in face
    }
    for i in torso.union(shells):
        x, y, z = mesh.v[i]
        if z > 9.0:
            blend = np.interp(y, [22.0, 30.0, 52.0, 57.0], [0.0, 1.0, 1.0, 0.0])
            blend *= np.interp(abs(x), [15.0, 19.0], [1.0, 0.0])
            mesh.v[i][2] -= 0.38 * (z - 9.0) * blend

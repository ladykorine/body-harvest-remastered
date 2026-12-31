"""Fit the field and ship outfits to the local rig."""

import numpy as np
import math
from source_model import load
from anatomy import make_body, outfit, pattern_rig


class Mesh:
    def __init__(self, v=None, f=None, m=None, j=None):
        self.custom_uvs = {}
        self.v = list(v) if v is not None else []
        self.f = f or []
        self.m = m or []
        self.j = j or []

    def add(self, v, f, mat, joint):
        if hasattr(self, "weights"):
            self.weights.extend([{joint: 1.0} for _ in v])
        n = len(self.v)
        self.v.extend([list(p) for p in v])
        self.f.extend([[x + n for x in t] for t in f])
        self.m.extend([mat] * len(f))
        self.j.extend([joint] * len(v))

    def tube(self, points, radii, mat, joint, sides=6, caps=(True, True)):
        vs = []
        for i, p in enumerate(points):
            tangent = (
                np.array(points[min(i + 1, len(points) - 1)]) - points[max(0, i - 1)]
            )
            tangent = tangent / np.linalg.norm(tangent)
            ref = np.array([0, 0, 1.0])
            if abs(tangent @ ref) > 0.95:
                ref = np.array([1.0, 0, 0])
            u = np.cross(tangent, ref)
            u /= np.linalg.norm(u)
            w = np.cross(tangent, u)
            r = radii[i]
            r = (r, r) if isinstance(r, (int, float)) else r
            vs.extend(
                [
                    np.array(p) + u * math.cos(a) * r[0] + w * math.sin(a) * r[1]
                    for a in np.arange(sides) * 2 * math.pi / sides
                ]
            )
        fs = []
        for i in range(len(points) - 1):
            for k in range(sides):
                a = i * sides + k
                b = i * sides + (k + 1) % sides
                c = b + sides
                d = a + sides
                fs.extend([[a, b, c], [a, c, d]])
        if caps[0]:
            fs.extend([[0, k + 1, k] for k in range(1, sides - 1)])
        z = (len(points) - 1) * sides
        if caps[1]:
            fs.extend([[z, z + k, z + k + 1] for k in range(1, sides - 1)])
        self.add(vs, fs, mat, joint)


# Canonical glTF units: 0.0074 m per native unit, y-up, +z forward.
SCALE = 0.0074


def final_model(mesh, source, name):
    v = np.array(mesh.v)
    f = np.array(mesh.f)
    j = np.array(mesh.j)
    normals = np.zeros_like(v)
    for tri in f:
        n = np.cross(v[tri[1]] - v[tri[0]], v[tri[2]] - v[tri[0]])
        normals[tri] += n
    lens = np.linalg.norm(normals, axis=1)
    normals /= np.maximum(lens[:, None], 1e-9)
    js = []
    ws = []
    for weights in mesh.weights:
        pairs = list(weights.items())
        js.append([k for k, w in pairs] + [0] * (4 - len(pairs)))
        ws.append([w for k, w in pairs] + [0.0] * (4 - len(pairs)))
    return {
        "name": name,
        "positions": (v * SCALE).tolist(),
        "normals": normals.tolist(),
        "triangles": f.tolist(),
        "materials": mesh.m,
        "joints": j.tolist(),
        "skinJoints": js,
        "skinWeights": ws,
        "bind": (np.array(source["bind"]) * SCALE).tolist(),
        "world": (np.array(source["world"]) * SCALE).tolist(),
        "parents": source["parents"],
        "jointNames": source["names"],
        "scale": SCALE,
        "triangleCount": len(f),
        "bodyVertexCount": mesh.body_vertex_count,
        "bodyTriangleCount": mesh.body_face_count,
        "customUVs": {str(k): uv for k, uv in mesh.custom_uvs.items()},
        "revision": 5,
    }


def uv_for(p, mat):
    p = np.array(p) / SCALE
    if mat == "face":
        return [(p[0] + 11) / 22, (98 - p[1]) / 28]
    if mat in ("ship_body", "ship_back"):
        return [(p[0] + 27) / 54, (70 - p[1]) / 100]
    if mat in ("armor_body", "armor_back"):
        return [(p[0] + 27) / 54, (70 - p[1]) / 82]
    if mat in ("ship_arm", "armor_arm"):
        return [(p[2] + 9) / 18, (66 - p[1]) / 84]
    if mat == "ship_leg":
        return [abs(p[0]) / 26, (5 - p[1]) / 140]
    if mat == "armor_leg":
        # Right and left boots share a material; each occupies half of its atlas.
        return [0.5 + p[0] / 52, (5 - p[1]) / 140]
    if mat == "collar":
        return [(p[0] + 6) / 12, (80 - p[1]) / 14]
    if mat == "reactor":
        return [(p[0] + 3.15) / 6.3, (37.65 - p[1]) / 8.3]
    if mat == "hair":
        return [(p[0] + p[2] * 0.25) / 25, (107 - p[1]) / 65]
    if mat in ("armor_belt", "armor_belt_back"):
        return [(p[0] + 27) / 54, (16.5 - p[1]) / 5]
    if mat == "armor_pauldron_right":
        return [(p[0] + 36) / 26, (74 - p[1] + 0.42 * p[2]) / 33]
    if mat == "armor_pauldron":
        return [0.5 + (p[2] - 0.6) / 19, 0.5 + (p[0] - 21.9) / 20]
    return [p[0] / 28, p[1] / 40]


def vertex_uv(model, vertex, material):
    authored = model.get("customUVs", {}).get(str(vertex))
    return (
        authored
        if authored is not None
        else uv_for(model.get("patternPositions", model["positions"])[vertex], material)
    )


def build(rom, adam):
    from hair_5000 import hair as add_hair
    from armor_5000 import add_armor, add_pauldrons, fit_chest_depth
    from ship_5000 import refine_ship_body, add_ship_garment
    from field_gloves import field_gloves
    from n64_fit import costume_pivots, fit_costume, fit_rig, lift_shoulders

    native = load(rom)
    drafted = pattern_rig(native)
    pivots = costume_pivots(native)
    source = fit_rig(native, pivots)

    def variant(key, name):
        gloves = field_gloves(adam, drafted, pivots) if key == "armor" else None
        shaped = outfit(make_body(gloves), key)
        if key == "ship":
            refine_ship_body(shaped)
        mesh = Mesh(shaped.v, shaped.f, shaped.m, shaped.j)
        mesh.weights = shaped.w
        mesh.custom_uvs.update(shaped.custom_uvs)
        mesh.body_vertex_count = shaped.body_vertex_count
        mesh.body_face_count = shaped.body_face_count
        start = len(mesh.f)
        add_hair(mesh, field_armor=key == "armor")
        hair_end = len(mesh.f)
        if key == "armor":
            chest = add_armor(mesh)
        else:
            add_ship_garment(mesh)
        for i in range(mesh.body_vertex_count, len(mesh.v)):
            if mesh.weights[i].get(9) == 1.0:
                mesh.v[i][1] -= 3
        patterns = (np.asarray(mesh.v) * SCALE).tolist()
        fit_costume(mesh, drafted, pivots, ship=key == "ship", gloves=gloves)
        if key == "armor":
            fit_chest_depth(mesh, chest)
            add_pauldrons(mesh, pivots)
            patterns.extend((np.asarray(mesh.v[len(patterns) :]) * SCALE).tolist())
        lift_shoulders(mesh)
        model = final_model(mesh, source, name)
        model["patternPositions"] = patterns
        model["triangleBreakdown"] = {
            "body": start,
            "hair": hair_end - start,
            "equipment": len(mesh.f) - hair_end,
        }
        if model["triangleCount"] > 5000:
            raise ValueError(f"{name} exceeds the 5,000-triangle limit")
        return model

    red = variant("ship", "Daisy 5000 • Ship & capture")
    armored = variant("armor", "Daisy 5000 • Field armor")
    models = {"ship": red, "armor": armored}
    return source, models

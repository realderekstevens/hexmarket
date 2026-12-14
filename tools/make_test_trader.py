#!/usr/bin/env python3
"""Writes a small rigged test trader as a .glb, to check the game's
assets/traders/<profession>.glb override without Blender: a blocky figure
1.8 m tall, facing +Z, six bones (hips, head, arms, legs), vertex colours,
and two animations named "Idle" and "Walk". Standard library only.

    tools/make_test_trader.py build/assets/traders/scribe.glb
"""
import json, math, struct, sys

def box(lo, hi, color, joint):
    """Flat-shaded box: 6 faces x 2 triangles, each vertex with its face normal."""
    (x0, y0, z0), (x1, y1, z1) = lo, hi
    faces = [  # normal, four corners counter-clockwise seen from outside
        ((1, 0, 0), [(x1, y0, z0), (x1, y1, z0), (x1, y1, z1), (x1, y0, z1)]),
        ((-1, 0, 0), [(x0, y0, z1), (x0, y1, z1), (x0, y1, z0), (x0, y0, z0)]),
        ((0, 1, 0), [(x0, y1, z0), (x0, y1, z1), (x1, y1, z1), (x1, y1, z0)]),
        ((0, -1, 0), [(x0, y0, z1), (x0, y0, z0), (x1, y0, z0), (x1, y0, z1)]),
        ((0, 0, 1), [(x1, y0, z1), (x1, y1, z1), (x0, y1, z1), (x0, y0, z1)]),
        ((0, 0, -1), [(x0, y0, z0), (x0, y1, z0), (x1, y1, z0), (x1, y0, z0)]),
    ]
    out = []
    for n, q in faces:
        for i in (0, 1, 2, 0, 2, 3):
            out.append((q[i], n, color, joint))
    return out

SKIN, ROBE, DARK, HAIR, GOLD = (0.86, 0.66, 0.52, 1), (0.55, 0.22, 0.20, 1), (0.25, 0.20, 0.18, 1), (0.35, 0.24, 0.15, 1), (0.85, 0.70, 0.25, 1)
# joints: 0 hips, 1 head, 2 arm L, 3 arm R, 4 leg L, 5 leg R (L = +x, the figure's left as it faces +Z)
JOINTS = [("hips", None, (0, 0.92, 0)), ("head", 0, (0, 1.48, 0)),
          ("arm_L", 0, (0.25, 1.40, 0)), ("arm_R", 0, (-0.25, 1.40, 0)),
          ("leg_L", 0, (0.10, 0.92, 0)), ("leg_R", 0, (-0.10, 0.92, 0))]
tris = []
tris += box((-0.21, 0.88, -0.12), (0.21, 1.46, 0.12), ROBE, 0)          # body
tris += box((-0.22, 0.88, -0.13), (0.22, 0.95, 0.13), GOLD, 0)          # belt
tris += box((-0.11, 1.46, -0.11), (0.11, 1.74, 0.11), SKIN, 1)          # head
tris += box((-0.12, 1.70, -0.12), (0.12, 1.80, 0.12), HAIR, 1)          # hair
tris += box((-0.02, 1.57, 0.11), (0.02, 1.63, 0.15), SKIN, 1)           # nose: the front is +Z
for s, j in ((1, 2), (-1, 3)):
    tris += box((s * 0.21 - 0.05 if s > 0 else -0.30, 0.85, -0.05), (0.30 if s > 0 else s * 0.21 + 0.05, 1.42, 0.05), ROBE, j)
    tris += box((s * 0.255 - 0.035, 0.78, -0.035), (s * 0.255 + 0.035, 0.85, 0.035), SKIN, j)
for s, j in ((1, 4), (-1, 5)):
    tris += box((s * 0.10 - 0.07, 0.08, -0.07), (s * 0.10 + 0.07, 0.92, 0.07), DARK, j)
    tris += box((s * 0.10 - 0.07, 0.0, -0.07), (s * 0.10 + 0.07, 0.08, 0.13), DARK, j)

def quat_x(a):
    return (math.sin(a / 2), 0.0, 0.0, math.cos(a / 2))

def quat_y(a):
    return (0.0, math.sin(a / 2), 0.0, math.cos(a / 2))

def build(path):
    blob = bytearray()
    views, accessors = [], []

    def add(data, target=None):
        while len(blob) % 4: blob.append(0)
        views.append({"buffer": 0, "byteOffset": len(blob), "byteLength": len(data), **({"target": target} if target else {})})
        blob.extend(data)
        return len(views) - 1

    def accessor(fmt, rows, ctype, atype, extra=None):
        data = b"".join(struct.pack(fmt, *r) for r in rows)
        accessors.append({"bufferView": add(data), "componentType": ctype, "count": len(rows), "type": atype, **(extra or {})})
        return len(accessors) - 1

    pos = [v[0] for v in tris]
    a_pos = accessor("<3f", pos, 5126, "VEC3", {"min": [min(p[i] for p in pos) for i in range(3)], "max": [max(p[i] for p in pos) for i in range(3)]})
    a_nrm = accessor("<3f", [v[1] for v in tris], 5126, "VEC3")
    a_col = accessor("<4f", [v[2] for v in tris], 5126, "VEC4")
    a_jnt = accessor("<4B", [(v[3], 0, 0, 0) for v in tris], 5121, "VEC4")
    a_wgt = accessor("<4f", [(1.0, 0.0, 0.0, 0.0) for v in tris], 5126, "VEC4")

    def world(j):
        x, y, z = JOINTS[j][2]
        return x, y, z
    ibm = []
    for j in range(len(JOINTS)):
        x, y, z = world(j)
        ibm.append((1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -x, -y, -z, 1))  # column-major
    a_ibm = accessor("<16f", ibm, 5126, "MAT4")

    nodes = []
    for j, (name, parent, w) in enumerate(JOINTS):
        pw = JOINTS[parent][2] if parent is not None else (0, 0, 0)
        node = {"name": name, "translation": [w[0] - pw[0], w[1] - pw[1], w[2] - pw[2]]}
        kids = [k for k, jj in enumerate(JOINTS) if jj[1] == j]
        if kids: node["children"] = kids
        nodes.append(node)
    nodes.append({"name": "trader", "mesh": 0, "skin": 0})

    # Animations: 1 s idle (head turns, a breath), 0.8 s walk (arms and legs swing).
    anims = []
    def channel_set(name, length, curves, steps=16):
        times = [length * i / steps for i in range(steps + 1)]
        a_t = accessor("<f", [(t,) for t in times], 5126, "SCALAR", {"min": [0.0], "max": [length]})
        samplers, channels = [], []
        for joint, fn in curves:
            a_q = accessor("<4f", [fn(t / length) for t in times], 5126, "VEC4")
            samplers.append({"input": a_t, "output": a_q, "interpolation": "LINEAR"})
            channels.append({"sampler": len(samplers) - 1, "target": {"node": joint, "path": "rotation"}})
        anims.append({"name": name, "samplers": samplers, "channels": channels})
    tau = 2 * math.pi
    channel_set("Idle", 2.0, [(1, lambda u: quat_y(0.35 * math.sin(tau * u))), (2, lambda u: quat_x(0.05 * math.sin(tau * u))), (3, lambda u: quat_x(-0.05 * math.sin(tau * u)))])
    channel_set("Walk", 0.8, [(4, lambda u: quat_x(0.5 * math.sin(tau * u))), (5, lambda u: quat_x(-0.5 * math.sin(tau * u))),
                              (2, lambda u: quat_x(-0.45 * math.sin(tau * u))), (3, lambda u: quat_x(0.45 * math.sin(tau * u)))])

    gltf = {
        "asset": {"version": "2.0", "generator": "hexmarket make_test_trader.py"},
        "scene": 0, "scenes": [{"nodes": [0, len(JOINTS)]}],
        "nodes": nodes,
        "meshes": [{"name": "trader", "primitives": [{"attributes": {"POSITION": a_pos, "NORMAL": a_nrm, "COLOR_0": a_col, "JOINTS_0": a_jnt, "WEIGHTS_0": a_wgt}, "material": 0}]}],
        "materials": [{"name": "cloth", "pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 1], "metallicFactor": 0, "roughnessFactor": 1}}],
        "skins": [{"joints": list(range(len(JOINTS))), "inverseBindMatrices": a_ibm, "skeleton": 0}],
        "animations": anims,
        "accessors": accessors, "bufferViews": views,
        "buffers": [{"byteLength": len(blob)}],
    }
    js = json.dumps(gltf, separators=(",", ":")).encode()
    js += b" " * (-len(js) % 4)
    while len(blob) % 4: blob.append(0)
    total = 12 + 8 + len(js) + 8 + len(blob)
    with open(path, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, total))
        f.write(struct.pack("<II", len(js), 0x4E4F534A)); f.write(js)
        f.write(struct.pack("<II", len(blob), 0x004E4942)); f.write(blob)
    print(f"{path}: {len(tris) // 3} triangles, {len(JOINTS)} bones, animations Idle and Walk")

if __name__ == "__main__":
    build(sys.argv[1] if len(sys.argv) > 1 else "test_trader.glb")

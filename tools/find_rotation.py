#!/usr/bin/env python3
"""Find a rotation of the hex grid relative to the Earth that puts all 12
pentagon tiles (the icosahedron vertices) in open ocean, as far from land as
possible. Prints a quaternion to paste into src/world.c (EARTH_GRID_ROTATION).

Coordinates match src/earth.c: x = cos(lat) sin(lon), y = sin(lat),
z = cos(lat) cos(lon).
"""
import math
import os
import random
import re

HERE = os.path.dirname(os.path.abspath(__file__))
src = open(os.path.join(HERE, "..", "src", "world_mask.h")).read()
body = src[src.index("world_mask_bits"):]
body = body[body.index("{") + 1:body.index("};")]
bits = bytes(int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]{2}", body))
LON, LAT = 1440, 720


def is_land(lat, lon):
    r = min(max(int(math.floor((lat + 90) * 4)), 0), LAT - 1)
    c = int(math.floor((lon + 180) * 4)) % LON
    i = r * LON + c
    return (bits[i >> 3] >> (i & 7)) & 1


def latlon(v):
    x, y, z = v
    return math.degrees(math.asin(max(-1, min(1, y)))), math.degrees(math.atan2(x, z))


def qrot(q, v):
    w, x, y, z = q
    vx, vy, vz = v
    # v' = q v q*
    tx = 2 * (y * vz - z * vy)
    ty = 2 * (z * vx - x * vz)
    tz = 2 * (x * vy - y * vx)
    return (vx + w * tx + (y * tz - z * ty),
            vy + w * ty + (z * tx - x * tz),
            vz + w * tz + (x * ty - y * tx))


t = (1 + 5 ** 0.5) / 2
raw = [(-1, t, 0), (1, t, 0), (-1, -t, 0), (1, -t, 0), (0, -1, t), (0, 1, t),
       (0, -1, -t), (0, 1, -t), (t, 0, -1), (t, 0, 1), (-t, 0, -1), (-t, 0, 1)]
ico = [tuple(c / math.sqrt(sum(k * k for k in v)) for c in v) for v in raw]

# Ring offsets (in degrees of arc) used to estimate distance to land.
RINGS = [(d, [(math.radians(d), math.radians(a)) for a in range(0, 360, 20)]) for d in (0, 2, 4, 6, 8, 10, 13, 16, 20)]


def dist_to_land(v):
    lat, lon = latlon(v)
    la, lo = math.radians(lat), math.radians(lon)
    best = 25
    for d, pts in RINGS:
        for dd, az in pts:
            la2 = math.asin(math.sin(la) * math.cos(dd) + math.cos(la) * math.sin(dd) * math.cos(az))
            lo2 = lo + math.atan2(math.sin(az) * math.sin(dd) * math.cos(la), math.cos(dd) - math.sin(la) * math.sin(la2))
            if is_land(math.degrees(la2), (math.degrees(lo2) + 540) % 360 - 180):
                return d
    return best


def score(q):
    return min(dist_to_land(qrot(q, v)) for v in ico)


def rand_quat(rng):
    u1, u2, u3 = rng.random(), rng.random(), rng.random()
    return (math.sqrt(u1) * math.cos(2 * math.pi * u3), math.sqrt(1 - u1) * math.sin(2 * math.pi * u2),
            math.sqrt(1 - u1) * math.cos(2 * math.pi * u2), math.sqrt(u1) * math.sin(2 * math.pi * u3))


def qmul(a, b):
    aw, ax, ay, az = a
    bw, bx, by, bz = b
    return (aw * bw - ax * bx - ay * by - az * bz, aw * bx + ax * bw + ay * bz - az * by,
            aw * by - ax * bz + ay * bw + az * bx, aw * bz + ax * by - ay * bx + az * bw)


def nudge(q, rng, deg):
    axis = [rng.gauss(0, 1) for _ in range(3)]
    n = math.sqrt(sum(a * a for a in axis))
    ang = math.radians(rng.uniform(-deg, deg)) / 2
    d = (math.cos(ang),) + tuple(math.sin(ang) * a / n for a in axis)
    return qmul(d, q)


def total(q):
    """Primary: worst pentagon distance; tiebreak: sum of all distances."""
    ds = [dist_to_land(qrot(q, v)) for v in ico]
    return (min(ds), sum(ds))


rng = random.Random(1300)
# Global random search, keep the best few as seeds for local refinement.
cands = sorted(((total(q), q) for q in (rand_quat(rng) for _ in range(6000))), reverse=True)[:12]
best_s, best_q = cands[0]
for s0, q0 in cands:
    cur_s, cur_q = s0, q0
    for step in (8, 4, 2, 1):
        for _ in range(250):
            q = nudge(cur_q, rng, step)
            s = total(q)
            if s > cur_s:
                cur_s, cur_q = s, q
    if cur_s > best_s:
        best_s, best_q = cur_s, cur_q
best_s = best_s[0]
print("min pentagon distance to land: %d deg" % best_s)
print("#define EARTH_GRID_ROTATION (Quaternion){ %.6ff, %.6ff, %.6ff, %.6ff }  /* x, y, z, w */"
      % (best_q[1], best_q[2], best_q[3], best_q[0]))
for v in ico:
    print("  pentagon at lat %6.1f lon %7.1f" % latlon(qrot(best_q, v)))

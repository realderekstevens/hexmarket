#!/usr/bin/env python3
"""bake_hydro.py - rivers and lakes for Europe from Natural Earth (public domain).

Usage:
    python3 tools/bake_hydro.py <dir with the Natural Earth GeoJSON> assets/earth/hydro.bin

Inputs (from github.com/nvkelso/natural-earth-vector, geojson/):
    ne_10m_rivers_lake_centerlines.geojson, ne_10m_rivers_europe.geojson,
    ne_10m_lakes.geojson, ne_10m_lakes_europe.geojson

Output, little endian:
    char[4] "HYD1"
    float lon0, lat0, step; int32 w, h       lake raster (cell (x, y) covers
                                             lon0 + x*step, lat0 + y*step)
    uint8 lakes[ceil(w*h / 8)]               1 bit per cell, row-major from the south
    int32 riverCount
    per river: float weight (0..1, 1 = the Rhine); int32 n; n x (float lon, float lat)

Man-made reservoirs are left out: in 1300 they didn't exist. Natural Earth
also tags natural lakes that are dammed today (Ilmen, Mjosa, Oulujarvi) as
reservoirs, so only those named as such are dropped. Lake centrelines (rivers
drawn across lakes) are left out, and so are lines from the Europe supplement
that retrace a river already in the main file (the Elbe and Rhine are in both).
"""
import json
import math
import struct
import sys

LON0, LON1, LAT0, LAT1, STEP = -12.0, 45.0, 42.0, 72.0, 0.02
MODERN = ("Reservoir", "Tekoj", "marios", "More", "Akkajaure")


def man_made(props):
    name = props.get("name")
    return props.get("featurecla") == "Reservoir" and (not name or any(m in name for m in MODERN))


def bucket(lon, lat, size=0.05):
    return (int(math.floor(lon / size)), int(math.floor(lat / size)))


def points(c):
    if not c:
        return
    if isinstance(c[0], (int, float)):
        yield c
    else:
        for x in c:
            yield from points(x)


def in_box(geom):
    return any(LON0 <= p[0] <= LON1 and LAT0 <= p[1] <= LAT1 for p in points(geom["coordinates"]))


def load(folder, name):
    with open(f"{folder}/{name}.geojson") as f:
        return [ft for ft in json.load(f)["features"] if ft["geometry"] and in_box(ft["geometry"])]


def lines_of(geom):
    if geom["type"] == "LineString":
        return [geom["coordinates"]]
    if geom["type"] == "MultiLineString":
        return geom["coordinates"]
    return []


def polygons_of(geom):
    if geom["type"] == "Polygon":
        return [geom["coordinates"]]
    if geom["type"] == "MultiPolygon":
        return geom["coordinates"]
    return []


def rasterize(mask, w, h, rings):
    """Even-odd scanline fill of one polygon (outer ring plus holes)."""
    ys = [p[1] for r in rings for p in r]
    y0 = max(0, int((min(ys) - LAT0) / STEP))
    y1 = min(h - 1, int((max(ys) - LAT0) / STEP) + 1)
    edges = []
    for r in rings:
        for i in range(len(r) - 1):
            (ax, ay), (bx, by) = r[i][:2], r[i + 1][:2]
            if ay != by:
                edges.append((ax, ay, bx, by))
    for y in range(y0, y1 + 1):
        cy = LAT0 + (y + 0.5) * STEP
        xs = []
        for ax, ay, bx, by in edges:
            if (ay <= cy < by) or (by <= cy < ay):
                xs.append(ax + (cy - ay) * (bx - ax) / (by - ay))
        xs.sort()
        for i in range(0, len(xs) - 1, 2):
            xa = max(0, int(math.ceil((xs[i] - LON0) / STEP - 0.5)))
            xb = min(w - 1, int(math.floor((xs[i + 1] - LON0) / STEP - 0.5)))
            row = y * w
            for x in range(xa, xb + 1):
                mask[row + x] = 1


def main():
    folder, out = sys.argv[1], sys.argv[2]
    w = int(round((LON1 - LON0) / STEP))
    h = int(round((LAT1 - LAT0) / STEP))

    mask = bytearray(w * h)
    lakes = 0
    for name in ("ne_10m_lakes", "ne_10m_lakes_europe"):
        for ft in load(folder, name):
            if man_made(ft["properties"]):
                continue
            for poly in polygons_of(ft["geometry"]):
                rasterize(mask, w, h, poly)
            lakes += 1

    rivers = []
    for ft in load(folder, "ne_10m_rivers_lake_centerlines"):
        p = ft["properties"]
        if p.get("featurecla") != "River":
            continue
        weight = min(1.0, max(0.3, 1.0 - (float(p.get("scalerank") or 9) - 2.0) * 0.09))
        rivers += [(weight, l) for l in lines_of(ft["geometry"])]
    # Index the main rivers' points to spot supplement lines that retrace them.
    seen = set()
    for _, line in rivers:
        for q in line:
            seen.add(bucket(q[0], q[1]))
    dropped = 0
    for ft in load(folder, "ne_10m_rivers_europe"):
        p = ft["properties"]
        if p.get("featurecla") != "River":
            continue
        weight = min(0.32, max(0.15, 0.32 - (float(p.get("min_zoom") or 7) - 6.0) * 0.12))
        for line in lines_of(ft["geometry"]):
            near = sum(1 for q in line if bucket(q[0], q[1]) in seen)
            if near > 0.6 * len(line):
                dropped += 1
                continue
            rivers.append((weight, line))
    print(f"dropped {dropped} duplicate river lines")

    bits = bytearray((w * h + 7) // 8)
    for i, v in enumerate(mask):
        if v:
            bits[i >> 3] |= 1 << (i & 7)

    with open(out, "wb") as f:
        f.write(b"HYD1")
        f.write(struct.pack("<fffii", LON0, LAT0, STEP, w, h))
        f.write(bits)
        f.write(struct.pack("<i", len(rivers)))
        npts = 0
        for weight, line in rivers:
            f.write(struct.pack("<fi", weight, len(line)))
            f.write(struct.pack(f"<{2 * len(line)}f", *[v for p in line for v in p[:2]]))
            npts += len(line)
    print(f"{lakes} lakes ({sum(mask)} cells), {len(rivers)} river lines, {npts} points -> {out}")


if __name__ == "__main__":
    main()

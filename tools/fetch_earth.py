#!/usr/bin/env python3
"""Download full-resolution Earth data for tools/bake_earth.c (stdlib only).

  * ETOPO1 elevation/bathymetry, 1 arc-minute (NOAA, public domain):
      10801 x 21601 grid points, rows south to north, lon -180..180
  * CHIRPS v2.0 annual precipitation, 0.05 degrees, 50S..50N (public domain):
      years 2016-2020, 2000 x 7200 cells each

Fetched from NOAA ERDDAP as DAP binary (.dods) in latitude bands, and written
as raw big-endian 32-bit values (the DAP payload as-is). Resumable: finished
pieces are skipped. About 1.2 GB.

Usage: python3 tools/fetch_earth.py [outdir]     (default: build/earth_raw)
"""
import os
import sys
import time
import urllib.request

ERDDAP = "https://coastwatch.pfeg.noaa.gov/erddap/griddap/"
ETOPO_ROWS, ETOPO_COLS = 10801, 21601
CHIRPS_ROWS, CHIRPS_COLS = 2000, 7200
YEARS = [2016, 2017, 2018, 2019, 2020]
BAND = 600  # rows per ETOPO request (~52 MB)


def fetch(url, tries=4):
    for attempt in range(tries):
        try:
            with urllib.request.urlopen(url, timeout=600) as r:
                return r.read()
        except Exception as e:  # network hiccups: back off and retry
            if attempt == tries - 1:
                raise
            print("   retry after error:", e)
            time.sleep(5 * (attempt + 1))


def dods_payload(data, count):
    """First array of a .dods response: two int32 lengths, then values."""
    i = data.find(b"Data:\n")
    if i < 0:
        raise RuntimeError("not a .dods response: " + data[:200].decode("latin-1"))
    i += 6
    n = int.from_bytes(data[i:i + 4], "big")
    if n != count:
        raise RuntimeError("expected %d values, got %d" % (count, n))
    return data[i + 8:i + 8 + 4 * count]


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "build", "earth_raw")
    os.makedirs(out, exist_ok=True)

    # ETOPO in bands, assembled into one file.
    etopo = os.path.join(out, "etopo_1m.be32")
    if not os.path.exists(etopo):
        parts = []
        for r0 in range(0, ETOPO_ROWS, BAND):
            r1 = min(r0 + BAND, ETOPO_ROWS) - 1
            part = os.path.join(out, "etopo_%05d.part" % r0)
            parts.append(part)
            if os.path.exists(part):
                continue
            t = time.time()
            url = ERDDAP + "etopo180.dods?altitude%%5B%d:1:%d%%5D%%5B0:1:%d%%5D" % (r0, r1, ETOPO_COLS - 1)
            data = dods_payload(fetch(url), (r1 - r0 + 1) * ETOPO_COLS)
            with open(part + ".tmp", "wb") as f:
                f.write(data)
            os.replace(part + ".tmp", part)
            print("ETOPO rows %5d-%5d  %.0f MB in %.0f s" % (r0, r1, len(data) / 1e6, time.time() - t))
        with open(etopo + ".tmp", "wb") as f:
            for part in parts:
                with open(part, "rb") as p:
                    f.write(p.read())
        os.replace(etopo + ".tmp", etopo)
        for part in parts:
            os.remove(part)
        print("wrote", etopo)

    # CHIRPS, one file per year.
    for y in YEARS:
        path = os.path.join(out, "chirps_005_%d.be32f" % y)
        if os.path.exists(path):
            continue
        t = time.time()
        url = (ERDDAP + "chirps20GlobalAnnualP05.dods?precip%%5B(%d-01-01)%%5D%%5B0:1:%d%%5D%%5B0:1:%d%%5D"
               % (y, CHIRPS_ROWS - 1, CHIRPS_COLS - 1))
        data = dods_payload(fetch(url), CHIRPS_ROWS * CHIRPS_COLS)
        with open(path + ".tmp", "wb") as f:
            f.write(data)
        os.replace(path + ".tmp", path)
        print("CHIRPS %d  %.0f MB in %.0f s" % (y, len(data) / 1e6, time.time() - t))
    print("all data in", os.path.normpath(out))


if __name__ == "__main__":
    main()

# Hexmarket

A merchant trading game on a hex-tiled globe of the medieval Earth (c. 1300).
Travel between real historical trade cities and trade with NPCs who each have
their own preferences.

Built in C11 with [raylib](https://www.raylib.com/) (rendering),
[Clay](https://github.com/nicbarker/clay) (layout) and
[raygui](https://github.com/raysan5/raygui) (controls).

## Status

Milestone 1 in progress. Working now:

- A hex globe of the Earth with about 10,000 tiles: geodesic sphere level 5,
  with the grid turned so all 12 pentagons sit in open ocean.
- Terrain from real data: land/water mask, ETOPO1 elevation, CHIRPS rainfall.
- 30 historical cities in 10 realms, with realm borders and coastlines.
- Orbit camera: drag to rotate (with momentum), scroll to zoom, hover and click to inspect.
- Nord dark HUD: top bar, details panel, map options, message log. Designed at
  1920×1080 and scaled to fit the window.

Coming next: the city screen, NPC stock and buying and selling, then caravan travel.

## Build

```sh
cmake -S . -B build              # fetches raylib 6.2 on first configure
cmake --build build -j
./build/hexmarket
```

Use `-DHEXMARKET_SYSTEM_RAYLIB=ON` to build against an installed raylib 6.2
instead of fetching it.

Controls: drag or WASD to rotate, scroll or +/- to zoom, click to inspect,
Tab toggles the details panel, F11 toggles borderless fullscreen.

`HEXMARKET_SCREENSHOT=out.png HEXMARKET_LOOK=lat,lon,zoom[,tile]` renders a
view, saves a screenshot and exits. Use tile `-2` to select the tile under
lat,lon.

## Layout

| Path | What |
|---|---|
| `src/hexsphere.c` | Icosphere subdivision, then hex/pentagon tiles with neighbour lists |
| `src/earth.c` | Lookups into the baked Earth data |
| `src/world.c` | `World` struct: terrain, realms, cities, border lines (no globals) |
| `src/globe.c` | Globe mesh, lighting shader, camera, picking, overlays |
| `src/ui.c` | Clay layout and renderer, raygui controls, Nord styling |
| `src/theme.h` | Nord palette |
| `tools/bake_earth.py` | Regenerates `src/earth_data.h` from NOAA ERDDAP |
| `tools/find_rotation.py` | Searches for the grid rotation that keeps pentagons at sea |

## Data and licences

- Elevation: ETOPO1 (NOAA), public domain. Rainfall: CHIRPS v2.0, public domain.
  Land mask: `global-land-mask` derived grid.
- Fonts: Noto Sans, SIL Open Font License (`assets/fonts/OFL.txt`).
- Clay (zlib) and raygui (zlib) are vendored in `vendor/` with their licences.

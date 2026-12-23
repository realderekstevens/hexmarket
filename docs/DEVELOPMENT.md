# Developing Hexmarket

## Tests

`ctest --test-dir build` (or `./build/test_economy --routes`).

## Screenshot and recording hooks

`HEXMARKET_SCREENSHOT=out.png HEXMARKET_LOOK=lat,lon,zoom[,tile]` renders a
view, saves a screenshot and exits. Use tile `-2` to select the tile under
lat,lon. Add `HEXMARKET_MARKET=1` to open the local market (and
`HEXMARKET_HAGGLE=1` to offer 85% of the price in coins; `HEXMARKET_MOUSE=x,y` holds the mouse there for hover states; `HEXMARKET_BALANCE=1` or `short` puts coins in the sample deal; `HEXMARKET_DRAG=spot,good` holds a tile as if dragged; `HEXMARKET_TALK=0..3` asks who/needs/advice/goodbye, with `HEXMARKET_REP=n` for reputation; `HEXMARKET_TRADER=i` picks a trader, `HEXMARKET_REACT=0..7` holds an expression), `HEXMARKET_TRAVEL=1` to set out for the
selected tile, `HEXMARKET_START=<city>` to begin elsewhere, `HEXMARKET_WORLD=0` to play
Earth instead of the Hanse (the default; screenshot runs always start there unless this is set), `HEXMARKET_BUY=cb` to buy a cog and a barge there, `HEXMARKET_SAIL=<ship>` to sail
it to the selected town, `HEXMARKET_LOAD=<good>:<n>` to fill ship 0's hold,
`HEXMARKET_CARGO=<ship>` to open the Cargo window (after any voyage),
`HEXMARKET_FIGURE=<npc>` to show a turntable of six 3D traders from that index (Left/Right pages, drag turns; `HEXMARKET_FIGURE_ORBIT=<rad>` fixes the angle, 0 = front), `HEXMARKET_PORTRAIT=<w>x<h>` with `HEXMARKET_FIGURE=<npc>` and `HEXMARKET_SCREENSHOT` saves that trader's market portrait at a slot of that size (add `HEXMARKET_FACES=1` for a labelled sheet of all eight expressions), `HEXMARKET_SCENE=<name>[:clicks]` to start a game and play that cutscene from assets/scenes (clicked on that many lines, choosing the first option), `HEXMARKET_PALETTE=0..3` for the Nord / Blue / Green / Black colours, Screenshot runs are silent. `HEXMARKET_COLLECTION=1` opens the Collection book, `HEXMARKET_TOWN=1` opens the Town screen, `HEXMARKET_MOVE=from,good,to,count,frame` moves goods in the market on that frame (spots: 0 their goods, 1 their offer, 2 your goods, 3 your offer, 4 concealed), `HEXMARKET_SEEN=<n>` (with `HEXMARKET_MARKET`) skips the first n traders in the day's queue, `HEXMARKET_REVISIT=<days>` (with `HEXMARKET_MARKET`) comes back to the market that many days later, `HEXMARKET_CLICKS=x,y,frame;...` to click raygui controls at window pixels (press on that frame, release the next), `HEXMARKET_PIXEL=1` for the pixel portraits in the market and the diamond marker on the map instead of the 3D trader and pack animals,
`HEXMARKET_FROM=<ship>` to trade from a hold, `HEXMARKET_DAY=<n>` to set the day, `HEXMARKET_SUPPLY=<good>:<units>` to record units sold into the
start town, `HEXMARKET_TO=<town>` to select a town, `HEXMARKET_NEWGAME=1` for the world picker, or
`HEXMARKET_GIVE=<good index>:<count>` to add goods, `HEXMARKET_ROUTE=lat,lon,lat,lon` to draw a route on the Hanse map, or `HEXMARKET_LEVEL=7` for the trading map's level, `HEXMARKET_OPTIONS=1` for the
Options screen, `HEXMARKET_MAPS=1` for the map menu, `HEXMARKET_MAP=1..3` to explore
the level 10 map (`HEXMARKET_FRAMES=n` sets the screenshot frame and logs FPS). Screenshot runs only write a
save if `HEXMARKET_SAVE` points somewhere.

`HEXMARKET_RECORD=<dir>` writes frames `<dir>/f0000.png`… at a fixed 30 fps timestep and exits (`HEXMARKET_RECORD_FRAMES=n`, default 150, after 20 warm-up frames). `HEXMARKET_SPIN=<rad/s>` turns the globe while it records, and `HEXMARKET_ZOOM_FROM=<zoom>` eases the camera in from that zoom to `HEXMARKET_LOOK`'s. The README clips were made this way, for example:

```sh
HEXMARKET_RECORD=build/rec_voyage HEXMARKET_WORLD=6 HEXMARKET_LOOK=55.3,5.5,1.55 \
  HEXMARKET_BUY=c HEXMARKET_TO=London HEXMARKET_SAIL=0 ./build/hexmarket
ffmpeg -framerate 30 -i build/rec_voyage/f%04d.png -vf "fps=20,scale=960:-1:flags=lanczos" \
  -c:v libwebp_anim -quality 70 -compression_level 6 -loop 0 docs/media/voyage.webp
```

Run them in a 1600×900 window so the shots match (on a tiling window manager, float the window first).

## Layout

| Path | What |
|---|---|
| `src/hexsphere.c` | Icosphere subdivision, then hex/pentagon tiles with neighbour lists |
| `src/earth.c` | Lookups into the baked Earth data |
| `src/world.c` | `World` struct: terrain, realms, cities, border lines (no globals) |
| `src/world_earth.c` | The Earth world c. 1300: realms, cities, bans, where goods come from |
| `src/world_hanse.c` | The Hanse world c. 1400: realms, towns and goods origins on the level 9 map |
| `src/goods.c` | Goods catalogue, tags, inventories, coins |
| `src/npc.c` | Professions, NPC generation, preferences, stock, prices |
| `src/trade.c` | Deal quotes and settlement |
| `src/travel.c` | Terrain travel costs, provisions and A* routes |
| `src/save.c` | Versioned save files (v5: the world, the town, your ships) |
| `src/vessel.c` | Cogs and barges: where they sail, voyages, holds, wages, buying and selling |
| `src/haggle.c` | Offers and counter-offers |
| `src/dialogue.c` | What traders say: who they are, their needs, advice |
| `src/looks.c` | Portrait part choices and trader mood |
| `src/portrait.c` | Pixel art portraits drawn in code, cached per trader |
| `src/icons.c` | Goods icon atlas (from `assets/goods/`) and the goods tile |
| `tools/import_goods_icons.sh` | Rebuilds `assets/goods/` from the CC0 icon set |
| `tools/draw_goods_icons.c` | Draws the goods icons the CC0 set lacks |
| `src/law.c` | Contraband and fines |
| `src/globe.c` | Globe mesh (chunked), shader-drawn hex grid, streaming LOD for huge maps, camera, picking |
| `src/geogrid.c` | Implicit icosahedral hex grid: tile positions, outlines and lookup without storage |
| `src/ui.c` | Clay layout and renderer, raygui controls, Nord styling, HUD |
| `src/ui_market.c` | Market screen |
| `tests/test_economy.c` | Headless checks for world, NPCs, deals and routes |
| `tests/test_geogrid.c` | The implicit grid covers the sphere exactly once (levels 1–12) |
| `src/theme.h` | Nord palette |
| `tools/bake_earth.py` | Regenerates `src/earth_data.h` from NOAA ERDDAP |
| `tools/find_rotation.py` | Searches for the grid rotation that keeps pentagons at sea |

## Terrain data

Terrain comes from three tiers. The game uses the best one available:

| Tier | Resolution | Where | Used for |
|---|---|---|---|
| Built in | 0.5° | `src/earth_data.h` (compiled in) | fallback |
| Tier 1 | 0.125° (~14 km) | `assets/earth/earth_0125.bin` (in the repo, 12 MB) | the trading maps, levels 5–9 |
| Tier 2 | 1 arc-minute elevation (~1.9 km), 0.05° rainfall | `~/.local/share/hexmarket/earth-hd/` (built locally, ~480 MB) | the streamed maps, levels 10–12 |

To rebuild tier 1 or build tier 2 (downloads ~1.2 GB from NOAA, about 15 minutes):

```sh
python3 tools/fetch_earth.py build/earth_raw          # resumable
cmake --build build --target bake_earth
./build/bake_earth tier1 build/earth_raw assets/earth/earth_0125.bin
./build/bake_earth tier2 build/earth_raw ~/.local/share/hexmarket/earth-hd
```

Each tier-1 cell averages the roughly 56 elevation points and 6 rainfall cells
inside it. Tier 2 keeps full resolution in 648 tiles of 10° × 10°, loaded on
demand. It's only used where hexes are smaller than 0.1°, because averaging
fine data over large hexes would add noise rather than accuracy. At tier-2
resolution, coastlines come from the elevation, and the coarse land mask
decides land below sea level (Qattara, the Dead Sea).

Rivers and lakes come from Natural Earth (`assets/earth/hydro.bin`, 1 MB):

```sh
mkdir -p build/hydro_raw   # ne_10m_rivers_lake_centerlines, ne_10m_rivers_europe,
                           # ne_10m_lakes, ne_10m_lakes_europe (.geojson) from
                           # github.com/nvkelso/natural-earth-vector/geojson
python3 tools/bake_hydro.py build/hydro_raw assets/earth/hydro.bin
```

`HEXMARKET_SITE=<n>` stands you at a wasteland site; with it `HEXMARKET_SEARCH=1` searches it and `HEXMARKET_DIG=<n>` digs by hand with n hexes cleared.

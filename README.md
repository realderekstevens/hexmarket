# Hexmarket

**A comfy medieval trading game on a hex globe of the real Earth.** Buy where
goods are cheap, haggle with traders who remember you, and sail your own cogs
across the Baltic in the days of the Hanseatic League.

![A cog sails from Lübeck to London across the North Sea](docs/media/voyage.webp)

Every town has a real place, a real population and real trade. Lüneburg
boils salt, Bergen dries stockfish, Bruges weaves cloth, and London eats more
grain than it grows. Prices come from what each town makes and what its
people need. Traders will tell you about it if you ask.

Hexmarket is written from scratch in C11 with [raylib](https://www.raylib.com/),
[Clay](https://github.com/nicbarker/clay) and
[raygui](https://github.com/raysan5/raygui). No engine.

## What you do

- **Trade face to face.** Every trader has a name, a face, a temperament and
  tastes of their own. Drag goods into an offer, haggle the price down
  ("Add 15 d and it's yours"), and earn better terms as they get to know you.
- **Ask around.** *How's trade?* gets you real market intelligence: what the
  town is short of, where to buy it cheap, and why.
- **Run a fleet.** Buy cogs for the open sea and barges for the rivers, load
  their holds and sail them port to port.
- **Follow the seasons.** The Scania herring fair, Bergen's stockfish summer,
  Novgorod's winter furs: goods come and go with the calendar.
- **Read the money.** Every realm mints its own coin, and each coin's value
  floats like any other good. Silver from the Rammelsberg mine slowly
  inflates the Rhenish gulden.
- **Mind the law and the roads.** Export duties, banned goods, tolls on
  historic roads, and roads that wear out when a realm neglects them.

<table>
<tr>
<td><img src="docs/media/market-haggle.webp" alt="Haggling with a merchant in Lübeck"></td>
<td><img src="docs/media/hanse-map.webp" alt="The Hanse map: the Baltic and North Sea c. 1400"></td>
</tr>
<tr>
<td align="center"><sub>Haggling in Lübeck</sub></td>
<td align="center"><sub>The Baltic and North Sea, c. 1400</sub></td>
</tr>
<tr>
<td><img src="docs/media/realms.webp" alt="The Realms window: coins, prices, export rules, tolls and roads"></td>
<td><img src="docs/media/market-talk.webp" alt="Asking a trader in Bergen how trade is"></td>
</tr>
<tr>
<td align="center"><sub>Seven realms, seven floating coins</sub></td>
<td align="center"><sub>"How's trade?" in Bergen</sub></td>
</tr>
</table>

## Two worlds

| | |
|---|---|
| **The Hanse, Anno 1400** | 27 towns in 7 realms around the Baltic and North Sea, from London to Novgorod. About 400,000 townspeople at work in 15 trades. Your own ships, four Kontore and the herring fair. This is where the game is heading. |
| **Earth, Anno 1300** | 30 cities in 10 realms from London to Khanbaliq, crossed by caravan and coastal boat. |

![Zooming in from orbit to medieval Europe](docs/media/zoom.webp)

The globe is a geodesic hex grid of the real Earth, built from public-domain
elevation, rainfall and river data, with land cover reconstructed for c. 1300.
Streamed maps go all the way down to 168 million hexes at about 60 fps.

## Download

**Linux (x86_64):** grab the latest build from [Releases](https://github.com/realderekstevens/hexmarket/releases/latest), unpack it and run `./hexmarket`. It runs on Ubuntu 22.04+, Debian 12+, Fedora 36+, Arch and similar distros.

## Build from source

```sh
cmake -S . -B build              # fetches raylib 6.2 on first configure
cmake --build build -j
./build/hexmarket
```

Linux is the main target. The code is kept portable to Windows and the web.
Use `-DHEXMARKET_SYSTEM_RAYLIB=ON` to build against an installed raylib 6.2.

**Controls:** drag or WASD to turn the globe, scroll to zoom, click a town to
select it. Tab shows or hides the details panel, F11 toggles fullscreen, and
Esc saves and returns to the title. In a market, pick a trader, then drag
goods into the offers (Shift moves five, Ctrl the whole stack). Press Offer to
haggle or Balance to meet their price.

## Status

Hexmarket is a work in progress and very playable. Done so far: markets,
haggling, portraits and talk, the Hanse world with ships, seasons, floating
coins, mining and inflation, export rules, roads and tolls, and town
populations with their works. A third world, Apocalypse Trader Tycoon, is under way:
trading and scavenging across Texas 25 years after the bombs, from a dirt bike up to a convoy.

- [Full feature list](docs/FEATURES.md): every system in detail, milestone by milestone
- [Development notes](docs/DEVELOPMENT.md): tests, screenshot hooks, source layout and terrain data

## Data and licences

- Elevation: ETOPO1 1 arc-minute (NOAA), public domain. Rainfall: CHIRPS v2.0
  0.05° annual, 2016–2020 mean (UCSB Climate Hazards Center), public domain.
  Land mask: `global-land-mask` derived grid. Rivers and lakes: Natural Earth
  1:10m, public domain.
- Goods icons: mostly from a CC0 pixel icon set, the rest drawn in the same
  style by `tools/draw_goods_icons.c` (see `assets/goods/CREDITS.md`).
- Fonts: Noto Sans, SIL Open Font License (`assets/fonts/OFL.txt`).
- Clay (zlib) and raygui (zlib) are vendored in `vendor/` with their licences.

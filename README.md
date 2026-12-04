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
- **Markets:** 37 goods (coins are goods too), 11 professions, and 4–6 traders per city.
  Each trader's prices come from their profession, their own quirks, their realm's
  tastes, and a discount on locally made goods. Strike deals by buying and selling;
  coin settles the difference, and pack animals add carrying capacity.
- **Travel:** A* routes over the tiles. Each terrain costs a set number of days, and
  coastal boats cross shallows. Pick a destination, check the route, travel, and watch
  the days pass.

- **Reputation:** each deal worth 20 d or more earns a point with that trader, and
  each point gives 1% better rates (up to 10%).
- **Provisions:** you eat 1 d a day, a packhorse 2 d and a camel 1 d. Journeys show
  their cost up front, and you pay as the days pass.
- **Intro:** a short raylib / Clay / raygui splash at startup, each scene drawn
  with the library it names (`src/ui_splash.c`). Click to skip a scene, Esc to
  skip them all; turn it off in Options. `HEXMARKET_SPLASH=<seconds>` renders
  one frame of it.
- **Title screen and saves:** a menu you can drive with the mouse or Up/Down
  and Enter, with the globe off to the right. Continue or start a new game.
  New game asks which world: Earth, Anno 1300 (begin in Constantinople) or
  the Hanse, Anno 1400 (begin in Lübeck), and warns if it would replace that
  world's save. The game autosaves after deals, on arrival and on quit. Each
  world keeps its own save (`~/.local/share/hexmarket/save.dat` for Earth,
  `save-L6.dat` and so on for finer Earth levels, `save-hanse.dat` for the
  Hanse). Saves record their world and the town you're in (version 4);
  older saves load as Earth.

- **Haggling:** put fewer coins in your offer than they ask and press Offer.
  Each trader has a temperament (frugal, haggle, close-to-deal, reaching-deal):
  close enough and they accept, otherwise they come down part of the way and
  say what's missing ("Add 6 pennies and it's yours"); Balance meets their new
  price. Lowball them and they're insulted; run out their patience and they stop
  haggling with you for the day. Priests keep fixed prices.
- **Goods icons:** pixel art, one PNG per good in `assets/goods/`: most from a
  public-domain (CC0) icon set, the rest drawn in the same style by
  `tools/draw_goods_icons.c` (see CREDITS.md there). Drop in a PNG to replace
  any of them; a good without a file gets a generated placeholder tile.
- **Goods per world:** the catalogue holds 46 goods, and each world lists the
  ones it trades and where they come from. Six were added for the Hanse world
  (stockfish, wax, pitch and tar, beer, flax, tin); Earth 1300 leaves them out,
  so its traders never stock, buy or ask for them. Saves made before the six
  were added still load.
- **Portraits and mood:** every trader has a pixel art bust, drawn in code to
  match the goods icons (dark outlines, highlights and shading, dithered fur
  and mail). The parts are chosen by their seed: head, skin tone weighted by
  realm, hair, headwear by realm or profession, clothing and a prop by
  profession, under a market awning in front of their realm's skyline. Their
  face reacts to what you do (pleased by goods they like, stern at refusals,
  thinking at a counter-offer, angry when insulted, smiling at a deal) and
  otherwise shows their mood, which your dealings move and which halves each day.
- **Talking:** ask a trader Who are you?, What do you need? (their tastes and
  what they're short of today) or Any advice?: once a day per trader, a market
  day or banned-goods warning for newcomers, and for regulars the nearby town
  that pays more for something you carry (with the price once they know you
  well). Goodbye goes back to the stalls.
- **Market days:** day 1 is Friday 1 January 1300. Each city holds a weekly market
  when every trader is present and stalls are fuller. Traders keep their own
  schedules, and stock carries over between deliveries. "Rest a day" waits in place.
- **Travelling traders:** one per realm tours nearby cities on real route times,
  carrying cheap goods from their homeland.
- **Contraband:** wine and ale (Mamluks), salt (Yuan, France) and silk (Byzantium).
  Banned goods fetch a 60% premium, but law-abiding traders refuse them and
  snitches report you.

- **Options:** play the trading map at level 5, 6, 7 or 8. Travel days stay the
  same, and each level has its own save. Also: text size, an FPS readout and
  fullscreen, saved in `settings.ini`.
- **Maps** (title → Change): the trading game, plus stress-test maps at
  levels 10, 11 and 12 (10.5M, 42M and 168M hexes). Their tiles are computed,
  not stored (`src/geogrid.c`): each tile is a lattice point on one of the 20
  faces of an icosahedron. Detail streams in where you look, at the finest
  level where hexes are still about 2 px wide, with blocks built on all
  cores and kept in a cache. All three load in about 0.05 s and run at
  57–60 fps on a GTX 1050 Ti, from orbit down to single 1.7 km hexes.

- **Regions** (title → Change → Regions): the Holy Roman Empire c. 1300 at
  levels 10 and 11 (~7 km and ~3.4 km hexes). The camera stays over
  44–56° N, 2–20° E (dashed box) and tilts 24° so the Earth's curve shows.
  56 real cities, the 17 largest always labelled (`src/regions.c`).
  `HEXMARKET_MAP=4` or `5` opens them directly.
- **The Hanse, Anno 1400** (its own section of the map menu, level 9, ~14 km hexes): the Baltic and North
  Sea c. 1400, 50.5–61.5° N, 2° W–34° E. Leading Hanse towns in gold, the four
  Kontore (London, Bruges, Bergen, Novgorod) as blue squares, 47 places in
  all. `HEXMARKET_MAP=6`. Unlike the other streamed maps, its region box is
  also stored as ordinary tiles (13,795 of them, built in 0.05 s), so routes
  work there: Lübeck to Hamburg is 0.8 days, to Danzig 7.9 along the coast.
  On it sits the Hanse world, c. 1400 (`src/world_hanse.c`): 7 realms (Lübeck
  and the Wendish towns, the Empire, the Teutonic Order, the Kalmar Union,
  Novgorod, England, Flanders), 27 trading towns with traders and market days,
  and its own goods list and origins (stockfish from Bergen's Kalmar Union, wax
  and furs from Novgorod, amber and pitch from the Order, Flemish cloth and
  southern spices through Bruges). Coastal boats already reach Visby (10 days
  from Lübeck), London and Bergen. Choose it under New game to play it; on
  this map a click picks the stored tile, so markets and travel work as on
  Earth. `HEXMARKET_MAP=6` still opens it in explore mode.
- **Ships you own** (the Hanse, `src/vessel.c`): a cog (2,000 d, hold 1,200,
  crew 8 d a day; sea, coast and estuaries) or a river barge (400 d, hold 240,
  crew 2 d a day; rivers, lakes and coastal shallows), bought at the shipyard
  of a town that builds them (cogs at the sea ports, barges on the rivers) and
  sold back for 60%. Up to four ships, each with a name of the period
  (Marienknecht, Sankt Jürgen...). They wait in port, drawn beside the town,
  and their crews are paid whenever your caravan is there; wages owed build
  up while you're away. Rivers are travel lanes: every tile a big river
  passes through, from the river data, with each river joined to the sea
  where the data stops short at the estuary. A cog sails up to 5 tiles up a
  river (Hamburg, Bremen, Stettin, London) and covers the last 2 tiles to a
  harbour (Lübeck up the Trave, Bruges behind the Zwin). By cog, Lübeck to
  Visby is 2.8 days (10 by coastal boat), Lübeck to London 6.5; by barge,
  Hamburg to Magdeburg 1.5.
- **Sailing:** with a ship in port where your caravan is, select another
  town: the panel lists each ship's voyage (days, arrival day, crew wages
  and provisions, plus any wages owed, which are paid when she sails) with a
  Sail button, and the voyage is drawn on the map in blue beside the road.
  You and your goods go aboard; the ship is your marker as she sails, wages
  and provisions are paid day by day, and she lies in the new port when you
  arrive, where she waits until you sail her again. Voyages play at 0.6 s a
  day so you can watch them.
- **Ships and caravans together:** in port, a ship's Cargo button opens a
  window with your caravan and her hold side by side; click a good to move
  one across (Shift five, Ctrl all), within the hold's and the caravan's
  capacity. Coins stay in your purse and horses ashore. In the market, a
  "Trading from" button switches between your caravan and the hold of each
  ship lying in the town: buy straight into a cog's 1,200 hold and sell from
  it, paying from your purse. A cog loaded in Lübeck, sailed to Danzig and
  unloaded there sends the goods on inland by caravan.
- **The League's year:** the Hanse keeps a calendar from 1 May 1400 (the top
  bar shows the date). Goods follow their seasons at the towns that live by
  them: Scania herring at Skanör (cheap and plentiful from mid-August to
  mid-October, scarce and dear the rest of the year), Bergen stockfish in
  summer, Novgorod furs after the winter and wax for the winter voyage,
  London wool after the clip, Bruges cloth at the spring fairs. The log
  brings news when a season opens or closes; the town panel, the market
  header and the price tooltips show what's in season.
- **Kontore:** you trade as a merchant of the League, so at the four Kontore
  (Bergen, Novgorod, Bruges, London) traders give you 10% better terms.
- **Ship-only sea:** in the Hanse there are no coastal boats for hire, so
  Visby, Copenhagen, Skanör, Bergen, Stockholm, London and Boston are
  reached only by your own ships.
- **Supply and demand:** every town remembers what's been sold into its
  market and bought out of it lately. Plenty makes a good cheap there,
  scarcity dear, and both fade back over the weeks (half gone in ten days).
  Cheap bulk goods have deep markets and dear ones shallow: a cartload of
  grain moves Hamburg's price as much as a few bolts of silk. Dump 100
  grain in Hamburg and it falls from 12 d to 6 d; five weeks later it's
  back. The price tooltip says when a good is plentiful or scarce in town.
- **Coins as commodities:** in the Hanse every realm mints its own coin:
  Lübeck schillings, Rhenish gulden, Prussian schillings, Swedish örtugs,
  Novgorod silver bars, English groats and Flemish groats, with copper
  pennies as everyone's small change and the unit of account ("d"). A coin's
  face value is its metal; market traders take it at face in its own realm,
  10% less abroad, and up or down with the town's supply of it like any
  good. Spend 200 gulden in Lübeck and they buy less there. Traders keep
  their own realm's coin, deals settle in the coins you hold (change from
  the trader), and nothing is re-minted. Yards, crews and fines take coin
  at face. The top bar shows what your purse is worth where you stand;
  coin tooltips give face value, the mint and the local rate. Earth's
  penny, groat and ducat float the same way, gently.
- **Mining and minting (inflation):** mines work every day. Rammelsberg
  silver goes to the Empire's mints as new gulden; Mansfeld copper reaches
  Magdeburg's market, Falun copper and Bergslagen iron Stockholm's, keeping
  those metals cheap there. Each realm starts with 200,000 d of its coin in
  circulation, and every coin minted on top makes each one buy less, so
  prices counted in that coin rise: after a year a gulden is worth 104 d
  instead of 110 and the Empire's price index stands at 106. Traders hold
  more of a coin that buys less. Town panels show the realm's coin, its
  price index and the mines that ship there; the log brings news at every
  5 points.
- **Export rules and mining policy:** realms decide what may leave their
  lands. England takes a third of wool's worth at customs (the great
  custom) and lets no English coin out; the Teutonic Order keeps its amber.
  There are no searches: customs check what you carry when you set out for
  another realm (your caravan, and the hold when you sail), take the duty or
  turn you back, and the travel and sail rows say so beforehand. Buying
  wool in London is fine; sailing it to Bruges costs the duty. Town panels
  list a realm's export rules, and market tooltips the rule for each good.
  Realms also run their mines: when prices counted in their coin pass 115,
  they shut their silver mine to steady it, and open it again at 105.
- **Historic roads:** nine roads of c. 1400 are laid over the land town to
  town when the world is built, drawn as tan dashed lines, and halve the
  days to cross a tile: the Old Salt Road (Lüneburg to Lübeck), the
  Lübeck–Hamburg road, the Bremen road, the Hellweg (Cologne, Dortmund,
  Magdeburg), the Elbe road, the Wendish coast road (Lübeck to Stettin),
  the Vistula road (Danzig to Thorn), the Prussian coast road (to
  Königsberg) and the Novgorod road (Riga, Pskov, Novgorod). Lübeck to
  Lüneburg takes half a day by the Old Salt Road instead of most of a day
  across country; Cologne to Magdeburg 2.7 days instead of 5.1. Routes
  find the roads by themselves, and the panel names the road a hex is on.
- **Tolls and upkeep:** each realm tolls the road through its lands (d per
  10 road tiles: the Empire's Hellweg 4, Novgorod 3, the Wendish towns 2),
  paid when you set off and shown as "Road tolls" before you go (Cologne
  to Magdeburg, 11 d). Every road tile has a repair that drifts toward its
  realm's road care over the months: Lübeck keeps the Old Salt Road sound,
  while Novgorod lets its road go rutted within a year, so Riga to
  Novgorod slows from 3.4 to 4.7 days. A ruined road is no quicker than
  open country. The panel shows a road's state (sound, worn, rutted,
  ruined) and its toll; repair is saved (v9). Travelling traders now plan
  their rounds by the roads too.
- **Realms window:** the Realms button in the top bar (Hanse) lays the
  realms side by side: each one's coin and face value, what a trader gives
  for it where you stand (foreign coin loses the money changer's cut),
  its price index since 1400, its mines (and whether they're shut), what
  it taxes or forbids at the border, its road toll and the state of its
  roads. The news reports a realm's roads wearing (or mended), from its
  capital: "News from Novgorod: the roads hereabouts are rutted now".
- **Balance over the years:** new coin drains away (worn, clipped, hoarded,
  carried abroad: 1/1200 of it a day), so a mine running steadily holds
  prices at a level instead of pushing them up for ever, and a realm whose
  roads fall to ruin mends them for a season. A ten-year run with nobody
  trading (in the tests) settles into cycles: the Rammelsberg pushes gulden
  prices to 115 by year 4.3, the Empire shuts it, prices sink back to 105
  and it opens again in year 7.5; Novgorod's road sinks to rutted and is
  mended about every two years. Indices stay 100 to 117, the gulden at
  Lübeck between 0.65 and 1 of face, and town supply within its bounds.

### Milestone 5: populations, works and talk

- **Populations:** every Hanse town has its people c. 1400, rounded middle
  figures from the usual estimates (Bairoch, Batou and Chèvre; Chandler;
  Dollinger), with the range noted in `world_hanse.c`: London 45,000,
  Cologne and Bruges 40,000, Novgorod 25,000, Lübeck 22,000, down to
  Skanör, a village of 800 outside the herring fair. About 400,000 in all.
  The town panel shows it. They stay in the background: the coming steps
  put them to work and at table, and the traders talk about it.
- **Works:** fifteen works make the Hanse's goods, each with its people:
  Lüneburg's saltworks (800), the breweries of Hamburg (1,500) and Wismar,
  Danzig's timber yards and the Vistula grain, the looms of Bruges, the
  Lofoten stockfish racks behind Bergen, the Scania salteries, the Rhine
  vineyards behind Cologne, the Lincolnshire wool clip at Boston, Livonian
  flax at Riga, Novgorod's trappers, and the Mansfeld, Falun and
  Bergslagen mines (now works; Rammelsberg stays the Empire's silver mine).
  Each worker turns out 0.025 d of goods a day into the town's market, so
  a work's pull on local prices follows its headcount: salt sells at about
  x0.78 in Lüneburg, Hamburg beer x0.63, Bergen stockfish x0.54. The town
  panel lists them ("Lüneburg saltworks · 800 at work"); townspeople at
  works never pass 40% of a town.
- **Consumption:** every town's people use a staple basket each day, in d
  per 1,000 people: grain 1.25, beer 0.8, salted herring 0.4, salt,
  stockfish, cloth and timber 0.3, wine 0.2, linen 0.15. A town's price for
  a staple now follows what its works make against what its people use:
  grain sells at x1.58 in London, x1.50 in Bruges and Cologne, x1.25 in
  Lübeck, about x1.1 in the small towns and x0.68 in Danzig with the
  Vistula grain; Hamburg's beer is cheap at home (x0.74) and dear in
  London. Selling grain to the great cities pays.
- **Underlying value:** a town's market is as deep as the square root of
  its people (10,000 = 1; never under half), so 20 bolts of cloth flood
  Visby and barely move London; Earth, with no figures, keeps capitals at
  x1.5. Each good's worth in a town (its value at the town's level) is
  what the traders' own tastes build on, and the market tooltip says
  where it stands and why: "London here: dear, +38%. London eats more
  than it grows", "The salt pans turn out more than Lüneburg can use",
  "Plenty sold in Visby lately". After two months grain runs from x0.59
  in Danzig to x1.38 in London.
- **How's trade?** A new thing to ask any trader. They talk about their
  town: one of its three worst shortages (the trader and the day choose
  which), the nearest town that has it cheap, and what its works make
  cheap. "We drink more beer than we brew, so it's dear here. Bring some
  from Hamburg and you'll do well. Flemish cloth is cheap here, with the
  looms on our doorstep." The wording varies; what they say always
  matches the prices. Advice now gives the reason too: "They pay well for
  grain in London, I hear: London eats more than it grows."
- **The year at the works:** a town's season now drives its works instead
  of setting prices on top of them: the Scania salteries run at x2.35
  through the autumn fair and about x0.13 the rest of the year (herring
  x0.35 at Skanör in late August, x0.9 in spring), Bergen's stockfish
  racks are busy in summer, Novgorod's trappers in winter, the Bruges
  looms for the spring fairs. Seasons without works (London wool,
  Novgorod wax) keep their price rule. Every year is fine or poor at each
  work, up to 20% either way for fields and fisheries and 5% for mines,
  the same years for the same world. The news reports them at New Year
  ("News from Bruges: a poor year for the Bruges looms, and less Flemish
  cloth about"), the town panel marks them, and traders mention them.
- **Small touches:** the town panel says what a town is "Short of" and has
  "Plenty of" (its two dearest and cheapest goods: Lüneburg is short of
  grain and beer, with plenty of salt), the market header has a "Made
  here" badge for its works' goods, and the year news names the work: "a
  fine year for the Novgorod trappers; sable furs will be cheap there".
- **Balance:** a ten-year run of the towns' economy (works, seasons, good
  and poor years, townsfolk at table, traders restocking) is in the tests.
  Staples stay between x0.35 and x1.39 everywhere; every town of 2,000 or
  more always has something dear; in the leanest month some staple is
  still 2.2x dearer in one town than another; about four remarkable years
  at the works make the news each year; residents' staple prices stay
  within 0.33 to 2.38 of value. Herring at the Scania fair and stockfish
  at Bergen in summer reach the floor (x0.35), as cheap as goods get. A
  good or poor year changes prices only in the work's own town: the towns
  don't trade with each other, so a poor Vistula harvest doesn't reach
  London.

- **Rivers, lakes and medieval land cover:** Natural Earth rivers (Rhine,
  Elbe, Oder, Vistula, Daugava, Volkhov and hundreds more) drawn as smooth
  ribbons over the regional and streamed maps, with greener water meadows on
  the hexes along them, and 800 lakes as fresh water (modern reservoirs left
  out). Across temperate and northern Europe, where the rainfall data stops
  at 50° N, land cover follows the 1300 landscape: forested uplands, farmland
  and woods, heath on the sandy northern plain, coastal marsh and fens, and
  boreal forest with bogs, in patches from smooth noise.

Coming next: milestone 3 (open: NPC political grid, inflation, complementary
goods and utility, roads and ships, more worlds).

## Build

```sh
cmake -S . -B build              # fetches raylib 6.2 on first configure
cmake --build build -j
./build/hexmarket
```

Use `-DHEXMARKET_SYSTEM_RAYLIB=ON` to build against an installed raylib 6.2
instead of fetching it.

Controls: drag or WASD to rotate, scroll or +/- to zoom, click to inspect,
Tab toggles the details panel, F11 toggles borderless fullscreen. In a market:
pick a trader at their stall, then drag goods tiles into the offers (or click
them), drag them back or right-click to put one back; Shift moves five, Ctrl
the whole stack, Esc drops nothing. Drag your goods into Concealed to keep them
out of sight. Hover a tile for its price. With no coins in the offers the difference settles itself; put
coins in (yours or theirs, as change) to pay by hand, or press Balance to fill
them in. Esc to leave. Outside a market, Esc saves and returns to the title.

Tests: `ctest --test-dir build` (or `./build/test_economy --routes`).

`HEXMARKET_SCREENSHOT=out.png HEXMARKET_LOOK=lat,lon,zoom[,tile]` renders a
view, saves a screenshot and exits. Use tile `-2` to select the tile under
lat,lon. Add `HEXMARKET_MARKET=1` to open the local market (and
`HEXMARKET_HAGGLE=1` to offer 85% of the price in coins; `HEXMARKET_MOUSE=x,y` holds the mouse there for hover states; `HEXMARKET_BALANCE=1` or `short` puts coins in the sample deal; `HEXMARKET_DRAG=spot,good` holds a tile as if dragged; `HEXMARKET_TALK=0..3` asks who/needs/advice/goodbye, with `HEXMARKET_REP=n` for reputation; `HEXMARKET_TRADER=i` picks a trader, `HEXMARKET_REACT=0..7` holds an expression), `HEXMARKET_TRAVEL=1` to set out for the
selected tile, `HEXMARKET_START=<city>` to begin elsewhere, `HEXMARKET_WORLD=6` to play the
Hanse instead of Earth, `HEXMARKET_BUY=cb` to buy a cog and a barge there, `HEXMARKET_SAIL=<ship>` to sail
it to the selected town, `HEXMARKET_LOAD=<good>:<n>` to fill ship 0's hold,
`HEXMARKET_CARGO=<ship>` to open the Cargo window (after any voyage),
`HEXMARKET_FROM=<ship>` to trade from a hold, `HEXMARKET_DAY=<n>` to set the day, `HEXMARKET_SUPPLY=<good>:<units>` to record units sold into the
start town, `HEXMARKET_TO=<town>` to select a town, `HEXMARKET_NEWGAME=1` for the world picker, or
`HEXMARKET_GIVE=<good index>:<count>` to add goods, `HEXMARKET_ROUTE=lat,lon,lat,lon` to draw a route on the Hanse map, or `HEXMARKET_LEVEL=7` for the trading map's level, `HEXMARKET_OPTIONS=1` for the
Options screen, `HEXMARKET_MAPS=1` for the map menu, `HEXMARKET_MAP=1..3` to explore
the level 10 map (`HEXMARKET_FRAMES=n` sets the screenshot frame and logs FPS). Screenshot runs only write a
save if `HEXMARKET_SAVE` points somewhere.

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

## Data and licences

- Elevation: ETOPO1 1 arc-minute (NOAA), public domain. Rainfall: CHIRPS v2.0
  0.05° annual, 2016–2020 mean (UCSB Climate Hazards Center), public domain.
  Land mask: `global-land-mask` derived grid. Rivers and lakes: Natural Earth
  1:10m, public domain.
- Fonts: Noto Sans, SIL Open Font License (`assets/fonts/OFL.txt`).
- Clay (zlib) and raygui (zlib) are vendored in `vendor/` with their licences.

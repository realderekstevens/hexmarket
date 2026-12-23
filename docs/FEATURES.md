# Hexmarket features

Everything the game does today, in the order it was built. The [README](../README.md) has the short version.

## Milestones 1–4: the globe, markets, haggling, the Hanse, ships and money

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
  with the library it names (`src/ui_splash.c`), then the wordmark over your 3D trader and packhorse walking a road across hexes (with 3D traders on). Click to skip a scene, Esc to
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

## Milestone 5: populations, works and talk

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

## Milestone 6: townspeople

- **One person per townsman:** the Hanse's towns hold about 378,000
  individual people, rebuilt from the world's seed (not saved), in Europa
  Universalis V's classes: nobles, clergy, burghers, peasants, laborers and
  soldiers (a default mix per town until per-town figures are pasted into
  `world_hanse.c`). Laborers are hired at the town's works; everyone earns
  a wage by class.
- **Needs:** once a week each person is paid and shops from the town's
  market in three tiers (food and drink; cloth, fuel and wine; luxuries),
  as far as their money goes at the town's prices. Nobles live in luxury,
  laborers rarely see a fur. What they buy leaves the market, so the
  townsfolk set each town's demand.
- **Mood:** contentment follows how well each tier was met and how much of
  the week's pay is left over: prosperous, content, getting by, grumbling,
  restless. Dear bread shows as grumbling long before anyone goes hungry.
  Cheap-grain Danzig is the happiest town, dear London the least content,
  and its soldiers and laborers grumble.
- **In the town panel:** a bar of the town's classes under its population
  (hover a class for its mood, how its needs are met, who is going hungry
  and how many work at the works), the townsfolk's mood, and "Going
  hungry" when more than one in 200 are.
- **In the talk:** "How's trade?" now mentions the townsfolk when it has
  something to say: "Times are hard for the soldiers; they can't pay for
  grain", "The laborers grumble at the price of beer", or that folk are
  doing well and the burghers have coin to spend. Market tooltips say who
  buys a dear good: "Lübeck's burghers buy more than Lübeck gets in".
- **Speed and balance:** each town's people are laid out in weekly
  shopping blocks, so a day of all the Hanse's shopping takes about 0.6 ms.
  A new or loaded game gives them four weeks of shopping at today's prices
  (without touching the markets), so moods are settled from the first day.
  In the tests' ten untraded years nobody goes hungry and town moods stay
  between "getting by" and "prosperous"; with every staple at its dearest,
  Lübeck's laborers turn restless and the hungry show in the panel and the
  talk.


## Towns trade with each other

- **The League's carriers:** besides you, cogs and carters move goods
  between the Hanse's towns. Every pair of towns has a link, by cog
  between ports or by cart overland (neighbours within three days by road
  always by cart), up to 30 days by sea and 14 by land: 270 links in all.
- **Price gaps narrow, but stay:** each day a little of each good flows
  from where it's cheap to where it's dear, when the gap beats the cost of
  carrying it: 12% for loading, handling and risk, plus 1.2% a day by sea
  or 4% a day by land, plus any export duty. Near towns trade most. What's
  left of the gap is a merchant's living. Realm export bans hold (no
  amber leaves the Teutonic Order's lands).
- **Effects:** Danzig's Vistula grain gets dearer at home as it flows out
  (x0.59 to about x0.83), most of it to Lübeck; a poor Vistula year is felt
  there too. Scania herring goes round the Baltic during the fair, Bergen
  stockfish reaches Bruges and London. London stays dear: the Vistula alone
  can't feed it.
- **Winter:** the League's cogs lay up from Martinmas (11 November) to St
  Peter's Chair (22 February), as Hanse ordinances required; the sea lanes
  carry nothing and the news says so. (Your own ships still sail.)
- **News and talk:** a monthly item on the busiest shipment ("News from
  Bruges: cogs from Bergen bring stockfish by the shipload."); traders say
  where a dear good comes in from, and the market tooltip adds "most comes
  in from Danzig".
- **The map:** the busiest trade routes lately are drawn along their real
  sea lanes and roads, pale blue by sea and gold by land, brighter and
  wider the busier, with dots running the way the goods go. "Trade routes"
  in the Map card turns them off.
- **Rivers, lakes and medieval land cover:** Natural Earth rivers (Rhine,
  Elbe, Oder, Vistula, Daugava, Volkhov and hundreds more) drawn as smooth
  ribbons over the regional and streamed maps, with greener water meadows on
  the hexes along them, and 800 lakes as fresh water (modern reservoirs left
  out). Across temperate and northern Europe, where the rainfall data stops
  at 50° N, land cover follows the 1300 landscape: forested uplands, farmland
  and woods, heath on the sandy northern plain, coastal marsh and fens, and
  boreal forest with bogs, in patches from smooth noise.

## Apocalypse Trader Tycoon

A third world beside the Hanse and Earth: Texas about 25 years after the
bombs, with the four states around it, on 452,810 hexes of ~1.7 km (level 12; `src/wasteland.c`, `src/world_wasteland.c`).

- **The map**: its own land types and colours, thirteen craters ringed by hot
  zones and scorched ground, ruined cities, and roads that are whole hexes.
- **Six factions, 24 towns** in Texas (the rest are below): each faction makes some goods cheaply and pays
  extra for what it lacks (the Factions window). The Gulf Crews tax gasoline
  leaving their land; the Panhandle Wind Company lets no solar panels out.
- **27 goods**, with item tiers and the collection book.
  Money is loose rounds, batteries and silver dollars.
- **Eleven trades**: mechanics, medics, radio techs, collectors, tire
  men and the rest, with their own workshops, stock and tastes.
- **Riding** (`src/ride.c`): pavement is quickest and easiest on gas, then
  dirt, plains, hills and mountains. The tank holds 5 gallons, 3 in the bike
  and 2 strapped to its side; cans in your pack are poured in as it runs dry.
  Every town has a pump, and another town within a tank.
- **Out of gas**: you push, at a quarter of the pace. The map shows where in
  red before you leave. No gas, bike or money ever strands you.
- **Hot zones**: rides go round them. Where cutting through saves real time
  you can, for a box of iodine pills per 25 hot miles. Craters are closed.
- **Tolls**: each faction charges per 40 miles of pavement. Dirt is free.
- Begin in Austin or any other town.
- **Scavenging** (`src/scavenge.c`): about 230 sites in 15 kinds, from town
  dumps and diners to hospitals and armories inside the hot zones. You spot
  them within about 20 miles as you ride. A search takes a day, and finds can
  be Rare or better. A stripped site refills in 30 to 60 days, a town dump in
  7, and every town has a dump within half a tank, so there is always a way
  back from broke.
- **The pack** (`src/pack.c`, `src/ui_pack.c`): in Texas goods have a shape and
  stack, and go in a grid (6 by 5 on the bike) as well as under a weight limit.
  Drag to move, right-click or R to turn, "Tidy up" to repack. A trade that
  won't fit is refused with the reason. The other worlds go by weight alone.
- **A place in Austin** (`src/base.c`, `src/ui_home.c`): a lockup (350 d, 800 lb
  of goods, one vehicle), then a garage (4,000 d, 4,000 lb, three vehicles),
  and no further. In the Austin market "Trading from" switches between your
  pack and what's in store.
- **Vehicles and parts** (`src/fleet.c`, `src/ui_fleet.c`): six to work up
  through, from the Honda XR400 you start on to a Ford LTL 9000 with a trailer.
  Each has its own tank, thirst, pace on and off the road, load and grid, and
  ten parts with a maker and a condition. Parts by the vehicle's own maker run
  best. Worn ones warn you before they give out, and a broken one slows you
  down but never strands you. Every town has a mechanic stocking two makers;
  parts you find can be fitted anywhere, and tape holds for a while. Dealers at
  the faction seats take yours in part exchange.
- **The convoy** (`src/fleet.c`): up to four of your vehicles on the road at
  once, the others with hired drivers at 8 d a day each. Their loads, grids and
  tanks add up, and the slowest sets the pace. Bring them from the garage or
  hire a driver at the dealer's when you buy.
- **The states next door**: Oklahoma, New Mexico, Louisiana and Arkansas, with
  four more factions, 22 towns, five craters and twice the scavenging sites.
  The line is closed until you own a truck, and always open on the way home.
  The map is 452,810 hexes. Older saves carry on in the same town; which sites
  you'd seen starts afresh.
- **Wasteland clothes** (`src/figure3d.c`): every trade has its own outfit,
  from dusters, dungarees and patched jackets to a guard in a football helmet
  and a vest made of road signs. Stalls are roofing tin, warning signs and a
  string of bulbs. You wear a leather jacket, goggles and a red bandana. The
  wasteland always uses the 3D traders; the pixel portraits are medieval.
- **Digging by hand** (`src/dig.c`, `src/ui_dig.c`): a site is a board of 37
  rubble hexes with twice a quick search's finds buried in it, and 12 hours of
  light. Rubble takes an hour, a slab two, and hand tools add two hours. A
  cleared hex shows how many finds are still buried beside it. Dug with care it
  pays about a third more than a quick search; dug blindly, about half.

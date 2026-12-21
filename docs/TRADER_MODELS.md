# Trader models from Blender

The game builds every trader from code (`src/figure3d.c`). You can replace
the figure for a whole profession with a model of your own: put a `.glb`
file named for the profession in `assets/traders/`, and every trader of that
profession uses it, in the market portrait, the stall thumbnails, cutscenes,
the map (when the profession is yours) and the intro.

| Profession   | File                 |
|--------------|----------------------|
| Merchant     | `merchant.glb`       |
| Blacksmith   | `blacksmith.glb`     |
| Weaver       | `weaver.glb`         |
| Farmer       | `farmer.glb`         |
| Innkeeper    | `innkeeper.glb`      |
| Apothecary   | `apothecary.glb`     |
| Priest       | `priest.glb`         |
| Scribe       | `scribe.glb`         |
| Soldier      | `soldier.glb`        |
| Jeweller     | `jeweller.glb`       |
| Horse trader | `horse_trader.glb`   |

The game looks next to the binary first (`build/assets/traders/`), then in
the source tree's `assets/traders/`. Delete the file to get the built-in
figure back. The log says which files it used:
`FIGURE: Merchant uses .../merchant.glb (… triangles, 2 animations, idle Idle, walk Walk)`.

## Modelling

- **Size and place.** Any size: the game scales the model to 1.78 m tall and
  stands its lowest point on the ground. Model it standing, feet at the
  origin.
- **Facing.** Face Blender's **-Y** (the Front view, numpad 1). The glTF
  exporter turns that into +Z, which is the way the game's traders face.
- **Low poly.** The built-in traders are about 2,000–3,000 triangles,
  flat-shaded. Up to ~10,000 is fine; a market shows at most a few dozen.
- **Colour.** Either works, and both together:
  - vertex colours (Color Attributes), the way the built-in traders are
    coloured, or
  - a material's Base Color, plain or an image texture (UV-mapped). Parts
    with texture alpha below 0.5 are cut out (hair cards, fringes).
- **Lighting** is the game's own: one sun plus a sky and ground ambient, the
  same as the built-in traders, so models sit in with them. Roughness,
  metallic, normal maps and emission are ignored.
- **Flat shading.** Shade Flat (or Auto Smooth at a low angle) keeps the
  faceted look of the rest of the game.

## Rig and animations

A model can be static. To move, give it an Armature and actions:

- **Skinning.** Parent the mesh to the armature with automatic weights. The
  game skins on the CPU and uses up to 4 bones per vertex.
- **Animations by name.** An action whose name contains **idle** plays
  while the trader stands, one containing **walk** while they travel (and
  the two blend). Without those names, the first action is used for both.
  Make them loop (first and last frames the same).
- **Export all actions.** In the exporter, under Animation, keep
  "Animations" on and choose Actions (or NLA tracks, one per action), so
  each action is its own glTF animation.
- **Speed.** Animations play in real time, at the rate you keyed them.
  raylib samples them at 60 frames a second.

## Exporting

File > Export > glTF 2.0 (.glb/.gltf):

1. **Format:** glTF Binary (`.glb`).
2. **Include:** Selected Objects (select the mesh and its armature) or the
   whole scene if it holds only the trader.
3. **Transform:** +Y Up (the default).
4. **Data > Mesh:** Apply Modifiers, UVs, Normals; **Vertex Colors**
   (Color Attributes) on if you used them.
5. **Data > Material:** Export.
6. **Animation:** on, as above.

Save as `assets/traders/<profession>.glb` and start the game.
`HEXMARKET_FIGURE=<npc>` shows a turntable of six traders from that index,
one of them walking; drag to turn it.

## What a model doesn't get (yet)

The built-in traders' faces change with their mood (brows, eyelids, mouth),
they blink and nod. A model plays only its idle and walk actions: no
expressions, and the same model for every trader of the profession (no
per-trader hair, skin or realm colours). Shape keys for expressions are a
possible next step.

## A test model

`tools/make_test_trader.py <out.glb>` writes a small rigged test trader
(blocky, 156 triangles, six bones, "Idle" and "Walk") with the Python
standard library, to check the override works without Blender:

```sh
mkdir -p build/assets/traders
tools/make_test_trader.py build/assets/traders/merchant.glb
HEXMARKET_FIGURE=0 ./build/hexmarket
```

`build/` is not in git, so the test model never reaches the repository.

## 2D portraits

Drop your own art into `assets/portraits/` and the market shows it instead of the 3D or pixel trader: `<name>.png` for one trader (lowercase, spaces as `_`, e.g. `wobbeke.png`), or `<profession>.png` for everyone in a trade (`merchant.png`, `horse_trader.png`). The picture is drawn whole, scaled to fit, standing on the bottom of the portrait panel, so a tall transparent PNG of the figure works best.

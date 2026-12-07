# Tilesets

Graphical tile sets for the NarSil apps (Android and iOS).  One folder per set; each holds a single sheet.

| folder | what | tile size |
|---|---|---|
| `microchasm/` | MicroChasm (Sil-Q's 16x16 set), the reference.  Pixel art. | 16 px |
| `narsil-flat/` | Our flat vector set, drawn by `tools/gen-tiles.py`.  Work in progress. | 64 px |
| `iron-and-ash/` | Dark stone, iron and ember pixel art. | 64 px |
| `elven-manuscript/` | Illuminated elven manuscript pixel art. | 64 px |
| `painted-legend/` | Ink-and-watercolor storybook art, with flat wall textures. | 64 px |
| `spirit-haunted/` | Cool slate, mist and hand-drawn animation-inspired figures. | 64 px |

`microchasm/` also holds `graf-mcm.prf` (the mapping, below) and `flvr-mcm.prf` (ring/potion/etc. flavours).
These are copies for reference and design work; the game reads the sets from `lib-silq/tiles/` (NarSil-Q) and
`lib/tiles/` (NarSil).  Copy a finished sheet back there (see "Installing a set").

## What a sheet must be

- **One PNG per set** in its own folder (the first `.png`/`.webp` found is used).  Any resolution or format the
  platform decodes, with an alpha channel.
- **A grid of 32 columns by 18 rows**, so the tile size is `sheet width / 32` and the sheet height is 18 tiles
  (MicroChasm: 512 x 288; narsil-flat: 2048 x 1152).  Square tiles.
- **The same cell for the same thing in every set.**  All sets share one mapping, `graf-mcm.prf`, so cell
  (row, col) must mean the same entity in every sheet.  A new set redraws the cells; it doesn't move them.
- **Transparent backgrounds** for everything that stands on a floor: monsters, objects, traps, doors that are
  drawn over floor.  The app paints the floor tile (row 0, col 1) first and the tile on top.  Terrain cells
  (floor, wall, rubble...) are opaque.
- **Dark, readable at small size.**  Tiles are shown at about 40-64 dp on a phone, over a dark floor.  Keep a thin
  dark outline and strong silhouettes; avoid detail finer than 1/32 of the tile.
- Vector-style sheets larger than 16 px are smoothed; MicroChasm and the two
  64 px pixel-art sets use nearest-neighbor scaling to keep their edges crisp.
- Cells you don't draw can stay blank or be filled with MicroChasm's tile enlarged (what narsil-flat does).

## Where the data about each thing lives

The mapping from game things to cells is **`microchasm/graf-mcm.prf`** (source of truth in
`lib-silq/tiles/microchasm/graf-mcm.prf`).  A line is `kind:name:attr:char`, with the cell
`row = attr & 0x7f`, `col = char & 0x7f`.  Example: `monster:Wolf:0x88:0x91` is row 8, column 17.

| kind in the prf | meaning | names are defined in |
|---|---|---|
| `monster` | each monster race, `<player>` is the hero | `lib-silq/gamedata/monster.txt` (NarSil-Q), `lib/gamedata/monster.txt` (NarSil); families in `monster_base.txt` |
| `monster-rage`, `monster-uncrowned` | the same race when enraged / crown-less (NarSil-Q) | same files |
| `object`, `object-depleted` | `type:subtype` of an object kind (e.g. `sword:Longsword`) | `object.txt`, `object_base.txt` (types), `artefact.txt` (named artefacts use their base kind) |
| `flavor` | unidentified ring, amulet, potion, mushroom etc. by flavour number | `flavor.txt`; `flvr-mcm.prf` |
| `feat` | dungeon features: floor, walls, doors, stairs, rubble, forges... | `terrain.txt` |
| `trap` | traps and runes | `trap.txt` |
| `GF` | projectile / spell effect graphics, in 4 directions plus `static` | `projection.txt` |
| `GS` | special: the alert/glow marker, digits 0-9 | the prf itself |

A generated, up-to-date table of every used cell (what is on it, and whether narsil-flat draws it) is
**`cells.md`**; regenerate it with `python3 tilesets/index.py > tilesets/cells.md` (run from the repo root).
Monster and object descriptions, depth and colour (a useful palette hint) are in the `.txt` files above: the
`glyph`/`color` (monsters) and `graphics` (objects, terrain, traps) lines give the original text-mode look,
and `desc` explains what the thing is.  NarSil-Q is `lib-silq/` over `lib/`: files in `lib-silq/gamedata/`
replace the same-named ones in `lib/gamedata/`.

Several things can share a cell (all the unique Valar share one, for instance), so check `cells.md` before
re-using one.

## How the apps draw

- **Map tiles** come from `bridge/narsil_tiles.c`: the bridge swaps in the tile table only while building the map
  and hands the app a (row, col) per grid.  Enraged monsters have their own `monster-rage` entries in the prf (rows 15-16 of the sheet), and the bridge also flags rage so the app can tint a tile.
- **Android**: `android/.../Tilesets.kt` lists sets by scanning `<lib>/tiles/*/` for a PNG/WebP; `MapView.kt`
  draws them. **iOS**: `ios/NarSil/Tilesets.swift` discovers sheets and `MapView.swift` draws them.
- The player picks a set in Options -> Tiles.

## Installing a set

1. Put the sheet in `lib-silq/tiles/<id>/` (NarSil-Q) and/or `lib/tiles/<id>/` (NarSil).  `<id>` is the folder
   name; give it a display name in `Tilesets.kt` (`NAMES`).
2. Rebuild: `android/gradlew assembleRelease` (Android bundles `tiles/**` from `lib-silq`; the base `lib`
   bundles MicroChasm and the named sets; extend `syncGameData` for other sets).
3. iOS: `ios/xtool-prepare.sh` and `ios/project.yml` bundle MicroChasm and the named sets.

## narsil-flat

`tools/gen-tiles.py` builds `narsil-flat/64x64.png` from SVG fragments (needs `rsvg-convert`, Pillow, numpy).
Each `tile(row, col, svg)` call draws one cell on a 64 x 64 box; a shading pass then adds a bevel, shadow and
grain to every drawn tile.  Cells it doesn't draw show MicroChasm enlarged 4x.  Remaining gaps: traps,
projectiles, rage variants, stat digits, and the bottom rows of figures.  Run
`python3 tools/gen-tiles.py tilesets/narsil-flat/64x64.png` to rebuild this copy.

## Iron and Ash and Elven Manuscript

The concept images are in `concepts/`. The earlier high-detail explorations in
`sprites/` and `sheets/` are reference material; the game art uses 64×64 pixels.
Individually authored sprites go in `sprites64/`, named
`RR-CC-description.png` for the mapped row and column. Every sprite must be
exactly 64×64 pixels; foreground sprites need transparent backgrounds. Artwork
in a regular grid may instead go in `sheets64/`, with a JSON manifest giving its filename, grid dimensions and mapped
`[row, column]` for each grid square in reading order (`null` skips a square).
Each grid square must be exactly 64×64 pixels. Check each square's contents and
separation before mapping it. `tilesets/import-sheet.py` converts an evenly
spaced source grid to this size with nearest-neighbor sampling.
For cells whose meanings differ between games, use `sprites64-narsil/` or
`sheets64-narsil/` (and `sprites64-silq/` or `sheets64-silq/`) to override the shared
artwork for that game. The overrides use the same filename and manifest format.

To build a preview with the remaining cells filled from the chosen game's
MicroChasm sheet:

```
python3 tilesets/build-atlas.py elven-manuscript silq /tmp/elven-preview.png
```

Use `narsil` or `silq` to select the base sheet and mapping. The builder follows
included preference files, including flavor mappings, and reports coverage.
Pass `--complete` to reject any sheet missing artwork for a mapped cell. Both
installed styles pass this check for both games. `draw-symbols.py` generates the
small pixel-art numbers and projectile symbols in `sprites64/`.
NarSil's MicroChasm sheet has 17 rows; the generated atlases have 18 for both
games.

## Painted Legend

`painted-legend/` follows the same 64×64 sheet and override format as the two
sets above. It uses edge-to-edge, flat wall textures so the same wall cell can
be repeated on any side of a room; doors and stairs retain some depth cues.
The initial design studies are in `tolkien/`. To rebuild a finished atlas, use
`build-atlas.py painted-legend narsil ... --complete` or select `silq` for the
Sil-Q mappings and artwork overrides.

## Spirit-Haunted

`spirit-haunted/` uses the same 64×64 sheet and game-specific override format.
The full-bleed, flat masonry supports walls around rooms; doorways retain depth
cues, so their perspective is an artistic compromise. The original concept is in
`concepts/mononoke-spirit-haunted.png`. Build each game's atlas using
`build-atlas.py spirit-haunted narsil ... --complete` or `silq`.

## Autotiles (chasms, planned)

Terrain whose look depends on its neighbours (chasm first, lava later) can supply connecting pieces. A tile folder
may contain `autotile.txt` with lines `kind:piece:row:col[:variants]`; for `chasm` the pieces are `void`, `edge`,
`corner`, `nub`, `peninsula`, `corridor`, `pit` and optionally `deep`. Pieces are drawn in one orientation (see
`prompt` for which) and the app rotates or flips them from the 8-neighbour mask. Without the file the apps draw a
procedural chasm (black void and a stone lip coloured from the neighbouring ground tile). The bridge already flags
chasm cells (`NB_TILE_CHASM`); the loader and mask code are the next step in `MapView`.

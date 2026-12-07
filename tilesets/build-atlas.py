#!/usr/bin/env python3
"""Assemble an in-progress 32x18 atlas from individually authored sprites.

Sprites are PNGs named ROW-COL-description.png under <style>/sprites64. For an
in-progress atlas, unpainted cells come from the appropriate game's MicroChasm
sheet. --complete refuses to build if any mapped cell lacks new artwork.
"""
import argparse
import json
import re
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
COLS, ROWS, SIZE = 32, 18, 64
SPRITE = re.compile(r"^(\d{2})-(\d{2})-.+\.png$", re.IGNORECASE)
KINDS = {"feat", "trap", "object", "object-depleted", "monster", "monster-rage",
         "monster-uncrowned", "flavor", "GF", "GS"}


def mapped_cells(pref, seen=None, kinds=KINDS):
    if seen is None:
        seen = set()
    if pref.name in seen:
        return set()
    seen.add(pref.name)
    cells = set()
    for line in pref.read_text().splitlines():
        fields = line.split(":")
        if fields[0] == "%" and len(fields) == 2:
            included = pref.parent / fields[1]
            # The Sil-Q data overlays the base game's library at runtime.
            if not included.exists():
                included = ROOT / "lib/tiles/microchasm" / fields[1]
            cells.update(mapped_cells(included, seen, kinds))
            continue
        if fields[0] not in kinds or len(fields) < 4:
            continue
        try:
            cell = (int(fields[-2], 16) & 0x7f, int(fields[-1], 16) & 0x7f)
        except ValueError as exc:
            raise ValueError(f"invalid mapping in {pref}: {line}") from exc
        if not (0 <= cell[0] < ROWS and 0 <= cell[1] < COLS):
            raise ValueError(f"mapping outside sheet: {line}")
        cells.add(cell)
    return cells


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("style", choices=("iron-and-ash", "elven-manuscript", "painted-legend", "spirit-haunted"))
    parser.add_argument("game", choices=("narsil", "silq"))
    parser.add_argument("output", type=Path)
    parser.add_argument("--complete", action="store_true", help="require artwork for every mapped cell")
    args = parser.parse_args()
    lib = ROOT / ("lib" if args.game == "narsil" else "lib-silq")
    used = mapped_cells(lib / "tiles/microchasm/graf-mcm.prf")
    terrain = mapped_cells(lib / "tiles/microchasm/graf-mcm.prf", kinds={"feat"})
    sprites = {}

    def collect(layer):
        assigned = set()

        def add(cell, source):
            if cell in assigned:
                raise ValueError(f"duplicate sprite for {cell} in {layer}: {source[0]}")
            assigned.add(cell)
            sprites[cell] = source

        folder = ROOT / "tilesets" / args.style / ("sprites64" + layer)
        for path in sorted(folder.glob("*.png")):
            match = SPRITE.fullmatch(path.name)
            if not match:
                raise ValueError(f"sprite filename must start with ROW-COL-: {path}")
            cell = tuple(map(int, match.groups()))
            if not (0 <= cell[0] < ROWS and 0 <= cell[1] < COLS):
                raise ValueError(f"sprite outside sheet: {path}")
            add(cell, (path, None))
        sheet_folder = ROOT / "tilesets" / args.style / ("sheets64" + layer)
        for manifest in sorted(sheet_folder.glob("*.json")):
            data = json.loads(manifest.read_text())
            path = manifest.parent / data["image"]
            columns, rows = data["columns"], data["rows"]
            cells = data["cells"]
            if columns <= 0 or rows <= 0 or len(cells) != columns * rows:
                raise ValueError(f"invalid sheet grid: {manifest}")
            with Image.open(path) as image:
                width, height = image.size
            if width != columns * SIZE or height != rows * SIZE:
                raise ValueError(f"sheet cells must be {SIZE}x{SIZE} pixels: {path}")
            for index, cell in enumerate(cells):
                if cell is None:
                    continue
                cell = tuple(cell)
                if len(cell) != 2 or not (0 <= cell[0] < ROWS and 0 <= cell[1] < COLS):
                    raise ValueError(f"invalid cell in {manifest}: {cell}")
                x, y = index % columns, index // columns
                box = (round(x * width / columns), round(y * height / rows),
                       round((x + 1) * width / columns), round((y + 1) * height / rows))
                add(cell, (path, box))
    collect("")
    collect("-" + args.game)
    # NONE is the unobserved tile, deliberately solid black in either style.
    reserved = {(0, 0)}
    missing = used - sprites.keys() - reserved
    print(f"{args.style}/{args.game}: {len(used) - len(missing)}/{len(used)} mapped cells authored")
    if missing:
        print("Missing: " + ", ".join(f"{r:02}-{c:02}" for r, c in sorted(missing)))
    if args.complete and missing:
        raise SystemExit("Refusing to publish an incomplete atlas")
    base = Image.open(lib / "tiles/microchasm/16x16.png").convert("RGBA")
    if base.width != COLS * 16 or base.height not in (17 * 16, ROWS * 16):
        raise ValueError(f"unexpected base sheet size: {base.size}")
    atlas = Image.new("RGBA", (COLS * SIZE, ROWS * SIZE))
    atlas.paste(base.resize((COLS * SIZE, base.height * SIZE // 16), Image.Resampling.NEAREST), (0, 0))
    atlas.paste((0, 0, 0, 255), (0, 0, SIZE, SIZE))
    resized = {}
    for (row, col), (path, box) in sprites.items():
        with Image.open(path) as image:
            image = image.convert("RGBA")
            if box is not None:
                image = image.crop(box)
            if image.size != (SIZE, SIZE):
                raise ValueError(f"sprite must be {SIZE}x{SIZE} pixels: {path}")
            resized[(row, col)] = image
    # The bridge may draw a terrain cell without a separate floor beneath it.
    # Composite authored terrain over the floor, but leave monsters, items and
    # other overlays transparent so the app can draw their actual terrain.
    floor = resized.get((0, 1), atlas.crop((SIZE, 0, SIZE * 2, SIZE)))
    for (row, col), image in resized.items():
        if (row, col) in terrain and (row, col) not in ((0, 0), (0, 1)):
            image = Image.alpha_composite(floor, image)
        atlas.paste(image, (col * SIZE, row * SIZE))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    atlas.save(args.output, optimize=True)
    print(f"Wrote {args.output}")


if __name__ == "__main__":
    main()

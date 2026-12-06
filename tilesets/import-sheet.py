#!/usr/bin/env python3
"""Convert an authored grid to a sheet with exactly 64x64 pixels per cell.

The input must already have isolated, evenly spaced cells. Review it before
importing: this tool does not infer subjects or repair grid boundaries.
"""
import argparse
from pathlib import Path

from PIL import Image

SIZE = 64


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--columns", type=int, required=True)
    parser.add_argument("--rows", type=int, required=True)
    args = parser.parse_args()
    if args.columns <= 0 or args.rows <= 0:
        parser.error("grid dimensions must be positive")
    with Image.open(args.source) as src:
        src = src.convert("RGBA")
        cell_w, cell_h = src.width / args.columns, src.height / args.rows
        if abs(cell_w - cell_h) > max(cell_w, cell_h) * 0.15:
            parser.error("input cells must be approximately square")
        sheet = Image.new("RGBA", (args.columns * SIZE, args.rows * SIZE))
        for y in range(args.rows):
            for x in range(args.columns):
                box = (round(x * cell_w), round(y * cell_h),
                       round((x + 1) * cell_w), round((y + 1) * cell_h))
                tile = src.crop(box).resize((SIZE, SIZE), Image.Resampling.NEAREST)
                sheet.paste(tile, (x * SIZE, y * SIZE))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(args.output, optimize=True)
    print(f"Wrote {args.output}: {args.columns}x{args.rows} cells of {SIZE}x{SIZE}")


if __name__ == "__main__":
    main()

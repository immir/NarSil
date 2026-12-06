import importlib.util
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from PIL import Image

SPEC = importlib.util.spec_from_file_location("build_atlas", Path(__file__).with_name("build-atlas.py"))
atlas = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(atlas)


class AtlasTest(unittest.TestCase):
    def test_game_mappings_include_flavors_and_variant_monsters(self):
        base = atlas.mapped_cells(atlas.ROOT / "lib/tiles/microchasm/graf-mcm.prf")
        silq = atlas.mapped_cells(atlas.ROOT / "lib-silq/tiles/microchasm/graf-mcm.prf")
        self.assertIn((2, 0), base)  # A ring flavor, from the included file.
        self.assertIn((2, 0), silq)
        self.assertIn((16, 14), silq)  # Raging balrogs.
        self.assertIn((13, 0), base)  # Player.

    def test_preview_dimensions_and_complete_guard(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            micro = root / "lib/tiles/microchasm"
            micro.mkdir(parents=True)
            (micro / "graf-mcm.prf").write_text("feat:FLOOR:0x80:0x81\n")
            Image.new("RGBA", (512, 272), (1, 2, 3, 255)).save(micro / "16x16.png")
            output = root / "preview.png"
            with patch.object(atlas, "ROOT", root), patch("sys.argv", ["build-atlas", "elven-manuscript", "narsil", str(output)]):
                atlas.main()
            with Image.open(output) as image:
                self.assertEqual(image.size, (2048, 1152))
                self.assertEqual(image.mode, "RGBA")
            output.unlink()
            with patch.object(atlas, "ROOT", root), patch("sys.argv", ["build-atlas", "elven-manuscript", "narsil", str(output), "--complete"]):
                with self.assertRaises(SystemExit):
                    atlas.main()
            self.assertFalse(output.exists())

    def test_grid_sprites_land_in_the_declared_cells(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            micro = root / "lib/tiles/microchasm"
            micro.mkdir(parents=True)
            (micro / "graf-mcm.prf").write_text("feat:FLOOR:0x80:0x81\nfeat:WALL:0x80:0x84\n")
            Image.new("RGBA", (512, 272)).save(micro / "16x16.png")
            sheets = root / "tilesets/iron-and-ash/sheets64"
            sheets.mkdir(parents=True)
            source = Image.new("RGBA", (128, 64), (255, 0, 0, 255))
            source.paste((0, 255, 0, 128), (64, 0, 128, 64))
            source.save(sheets / "pair.png")
            (sheets / "pair.json").write_text(json.dumps({"image": "pair.png", "columns": 2, "rows": 1,
                                                           "cells": [[0, 1], [0, 4]]}))
            output = root / "complete.png"
            with patch.object(atlas, "ROOT", root), patch("sys.argv", ["build-atlas", "iron-and-ash", "narsil", str(output), "--complete"]):
                atlas.main()
            with Image.open(output) as image:
                self.assertEqual(image.getpixel((64 + 32, 32)), (255, 0, 0, 255))
                self.assertEqual(image.getpixel((4 * 64 + 32, 32)), (127, 128, 0, 255))
            override = root / "tilesets/iron-and-ash/sprites64-narsil"
            override.mkdir()
            Image.new("RGBA", (64, 64), (0, 0, 255, 255)).save(override / "00-04-wall.png")
            with patch.object(atlas, "ROOT", root), patch("sys.argv", ["build-atlas", "iron-and-ash", "narsil", str(output), "--complete"]):
                atlas.main()
            with Image.open(output) as image:
                self.assertEqual(image.getpixel((4 * 64 + 32, 32)), (0, 0, 255, 255))

    def test_oversized_sprite_is_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            micro = root / "lib/tiles/microchasm"
            micro.mkdir(parents=True)
            (micro / "graf-mcm.prf").write_text("feat:FLOOR:0x80:0x81\n")
            Image.new("RGBA", (512, 272)).save(micro / "16x16.png")
            sprites = root / "tilesets/iron-and-ash/sprites64"
            sprites.mkdir(parents=True)
            Image.new("RGBA", (128, 128), (255, 255, 255, 255)).save(sprites / "00-01-floor.png")
            with patch.object(atlas, "ROOT", root), patch("sys.argv", ["build-atlas", "iron-and-ash", "narsil", str(root / "out.png")]):
                with self.assertRaisesRegex(ValueError, "64x64"):
                    atlas.main()


if __name__ == "__main__":
    unittest.main()

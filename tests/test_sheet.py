"""Tests for tools/globe.py's lighting, tools/diversity.py and tools/sheet.py.

Run from the repository root: python3 -m unittest tests.test_sheet -v
"""
import json
import os
import sys
import tempfile
import unittest

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools'))
import globe  # noqa: E402


def fake_bake(d, name='w', w=64):
    """A bake dir with a flat grey world: albedo, flat normal, world.json."""
    json.dump({'maps': {}}, open(f'{d}/{name}_world.json', 'w'))
    Image.new('RGB', (w, w // 2), (128, 128, 128)).save(f'{d}/{name}_albedo_equirect.png')
    Image.new('RGB', (w, w // 2), (128, 128, 255)).save(f'{d}/{name}_normal_equirect.png')
    return name


class GlobeLight(unittest.TestCase):
    def test_globe_light_moves_terminator(self):
        with tempfile.TemporaryDirectory() as d:
            name = fake_bake(d)
            right = np.asarray(globe.globe(d, name, n=64, light=np.array([1.0, 0, 0])), float)[..., :3].sum(-1)
            left = np.asarray(globe.globe(d, name, n=64, light=np.array([-1.0, 0, 0])), float)[..., :3].sum(-1)
            self.assertGreater(right[:, 40:].mean(), right[:, :24].mean() + 20)
            self.assertGreater(left[:, :24].mean(), left[:, 40:].mean() + 20)


if __name__ == '__main__':
    unittest.main()

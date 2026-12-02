"""Exercise the fixed-view glyph oracle without needing an OpenGL context."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from validate_cli_relocated_resources import check_glyph_pixels


class GlyphOracleTests(unittest.TestCase):
    def test_requires_a_localized_change(self):
        control = bytes(18 + 160 * 120 * 3)
        with self.assertRaises(AssertionError):
            check_glyph_pixels(control, control)
        rendered = bytearray(control)
        rendered[18 + (50 * 160 + 40) * 3] = 255
        check_glyph_pixels(rendered, control)
        rendered[18 + (10 * 160 + 10) * 3] = 255
        with self.assertRaises(AssertionError):
            check_glyph_pixels(rendered, control)


if __name__ == "__main__":
    unittest.main()

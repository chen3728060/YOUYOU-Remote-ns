"""Native checks for original artwork conversion; no credentials are used."""
import io
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
import extract_ui_assets as assets


class AssetTests(unittest.TestCase):
    def test_complete_mapping_and_sizes(self):
        self.assertEqual({name + '.rgba' for name in assets.SOURCES}, set(assets.PRIVATE_UI))
        self.assertEqual(assets.UI_SIZES['gamepad.rgba'], (420, 300))

    def test_vector_color_alpha_and_transparency(self):
        xml = b'''<vector xmlns:android="http://schemas.android.com/apk/res/android"
            android:viewportWidth="10" android:viewportHeight="10">
            <path android:pathData="M2,2 H8 V8 H2 Z" android:fillColor="#80ff0000" android:fillAlpha="0.5"/>
            </vector>'''
        svg = assets.vector_svg(assets.decode_xml(xml))
        image = assets.Image.open(io.BytesIO(assets.resvg_py.svg_to_bytes(svg_string=svg, width=100, height=100)))
        self.assertEqual(image.getpixel((50, 50)), (255, 0, 0, 64))
        self.assertEqual(image.getpixel((0, 0))[3], 0)

    def test_aspect_ratio_and_rgba_size(self):
        image = assets.Image.new('RGBA', (100, 50), (255, 255, 255, 255))
        output = assets.fit(image, (64, 64))
        self.assertEqual(output.getchannel('A').getbbox(), (0, 16, 64, 48))
        self.assertEqual(len(output.tobytes()), 64 * 64 * 4)

    def test_blank_and_unsupported_art_fail(self):
        with self.assertRaises(ValueError):
            assets.fit(assets.Image.new('RGBA', (64, 64)), (64, 64))
        with self.assertRaises(ValueError):
            assets.color('@0x7f000001')
        with self.assertRaises(ValueError):
            assets.vector_svg(assets.decode_xml(b'<vector viewportWidth="10" viewportHeight="10"><clip-path/></vector>'))

    def test_broken_binary_xml_fails(self):
        with self.assertRaises(ValueError):
            assets.decode_xml(b'not xml')
        with self.assertRaises(ValueError):
            assets.decode_xml(bytes.fromhex('03000800100000000100080000000000'))


if __name__ == '__main__':
    unittest.main()

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import hid_log as h


class ModeAnimationTests(unittest.TestCase):
    def reply(self, animation=None):
        d = [0] * 63
        d[0], d[3], d[4], d[6], d[7], d[29], d[30] = 5, 1, 1, 1, 5, 1, 5
        if animation is not None:
            d[h.SET_OFF_ANIM_TAG] = h.SET_ANIM_TAG
            d[h.SET_OFF_ANIM] = animation
        d[62] = sum(d[:62]) & 255
        return d

    def test_legacy_report_unchanged(self):
        r = h.settings_out(h.SET_WRITE, [0, 5])
        self.assertEqual(r[59:63], [0, 0, 0, 0])
        self.assertIsNone(h.parse_settings(self.reply())["animation"])

    def test_all_options(self):
        for animation in h.ANIMATIONS:
            with self.subTest(animation=animation):
                r = h.settings_out(h.SET_WRITE, [0, 5], animation=animation)
                self.assertEqual(len(r), 64)
                self.assertEqual(r[59:61], [h.SET_ANIM_TAG, animation])
                self.assertEqual(r[63], sum(r[1:63]) & 255)
                self.assertEqual(h.parse_settings([h.REPORT_ID] + self.reply(animation))["animation"], animation)

    def test_replacement_animation_protocol_ids(self):
        self.assertEqual(h.ANIM_ZOOM, 5)
        self.assertEqual(h.ANIM_CYLINDER, 6)
        self.assertEqual(h.ANIMATIONS, tuple(range(7)))

    def test_invalid_and_corrupt(self):
        for animation in (-1, 7, 255, "2", True, 1.5):
            with self.assertRaises(ValueError):
                h.settings_out(h.SET_WRITE, [0, 5], animation=animation)
        self.assertIsNone(h.parse_settings(self.reply(7))["animation"])
        d = self.reply(2)
        d[59] = 1
        self.assertIsNone(h.parse_settings(d))


if __name__ == "__main__":
    unittest.main()

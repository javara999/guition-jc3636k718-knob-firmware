import contextlib
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import volume_sync as vs
import hid_log


class EndpointVolumeTests(unittest.TestCase):
    def setUp(self):
        self.level = .28
        self.muted = False
        self.endpoint = object()
        self.calls = []

        @contextlib.contextmanager
        def endpoint():
            yield self.endpoint

        def read(ep):
            self.assertIs(ep, self.endpoint)
            return self.level, self.muted

        def method(ep, index, *args):
            self.assertIs(ep, self.endpoint)

            def invoke(actual, value, context):
                self.assertIs(actual, self.endpoint)
                self.calls.append(index)
                if index == 7:
                    self.level = float(value)
                elif index == 14:
                    self.muted = bool(value)
                else:
                    raise AssertionError(index)
                return 0
            return invoke

        for p in (patch.object(vs, "default_endpoint_volume", endpoint),
                  patch.object(vs, "_read_endpoint", read),
                  patch.object(vs, "_method", method)):
            p.start()
            self.addCleanup(p.stop)

    def test_signed_steps_and_readback(self):
        self.assertEqual(vs.step_volume(3), (34, False))
        self.assertEqual(vs.step_volume(-2), (30, False))
        self.assertEqual(vs.read_volume(), (30, False))
        self.assertEqual(self.calls, [7, 7])

    def test_clamp_and_preserve_mute(self):
        self.level = .99
        self.muted = True
        self.assertEqual(vs.step_volume(10), (100, True))
        self.assertEqual(vs.step_volume(1), (100, True))
        self.level = .01
        self.assertEqual(vs.step_volume(-10), (0, True))
        self.assertEqual(self.calls, [7, 7])

    def test_mute_same_endpoint(self):
        self.assertEqual(vs.toggle_mute(), (28, True))
        self.assertEqual(vs.toggle_mute(), (28, False))
        self.assertEqual(self.calls, [14, 14])

    def test_invalid_steps(self):
        for n in (0, 11, -11, 1.5):
            with self.assertRaises(ValueError):
                vs.step_volume(n)
        self.assertFalse(self.calls)

    def test_capability_report(self):
        r = hid_log.volume_report((28, False), 1, direct_control=True)
        self.assertEqual(r[9], 1)
        self.assertEqual(sum(r[1:63]) & 255, r[63])
        self.assertEqual(hid_log.volume_report(None, 1, direct_control=True)[9], 0)
        self.assertEqual(hid_log.volume_report((28, False), 1)[9], 0)


if __name__ == "__main__":
    unittest.main()

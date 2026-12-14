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
                  patch.object(vs, "named_endpoint_volume", lambda endpoint_id: endpoint()),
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

    def test_prepare_safe_level_before_output_switch(self):
        self.level = 1.0
        previous, after = vs.prepare_safe_output("knob", 25)
        self.assertEqual((previous, after), ((100, False), (25, False)))
        self.assertEqual(self.calls, [7])

    def test_safe_level_never_raises_an_already_quiet_output(self):
        self.level = .12
        self.muted = True
        self.assertEqual(vs.prepare_safe_output("knob", 25),
                         ((12, True), (12, True)))
        self.assertFalse(self.calls)

    def test_mute_is_carried_to_output(self):
        self.level = .99
        self.assertEqual(vs.prepare_safe_output("knob", 20, mute=True),
                         ((99, False), (20, True)))
        self.assertEqual(self.calls, [7, 14])

    def test_unverified_volume_must_refuse_switch(self):
        self.level = 1.0

        def ignore_write(endpoint, index, *args):
            return lambda *values: 0

        with patch.object(vs, "_method", ignore_write):
            with self.assertRaisesRegex(OSError, "Unsafe playback volume"):
                vs.prepare_safe_output("knob", 25)

    def test_reject_unsafe_ceiling(self):
        for invalid in (-1, 101, float("nan"), None):
            with self.assertRaises(ValueError):
                vs.prepare_safe_output("knob", invalid)

    def test_capability_report(self):
        r = hid_log.volume_report((28, False), 1, direct_control=True)
        self.assertEqual(r[9], 1)
        self.assertEqual(sum(r[1:63]) & 255, r[63])
        self.assertEqual(hid_log.volume_report(None, 1, direct_control=True)[9], 0)
        self.assertEqual(hid_log.volume_report((28, False), 1)[9], 0)


if __name__ == "__main__":
    unittest.main()

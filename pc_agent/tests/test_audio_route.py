import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import audio_route as ar
import hid_log


class RouteTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.path = Path(self.tmp.name) / "previous.json"
        self.router = ar.AudioRouter(self.path)
        self.normal = ("speakers", "other")
        self.current = self.normal
        self.active = {"speakers": ("Speakers", "High Definition Audio", ""),
                       "other": ("Monitor", "HDMI", ""),
                       "knob": ("Headphones (TinyUSB UAC1)", "TinyUSB UAC1", "44BD8D6E411C")}
        self.calls = []
        self.snap = patch.object(ar, "snapshot", side_effect=lambda: (self.current, self.active))
        self.change = patch.object(ar, "change_defaults", side_effect=self.change_defaults)
        self.snap.start()
        self.change.start()
        self.addCleanup(self.tmp.cleanup)
        self.addCleanup(self.snap.stop)
        self.addCleanup(self.change.stop)

    def change_defaults(self, before, after, active):
        self.assertEqual(before, self.current)
        self.assertTrue(all(x in active for x in after))
        self.calls.append(after)
        self.current = after

    def test_switch_and_restore_both_roles(self):
        self.assertEqual(self.router.status(), ar.PC)
        self.assertEqual(self.router.toggle(), ar.KNOB)
        self.assertEqual(self.current, ("knob", "knob"))
        self.router = ar.AudioRouter(self.path)  # Agent restart
        self.assertEqual(self.router.toggle(), ar.PC)
        self.assertEqual(self.current, self.normal)
        self.assertEqual(self.calls, [("knob", "knob"), self.normal])

    def test_no_audio_endpoint(self):
        del self.active["knob"]
        self.assertEqual(self.router.status(), ar.UNAVAILABLE)
        self.assertEqual(self.router.toggle(), ar.ERROR)
        self.assertFalse(self.calls)
        self.assertEqual(self.current, self.normal)

    def test_ambiguous_endpoint(self):
        self.active["knob2"] = self.active["knob"]
        self.assertEqual(self.router.toggle(), ar.ERROR)
        self.assertFalse(self.calls)

    def test_physical_serial_match_ignores_cached_name(self):
        self.active["knob"] = ("Custom Headphones", "Renamed device", "44BD8D6E411C")
        self.active["other_knob"] = ("Headphones (TinyUSB UAC1)", "TinyUSB UAC1", "123456789ABC")
        self.active["fake"] = ("Headphones (TinyUSB UAC1)", "TinyUSB UAC1", "")
        self.assertEqual(ar.knob_ids(self.active, "44:BD:8D:6E:41:1C"), ["knob"])
        self.assertEqual(self.router.toggle(True, "44BD8D6E411C"), ar.KNOB)
        self.assertEqual(self.router.toggle(True, "44BD8D6E411C"), ar.PC)

    def test_wrong_usb_serial_refuses_switch(self):
        self.assertEqual(self.router.toggle(True, "OTHER_SERIAL"), ar.ERROR)
        self.assertFalse(self.calls)

    def test_bluetooth_cannot_switch(self):
        self.assertEqual(self.router.toggle(False), ar.ERROR)
        self.assertFalse(self.calls)

    def test_missing_saved_device_no_switch(self):
        self.router.status()
        self.router.toggle()
        del self.active["speakers"]
        self.assertEqual(self.router.toggle(), ar.ERROR)
        self.assertEqual(self.current, ("knob", "knob"))
        self.assertEqual(len(self.calls), 1)

    def test_heartbeat_backwards_compatible(self):
        for route in range(4):
            r = hid_log.volume_report((73, True), route)
            self.assertEqual(len(r), 64)
            self.assertEqual(r[:7], [6, 1, 86, 76, 1, 73, 3])
            self.assertEqual(r[7:9], [1, route])
            self.assertEqual(sum(r[1:63]) & 255, r[63])


if __name__ == "__main__":
    unittest.main()


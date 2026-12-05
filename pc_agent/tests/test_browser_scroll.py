import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import browser_scroll as bs
import hid_log


class BrowserRuleTests(unittest.TestCase):
    def test_whale_korean_address_bar(self):
        from types import SimpleNamespace as N
        root = N(Current=N(ControlType="Window"))
        toolbar = N(Current=N(ControlType="ToolBar"), parent=root)
        field = N(Current=N(AutomationId="view_1012",
                            Name="주소창 및 검색창"),
                  parent=toolbar)
        reader = bs.AddressReader.__new__(bs.AddressReader)
        reader.CT = N(Document="Document")
        reader.walker = N(GetParent=lambda e: getattr(e, "parent", None))
        self.assertTrue(reader._is_browser_address(field, root))
        field.parent = N(Current=N(ControlType="Document"), parent=root)
        self.assertFalse(reader._is_browser_address(field, root))

    def test_exact_domain_and_subdomains(self):
        for url in ("example.com", "https://app.example.com/path?q=1",
                    "http://EXAMPLE.COM:8080/", "a.b.example.com/"):
            self.assertTrue(bs.matches_url(url, ("example.com",)), url)

    def test_no_false_matches(self):
        for url in ("notexample.com", "example.com.evil.test",
                    "https://evil.test/example.com", "https://example.com@evil.test/",
                    "https://evil.test@example.com", "chrome://settings",
                    "https://example.com:invalid", "search example.com", "", None):
            self.assertFalse(bs.matches_url(url, ("example.com",)), url)

    def test_local_config(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / bs.CONFIG
            self.assertEqual(bs.load_rules(p), ())
            obj = bs.save_config(p, True, "*.Example.COM" + chr(10) + "https://app.example.org/path,example.com")
            self.assertEqual(obj["domains"], ["example.com", "app.example.org"])
            self.assertEqual(bs.load_rules(p), ("example.com", "app.example.org"))
            bs.save_config(p, False, "example.com")
            self.assertEqual(bs.load_rules(p), ())
            with self.assertRaises(ValueError):
                bs.save_config(p, True, "https://user:pass@example.com/")
            self.assertEqual(bs.load_rules(p), ())

    def test_heartbeat_without_volume(self):
        r = hid_log.volume_report(None, browser_scroll=True)
        self.assertEqual(r[10], 1)
        self.assertEqual(r[6], 0)
        self.assertEqual(sum(r[1:63]) & 255, r[63])
        self.assertEqual(hid_log.volume_report((30, False))[10], 0)


if __name__ == "__main__":
    unittest.main()

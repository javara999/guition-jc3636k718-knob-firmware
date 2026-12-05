"""Local-only foreground Chromium address-bar rule.

Only a boolean is shared with the HID worker. No URLs are logged or sent
to the knob. UI Automation is read-only; no keyboard/clipboard access.
"""
import os
import json
import time
import threading
import re
import tempfile
from pathlib import Path
from urllib.parse import urlsplit

BROWSERS = frozenset(("chrome.exe", "msedge.exe", "whale.exe", "brave.exe",
                      "vivaldi.exe", "opera.exe", "opera_gx.exe", "chromium.exe"))
CONFIG = "browser-scroll.local.json"
ADDRESS_IDS = frozenset(("addressEditBox", "omnibox", "AddressBar", "address-bar"))
ADDRESS_NAMES = frozenset(("Address and search bar", "Address bar", "Search or enter web address",
                            "주소창 및 검색창",  # Whale (Korean)
                            "주소 및 검색 표시줄", "주소 및 검색창", "주소창", "주소 표시줄",
                            "주소 및 검색 바", "주소 또는 검색어 입력", "주소 및 검색",
                            "주소 검색창", "주소 및 검색어 입력", "주소 입력창"))


def matches_url(value, domains):
    """Match real DNS host boundaries, not arbitrary URL substrings."""
    if not isinstance(value, str):
        return False
    value = value.strip()
    if not value or any(c.isspace() for c in value):
        return False
    try:
        parsed = urlsplit(value if "://" in value else "https://" + value)
        if parsed.scheme not in ("http", "https") or parsed.username is not None or parsed.password is not None:
            return False
        # Force validation of malformed ports.
        _ = parsed.port
        host = (parsed.hostname or "").rstrip(".").lower()
        return bool(host) and any(host == d or host.endswith("." + d) for d in domains)
    except ValueError:
        return False


def normalize_domain(value):
    """Accept a domain, wildcard domain, or HTTP(S) URL; store host only."""
    if not isinstance(value, str):
        raise ValueError("Enter a domain or URL")
    value = value.strip().lower().removeprefix("*.")
    if not value or any(c.isspace() for c in value):
        raise ValueError("Enter a domain or URL")
    p = urlsplit(value if "://" in value else "https://" + value)
    if p.scheme not in ("http", "https") or p.username is not None or p.password is not None:
        raise ValueError("Only HTTP(S) domains are supported")
    _ = p.port
    host = (p.hostname or "").rstrip(".").encode("idna").decode("ascii")
    if len(host) > 253 or "." not in host or not all(
            re.fullmatch(r"[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?", label)
            for label in host.split(".")):
        raise ValueError("Invalid domain")
    return host


def read_config(path):
    try:
        obj = json.loads(Path(path).read_text(encoding="utf-8-sig"))
        domains = obj.get("domains", [])
        if not isinstance(domains, list):
            raise ValueError("Invalid domain list")
        return {"enabled": obj.get("enabled") is True,
                "domains": list(dict.fromkeys(normalize_domain(d) for d in domains))}
    except FileNotFoundError:
        return {"enabled": False, "domains": []}


def save_config(path, enabled, text):
    if not isinstance(text, str) or len(text) > 16384:
        raise ValueError("Domain list is too long")
    domains = list(dict.fromkeys(normalize_domain(line) for line in text.replace(",", chr(10)).splitlines()
                                 if line.strip()))
    if len(domains) > 100:
        raise ValueError("Maximum 100 domains")
    obj = {"enabled": bool(enabled), "domains": domains}
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp = tempfile.mkstemp(prefix=".browser-scroll-", suffix=".tmp", dir=path.parent)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as f:
            json.dump(obj, f, indent=2)
            f.write(chr(10))
        os.replace(tmp, path)
    finally:
        if os.path.exists(tmp):
            os.unlink(tmp)
    return obj


def load_rules(path):
    try:
        obj = read_config(path)
        return tuple(obj["domains"]) if obj["enabled"] else ()
    except (OSError, ValueError, TypeError, AttributeError):
        return ()


class AddressReader:
    def __init__(self):
        import clr
        import struct
        framework = "Framework64" if struct.calcsize("P") == 8 else "Framework"
        p = Path(os.environ["WINDIR"]) / "Microsoft.NET" / framework / "v4.0.30319" / "WPF"
        clr.AddReference(str(p / "UIAutomationTypes.dll"))
        clr.AddReference(str(p / "UIAutomationClient.dll"))
        from System import IntPtr
        from System.Windows.Automation import (AutomationElement, ControlType, PropertyCondition,
                                               TreeScope, ValuePattern, TreeWalker)
        self.IntPtr = IntPtr
        self.AE, self.CT, self.PC, self.Scope, self.VP = AutomationElement, ControlType, PropertyCondition, TreeScope, ValuePattern
        self.walker = TreeWalker.ControlViewWalker
        self.condition = PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.Edit)
        self.hwnd, self.element = None, None

    def _is_browser_address(self, element, root):
        current = element.Current
        if current.AutomationId not in ADDRESS_IDS and current.Name not in ADDRESS_NAMES:
            return False
        # Do not accept a web page's editable controls posing as the address bar.
        ancestor = self.walker.GetParent(element)
        for _ in range(16):
            if ancestor is None:
                return False
            if ancestor.Current.ControlType == self.CT.Document:
                return False
            if ancestor == root:
                return True
            ancestor = self.walker.GetParent(ancestor)
        return False

    def read(self, hwnd):
        try:
            root = self.AE.FromHandle(self.IntPtr(int(hwnd)))
            if root is None:
                return None
            if self.hwnd != hwnd:
                self.hwnd, self.element = hwnd, None
            if self.element is not None:
                try:
                    if not self.element.Current.IsOffscreen and self._is_browser_address(self.element, root):
                        if self.element.Current.HasKeyboardFocus:
                            return None  # address being edited, not a committed navigation
                        return str(self.element.GetCurrentPattern(self.VP.Pattern).Current.Value)
                except Exception:
                    pass
                self.element = None
            # Search the native browser accessibility tree only. Do not read
            # values from arbitrary page textboxes.
            for e in root.FindAll(self.Scope.Descendants, self.condition):
                if not e.Current.IsOffscreen and self._is_browser_address(e, root):
                    self.element = e
                    if e.Current.HasKeyboardFocus:
                        return None
                    return str(e.GetCurrentPattern(self.VP.Pattern).Current.Value)
        except Exception:
            self.element = None
        return None


class Monitor:
    def __init__(self, path):
        self.path = Path(path)
        self._state = (False, 0.)
        self._last = False
        self._started = False

    def start(self):
        if not self._started:
            self._started = True
            threading.Thread(target=self._loop, daemon=True, name="browser-scroll").start()

    def active(self):
        active, stamp = self._state
        return active and time.monotonic() - stamp < 3.

    def _loop(self):
        import autoswitch
        reader = None
        error_reported = False
        hits = 0
        previous = None
        while True:
            try:
                domains = load_rules(self.path)
                hwnd = autoswitch.user32.GetForegroundWindow()
                app = autoswitch.window_app(hwnd, False)
                match = False
                if domains and app and app[0] in BROWSERS:
                    if reader is None:
                        reader = AddressReader()
                    value = reader.read(hwnd)
                    match = (hwnd == autoswitch.user32.GetForegroundWindow()
                             and matches_url(value, domains))
                # Debounce two successful polls; leave promptly on app/tab change.
                hits = hits + 1 if match and previous == hwnd else int(match)
                previous = hwnd if match else None
                active = hits >= 2
                self._state = (active, time.monotonic())
                if active != self._last:
                    print("[browser-scroll] " + ("matched" if active else "released"), flush=True)
                    self._last = active
                error_reported = False
            except Exception:
                self._state = (False, time.monotonic())
                hits = 0
                previous = None
                if not error_reported:
                    print("[browser-scroll] UI Automation unavailable", flush=True)
                    error_reported = True
            time.sleep(.45)

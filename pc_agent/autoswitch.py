"""Pick the set from the foreground window (12/02).

config.json, per set (both optional):
  "apps":   ["POWERPNT.EXE"]      exe names, any case. "*" = the set for apps no set lists
                                  (the common set); at most one set has it.
  "titles": ["Notion"]            text in the window title (any case). With apps: that exe AND the title;
                                  alone: any exe with that title. Beats a set that matches by exe only
                                  (e.g. two sets for chrome.exe: a web app by title, the browser by exe).
top level (optional):
  "ignore_apps": ["foo.exe"]      more short-lived windows to pass over (the built-in list is below)

No set has apps / titles -> auto switching is off (old configs behave as before).
Titles are compared only, never logged or saved (they can hold file names).

Who wins: the auto choice is applied when the app (exe + chosen set) changes. A set the user picked
by hand (dial swipe) stays until then -- going through the taskbar or Alt+Tab and back is no change.
Ignored windows (taskbar, desktop, Start, search, Alt+Tab, Snipping Tool, this agent ...) change nothing.
"""
import ctypes as C
import os
import sys
import time
from ctypes import wintypes as W

user32 = C.WinDLL("user32", use_last_error=True)
kernel32 = C.WinDLL("kernel32", use_last_error=True)

EVENT_SYSTEM_FOREGROUND = 0x0003
EVENT_OBJECT_NAMECHANGE = 0x800C
WINEVENT_OUTOFCONTEXT = 0x0000
WINEVENT_SKIPOWNPROCESS = 0x0002
OBJID_WINDOW = 0
PROCESS_QUERY_LIMITED_INFORMATION = 0x1000

WINEVENTPROC = C.WINFUNCTYPE(None, W.HANDLE, W.DWORD, W.HWND, W.LONG, W.LONG, W.DWORD, W.DWORD)
ENUMPROC = C.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)


def _sig(dll, name, argtypes, restype):
    f = getattr(dll, name)
    f.argtypes, f.restype = argtypes, restype


_sig(user32, "SetWinEventHook", [W.DWORD, W.DWORD, W.HMODULE, WINEVENTPROC, W.DWORD, W.DWORD, W.DWORD],
     W.HANDLE)
_sig(user32, "UnhookWinEvent", [W.HANDLE], W.BOOL)
_sig(user32, "GetForegroundWindow", [], W.HWND)
_sig(user32, "GetWindowThreadProcessId", [W.HWND, C.POINTER(W.DWORD)], W.DWORD)
_sig(user32, "GetClassNameW", [W.HWND, W.LPWSTR, C.c_int], C.c_int)
_sig(user32, "GetWindowTextW", [W.HWND, W.LPWSTR, C.c_int], C.c_int)
_sig(user32, "EnumChildWindows", [W.HWND, ENUMPROC, W.LPARAM], W.BOOL)
_sig(kernel32, "OpenProcess", [W.DWORD, W.BOOL, W.DWORD], W.HANDLE)
_sig(kernel32, "QueryFullProcessImageNameW", [W.HANDLE, W.DWORD, W.LPWSTR, C.POINTER(W.DWORD)], W.BOOL)
_sig(kernel32, "CloseHandle", [W.HANDLE], W.BOOL)

# windows you pass through on the way to an app -- switching on them would flicker the set
IGNORE_EXES = {
    "startmenuexperiencehost.exe", "searchhost.exe", "searchapp.exe", "shellexperiencehost.exe",
    "shellhost.exe", "textinputhost.exe", "lockapp.exe", "logonui.exe", "consent.exe",
    "snippingtool.exe", "screenclippinghost.exe",  # capturing while using the dial (usage log)
}
# explorer.exe is the desktop, the taskbar, Alt+Tab ... and File Explorer: only File Explorer is an app
EXPLORER_APP_CLASSES = {"CabinetWClass"}
FRAME_HOST = "applicationframehost.exe"  # Store apps: the real app is a child window of another process
OWN_EXES = {os.path.basename(sys.executable).lower()}
if not getattr(sys, "frozen", False):  # script: the settings window runs under pythonw / python
    OWN_EXES |= {"python.exe", "pythonw.exe"}


def dlog(*a):
    """[auto] line with time. Never pass window titles."""
    t = time.time()
    print(f"[auto {time.strftime('%H:%M:%S', time.localtime(t))}.{int(t * 1000) % 1000:03d}]", *a, flush=True)


def _pid(hwnd):
    pid = W.DWORD()
    user32.GetWindowThreadProcessId(hwnd, C.byref(pid))
    return pid.value


def _exe(pid):
    h = kernel32.OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, False, pid)
    if not h:
        return ""
    try:
        buf = C.create_unicode_buffer(520)
        n = W.DWORD(len(buf))
        if kernel32.QueryFullProcessImageNameW(h, 0, buf, C.byref(n)):
            return os.path.basename(buf.value).lower()
        return ""
    finally:
        kernel32.CloseHandle(h)


def _class(hwnd):
    buf = C.create_unicode_buffer(256)
    user32.GetClassNameW(hwnd, buf, len(buf))
    return buf.value


def _title(hwnd):
    buf = C.create_unicode_buffer(512)
    user32.GetWindowTextW(hwnd, buf, len(buf))
    return buf.value


def _frame_child_pid(hwnd, host_pid):
    """Store app: pid of the first child window owned by another process, or 0."""
    found = []

    def cb(child, _):
        p = _pid(child)
        if p and p != host_pid:
            found.append(p)
            return False
        return True

    user32.EnumChildWindows(hwnd, ENUMPROC(cb), 0)
    return found[0] if found else 0


def window_app(hwnd, want_title, extra_ignore=()):
    """-> (exe lower, title) for an app window, or None for a window to pass over."""
    if not hwnd:
        return None
    pid = _pid(hwnd)
    if not pid or pid == os.getpid():
        return None
    exe = _exe(pid)
    if not exe or exe in IGNORE_EXES or exe in OWN_EXES or exe in extra_ignore:
        return None
    if exe == "explorer.exe" and _class(hwnd) not in EXPLORER_APP_CLASSES:
        return None
    if exe == FRAME_HOST:
        child = _frame_child_pid(hwnd, pid)
        exe = (_exe(child) if child else "") or FRAME_HOST  # not found -> no set lists it -> common set
    return exe, (_title(hwnd) if want_title else "")


class Rules:
    """Built from the checked config: which set index for (exe, title)."""

    def __init__(self, sets_raw, ignore_apps):
        self.by_title = []   # (idx, apps or None, [title lower])
        self.by_exe = {}     # exe -> idx (first set wins)
        self.default = None  # idx of the "*" set
        for i, st in enumerate(sets_raw):
            apps = [a.lower() for a in st.get("apps", []) if a != "*"]
            if "*" in st.get("apps", []):
                self.default = i
            titles = [t.lower() for t in st.get("titles", [])]
            if titles:
                self.by_title.append((i, set(apps) or None, titles))
            else:
                for a in apps:
                    self.by_exe.setdefault(a, i)
        self.ignore = {a.lower() for a in ignore_apps}
        self.on = bool(self.by_title or self.by_exe or self.default is not None)
        self.want_title = bool(self.by_title)

    def pick(self, exe, title):
        """-> set index, or None (no rule fits and there is no common set: keep the current set)."""
        t = title.lower()
        for i, apps, titles in self.by_title:
            if (apps is None or exe in apps) and any(x in t for x in titles):
                return i
        return self.by_exe.get(exe, self.default)


class Watcher:
    """Calls on_change(hwnd) on the installing thread (it needs a message loop) when the
    foreground window changes, and when the foreground window's title changes (only if titles
    are used: the title hook is limited to the foreground process)."""

    def __init__(self, on_change):
        self._on_change = on_change
        self._proc = WINEVENTPROC(self._event)  # keep a reference
        self._fg_hook = None
        self._name_hook = None
        self._name_pid = 0
        self.want_title = False

    def start(self, want_title):
        self.want_title = want_title
        if not self._fg_hook:
            self._fg_hook = user32.SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, None,
                                                   self._proc, 0, 0,
                                                   WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS)
            if not self._fg_hook:
                print("[auto] foreground hook failed:", C.get_last_error(), flush=True)
        self._track_title(user32.GetForegroundWindow())

    def stop(self):
        for h in (self._fg_hook, self._name_hook):
            if h:
                user32.UnhookWinEvent(h)
        self._fg_hook = self._name_hook = None
        self._name_pid = 0

    def _track_title(self, hwnd):
        pid = _pid(hwnd) if (hwnd and self.want_title) else 0
        if pid == self._name_pid:
            return
        if self._name_hook:
            user32.UnhookWinEvent(self._name_hook)
            self._name_hook = None
        self._name_pid = pid
        if pid:
            self._name_hook = user32.SetWinEventHook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE, None,
                                                     self._proc, pid, 0, WINEVENT_OUTOFCONTEXT)

    def check_now(self):
        self._event(None, EVENT_SYSTEM_FOREGROUND, user32.GetForegroundWindow(), OBJID_WINDOW, 0, 0, 0)

    def _event(self, hook, event, hwnd, id_obj, id_child, thread, t):
        try:
            if event == EVENT_OBJECT_NAMECHANGE:
                if id_obj != OBJID_WINDOW or id_child != 0 or hwnd != user32.GetForegroundWindow():
                    return
            else:
                # Events can arrive out of order (taskbar click: chrome, then a late explorer
                # event 9 ms after) -> trusting the event's hwnd left the title hook on explorer and
                # every tab switch was missed until the next app change. Use the real foreground now.
                now_fg = user32.GetForegroundWindow()
                fp = _pid(hwnd) if hwnd else 0
                if now_fg and now_fg != hwnd:
                    np_ = _pid(now_fg)
                    dlog(f"foreground event {_exe(fp) if fp else '-'} is stale, now {_exe(np_) if np_ else '-'}")
                    hwnd = now_fg
                self._track_title(hwnd)
            self._on_change(hwnd)
        except Exception as e:  # never let an exception escape into Win32
            print("[auto] event error:", repr(e), flush=True)

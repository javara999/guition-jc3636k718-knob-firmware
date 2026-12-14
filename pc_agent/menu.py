"""Menu: the radial menu's state machine -- open / close / pin / drag / select / run / adjust / set.

  hotkey (config, e.g. Alt+`) = open the menu PINNED (12/01): it stays until the hotkey again.
      A menu the dial opened (short-lived) becomes pinned on the hotkey.
  pinned: no idle close, the real mouse wheel is NOT taken (no hook) -- the app scrolls as usual;
      wheel over the circle = move selection; drag the circle with the left button (position kept
      in state.json); the dial selects / runs, the menu stays after running.
  short-lived menu (dial): wheel anywhere = move selection (swallowed), Esc / idle_close_s = close.
  adjust slot (cw/ccw instead of keys): running it enters adjust mode -- wheel down = cw keys,
  wheel up = ccw keys; close_s without input = close (short-lived menu only).

All menu state lives here; every input (hotkey, wheel, dial, auto switch) only calls Menu methods.
Runs on the window thread. The window (overlay.Overlay) belongs to the app, which hands this
object the messages it does not handle itself (on_message).

Timers on the window (id -> owner): 1 T_IDLE, 2 T_FADE, 3 T_SEND, 4 T_WARM, 6 T_ADJ, 7 T_FLASH = Menu; 8 T_BAT = agent.py;
5 = the app (config poll). Hotkey ids: 1 = the app (menu key), 2 HK_ESC = Menu.
"""
import ctypes as C
import os
import time
from ctypes import wintypes as W

import actions
import applog
import draw
import mouse_hook
import overlay
from overlay import user32

WM_TIMER = 0x0113
WM_APP_REDRAW = 0x8001  # the wheel hook hands a wheel delta over (wParam)
WM_MOUSEWHEEL = 0x020A
WM_SETCURSOR, WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP, WM_CAPTURECHANGED = 0x20, 0x200, 0x201, 0x202, 0x215
IDC_SIZEALL = 32646
MOD_NOREPEAT = 0x4000
VK_ESCAPE = 0x1B
HK_ESC = 2
T_IDLE, T_FADE, T_SEND, T_WARM, T_ADJ, T_FLASH = 1, 2, 3, 4, 6, 7
TIMERS = (T_IDLE, T_FADE, T_SEND, T_WARM, T_ADJ, T_FLASH)
WHEEL_DELTA = 120
FADE_STEPS = (90, 170, 230, 255)
SEND_WAIT_S = 1.5
ADJ_STEP_MS = 20      # adjust mode: one key per tick, so a fast turn never blocks the window thread
ADJ_MAX_PENDING = 8  # steps queued at most -- turning stops, the app stops soon after
FLASH_MS = 160
TIMING = os.environ.get("DESK_AGENT_TIMING") == "1"  # print dial step -> SendInput delays (debug)


def _sig(dll, name, argtypes, restype):
    f = getattr(dll, name)
    f.argtypes, f.restype = argtypes, restype


_sig(user32, "RegisterHotKey", [W.HWND, C.c_int, W.UINT, W.UINT], W.BOOL)
_sig(user32, "UnregisterHotKey", [W.HWND, C.c_int], W.BOOL)
_sig(user32, "SetTimer", [W.HWND, C.c_size_t, W.UINT, C.c_void_p], C.c_size_t)
_sig(user32, "KillTimer", [W.HWND, C.c_size_t], W.BOOL)
_sig(user32, "SetCapture", [W.HWND], W.HWND)
_sig(user32, "ReleaseCapture", [], W.BOOL)
_sig(user32, "GetMessageExtraInfo", [], C.c_ssize_t)
_sig(user32, "LoadCursorW", [W.HINSTANCE, C.c_void_p], W.HANDLE)
_sig(user32, "SetCursor", [W.HANDLE], W.HANDLE)


class Menu:
    def __init__(self, ov, st, on_set):
        """ov = the app's overlay window, st = checked config (cfgcheck.Settings),
        on_set() = called after the shown set changed (the app updates the tray tip)."""
        self.ov = ov
        self.on_set = on_set
        self.src = "key"  # who drives the menu now: 'key' (hotkey / wheel) or 'dial' -> log suffix
        self.set_idx = 0  # which set the menu shows; not saved
        self.apply(st)
        self.pinned = False  # opened / switched by the hotkey: stays until the hotkey again
        self.scale = 1.0     # DPI scale of the monitor the menu is on
        self.drag = None     # (cursor x, y, window x, y) at button down while dragging the pinned menu
        self.state = applog.load_state()
        self.open = False
        self.sel = 0
        self.wheel_acc = 0
        self.last_input = 0.0
        self.diameter = self.base_px
        self.frames = {}  # (diameter, sel) -> Image
        self.warm_queue = []
        self.fade_i = 0
        self.pending = None  # (keys, timing, deadline) while waiting for modifiers release
        self.adjust = None   # adjust slot while in adjust mode (menu stays open, steps send its keys)
        self.adj_acc = 0     # steps not sent yet: + = cw, - = ccw
        self.adj_flash = 0
        self.ev_t = None     # dial event receive time (DESK_AGENT_TIMING)
        # installed only while a short-lived menu is open
        self.hook = mouse_hook.WheelHook(ov.hwnd, WM_APP_REDRAW, lambda: self.open)

    def log(self, event, label=""):
        applog.log_event(event + ("/dial" if self.src == "dial" else ""), label)

    # ---- config ----
    def apply(self, st):
        """New config: keep the same set, found by name. The caller drops the frames (drop_frames)."""
        self.idle_s, self.base_px = st.idle_s, st.base_px
        draw.set_colors(st.sel_arc, st.sel_fill)
        cur = getattr(self, "set_name", None)
        self.sets = st.sets
        names = [n for n, _ in self.sets]
        self.set_idx = names.index(cur) if cur in names else 0
        self.set_name, self.slots = self.sets[self.set_idx]
        self.auto_pending = None  # set index waiting until the menu is free (see want_set)

    def drop_frames(self):
        self.frames.clear()
        self.warm_queue = []  # slot indexes of the old config

    def refit(self):
        """Open (pinned) menu after a reload: show the new config in place."""
        self.sel = min(self.sel, len(self.slots) - 1)
        self._resize(int(round(self.base_px * self.scale)))

    @property
    def busy(self):
        """A short-lived menu, adjust mode or a drag is going on (a pinned idle menu is not busy)."""
        return self.open and not (self.pinned and self.adjust is None and self.drag is None)

    # ---- sets ----
    def switch_set(self, d):
        """By hand (dial swipe): d = +1 next / -1 previous (wraps). Caller redraws.
        Beats a waiting auto choice; the next app change decides again."""
        self.auto_pending = None
        self._set_to((self.set_idx + d) % len(self.sets))

    def _set_to(self, idx):
        self.set_idx = idx
        self.set_name, self.slots = self.sets[self.set_idx]
        self.sel = 0
        self.frames.clear()
        self.warm_queue = []
        self.on_set()

    def want_set(self, idx, why=""):
        """Auto switch. The menu belongs to the app it was opened for: another app closes a dial-opened
        menu (adjust included) and a pinned menu leaves adjust, then the set changes at once.
        Only a drag of the pinned menu waits (applied on drop).
        Before 0.7.0, waiting until the 3 s close let the old set's keys reach the newly clicked app
        (VS Code menu still open, click Chrome / YouTube, tap)."""
        if idx == self.set_idx:
            self.auto_pending = None
            return
        if self.busy:
            if self.drag is not None:
                self.auto_pending = idx
                return
            self.auto_pending = None
            if self.pinned:
                self.leave_adjust()  # busy + pinned + no drag = adjust mode
            else:
                self.close_menu("app_change", self.set_name)
            print(f"[auto] app changed -> menu {'left adjust' if self.open else 'closed'}", flush=True)
        self.auto_pending = None
        self._set_to(idx)
        print(f"[auto] set -> {self.set_name} ({why or 'waited'})", flush=True)
        if self.open:  # pinned: redraw in place
            self.show_frame(self.frame(self.sel))
            self.warm_queue = [i for i in range(len(self.slots)) if (self.diameter, i) not in self.frames]
            if self.warm_queue:
                user32.SetTimer(self.ov.hwnd, T_WARM, 10, None)

    def _auto_flush(self):
        if self.auto_pending is not None:
            self.want_set(self.auto_pending)

    # ---- frames ----
    def frame(self, sel):
        key = (self.diameter, sel)
        img = self.frames.get(key)
        if img is None:
            img = draw.render(self.set_name, self.slots, sel, self.diameter)
            self.frames[key] = img
        return img

    def show_frame(self, img):
        self.ov.set_image(img, alpha=255 if self.fade_i >= len(FADE_STEPS) else FADE_STEPS[self.fade_i])

    def adjust_frame(self):
        key = ("adj", self.diameter, self.sel, self.adj_flash)
        img = self.frames.get(key)
        if img is None:
            img = draw.render_adjust(self.set_name, self.adjust, self.diameter, self.adj_flash)
            self.frames[key] = img
        return img

    def refresh(self):
        """Input on the open menu: idle timer restarts, current selection shown."""
        self.last_input = time.monotonic()
        self.show_frame(self.frame(self.sel))

    def select_step(self, d):
        """d > 0 = clockwise = next slot (wraps)."""
        self.sel = (self.sel + d) % len(self.slots)
        self.refresh()

    # ---- open / close ----
    def open_menu(self, pinned=False):
        pos = self._saved_pin_pos() if pinned else None
        if pos is None:
            pt, work, self.scale = overlay.cursor_monitor()
            self.diameter = int(round(self.base_px * self.scale))
            pos = overlay.place_near(pt, work, self.diameter, int(24 * self.scale))
        self.sel = 0
        self.wheel_acc = 0
        self.ov.set_image(self.frame(self.sel), pos, alpha=FADE_STEPS[0])
        self.ov.show()
        self.open = True
        self.last_input = time.monotonic()
        self.fade_i = 0
        user32.SetTimer(self.ov.hwnd, T_FADE, 16, None)
        user32.SetTimer(self.ov.hwnd, T_IDLE, 200, None)
        self.warm_queue = [i for i in range(len(self.slots)) if (self.diameter, i) not in self.frames]
        if self.warm_queue:
            user32.SetTimer(self.ov.hwnd, T_WARM, 10, None)
        if pinned:
            self.pin()
        else:
            user32.RegisterHotKey(self.ov.hwnd, HK_ESC, MOD_NOREPEAT, VK_ESCAPE)
            self.hook.on()
            self.log("open")

    def pin(self):
        """Open menu -> pinned: no idle close, real wheel left to the apps, Esc not taken, draggable."""
        if self.pinned or not self.open:
            return
        self.pinned = True
        self.hook.off()
        user32.UnregisterHotKey(self.ov.hwnd, HK_ESC)  # pinned for long: the apps need their Esc
        self.wheel_acc = 0
        self.ov.set_clickable(True)
        self.log("pin")

    def on_hotkey(self):
        """The menu key: closed -> open pinned; short-lived (dial) -> pinned; pinned -> close."""
        if self.pinned:
            self.close_menu("unpin", self.adjust["label"] if self.adjust is not None else "")
        elif self.open:
            self.pin()
        elif self.pending is None:
            self.open_menu(pinned=True)

    def _saved_pin_pos(self):
        """Top-left for the pinned menu from state.json, or None (never saved / that monitor is gone).
        Saved as the circle's center so a DPI change keeps the spot."""
        c = self.state.get("pin_center")
        if not (isinstance(c, list) and len(c) == 2 and all(isinstance(v, int) for v in c)):
            return None
        m = overlay.monitor_at(W.POINT(*c), nearest=False)
        if m is None:
            return None
        work, self.scale = m
        self.diameter = int(round(self.base_px * self.scale))
        return self._clamp(c[0] - self.diameter // 2, c[1] - self.diameter // 2, work)

    def _clamp(self, x, y, work):
        d = self.diameter
        return (max(work.left, min(x, work.right - d)), max(work.top, min(y, work.bottom - d)))

    def _current_frame(self):
        return self.adjust_frame() if self.adjust is not None else self.frame(self.sel)

    def _resize(self, diameter):
        """New diameter (DPI / size change) keeping the circle's center."""
        x, y = self.ov.pos
        cx, cy = x + self.diameter // 2, y + self.diameter // 2
        self.diameter = diameter
        work, _ = overlay.monitor_at(W.POINT(cx, cy))
        self.ov.set_image(self._current_frame(), self._clamp(cx - diameter // 2, cy - diameter // 2, work))

    # ---- drag (pinned only; the window gets mouse input only while pinned) ----
    def _drag_start(self):
        pt = overlay.cursor_pos()
        x, y = self.ov.pos
        self.drag = (pt.x, pt.y, x, y)
        user32.SetCapture(self.ov.hwnd)

    def _drag_move(self):
        if self.drag is None:
            return
        pt = overlay.cursor_pos()
        sx, sy, wx, wy = self.drag
        self.ov.move(wx + pt.x - sx, wy + pt.y - sy)

    def _drag_end(self):
        if self.drag is None:
            return
        self.drag = None
        x, y = self.ov.pos
        cx, cy = x + self.diameter // 2, y + self.diameter // 2
        work, scale = overlay.monitor_at(W.POINT(cx, cy))
        if scale != self.scale:  # dropped on a monitor with another DPI: redraw at its size
            self.scale = scale
            self._resize(int(round(self.base_px * scale)))
        else:
            self.ov.move(*self._clamp(x, y, work))
        x, y = self.ov.pos
        self.state["pin_center"] = [x + self.diameter // 2, y + self.diameter // 2]
        applog.save_state(self.state)
        self._auto_flush()

    def close_menu(self, event, label=""):
        if not self.open:
            return
        self.open = False
        if self.pinned:
            self.pinned = False
            if self.drag is not None:
                self.drag = None
                user32.ReleaseCapture()
            self.ov.set_clickable(False)
        if self.adjust is not None:
            if self.adj_acc:
                print(f"[t0] adjust closed with {self.adj_acc} steps unsent")
            self.adjust, self.adj_acc, self.adj_flash = None, 0, 0
        self.hook.off()
        user32.UnregisterHotKey(self.ov.hwnd, HK_ESC)
        for t in (T_IDLE, T_FADE, T_WARM, T_ADJ, T_FLASH):
            user32.KillTimer(self.ov.hwnd, t)
        self.ov.hide()
        self.log(event, label)
        self._auto_flush()

    def shutdown(self):
        if self.open:
            self.close_menu("quit")
        self.hook.stop()

    def run_selected(self):
        slot = self.slots[self.sel]
        if "cw" in slot:
            self.enter_adjust(slot)
            return
        if self.pinned:
            self.log("run", slot["label"])  # pinned: the menu stays
        else:
            self.close_menu("run", slot["label"])
        # user is still holding the hotkey modifiers; wait until released,
        # otherwise the app would get e.g. Ctrl+Alt+Z instead of Ctrl+Z
        self.pending = (slot["keys"], slot["timing"], time.monotonic() + SEND_WAIT_S)
        user32.SetTimer(self.ov.hwnd, T_SEND, 15, None)

    def _try_send(self):
        keys, (hold_s, gap_s), deadline = self.pending
        if actions.modifiers_held():
            if time.monotonic() > deadline:
                print("[t0] modifiers still held -- not sent:", keys)
                self.pending = None
                user32.KillTimer(self.ov.hwnd, T_SEND)
            return
        self.pending = None
        user32.KillTimer(self.ov.hwnd, T_SEND)
        try:
            actions.send(keys, hold_s, gap_s)
        except OSError as e:
            print("[t0] send failed:", e)

    # ---- adjust mode ----
    def enter_adjust(self, slot):
        self.adjust, self.adj_acc, self.adj_flash = slot, 0, 0
        self.last_input = time.monotonic()
        self.show_frame(self.adjust_frame())
        self.log("adjust", slot["label"])

    def leave_adjust(self):
        """Adjust mode -> back to the menu, same slot selected. Steps still queued are dropped."""
        label = self.adjust["label"]
        if self.adj_acc:
            print(f"[t0] adjust left with {self.adj_acc} steps unsent")
        self.adjust, self.adj_acc, self.adj_flash = None, 0, 0
        for t in (T_ADJ, T_FLASH):
            user32.KillTimer(self.ov.hwnd, t)
        self.last_input = time.monotonic()
        self.show_frame(self.frame(self.sel))
        self.log("back", label)
        self._auto_flush()

    def adjust_step(self, delta):
        """delta > 0 = clockwise = cw keys. Sent from a timer, one step per tick."""
        if self.adjust is None or not delta:
            return
        if self.adj_acc * delta < 0:  # direction changed: drop the steps still queued the other way
            self.adj_acc = 0
        self.adj_acc = max(-ADJ_MAX_PENDING, min(ADJ_MAX_PENDING, self.adj_acc + delta))
        self.last_input = time.monotonic()
        flash = 1 if delta > 0 else -1
        if flash != self.adj_flash:
            self.adj_flash = flash
            self.show_frame(self.adjust_frame())
        user32.SetTimer(self.ov.hwnd, T_FLASH, FLASH_MS, None)  # restarts while turning
        self._adj_tick()
        if self.adj_acc:
            user32.SetTimer(self.ov.hwnd, T_ADJ, ADJ_STEP_MS, None)

    def _adj_tick(self):
        if self.adjust is None or not self.adj_acc:
            user32.KillTimer(self.ov.hwnd, T_ADJ)
            return
        if actions.modifiers_held():  # hotkey path: user may still hold e.g. Alt -> wait, keep the steps
            return
        sign = 1 if self.adj_acc > 0 else -1
        self.adj_acc -= sign
        hold_s, gap_s = self.adjust["timing"]
        try:
            actions.send(self.adjust["cw" if sign > 0 else "ccw"], hold_s, gap_s)
            if TIMING and self.ev_t:
                print(f"[timing] sent {sign:+d}  recv->sent {(time.perf_counter() - self.ev_t) * 1000:5.1f} ms"
                      f"  pending {self.adj_acc}", flush=True)
        except OSError as e:
            print("[t0] send failed:", e)
            self.adj_acc = 0
        if not self.adj_acc:
            user32.KillTimer(self.ov.hwnd, T_ADJ)

    # ---- wheel ----
    def _apply_wheel(self):
        steps = int(self.wheel_acc / WHEEL_DELTA)  # toward zero
        if not steps:
            return
        self.wheel_acc -= steps * WHEEL_DELTA
        if self.adjust is not None:
            self.adjust_step(-steps)  # wheel down = clockwise = cw
            return
        self.select_step(-steps)  # wheel down (negative) = clockwise = next slot

    # ---- window messages the app passes on ----
    def on_message(self, hwnd, msg, wp, lp):
        """-> result, or None = not ours."""
        if msg == WM_APP_REDRAW:
            if self.open:
                self.wheel_acc += C.c_short(wp & 0xFFFF).value
                self._apply_wheel()
            return 0
        if self.pinned:  # mouse input reaches the window only while pinned (not click-through)
            if msg == WM_SETCURSOR:
                user32.SetCursor(user32.LoadCursorW(None, C.c_void_p(IDC_SIZEALL)))
                return 1
            if msg == WM_LBUTTONDOWN:
                self._drag_start()
                return 0
            if msg == WM_MOUSEMOVE:
                self._drag_move()
                return 0
            if msg == WM_LBUTTONUP:
                user32.ReleaseCapture()  # -> WM_CAPTURECHANGED ends the drag
                self._drag_end()
                return 0
            if msg == WM_CAPTURECHANGED:
                self._drag_end()
                return 0
            if msg == WM_MOUSEWHEEL:  # wheel over the circle = move selection / adjust
                if user32.GetMessageExtraInfo() != actions.AGENT_TAG:  # not our own ctrl+wheel output
                    self.wheel_acc += C.c_short((wp >> 16) & 0xFFFF).value
                    self._apply_wheel()
                return 0
        if msg == WM_TIMER and wp in TIMERS:
            self._on_timer(hwnd, wp)
            return 0
        return None

    def _on_timer(self, hwnd, wp):
        if wp == T_FADE:
            self.fade_i += 1
            if self.fade_i >= len(FADE_STEPS):
                user32.KillTimer(hwnd, T_FADE)
                self.ov.present(255)
            else:
                self.ov.present(FADE_STEPS[self.fade_i])
        elif wp == T_IDLE:
            limit = self.adjust["close_s"] if self.adjust is not None else self.idle_s
            if self.open and not self.pinned and time.monotonic() - self.last_input > limit:
                self.close_menu("timeout", self.adjust["label"] if self.adjust is not None else "")
        elif wp == T_SEND:
            if self.pending:
                self._try_send()
        elif wp == T_ADJ:
            self._adj_tick()
        elif wp == T_FLASH:
            user32.KillTimer(hwnd, T_FLASH)
            if self.adjust is not None and self.adj_flash:
                self.adj_flash = 0
                self.show_frame(self.adjust_frame())
        elif wp == T_WARM:
            if self.warm_queue:
                self.frame(self.warm_queue.pop(0))
            if not self.warm_queue:
                user32.KillTimer(hwnd, T_WARM)

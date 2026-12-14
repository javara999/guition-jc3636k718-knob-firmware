"""The desk knob in Radial mode (vendor HID): reader thread, 'agent alive' beat, events -> Menu calls.

  dial turn (menu closed) = open menu        dial turn (open) = move selection (clockwise = next)
  dial tap  (open)        = run selected     dial tap (closed) = nothing
  side swipe = next / previous set (opens the menu to show it)
  adjust mode: turn = cw / ccw keys; tap / side swipe = done (closes), swipe down = back to the menu
  vertical swipe (fw 1.2.9): down = one step back (adjust -> menu, menu -> closed), up = close all.
  pinned menu: turn = select, tap = run and the menu stays; in adjust mode tap / swipe down /
  side swipe = back to the menu; swipe up = unpin and close (like the hotkey).

The knob only sends turn / tap / swipe events; which keys get sent is decided by the config only.
Needs `pip install hidapi`.
"""
import queue
import threading
import time
from ctypes import wintypes as W

import hid_log
import volume_sync
import audio_route
import browser_scroll
import paths
import menu
from overlay import user32

WM_APP_DIAL = 0x8002  # events queued -> handle them on the window thread
WM_APP_KNOB = 0x8003  # knob connected / lost -> the app updates the tray tip
EV_TURN, EV_TAP, EV_SWIPE, EV_SWIPE_V = 1, 2, 3, 4  # SWIPE (fw 29w): delta +1 = finger left = next set
# SWIPE_V (fw 1.2.9): delta +1 = finger up = close all, -1 = finger down = one step back
# output report: Report ID + 63 bytes. The dial does not read the content -- arrival alone means 'agent alive'
ALIVE_EVERY_S = 1.0
VOLUME_POLL_S = 0.20

user32.PostMessageW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM]
user32.PostMessageW.restype = W.BOOL


class Dial:
    def __init__(self, m, hwnd):
        """m = the Menu, hwnd = the window whose thread handles WM_APP_DIAL / WM_APP_KNOB."""
        self.menu = m
        self.hwnd = hwnd
        self.connected = False
        self.events = queue.Queue()
        self._t_prev = None
        self.browser_scroll = browser_scroll.Monitor(paths.data(browser_scroll.CONFIG))

    def start(self):
        self.browser_scroll.start()
        threading.Thread(target=self._hid_thread, daemon=True).start()

    # ---- reader thread: only queues + wakes the window thread ----
    def _hid_thread(self):
        said_wait = False
        router = audio_route.AudioRouter()
        while True:
            connection = hid_log.open_knob(return_info=True)
            if connection is None:
                if not said_wait:
                    print("[agent] knob not found - waiting (USB or Bluetooth; Radial mode needs no setup)", flush=True)
                    said_wait = True
                time.sleep(2)
                continue
            h, info = connection
            usb = info.get("bus_type") == 1
            usb_serial = info.get("serial_number") if usb else None
            said_wait = False
            print("[agent] knob connected", flush=True)
            self._set_connected(True)
            last_seq = None
            last_beat = 0.0
            last_poll = 0.0
            last_state = object()
            state = None
            volume_error = False
            route = audio_route.UNAVAILABLE
            last_route_poll = 0.0
            route_error = False
            try:
                while True:
                    now = time.monotonic()
                    if now - last_poll >= VOLUME_POLL_S:
                        last_poll = now
                        try:
                            state = volume_sync.read_volume()
                            if volume_error:
                                print("[volume] default playback endpoint available", flush=True)
                            volume_error = False
                        except (OSError, ValueError) as e:
                            state = None
                            if not volume_error:
                                print(f"[volume] endpoint unavailable: {e}", flush=True)
                            volume_error = True
                    if now - last_route_poll >= 1.0:
                        last_route_poll = now
                        try:
                            route = router.status(usb, usb_serial, safeguard=True)
                            route_error = False
                        except (OSError, ValueError) as e:
                            route = audio_route.ERROR
                            if not route_error:
                                print(f"[route] status unavailable: {e}", flush=True)
                            route_error = True
                    # Changes go immediately; unchanged values refresh every second.
                    current = (state, route, usb and state is not None, usb and self.browser_scroll.active())
                    if current != last_state or now - last_beat >= ALIVE_EVERY_S:
                        last_beat = now
                        h.write(hid_log.volume_report(state, route, direct_control=current[2], browser_scroll=current[3]))
                        last_state = current
                    data = h.read(64, 100)
                    if not data:
                        continue
                    ev = hid_log.parse(data)
                    if ev is None or ev[3] != hid_log.PROTO_VER:
                        continue
                    kind, delta, seq, _ = ev
                    if kind == hid_log.EV_SETTINGS:  # fw 1.3.0 reply to the settings window - not a hand event
                        last_seq = seq
                        continue
                    if seq == last_seq:
                        continue
                    last_seq = seq
                    if kind == hid_log.EV_AUDIO_TOGGLE:
                        route = router.toggle(usb, usb_serial)
                        last_poll = 0.0
                        last_route_poll = 0.0
                        last_state = object()
                        continue
                    if kind in (hid_log.EV_VOLUME_STEP, hid_log.EV_VOLUME_MUTE):
                        # These are explicit USB volume requests, not Radial events.
                        if usb:
                            try:
                                state = (volume_sync.step_volume(delta) if kind == hid_log.EV_VOLUME_STEP
                                         else volume_sync.toggle_mute())
                                volume_error = False
                                print(f"[volume] endpoint {state[0]}% mute={state[1]}", flush=True)
                            except (OSError, ValueError) as e:
                                state = None
                                volume_error = True
                                print(f"[volume] control failed: {e}", flush=True)
                            last_poll = time.monotonic()
                            last_state = object()  # immediate confirmed telemetry on next loop
                        continue
                    self.events.put((kind, delta, time.perf_counter()))
                    user32.PostMessageW(self.hwnd, WM_APP_DIAL, 0, 0)
            except OSError as e:
                print(f"[agent] knob lost ({e}) - reconnecting", flush=True)
            finally:
                h.close()
                self._set_connected(False)

    def _set_connected(self, on):  # reader thread -> window thread
        self.connected = on
        user32.PostMessageW(self.hwnd, WM_APP_KNOB, 0, 0)

    # ---- window thread ----
    def on_dial_message(self):
        """WM_APP_DIAL: handle every queued event."""
        while True:
            try:
                kind, delta, t_recv = self.events.get_nowait()
            except queue.Empty:
                break
            if menu.TIMING:  # DESK_AGENT_TIMING=1: where does a dial step wait?
                now = time.perf_counter()
                gap = (t_recv - self._t_prev) * 1000 if self._t_prev else 0
                self._t_prev = t_recv
                print(f"[timing] ev {kind} {delta:+d}  hid gap {gap:6.1f} ms  recv->dispatch "
                      f"{(now - t_recv) * 1000:5.1f} ms", flush=True)
            self.menu.ev_t = t_recv
            self.handle(kind, delta)

    def handle(self, kind, delta):
        m = self.menu
        if m.pending is not None:  # keys still being sent
            return
        m.src = "dial"
        if m.pinned and kind == EV_SWIPE_V and delta == 1:  # swipe up = close all, pin included
            m.close_menu("unpin", m.adjust["label"] if m.adjust is not None else "")
            return
        if m.pinned and m.adjust is not None and kind in (EV_TAP, EV_SWIPE, EV_SWIPE_V):
            m.leave_adjust()  # pinned: leaving adjust goes back to the menu, never closes it
            return
        if kind == EV_SWIPE_V and delta in (1, -1):
            if not m.open or m.pinned:
                return  # closed: nothing to go back from; pinned: swipe down does not close (up does, above)
            if m.adjust is not None and delta < 0:
                m.leave_adjust()
            else:
                m.close_menu("close", m.adjust["label"] if m.adjust is not None else "")
            return
        if m.adjust is not None:
            if kind == EV_TURN:
                m.adjust_step(delta)
            elif kind in (EV_TAP, EV_SWIPE):
                m.close_menu("done", m.adjust["label"])
            return
        if kind == EV_TURN:
            if not m.open:
                m.open_menu()  # first turn only opens; selection starts at slot 0
                return
            m.select_step(delta)
        elif kind == EV_SWIPE and delta in (1, -1):
            if len(m.sets) < 2:
                return
            m.switch_set(delta)
            m.log("set", m.set_name)
            if not m.open:
                m.open_menu()  # show which set is now active; idle close as usual
            else:
                m.refresh()
        elif kind == EV_TAP and m.open:
            m.run_selected()

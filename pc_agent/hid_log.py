"""T1: print Radial-mode events from the desk knob (vendor HID, usage page 0xFF00). Log only - sends no keys.

    python hid_log.py            # wait for the knob, print events, reconnect after unplug / sleep
    python hid_log.py --list     # list the knob's HID collections and exit

Report (firmware modes.h AGENT_*): 63 bytes, Report ID 6.
    byte0 kind (1 turn, 2 tap, 3 swipe, 4 vertical swipe, 5 settings reply) . byte1 delta int8 . byte2 seq (wraps) . byte3 format version . rest 0
Needs `pip install hidapi` (module name `hid`).
"""
import sys
import time

import hid

VID = 0x303A
USAGE_PAGE = 0xFF00
REPORT_ID = 6
PROTO_VER = 1
KINDS = {1: "turn", 2: "tap", 3: "swipe", 4: "vswipe", 5: "settings"}


def knob_paths():
    return [d for d in hid.enumerate(VID) if d.get("usage_page") == USAGE_PAGE]


def list_all():
    for d in hid.enumerate(VID):
        print(f"pid {d['product_id']:04x}  usage_page {d['usage_page']:04x}  usage {d['usage']:02x}  "
              f"if {d['interface_number']}  {d['product_string']!r}")


def open_knob(return_info=False):
    for d in sorted(knob_paths(), key=lambda d: d.get("bus_type") != 1):
        h = hid.device()
        try:
            h.open_path(d["path"])
            return (h, d) if return_info else h
        except OSError:
            h.close()
    return None


def parse(data):
    """Return (kind, delta, seq, ver) or None. Windows hands the report with its ID first."""
    if data and data[0] == REPORT_ID and len(data) >= 5:
        data = data[1:]
    if len(data) < 4:
        return None
    kind, delta, seq, ver = data[0], data[1], data[2], data[3]
    if delta > 127:
        delta -= 256
    return kind, delta, seq, ver


# ---- settings channel (knob firmware 1.3.0+, modes.h SET_*) ----
# Out b0 2 = read, 3 = write: 'K' 'S' . 0 . body . b62 = sum of b0..b61 (low 8 bits).
# body (b4..b28): format 1 . reverse bits (1 vertical, 2 horizontal) . n . kinds[16] . RGB vertical . RGB horizontal.
# In reply = kind 5: b1 result . b2 seq . b3 1 . body . b29 count . b30 kinds of the firmware [16] . b46 fw text [12] . b62 sum.
# The knob checks everything and keeps the values (its NVS); it never takes keys or actions, and BT cannot be hidden.
# Out b0 4 (track text) and 5 (cover piece) are reserved for a possible now-playing source - the knob does not handle them yet.
EV_SETTINGS = 5
EV_AUDIO_TOGGLE = 6
EV_VOLUME_STEP = 7
EV_VOLUME_MUTE = 8
SET_READ, SET_WRITE = 2, 3
SET_FMT = 1
SET_MAX = 16
REV_V, REV_H = 1, 2
# Optional a14 extension; legacy reports have zero in the reserved bytes.
SET_ANIM_TAG = 0x41
SET_OFF_ANIM_TAG, SET_OFF_ANIM = 58, 59
ANIM_OFF, ANIM_SLIDE, ANIM_ROTATE, ANIM_FLIP, ANIM_RADAR, ANIM_ZOOM, ANIM_CYLINDER = range(7)
ANIMATIONS = (ANIM_OFF, ANIM_SLIDE, ANIM_ROTATE, ANIM_FLIP, ANIM_RADAR, ANIM_ZOOM, ANIM_CYLINDER)
SET_RESULTS = {0: "ok", 1: "format", 2: "count", 3: "unknown mode", 4: "duplicate", 5: "BT must stay",
               6: "unused bits", 7: "header", 8: "animation"}
# mode kinds (knob/modes.h ModeKind) -> names as the knob shows them. Unknown kinds show as 'Mode n'
MODE_NAMES = {0: "Volume", 1: "Scroll", 2: "Timer", 3: "HTTP", 4: "Toy", 5: "BT", 7: "Radial"}
MODE_BT = 5


def mode_name(kind):
    return MODE_NAMES.get(kind, f"Mode {kind}")


def _rgb(c):
    return [(c >> 16) & 255, (c >> 8) & 255, c & 255]


def volume_report(state, route=None, direct_control=False, browser_scroll=False):
    """Backwards-compatible heartbeat; (percent, muted) or None."""
    r = [0] * 63
    r[:4] = [1, ord("V"), ord("L"), 1]
    if state is not None:
        level, muted = state
        if not 0 <= level <= 100:
            raise ValueError("volume percent")
        r[4] = int(level)
        r[5] = 1 | (2 if muted else 0)
    if route is not None:
        if route not in (0, 1, 2, 3):
            raise ValueError("audio route")
        r[6:8] = [1, route]  # extension, old firmware ignores bytes 6..61
    r[8] = int(bool(direct_control and state is not None))
    r[9] = int(bool(browser_scroll))  # local rule match, no URL is transmitted
    r[62] = sum(r[:62]) & 255
    return [REPORT_ID] + r


def settings_out(cmd, order=None, rev_v=False, rev_h=False, col_v=0, col_h=0, animation=None):
    """Output report (with Report ID first, as hidapi writes it)."""
    r = [0] * 63
    r[0], r[1], r[2] = cmd, ord("K"), ord("S")
    if cmd == SET_WRITE:
        order = list(order or [])
        if not 1 <= len(order) <= SET_MAX:
            raise ValueError("mode count")
        body = [SET_FMT, (REV_V if rev_v else 0) | (REV_H if rev_h else 0), len(order)]
        body += order + [0] * (SET_MAX - len(order)) + _rgb(col_v) + _rgb(col_h)
        r[4:4 + len(body)] = body
        if animation is not None:
            if type(animation) is not int or animation not in ANIMATIONS:
                raise ValueError("animation")
            r[SET_OFF_ANIM_TAG], r[SET_OFF_ANIM] = SET_ANIM_TAG, animation
    r[62] = sum(r[:62]) & 0xFF
    return [REPORT_ID] + r


def parse_settings(data):
    """Settings reply as a dict, or None (not a settings reply / bad checksum)."""
    d = list(data)
    if d and d[0] == REPORT_ID and len(d) >= 64:
        d = d[1:]
    if len(d) < 63 or d[0] != EV_SETTINGS or (sum(d[:62]) & 0xFF) != d[62]:
        return None
    n, n_all = d[6], d[29]
    if n > SET_MAX or n_all > SET_MAX:
        return None
    return {
        "result": d[1],
        "result_text": SET_RESULTS.get(d[1], f"code {d[1]}"),
        "format": d[4],
        "animation": d[SET_OFF_ANIM] if d[SET_OFF_ANIM_TAG] == SET_ANIM_TAG
                     and d[SET_OFF_ANIM] in ANIMATIONS else None,
        "order": d[7:7 + n],
        "all": d[30:30 + n_all],
        "rev_v": bool(d[5] & REV_V),
        "rev_h": bool(d[5] & REV_H),
        "col_v": (d[23] << 16) | (d[24] << 8) | d[25],
        "col_h": (d[26] << 16) | (d[27] << 8) | d[28],
        "fw": bytes(d[46:58]).split(b"\0")[0].decode("ascii", "replace"),
    }


def settings_request(report, timeout=1.0):
    """Send one Out 2/3 to the first knob that answers; returns the reply dict.
    Raises LookupError('no_knob') when no knob is there, TimeoutError when none answers (firmware before 1.3.0).
    Opens its own handle, so it works next to the running agent (both get the reply)."""
    paths = knob_paths()
    if not paths:
        raise LookupError("no_knob")
    for d in paths:  # USB and Bluetooth can both be listed; a path that is listed but not connected fails or stays quiet
        h = hid.device()
        try:
            h.open_path(d["path"])
            h.write(report)
            end = time.monotonic() + timeout
            while time.monotonic() < end:
                data = h.read(64, 100)
                rep = parse_settings(data) if data else None
                if rep is not None:
                    return rep
        except OSError:
            pass
        finally:
            h.close()
    raise TimeoutError("no_reply")


def run():
    last_seq = None
    waiting_said = False
    while True:
        h = open_knob()
        if h is None:
            if not waiting_said:
                print("[hid] knob not found (vendor collection) - waiting ...", flush=True)
                waiting_said = True
            time.sleep(2)
            continue
        waiting_said = False
        print("[hid] opened", flush=True)
        try:
            while True:
                data = h.read(64, 1000)
                if not data:
                    continue
                ev = parse(data)
                stamp = time.strftime("%H:%M:%S")
                if ev is None:
                    print(f"{stamp} [hid] short report {bytes(data).hex()}", flush=True)
                    continue
                kind, delta, seq, ver = ev
                if ver != PROTO_VER:
                    print(f"{stamp} [hid] unknown format v{ver} - ignored ({bytes(data[:8]).hex()})", flush=True)
                    continue
                gap = ""
                if last_seq is not None:
                    step = (seq - last_seq) & 0xFF
                    if step == 0:
                        gap = "  (dup seq)"
                    elif step != 1:
                        gap = f"  (missed {step - 1})"
                last_seq = seq
                name = KINDS.get(kind, f"kind{kind}")
                extra = f" {delta:+d}" if kind in (1, 3, 4) else ""
                print(f"{stamp} {name}{extra}  seq {seq}{gap}", flush=True)
        except OSError as e:
            print(f"[hid] lost ({e}) - reconnecting", flush=True)
            last_seq = None
        finally:
            h.close()


if __name__ == "__main__":
    if "--list" in sys.argv:
        list_all()
    else:
        try:
            run()
        except KeyboardInterrupt:
            pass

"""config.json: load, check, resolve. Shared by the agent and the settings editor,
so both accept exactly the same files.

check(cfg) -> Settings, or raises ConfigError with a message for the user.
"""
import json
import os
import re

import actions
import i18n
import paths

CONFIG_PATH = paths.CONFIG_PATH

KEY_MS_MAX = 1000     # sending blocks the window thread; keep it short
SLOTS_MAX = 12
IDLE_MIN, IDLE_MAX = 0.5, 60  # idle_close_s and an adjust slot's close_s
DEFAULT_HOLD_MS, DEFAULT_GAP_MS = 0, 30
_HEX4 = re.compile(r"^[0-9A-Fa-f]{4}$")
_COLOR = re.compile(r"^#[0-9A-Fa-f]{6}$")
DEFAULT_SEL_ARC, DEFAULT_SEL_FILL = "#0A84FF", "#1E2C42"  # selected slot: rim arc, wedge


class ConfigError(ValueError):
    pass


class Settings:
    """What the agent uses. Times in seconds."""
    def __init__(self, cfg, hotkey, hk, idle_s, base_px, sets, language):
        self.cfg = cfg
        self.language = language      # "auto" or a language file code (missing file -> English)
        self.hotkey = hotkey          # text, e.g. "alt+`"
        self.hk_mods, self.hk_vk = hk
        self.idle_s = idle_s
        self.base_px = base_px
        # [(name, slots)]; slot = dict: label, icon, timing=(hold_s, gap_s), and either
        #   keys                    (shortcut: tap runs it once), or
        #   cw, ccw, close_s        (adjust: tap enters adjust mode, each dial step sends cw / ccw)
        self.sets = sets


def load(path=None):
    path = path or CONFIG_PATH
    try:
        with open(path, encoding="utf-8") as f:
            return json.load(f)
    except json.JSONDecodeError as e:
        raise ConfigError(f"config.json is not valid JSON (line {e.lineno}): {e.msg}")


def _num(d, key, default, lo, hi, where):
    v = d.get(key, default)
    if not isinstance(v, (int, float)) or isinstance(v, bool) or not lo <= v <= hi:
        raise ConfigError(f"{where}: {key} must be a number {lo}~{hi}, got {v!r}")
    return v


def _color(d, key, default):
    v = d.get(key, default)
    if not isinstance(v, str) or not _COLOR.match(v):
        raise ConfigError(f"config: {key} must be a color like '#1E2C42', got {v!r}")
    return tuple(int(v[i:i + 2], 16) for i in (1, 3, 5))


def _timing(d, base, where):
    """base = (hold_ms, gap_ms); 'key_timing' object or the slot itself may override."""
    return (_num(d, "hold_ms", base[0], 0, KEY_MS_MAX, where),
            _num(d, "gap_ms", base[1], 0, KEY_MS_MAX, where))


def _obj(v, where):
    if not isinstance(v, dict):
        raise ConfigError(f"{where} must be an object")
    return v


def _keys(s, key, where):
    v = s.get(key)
    if not isinstance(v, str):
        raise ConfigError(f"{where}: {key} is empty")
    try:
        if not actions.parse(v):
            raise ValueError(f"{key} is empty")
    except ValueError as e:
        raise ConfigError(f"{where}: {key}: {e}")
    return v


def _names(d, key, where, exe=False):
    """Optional list of non-empty strings (auto switch: apps / titles / ignore_apps) -> the list."""
    v = d.get(key, [])
    if not isinstance(v, list) or not all(isinstance(x, str) and x.strip() for x in v):
        raise ConfigError(f"{where}: {key} must be a list of names, got {v!r}")
    if exe:
        for x in v:
            if x != "*" and (x != x.strip() or any(c in x for c in '\\/:*?"<>|')):
                raise ConfigError(f"{where}: {key}: an exe name only (e.g. EXCEL.EXE), got {x!r}")
    return v


def check(cfg):
    _obj(cfg, "config")
    hotkey = cfg.get("hotkey", "ctrl+alt+q")
    try:
        hk = actions.hotkey_spec(hotkey)
    except (ValueError, AttributeError) as e:
        raise ConfigError(f"hotkey: {e}")
    if hk[0] == 0:
        raise ConfigError("hotkey: needs at least one of ctrl / alt / shift / win")
    language = cfg.get("language", i18n.AUTO)
    if not isinstance(language, str) or not (language == i18n.AUTO or i18n.CODE_RE.match(language)):
        raise ConfigError(f"language: 'auto' or a code like 'en', 'ko', 'pt-BR', got {language!r}")
    idle_s = float(_num(cfg, "idle_close_s", 3, IDLE_MIN, IDLE_MAX, "config"))
    base_px = int(_num(cfg, "size_px", 300, 150, 800, "config"))
    sel_arc = _color(cfg, "sel_arc_color", DEFAULT_SEL_ARC)
    sel_fill = _color(cfg, "sel_fill_color", DEFAULT_SEL_FILL)
    top = _timing(_obj(cfg.get("key_timing", {}), "key_timing"), (DEFAULT_HOLD_MS, DEFAULT_GAP_MS), "key_timing")

    _names(cfg, "ignore_apps", "config", exe=True)
    sets = cfg.get("sets")
    if not isinstance(sets, list) or not sets:
        raise ConfigError("sets: needs at least one set")
    out_sets = []
    common = None
    for si, st in enumerate(sets):
        where = f"set {si + 1}"
        _obj(st, where)
        name = st.get("name")
        if not isinstance(name, str) or not name.strip():
            raise ConfigError(f"{where}: name is empty")
        where = f"set '{name}'"
        if "*" in _names(st, "apps", where, exe=True):
            if common is not None:
                raise ConfigError(f"{where}: apps '*' (apps no set lists) is already in set '{common}'")
            common = name
        _names(st, "titles", where)
        base =_timing(_obj(st.get("key_timing", {}), where + " key_timing"), top, where + " key_timing")
        slots = st.get("slots")
        if not isinstance(slots, list) or not 1 <= len(slots) <= SLOTS_MAX:
            raise ConfigError(f"{where}: needs 1~{SLOTS_MAX} slots")
        out = []
        for i, s in enumerate(slots):
            sw = f"{where} slot {i + 1}"
            _obj(s, sw)
            label = s.get("label")
            if not isinstance(label, str) or not label.strip():
                raise ConfigError(f"{sw}: label is empty")
            icon = s.get("icon", "")
            if icon and not (isinstance(icon, str) and _HEX4.match(icon)):
                raise ConfigError(f"{sw}: icon must be 4 hex digits, got {icon!r}")
            adjust = "cw" in s or "ccw" in s
            if adjust and "keys" in s:
                raise ConfigError(f"{sw} ({label}): use either keys (shortcut) or cw + ccw (adjust), not both")
            hold, gap = _timing(s, base, sw)
            slot = {"label": label, "icon": icon, "timing": (hold / 1000.0, gap / 1000.0)}
            for k in (("cw", "ccw") if adjust else ("keys",)):
                slot[k] = _keys(s, k, f"{sw} ({label})")
            if adjust:
                slot["close_s"] = float(_num(s, "close_s", idle_s, IDLE_MIN, IDLE_MAX, sw))
            out.append(slot)
        out_sets.append((name, out))
    st = Settings(cfg, hotkey, hk, idle_s, base_px, out_sets, language)
    st.sel_arc, st.sel_fill = sel_arc, sel_fill  # (r, g, b)
    return st


def dumps(cfg):
    """JSON text kept hand-editable: one slot per line."""
    def one(v):
        return json.dumps(v, ensure_ascii=False)

    lines = ["{"]
    keys = list(cfg.keys())
    for ki, k in enumerate(keys):
        end = "," if ki < len(keys) - 1 else ""
        if k != "sets":
            lines.append(f"  {one(k)}: {one(cfg[k])}{end}")
            continue
        lines.append('  "sets": [')
        for si, st in enumerate(cfg["sets"]):
            lines.append("    {")
            sk = list(st.keys())
            for j, kk in enumerate(sk):
                e2 = "," if j < len(sk) - 1 else ""
                if kk != "slots":
                    lines.append(f"      {one(kk)}: {one(st[kk])}{e2}")
                    continue
                lines.append('      "slots": [')
                for i, s in enumerate(st["slots"]):
                    lines.append(f"        {one(s)}{',' if i < len(st['slots']) - 1 else ''}")
                lines.append(f"      ]{e2}")
            lines.append("    }" + ("," if si < len(cfg["sets"]) - 1 else ""))
        lines.append(f"  ]{end}")
    lines.append("}")
    return "\n".join(lines) + "\n"


def save(cfg, path=None):
    """check, then write atomically (tmp + replace). Previous file -> config.json.prev"""
    path = path or CONFIG_PATH
    check(cfg)
    text = dumps(cfg)
    if json.loads(text) != cfg:  # the formatter must not change content
        raise ConfigError("internal: formatted JSON differs from data")
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    if os.path.exists(path):
        prev = path + ".prev"
        try:
            with open(path, "rb") as src, open(prev, "wb") as dst:
                dst.write(src.read())
        except OSError:
            pass
    os.replace(tmp, path)

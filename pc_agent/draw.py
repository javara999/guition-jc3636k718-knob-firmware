"""Radial menu image (Pillow, RGBA). Dark disc, icons around the rim,
selected slot = lighter wedge + blue rim arc, center = set name / icon / label / keys."""
import math
import os

from PIL import Image, ImageDraw, ImageFont

FONTS = os.path.join(os.environ.get("WINDIR", r"C:\Windows"), "Fonts")
ICON_FONT = next((p for p in (os.path.join(FONTS, "SegoeIcons.ttf"),
                              os.path.join(FONTS, "segmdl2.ttf")) if os.path.exists(p)), None)
TEXT_FONT = os.path.join(FONTS, "malgun.ttf")
TEXT_BOLD = os.path.join(FONTS, "malgunbd.ttf")

SS = 3  # supersampling factor for smooth edges

# Colors are opaque RGB pre-mixed over the disc; transparency comes only from the disc mask.
# (ImageDraw overwrites RGBA pixels instead of blending, so no per-shape alpha.)
BG = (28, 28, 30)
DISC_ALPHA = 238
RIM = (46, 46, 49)
ICON = (178, 178, 184)
ICON_SEL = (255, 255, 255)
BUBBLE = (58, 58, 62)
ACCENT = (10, 132, 255)
SEL_ARC_W = 0.06  # selected-slot arc width, fraction of radius (0.035 before 0.7.0)
# Selected slot = lighter wedge behind the icon + rim arc (0.7.0). Both colors come from config
# (sel_arc_color / sel_fill_color) through set_colors(); ACCENT is also the adjust-mode arc.
SEL_FILL = (30, 44, 66)
SEL_WEDGE_IN = 0.57  # wedge inner edge, fraction of radius (icons sit at 0.76)
TEXT = (245, 245, 247)
SUB = (152, 152, 160)

_font_cache = {}


def set_colors(arc, fill):
    """Config colors as (r, g, b). Cached frames must be dropped by the caller."""
    global ACCENT, SEL_FILL
    ACCENT, SEL_FILL = tuple(arc), tuple(fill)


def _font(path, px):
    key = (path, px)
    f = _font_cache.get(key)
    if f is None:
        f = ImageFont.truetype(path, px)
        _font_cache[key] = f
    return f


def _fit_text(d, text, path, px, max_w):
    while px > 8:
        f = _font(path, px)
        if d.textlength(text, font=f) <= max_w:
            return f
        px -= max(1, px // 12)
    return _font(path, px)


def _glyph(code):
    try:
        return chr(int(code, 16))
    except (TypeError, ValueError):
        return "?"


_NUMPAD_SHOW = {"numplus": "Num+", "numadd": "Num+", "numminus": "Num-", "numsub": "Num-",
                "numstar": "Num*", "nummul": "Num*", "numslash": "Num/", "numdiv": "Num/",
                "numdot": "Num.", "numdec": "Num.",
                "wheelup": "Wheel↑", "wheeldown": "Wheel↓",
                "wheelleft": "Wheel←", "wheelright": "Wheel→"}


def _pretty_key(k):
    k = k.strip()
    low = k.lower()
    if low in _NUMPAD_SHOW:
        return _NUMPAD_SHOW[low]
    if len(low) == 4 and low.startswith("num") and low[3].isdigit():
        return "Num" + low[3]
    return k.capitalize() if len(k) > 1 else k.upper()


def pretty_keys(keys):
    out = []
    for chord in keys.split(","):
        out.append("+".join(_pretty_key(p) for p in chord.split("+")))
    return " , ".join(out)


def slot_hint(s):
    if "cw" in s or "ccw" in s:  # adjust slot
        # left = counter-clockwise, right = clockwise (matches the chevrons in adjust mode).
        # Malgun has no ↺ ↻ glyphs, plain arrows only.
        return f"← {pretty_keys(s.get('ccw', ''))}   {pretty_keys(s.get('cw', ''))} →"
    return pretty_keys(s.get("keys", ""))


CHEV_L, CHEV_R = "E76B", "E76C"


def render_adjust(set_name, slot, diameter, flash=0):
    """Adjust mode: one slot, dial steps send its keys. flash = +1 / -1 lights the side just turned."""
    S = diameter * SS
    c = S / 2
    R = c - 2 * SS
    im = Image.new("RGB", (S, S), BG)
    d = ImageDraw.Draw(im)
    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).ellipse([c - R, c - R, c + R, c + R], fill=DISC_ALPHA)
    rim_w = max(1, int(R * 0.035))
    inset = rim_w / 2 + SS
    box = [c - R + inset, c - R + inset, c + R - inset, c + R - inset]
    # thin full ring = 'adjusting'; the half on the turned side lights up (right = clockwise)
    d.arc(box, 0, 360, fill=BUBBLE, width=rim_w)
    if flash:
        start = -80 if flash > 0 else 100
        d.arc(box, start, start + 160, fill=ACCENT, width=rim_w)

    inner_w = R * 1.0
    d.text((c, c - R * 0.40), set_name, font=_fit_text(d, set_name, TEXT_FONT, int(R * 0.075), inner_w),
           anchor="mm", fill=SUB)
    if ICON_FONT:
        d.text((c, c - R * 0.14), _glyph(slot.get("icon")), font=_font(ICON_FONT, int(R * 0.24)),
               anchor="mm", fill=ICON_SEL)
        cf = _font(ICON_FONT, int(R * 0.13))
        for side, code in ((-1, CHEV_L), (1, CHEV_R)):
            d.text((c + side * R * 0.74, c), _glyph(code), font=cf, anchor="mm",
                   fill=ICON_SEL if flash == side else ICON)
    label = slot.get("label", "")
    d.text((c, c + R * 0.12), label, font=_fit_text(d, label, TEXT_BOLD, int(R * 0.115), inner_w),
           anchor="mm", fill=TEXT)
    hint = slot_hint(slot)
    d.text((c, c + R * 0.30), hint, font=_fit_text(d, hint, TEXT_FONT, int(R * 0.07), inner_w),
           anchor="mm", fill=SUB)

    im.putalpha(mask)
    return im.resize((diameter, diameter), Image.LANCZOS)


def render(set_name, slots, sel, diameter):
    S = diameter * SS
    c = S / 2
    R = c - 2 * SS
    im = Image.new("RGB", (S, S), BG)
    d = ImageDraw.Draw(im)
    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).ellipse([c - R, c - R, c + R, c + R], fill=DISC_ALPHA)
    rim_w = max(1, int(R * 0.035))
    d.ellipse([c - R + 1, c - R + 1, c + R - 1, c + R - 1], outline=RIM, width=max(1, SS))

    n = max(1, len(slots))
    step = 360 / n
    ring = R * 0.76
    icon_px = int(R * 0.13)
    bub = R * 0.135
    ifont = _font(ICON_FONT, icon_px) if ICON_FONT else None

    for i, s in enumerate(slots):
        ang = -90 + i * step
        x = c + ring * math.cos(math.radians(ang))
        y = c + ring * math.sin(math.radians(ang))
        if i == sel:
            gap = min(4.0, step * 0.08)
            a0, a1 = ang - step / 2 + gap, ang + step / 2 - gap
            r_out = R - SS - 1
            r_in = R * SEL_WEDGE_IN
            d.pieslice([c - r_out, c - r_out, c + r_out, c + r_out], a0, a1, fill=SEL_FILL)
            d.pieslice([c - r_in, c - r_in, c + r_in, c + r_in], a0 - 1, a1 + 1, fill=BG)  # cut the inner part
            sel_w = max(1, int(R * SEL_ARC_W))
            d.arc([c - r_out, c - r_out, c + r_out, c + r_out], a0, a1, fill=ACCENT, width=sel_w)
        if ifont:
            d.text((x, y), _glyph(s.get("icon")), font=ifont, anchor="mm",
                   fill=ICON_SEL if i == sel else ICON)

    if slots:
        s = slots[sel]
        inner_w = R * 1.0
        d.text((c, c - R * 0.33), set_name, font=_fit_text(d, set_name, TEXT_FONT, int(R * 0.075), inner_w),
               anchor="mm", fill=SUB)
        if ICON_FONT:
            d.text((c, c - R * 0.11), _glyph(s.get("icon")), font=_font(ICON_FONT, int(R * 0.19)),
                   anchor="mm", fill=ICON_SEL)
        label = s.get("label", "")
        d.text((c, c + R * 0.11), label, font=_fit_text(d, label, TEXT_BOLD, int(R * 0.105), inner_w),
               anchor="mm", fill=TEXT)
        hint = slot_hint(s)
        d.text((c, c + R * 0.27), hint, font=_fit_text(d, hint, TEXT_FONT, int(R * 0.07), inner_w),
               anchor="mm", fill=SUB)

    im.putalpha(mask)
    return im.resize((diameter, diameter), Image.LANCZOS)


if __name__ == "__main__":
    # preview: python draw.py -> preview.png
    import json
    import sys
    here = os.path.dirname(os.path.abspath(__file__))
    path = os.path.join(here, "config.json")
    if not os.path.exists(path):                       # never started yet: use the sample
        path = os.path.join(here, "config.json.sample")
    with open(path, encoding="utf-8") as f:
        cfg = json.load(f)
    st = cfg["sets"][0]
    sel = int(sys.argv[1]) if len(sys.argv) > 1 else 0
    bg = Image.new("RGBA", (360, 360), (230, 230, 230, 255))
    img = render(st["name"], st["slots"], sel, 300)
    bg.alpha_composite(img, (30, 30))
    out = os.path.join(here, "preview.png")
    bg.save(out)
    print(out)

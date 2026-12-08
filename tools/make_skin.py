#!/usr/bin/env python3
"""make_skin.py - draws Form-4's touch UI for the MPC and writes it to skins/.

    python3 tools/make_skin.py            (after a native build: it reads build/params.json)

Writes skins/TUI.json, skins/Q-Links.json and every image they use, plus preview/*.png (each page
at the default values, to check the layout without an MPC).

The look is an original take on a compact 2020s analogue poly: a graphite panel between walnut
end cheeks, white silkscreen section headers, black knobs with a white pointer and an amber
position arc, rubber buttons with red LEDs, LED selector lists for 2-4-way switches and a small
amber character window for longer lists. No maker's name or artwork.

A page has 16 controls, one per Q-Link, in two bands of eight. Each band is two groups of four
under one section header, and each group is one Q-Link row (Bank Direction RowTopDown):
  band 1  left group = Q-Link row 1 (13-16), right group = row 2 (9-12)
  band 2  left group = row 3 (5-8),           right group = row 4 (1-4)
The strip at the bottom mirrors the MPC's 5 page buttons (BUTTONS): PLAY, OSC, FILTER, MOD, SEQ.
A button holds 1-3 pages; pressing it again shows the next one, and the LED dots under it show
which page is up. Each parameter is on one page only, except PERFORM.

Needs Pillow. Format reference: docs/ui-reference.md of the MPC Plugin SDK.
"""

import json
import math
import os
import random

from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "skins")
PREVIEW = os.path.join(ROOT, "preview")
SS = 3                                    # supersampling of everything drawn here
W, H = 1280, 628

# ------------------------------------------------------------------------------------------ geometry
CHEEK = 14                                # walnut end cheeks
HEAD_H = 46
BAND_Y = [52, 300]
BAND_H = 240
GROUP_HEAD = 28
CELL_W = 151
GAP = 24
X0 = CHEEK + 12
CELL_X = [X0 + (i // 4) * GAP + i * CELL_W for i in range(8)]
CELL_H = BAND_H - GROUP_HEAD - 4
KNOB = 104                                # film strip frame
KNOB_TOP = 32
FRAMES = 101
BTN_W, BTN_H = 74, 44                     # LED push button
SEG_W, SEG_H = 136, 32                    # one row of an LED selector list
MOD_Y = 552                               # page buttons

# ------------------------------------------------------------------------------------------ colours
PANEL = (30, 30, 33)
PANEL_HI = (40, 40, 44)
SILK = (236, 234, 228)
SILK_DIM = (150, 148, 142)
AMBER = (255, 150, 40)
LED_ON = (255, 46, 36)
LED_OFF = (70, 20, 20)
WALNUT = (92, 54, 30)
WINDOW = (14, 9, 4)


def argb(rgb, a=255):
    return "%02x%02x%02x%02x" % (a, rgb[0], rgb[1], rgb[2])


def mix(a, b, t):
    return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(3))


# ------------------------------------------------------------------------------------------ fonts
FONTS = {
    "bold": "/usr/share/fonts/truetype/roboto/unhinted/RobotoCondensed-Bold.ttf",
    "medium": "/usr/share/fonts/truetype/roboto/unhinted/RobotoCondensed-Medium.ttf",
}
for k, p in FONTS.items():
    if not os.path.isfile(p):
        FONTS[k] = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
_fonts = {}


def font(size, kind="bold"):
    key = (size, kind)
    if key not in _fonts:
        _fonts[key] = ImageFont.truetype(FONTS[kind], size)
    return _fonts[key]


def text(d, xy, s, size, fill, kind="bold", anchor="la", spacing=0.0):
    f = font(int(size * SS), kind)
    x, y = xy[0] * SS, xy[1] * SS
    if not spacing:
        d.text((x, y), s, font=f, fill=fill, anchor=anchor)
        return
    widths = [d.textlength(c, font=f) for c in s]
    total = sum(widths) + spacing * SS * (len(s) - 1)
    if anchor[0] == "m":
        x -= total / 2
    elif anchor[0] == "r":
        x -= total
    for c, w in zip(s, widths):
        d.text((x, y), c, font=f, fill=fill, anchor="l" + anchor[1])
        x += w + spacing * SS


def canvas(w, h, fill=(0, 0, 0, 0)):
    return Image.new("RGBA", (w * SS, h * SS), fill)


def down(img):
    return img.resize((img.width // SS, img.height // SS), Image.LANCZOS)


def rr(d, box, r, fill=None, outline=None, width=1):
    x0, y0, x1, y1 = [v * SS for v in box]
    d.rounded_rectangle((x0, y0, x1, y1), radius=r * SS, fill=fill, outline=outline, width=max(1, int(width * SS)))


def vgrad(w, h, top, bottom):
    g = Image.new("RGBA", (1, h))
    for y in range(h):
        g.putpixel((0, y), mix(top, bottom, y / max(1, h - 1)) + (255,))
    return g.resize((w, h))


# ------------------------------------------------------------------------------------------ pages
# The page buttons under the screen and the pages each one holds, in order: pressing a button again
# moves to its next page (fnKeySubIndex). A page: (tab name, [4 groups]); a group is (title, 4 names)
# or None (an empty plate). Groups 1-4 = top left, top right, bottom left, bottom right = Q-Link rows
# 1-4. Every parameter is on exactly one page, except PERFORM, which repeats the ones played most.
BUTTONS = [
    ("PLAY", [
        ("PERFORM", [
            ("FILTER", ["Cutoff", "Resonance", "Filter Env", "Feedback"]),
            ("PLAY", ["Glide", "Vintage", "LFO Amount", "Volume"]),
            ("ENVELOPES", ["Flt Decay", "Amp Attack", "Amp Decay", "Amp Release"]),
            ("MODES", ["Arp", "Seq", "Chord", "Voice Mode"])]),
        ("VOICE", [
            ("VOICES", ["Voice Mode", "Voices", "Uni Voices", "Uni Detune"]),
            ("PLAYING", ["Glide", "Bend Range", "Chord", None]),
            ("CHARACTER", ["Vintage", "Volume", None, None]),
            None]),
    ]),
    ("OSC", [
        ("OSCILLATORS", [
            ("OSCILLATOR A", ["A Freq", "A PW", "A Saw", "A Pulse"]),
            ("OSCILLATOR B", ["B Freq", "B Fine", "B PW", "B Lo Freq"]),
            ("OSC A SYNC", ["A Sync", None, None, None]),
            ("OSC B WAVES", ["B Saw", "B Tri", "B Pulse", "B Keyboard"])]),
        ("MIXER", [
            ("LEVELS", ["A Level", "B Level", "Noise", "Noise Type"]),
            ("FEEDBACK", ["Feedback", None, None, None]),
            None, None]),
    ]),
    ("FILTER", [
        ("FILTER AMP", [
            ("FILTER", ["Cutoff", "Resonance", "Filter Env", "Key Track"]),
            ("FILTER ENVELOPE", ["Flt Attack", "Flt Decay", "Flt Sustain", "Flt Release"]),
            ("VELOCITY", ["Filter Vel", "Amp Vel", None, None]),
            ("AMP ENVELOPE", ["Amp Attack", "Amp Decay", "Amp Sustain", "Amp Release"])]),
    ]),
    ("MOD", [
        ("SOURCES", [
            ("LFO", ["LFO Shape", "LFO Rate", "LFO Sync", "LFO Retrig"]),
            ("SOURCE AMOUNTS", ["FEnv Amount", "OscB Amount", "LFO Amount", None]),
            None,
            ("SOURCE BUS", ["FEnv Bus", "OscB Bus", "LFO Bus", None])]),
        ("BUSES", [
            ("WHEEL BUS", ["W A Freq", "W B Freq", "W A PW", "W B PW"]),
            ("WHEEL BUS", ["W Cutoff", "W Amp", "W LFO Rate", "W LFO Amt"]),
            ("DIRECT BUS", ["D A Freq", "D B Freq", "D A PW", "D B PW"]),
            ("DIRECT BUS", ["D Cutoff", "D Amp", "D LFO Rate", "D LFO Amt"])]),
        ("PRESSURE", [
            ("PRESSURE", ["AT Mode", "AT Amount", None, None]),
            ("PRESSURE DESTINATIONS", ["AT A Freq", "AT B Freq", "AT Cutoff", "AT Amp"]),
            None,
            ("PRESSURE DESTINATIONS", ["AT LFO Rate", "AT LFO Amt", None, None])]),
    ]),
    ("SEQ", [
        ("ARP", [
            ("ARPEGGIATOR", ["Arp", "Arp Mode", "Arp Rate", "Arp Hold"]),
            ("PATTERN", ["Arp Octaves", "Arp Repeats", "Arp Gate", "Arp Swing"]),
            None, None]),
        ("SEQUENCER", [
            ("SEQUENCER", ["Seq", "Seq Pattern", "Seq Mode", "Seq Rate"]),
            ("PLAY", ["Seq Gate", "Seq Swing", "Seq Latch", None]),
            ("RECORD", ["Seq Rec", "Seq Rest", "Seq Tie", "Seq Clear"]),
            ("MODULATION", ["Seq Dest", "Seq Depth", None, None])]),
    ]),
]


def pages():
    """Every page in button order: (tab name, button index, page index, pages on the button, groups)."""
    out = []
    for b, (_cap, plist) in enumerate(BUTTONS):
        assert 1 <= len(plist) <= 8, "1-8 pages per button"
        for k, (name, groups) in enumerate(plist):
            out.append((name, b, k, len(plist), groups))
    return out


PROGRAM_QLINKS = ["Cutoff", "Resonance", "Filter Env", "Feedback", "Glide", "Vintage", "LFO Rate", "Volume",
                  "Amp Attack", "Amp Release", "Flt Decay", "LFO Amount", "A PW", "B Freq", "Noise", "Uni Detune"]

# shown on the panel in place of the parameter name (screen text comes from the plugin)
CAPTION = {"FEnv Amount": "FILT ENV", "OscB Amount": "OSC B", "LFO Amount": "LFO", "AT Amount": "PRESSURE",
           "FEnv Bus": "FILT ENV", "OscB Bus": "OSC B", "LFO Bus": "LFO",
           "W A Freq": "A FREQ", "W B Freq": "B FREQ", "W A PW": "A PW", "W B PW": "B PW", "W Cutoff": "CUTOFF",
           "W Amp": "AMP", "W LFO Rate": "LFO RATE", "W LFO Amt": "LFO AMT",
           "D A Freq": "A FREQ", "D B Freq": "B FREQ", "D A PW": "A PW", "D B PW": "B PW", "D Cutoff": "CUTOFF",
           "D Amp": "AMP", "D LFO Rate": "LFO RATE", "D LFO Amt": "LFO AMT",
           "AT A Freq": "A FREQ", "AT B Freq": "B FREQ", "AT Cutoff": "CUTOFF", "AT Amp": "AMP",
           "AT LFO Rate": "LFO RATE", "AT LFO Amt": "LFO AMT",
           "Flt Attack": "ATTACK", "Flt Decay": "DECAY", "Flt Sustain": "SUSTAIN", "Flt Release": "RELEASE",
           "Amp Attack": "ATTACK", "Amp Decay": "DECAY", "Amp Sustain": "SUSTAIN", "Amp Release": "RELEASE"}


def caption(n):
    return CAPTION.get(n, n.upper())


def cell_rect(band, k):
    """Cell k (0-7) of a band: x, y, w, h."""
    return CELL_X[k], BAND_Y[band] + GROUP_HEAD + 2, CELL_W, CELL_H


# ------------------------------------------------------------------------------------------ artwork
_noise = None


def panel_texture():
    """Graphite with a fine brushed grain, walnut cheeks. Drawn once, reused for every page."""
    global _noise
    if _noise is not None:
        return _noise.copy()
    rnd = random.Random(4)
    img = Image.new("RGBA", (W, H), PANEL + (255,))
    grain = Image.new("L", (W, H))
    px = grain.load()
    for y in range(H):
        row = rnd.random() * 10
        for x in range(W):
            px[x, y] = int(row + rnd.random() * 9)
    light = Image.new("RGBA", (W, H), (255, 255, 255, 0))
    light.putalpha(grain)
    img.alpha_composite(light)
    # walnut cheeks: warm vertical grain
    for x0 in (0, W - CHEEK):
        wood = Image.new("RGBA", (CHEEK, H), WALNUT + (255,))
        wp = wood.load()
        for x in range(CHEEK):
            for y in range(H):
                t = math.sin(y * 0.045 + x * 0.9 + math.sin(y * 0.011) * 3) * 0.5 + 0.5
                c = mix((70, 38, 20), (124, 76, 44), t * 0.8 + rnd.random() * 0.2)
                wp[x, y] = c + (255,)
        img.paste(wood, (x0, 0))
    _noise = img
    return img.copy()


def page_background(page):
    tab_name, b, k, nk, groups = page
    img = panel_texture().resize((W * SS, H * SS), Image.NEAREST)
    d = ImageDraw.Draw(img)

    # --- header: logo, page name, page number
    d.line(((CHEEK + 10) * SS, (HEAD_H - 2) * SS, (W - CHEEK - 10) * SS, (HEAD_H - 2) * SS), fill=SILK_DIM, width=SS)
    text(d, (CHEEK + 14, HEAD_H / 2 - 1), "FORM-4", 30, SILK, anchor="lm", spacing=4.0)
    text(d, (CHEEK + 172, HEAD_H / 2 + 3), "FOUR VOICE ANALOGUE", 12.5, SILK_DIM, kind="medium", anchor="lm", spacing=2.2)
    btn = BUTTONS[b][0]
    title = tab_name if tab_name == btn or nk == 1 else "%s  \u00b7  %s" % (btn, tab_name)
    text(d, (W - CHEEK - 14, HEAD_H / 2), title, 21, AMBER, anchor="rm", spacing=1.8)
    if nk > 1:
        f = font(int(21 * SS))
        tw = d.textlength(title, font=f) / SS + 1.8 * (len(title) - 1)
        text(d, (W - CHEEK - 14 - tw - 22, HEAD_H / 2), "%d / %d" % (k + 1, nk), 15, SILK_DIM, kind="medium", anchor="rm")

    # --- groups: header line with title, recessed plate
    for gi, grp in enumerate(groups):
        if grp is None:
            continue
        title, _names = grp
        band, side = divmod(gi, 2)
        x0 = CELL_X[4 * side] - 4
        x1 = CELL_X[4 * side + 3] + CELL_W + 4
        y0 = BAND_Y[band]
        rr(d, (x0, y0 + GROUP_HEAD - 2, x1, y0 + BAND_H), 8, fill=PANEL_HI + (255,), outline=(52, 52, 56), width=1)
        f = font(int(15 * SS))
        tw = d.textlength(title, font=f) / SS + 2.0 * (len(title) - 1)
        cx = (x0 + x1) / 2
        ly = y0 + 12
        d.line(((x0 + 4) * SS, ly * SS, (cx - tw / 2 - 10) * SS, ly * SS), fill=SILK, width=int(1.6 * SS))
        d.line(((cx + tw / 2 + 10) * SS, ly * SS, (x1 - 4) * SS, ly * SS), fill=SILK, width=int(1.6 * SS))
        for xe in (x0 + 4, x1 - 4):
            d.line((xe * SS, ly * SS, xe * SS, (ly + 6) * SS), fill=SILK, width=int(1.6 * SS))
        text(d, (cx, ly), title, 15, SILK, anchor="mm", spacing=2.0)
    return img


def draw_cell_art(img, kind, name, rect, choices):
    """Static art for one control: its caption, knob scale, selector captions, window frame."""
    d = ImageDraw.Draw(img)
    x, y, w, h = rect
    text(d, (x + w / 2, y + 15), caption(name), 14.5, SILK, anchor="mm", spacing=0.8)
    if kind in ("uni", "bi"):
        cx, cy = x + w / 2, y + KNOB_TOP + KNOB / 2
        for t in range(11):
            a = math.radians(225 - 270 * t / 10)
            r0, r1 = KNOB / 2 + 3, KNOB / 2 + (9 if t in (0, 5, 10) else 6)
            d.line(((cx + r0 * math.cos(a)) * SS, (cy - r0 * math.sin(a)) * SS,
                    (cx + r1 * math.cos(a)) * SS, (cy - r1 * math.sin(a)) * SS), fill=SILK_DIM, width=int(1.5 * SS))
    elif kind.startswith("seg"):
        n = len(choices)
        top = seg_top(y, n)
        for i, c in enumerate(choices):
            ry = top + i * SEG_H
            text(d, (x + (w - SEG_W) / 2 + 34, ry + SEG_H / 2), c.upper(), 15, SILK, kind="medium", anchor="lm", spacing=0.5)
    elif kind == "menu":
        wx0, wy0, wx1, wy1 = x + 10, y + 58, x + w - 10, y + 118
        rr(d, (wx0 - 3, wy0 - 3, wx1 + 3, wy1 + 3), 7, fill=(12, 12, 13), outline=(70, 70, 74), width=1)
        rr(d, (wx0, wy0, wx1, wy1), 5, fill=WINDOW + (255,))
        text(d, (x + w / 2, wy1 + 20), "DOUBLE-TAP: LIST", 11, SILK_DIM, kind="medium", anchor="mm", spacing=0.6)
    elif kind == "toggle":
        bx, by = x + (w - BTN_W) / 2, y + 60
        rr(d, (bx - 3, by - 3, bx + BTN_W + 3, by + BTN_H + 3), 8, fill=(14, 14, 16))


def seg_top(y, n):
    return y + 32 + (4 - n) * SEG_H // 2


def knob_strip(path, bipolar):
    """A black knurled knob with a white pointer and an amber position arc, FRAMES frames."""
    S = KNOB
    strip = Image.new("RGBA", (S, S * FRAMES), (0, 0, 0, 0))
    base = canvas(S, S)
    c = S / 2
    sh = canvas(S, S)
    ImageDraw.Draw(sh).ellipse(((c - 36) * SS, (c - 32) * SS, (c + 38) * SS, (c + 42) * SS), fill=(0, 0, 0, 210))
    base.alpha_composite(sh.filter(ImageFilter.GaussianBlur(4 * SS)))
    d = ImageDraw.Draw(base)
    d.ellipse(((c - 37) * SS, (c - 37) * SS, (c + 37) * SS, (c + 37) * SS), fill=(16, 16, 18), outline=(64, 64, 70), width=SS)
    for k in range(48):
        a = 2 * math.pi * k / 48
        d.line(((c + 32 * math.cos(a)) * SS, (c + 32 * math.sin(a)) * SS, (c + 37 * math.cos(a)) * SS, (c + 37 * math.sin(a)) * SS),
               fill=(44, 44, 50), width=SS)
    cap = vgrad(58 * SS, 58 * SS, (62, 62, 68), (20, 20, 23))
    m = Image.new("L", cap.size, 0)
    ImageDraw.Draw(m).ellipse((0, 0, cap.width - 1, cap.height - 1), fill=255)
    base.paste(cap, (int((c - 29) * SS), int((c - 29) * SS)), m)
    ring = 46
    for f in range(FRAMES):
        v = f / (FRAMES - 1)
        img = base.copy()
        d = ImageDraw.Draw(img)
        a0, a1 = (225 - 270 * 0.5, 225 - 270 * v) if bipolar else (225, 225 - 270 * v)
        lo, hi = min(a0, a1), max(a0, a1)
        box = ((c - ring) * SS, (c - ring) * SS, (c + ring) * SS, (c + ring) * SS)
        d.arc(box, -225, 45, fill=(46, 40, 34, 255), width=int(3 * SS))
        if hi - lo > 0.5:
            lit = Image.new("RGBA", img.size, (0, 0, 0, 0))
            ImageDraw.Draw(lit).arc(box, -hi, -lo, fill=AMBER + (255,), width=int(3.4 * SS))
            img.alpha_composite(lit.filter(ImageFilter.GaussianBlur(2.2 * SS)))
            img.alpha_composite(lit)
        d = ImageDraw.Draw(img)
        a = math.radians(225 - 270 * v)
        d.line(((c + 8 * math.cos(a)) * SS, (c - 8 * math.sin(a)) * SS, (c + 29 * math.cos(a)) * SS, (c - 29 * math.sin(a)) * SS),
               fill=(246, 244, 238), width=int(3.6 * SS))
        strip.paste(down(img), (0, f * S))
    strip.save(path, optimize=True)


def button_images(on_path, off_path):
    """A rubber push button with a red LED in its top edge."""
    for path, on in ((on_path, True), (off_path, False)):
        img = canvas(BTN_W, BTN_H)
        d = ImageDraw.Draw(img)
        rr(d, (1, 2, BTN_W - 1, BTN_H - 1), 7, fill=(8, 8, 9))
        body = vgrad((BTN_W - 4) * SS, (BTN_H - 5) * SS, (84, 84, 88) if on else (70, 70, 74), (44, 44, 48))
        m = Image.new("L", body.size, 0)
        ImageDraw.Draw(m).rounded_rectangle((0, 0, body.width - 1, body.height - 1), radius=6 * SS, fill=255)
        img.paste(body, (2 * SS, 1 * SS), m)
        d = ImageDraw.Draw(img)
        lx, ly = BTN_W / 2, 10
        if on:
            glow = canvas(BTN_W, BTN_H)
            ImageDraw.Draw(glow).ellipse(((lx - 16) * SS, (ly - 9) * SS, (lx + 16) * SS, (ly + 9) * SS), fill=LED_ON + (170,))
            img.alpha_composite(glow.filter(ImageFilter.GaussianBlur(4 * SS)))
            d = ImageDraw.Draw(img)
        d.rounded_rectangle(((lx - 11) * SS, (ly - 3) * SS, (lx + 11) * SS, (ly + 3) * SS), radius=2 * SS,
                            fill=(255, 120, 100) if on else LED_OFF)
        down(img).save(path, optimize=True)


def seg_images(on_path, off_path):
    """One row of an LED selector list: a round LED at the left, the row is the touch area."""
    for path, on in ((on_path, True), (off_path, False)):
        img = canvas(SEG_W, SEG_H)
        d = ImageDraw.Draw(img)
        if on:
            rr(d, (0, 2, SEG_W, SEG_H - 2), 6, fill=(255, 255, 255, 16))
        lx, ly = 16, SEG_H / 2
        if on:
            glow = canvas(SEG_W, SEG_H)
            ImageDraw.Draw(glow).ellipse(((lx - 10) * SS, (ly - 10) * SS, (lx + 10) * SS, (ly + 10) * SS), fill=LED_ON + (190,))
            img.alpha_composite(glow.filter(ImageFilter.GaussianBlur(3 * SS)))
            d = ImageDraw.Draw(img)
        d.ellipse(((lx - 6) * SS, (ly - 6) * SS, (lx + 6) * SS, (ly + 6) * SS), fill=(14, 14, 15))
        d.ellipse(((lx - 4.5) * SS, (ly - 4.5) * SS, (lx + 4.5) * SS, (ly + 4.5) * SS), fill=(255, 110, 90) if on else LED_OFF)
        down(img).save(path, optimize=True)


def page_buttons(img, b_on, k_on):
    d = ImageDraw.Draw(img)
    n = len(BUTTONS)
    x0, x1 = CHEEK + 14, W - CHEEK - 14
    bw = (x1 - x0) / n
    d.line((x0 * SS, (MOD_Y - 6) * SS, x1 * SS, (MOD_Y - 6) * SS), fill=(60, 60, 64), width=SS)
    for i, (cap, plist) in enumerate(BUTTONS):
        x = x0 + i * bw
        on = i == b_on
        bx0, by0, bx1, by1 = x + 12, MOD_Y + 6, x + bw - 12, MOD_Y + 42
        rr(d, (bx0, by0 + 2, bx1, by1 + 2), 6, fill=(6, 6, 7))
        rr(d, (bx0, by0, bx1, by1), 6, fill=(78, 78, 82) if on else (52, 52, 56), outline=(84, 84, 90), width=1)
        lx, ly = (bx0 + bx1) / 2, by0 + 8
        if on:
            glow = Image.new("RGBA", img.size, (0, 0, 0, 0))
            ImageDraw.Draw(glow).ellipse(((lx - 16) * SS, (ly - 9) * SS, (lx + 16) * SS, (ly + 9) * SS), fill=LED_ON + (160,))
            img.alpha_composite(glow.filter(ImageFilter.GaussianBlur(5 * SS)))
            d = ImageDraw.Draw(img)
        d.rounded_rectangle(((lx - 10) * SS, (ly - 2.5) * SS, (lx + 10) * SS, (ly + 2.5) * SS), radius=2 * SS,
                            fill=(255, 120, 100) if on else LED_OFF)
        text(d, ((bx0 + bx1) / 2, by1 - 11), cap, 14, SILK if on else SILK_DIM, anchor="mm", spacing=1.2)
        # one LED dot per page on the button; the page on screen is lit
        nk = len(plist)
        if nk > 1:
            for j in range(nk):
                dx = (bx0 + bx1) / 2 + (j - (nk - 1) / 2) * 16
                lit = on and j == k_on
                dy = by1 + 13
                d.ellipse(((dx - 3.5) * SS, (dy - 3.5) * SS, (dx + 3.5) * SS, (dy + 3.5) * SS),
                          fill=(255, 110, 90) if lit else ((120, 50, 46) if on else LED_OFF))


# ------------------------------------------------------------------------------------------ TUI JSON
class O(list):
    """An object as an ordered list of (key, value) pairs: the overlay widgets need two "version" keys."""


def obj(*pairs):
    return O(pairs)


def dumps(o):
    if isinstance(o, O):
        return "{" + ", ".join(json.dumps(k) + ": " + dumps(v) for k, v in o) + "}"
    if isinstance(o, (list, tuple)):
        return "[" + ", ".join(dumps(v) for v in o) + "]"
    return json.dumps(o)


TRANSPARENT = obj(("version", 1), ("focussed", obj(("version", 1), ("colour", "0"), ("image", ""))),
                  ("unfocussed", obj(("version", 1), ("colour", "0"), ("image", ""))))


def bounds(rect, focus="No", invalid="Show", when="Always"):
    return obj(("version", 1), ("acceptsHWFocus", focus), ("showWhenDataModelInvalid", invalid),
               ("whenVisible", when), ("boundsType", "Absolute"), ("bounds", "%g %g %g %g" % tuple(rect)))


def entry(name, typ, data, rect, remap=None, **kw):
    return obj(("version", 2),
               ("componentData", obj(("version", 1), ("name", name), ("type", typ), ("data", data))),
               ("handle remapping", obj(("version", 1), ("map", [obj(("key", k), ("value", v)) for k, v in (remap or [])]))),
               ("bounds", bounds(rect, **kw)))


def action(on, handler, extra=""):
    return obj(("version", 1), ("onAction", on), ("handler", handler), ("handleName", "Data"), ("additionalData", extra))


def component(children, overlay, double_click=True):
    acts = [action("Mouse Down", "Q-Link")]
    if double_click:
        acts.append(action("Double Click", "Show Overlay", overlay))
    acts.append(action("Enter Pressed", "Show Overlay", overlay))
    return obj(("version", 2), ("actions", acts), ("backgroundData", TRANSPARENT), ("ignoreMousePresses", False),
               ("disableCoarseDataWheel", False), ("componentsData", children))


def text_style(height, colour, just, style="SemiBold", case="Original", name="Titillium Web"):
    return obj(("version", 1), ("font", obj(("version", 1), ("name", name), ("style", style), ("height", float(height)))),
               ("colour", colour), ("justification", just), ("case", case))


def label(kind, rect, height, colour, just, style="SemiBold", case="Original"):
    return entry(kind.lower(), "Label", obj(("version", 1), ("textStyle", text_style(height, colour, just, style, case)),
                                            ("type", kind), ("handleName", "Data")), rect)


def focus_ring(w, h, inset=3.0):
    return entry("focus", "Focus", obj(("version", 1), ("backgroundColour", "14ff9628"), ("outlineColour", "ffff9628"),
                                       ("backgroundInset", inset), ("outlineThickness", 2.0)),
                 (0, 0, w, h), when="WhenFocussed")


def button(name, on, off, bid, n, rect):
    return entry(name, "Button", obj(("version", 2), ("onImage", on), ("offImage", off), ("buttonId", bid),
                                     ("numButtonsInGroup", n), ("handleName", "Data"), ("gestureBehaviour", "Instant")), rect)


def overlay_component(typ, data_pairs):
    focus_lost = [obj(("version", 1), ("onAction", "Focus Lost"), ("handler", "Focus Lost"), ("handleName", "Focus Lost"), ("additionalData", ""))]
    data = O([data_pairs[0], ("version", 1), ("actions", focus_lost)] + data_pairs[1:])
    dark = obj(("version", 1), ("focussed", obj(("version", 1), ("colour", "ff141416"), ("image", ""))),
               ("unfocussed", obj(("version", 1), ("colour", "ff141416"), ("image", ""))))
    return obj(("version", 2), ("actions", []), ("backgroundData", dark), ("ignoreMousePresses", True), ("disableCoarseDataWheel", False),
               ("componentsData", [entry("overlay", typ, data, (0, 0, 1280, 800))]))


def knob_overlay(polarity):
    return overlay_component("KnobOverlay", [("version", 2), ("overlayType", "Knob With Header"), ("scaleType", "Linear"),
                                             ("polarityType", polarity), ("showMinusSign", True), ("handleName", "Data")])


def menu_overlay():
    return overlay_component("MenuOverlay", [("version", 1), ("withNumbers", False), ("handleName", "Data")])


# ------------------------------------------------------------------------------------------ build
def main():
    params_path = os.path.join(ROOT, "build", "params.json")
    if not os.path.isfile(params_path):
        raise SystemExit("build/params.json is missing: run the SDK's tools/build.py first")
    info = json.load(open(params_path))
    plist = info["params"]
    index = {p["name"]: p["index"] for p in plist}
    by_index = {p["index"]: p for p in plist}

    def pinfo(n):
        return by_index[index[n]]

    def bipolar(n):
        return n.endswith((" Amount", " Fine", " Freq")) and not n.startswith(("W ", "D ", "AT ")) or n in ("Filter Env", "Seq Depth")

    def kind_of(n):
        p = pinfo(n)
        if p["kind"] == "bool":
            return "toggle"
        if p["kind"] == "choice":
            ch = p["choices"]
            return "seg%d" % len(ch) if len(ch) <= 4 else "menu"
        return "bi" if bipolar(n) else "uni"

    P = pages()
    where = {}
    for tab_name, _b, _k, _nk, groups in P:
        assert len(groups) == 4
        for grp in groups:
            if grp is None:
                continue
            _title, names = grp
            assert len(names) == 4
            for n in names:
                if n is None:
                    continue
                if n not in index:
                    raise SystemExit("unknown parameter %r" % n)
                if tab_name != "PERFORM":
                    if n in where:
                        raise SystemExit("%s is on %s and %s: only PERFORM repeats controls" % (n, where[n], tab_name))
                    where[n] = tab_name
    missing = [p["name"] for p in plist if p["name"] not in where]
    if missing:
        raise SystemExit("not on any page: %s" % ", ".join(missing))
    assert len(P) <= 32

    os.makedirs(OUT, exist_ok=True)
    os.makedirs(PREVIEW, exist_ok=True)
    for d_ in (OUT, PREVIEW):
        for f in os.listdir(d_):
            if f.endswith((".png", ".json")):
                os.remove(os.path.join(d_, f))

    knob_strip(os.path.join(OUT, "knob_uni.png"), False)
    knob_strip(os.path.join(OUT, "knob_bi.png"), True)
    button_images(os.path.join(OUT, "btn_on.png"), os.path.join(OUT, "btn_off.png"))
    seg_images(os.path.join(OUT, "seg_on.png"), os.path.join(OUT, "seg_off.png"))

    defs = {}
    VALUE = "ffeceae4"

    def comp_for(kind):
        if kind in defs:
            return kind
        w, h = CELL_W, CELL_H
        if kind in ("uni", "bi"):
            defs[kind] = component([
                focus_ring(w, h, 2.0),
                entry("knob", "Knob", obj(("version", 3), ("knobType", "FilmStrip"), ("filmStrip", "knob_%s.png" % kind),
                                          ("numFrames", FRAMES), ("invert", False), ("dragOrientation", "Vertical"),
                                          ("handleName", "Data")),
                      ((w - KNOB) // 2, KNOB_TOP, KNOB, KNOB)),
                label("Value", (4, KNOB_TOP + KNOB + 12, w - 8, 30), 21, VALUE, "horizontallyCentred verticallyCentred"),
            ], "knob overlay bipolar" if kind == "bi" else "knob overlay")
        elif kind == "toggle":
            defs[kind] = component([
                focus_ring(w, h, 2.0),
                button("toggle", "btn_on.png", "btn_off.png", 1, 1, ((w - BTN_W) // 2, 60, BTN_W, BTN_H)),
                label("Value", (4, 60 + BTN_H + 16, w - 8, 28), 19, VALUE, "horizontallyCentred verticallyCentred"),
            ], "knob overlay", double_click=False)
        elif kind.startswith("seg"):
            n = int(kind[3:])
            ch = [focus_ring(w, h, 2.0)]
            top = seg_top(0, n)
            for i in range(n):
                ch.append(button("seg %d" % i, "seg_on.png", "seg_off.png", i, n, ((w - SEG_W) // 2, top + i * SEG_H, SEG_W, SEG_H)))
            defs[kind] = component(ch, "knob overlay", double_click=False)
        elif kind == "menu":
            defs[kind] = component([
                focus_ring(w, h, 2.0),
                label("Value", (12, 60, w - 24, 56), 24, argb(AMBER), "horizontallyCentred verticallyCentred", style="Bold"),
            ], "menu overlay")
        return kind

    tabs, qmaps, previews = [], [], []
    for tab_i, page in enumerate(P):
        tab_name, b, sub, _nk, groups = page
        bg = page_background(page)
        items = []
        qlinks = {q: -1 for q in range(1, 17)}
        children = []
        for gi, grp in enumerate(groups):
            if grp is None:
                continue
            _title, names = grp
            band, side = divmod(gi, 2)
            r = gi                                    # Q-Link row 1-4 = group order
            for c, n in enumerate(names):
                if n is None:
                    continue
                k = kind_of(n)
                rect = cell_rect(band, 4 * side + c)
                draw_cell_art(bg, k, n, rect, pinfo(n).get("choices") or [])
                children.append(entry(n, comp_for(k), obj(("version", 1), ("handleName", "Data")), rect,
                                      remap=[("Data", "Parameter %d" % index[n])], focus="Yes", invalid="Hide"))
                qlinks[13 + c - 4 * r] = index[n]
                items.append((k, n, rect))
        page_buttons(bg, b, sub)
        bg_name = "page_%02d.png" % (tab_i + 1)
        down(bg).convert("RGB").save(os.path.join(OUT, bg_name), optimize=True)
        children.insert(0, entry("panel", "Image", obj(("version", 2), ("imageType", "Regular"), ("colour", "0"), ("image", bg_name)),
                                 (0, 0, W, H)))
        previews.append(items)
        root = obj(("version", 2), ("actions", []),
                   ("backgroundData", obj(("version", 1), ("focussed", obj(("version", 1), ("colour", argb(PANEL)), ("image", ""))),
                                          ("unfocussed", obj(("version", 1), ("colour", argb(PANEL)), ("image", ""))))),
                   ("ignoreMousePresses", False), ("disableCoarseDataWheel", False), ("componentsData", children))
        qbounds = []
        for gi in range(4):
            band, side = divmod(gi, 2)
            x = CELL_X[4 * side] - 6
            qbounds.append("%d %d %d %d" % (x, BAND_Y[band] + GROUP_HEAD - 4, 4 * CELL_W + 12, BAND_H - GROUP_HEAD + 8))
        tabs.append(obj(("version", 1), ("tabName", tab_name), ("fnKeyIndex", b), ("fnKeySubIndex", sub), ("componentDefinition", root),
                        ("qlinkBoundsData", qbounds)))
        qmaps.append(obj(("Tab", b + 1), ("SubTab", sub + 1), ("Bank Direction", "RowTopDown"),
                         ("Q-Links", O([("Q-Link %d" % q, qlinks[q]) for q in range(1, 17)]))))

    defs["knob overlay"] = knob_overlay("Unipolar")
    defs["knob overlay bipolar"] = knob_overlay("Bipolar")
    defs["menu overlay"] = menu_overlay()
    tui = obj(("pageData", obj(
        ("version", 1),
        ("componentDefinitions", obj(("version", 2), ("importFiles", []),
                                     ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs.items()]))),
        ("replacementStrings", []),
        ("info", obj(("version", 1), ("type", "CompleteDescription"))),
        ("tabs", tabs))))
    open(os.path.join(OUT, "TUI.json"), "w").write(dumps(tui) + "\n")
    qfile = obj(("version", 4), ("info", obj(("version", 1), ("type", "CompleteDescription"))),
                ("Screen Mode Q-Links", obj(("version", 4), ("map", qmaps))),
                ("Program Mode Q-Links", O([("Q-Link %d" % (i + 1), index[n]) for i, n in enumerate(PROGRAM_QLINKS)])))
    open(os.path.join(OUT, "Q-Links.json"), "w").write(dumps(qfile) + "\n")

    make_previews(P, previews, pinfo)
    n_png = len([f for f in os.listdir(OUT) if f.endswith(".png")])
    size = sum(os.path.getsize(os.path.join(OUT, f)) for f in os.listdir(OUT))
    print("skins/: %d tabs, %d components, %d images, %.1f MB; previews in preview/" % (len(tabs), len(defs), n_png, size / 1e6))


# ------------------------------------------------------------------------------------------ previews
def make_previews(P, previews, pinfo):
    """Each page at the default values; the MPC's own text (Titillium) is approximated with Roboto."""
    strips = {k: Image.open(os.path.join(OUT, k + ".png")) for k in ("knob_uni", "knob_bi", "btn_on", "btn_off", "seg_on", "seg_off")}
    f = lambda s, k="bold": ImageFont.truetype(FONTS[k], s)
    for tab_i, ((tab_name, *_), items) in enumerate(zip(P, previews)):
        img = Image.open(os.path.join(OUT, "page_%02d.png" % (tab_i + 1))).convert("RGBA")
        d = ImageDraw.Draw(img)
        for kind, n, (x, y, w, h) in items:
            p = pinfo(n)
            v, disp = p["default"], p["display"]
            if kind in ("uni", "bi"):
                fr = int(round(v * (FRAMES - 1)))
                s = strips["knob_" + kind]
                img.alpha_composite(s.crop((0, fr * KNOB, KNOB, (fr + 1) * KNOB)), (x + (w - KNOB) // 2, y + KNOB_TOP))
                d.text((x + w / 2, y + KNOB_TOP + KNOB + 27), disp, font=f(19, "medium"), fill=(236, 234, 228), anchor="mm")
            elif kind == "toggle":
                img.alpha_composite(strips["btn_on" if v >= 0.5 else "btn_off"], (x + (w - BTN_W) // 2, y + 60))
                d.text((x + w / 2, y + 60 + BTN_H + 30), disp, font=f(17, "medium"), fill=(236, 234, 228), anchor="mm")
            elif kind.startswith("seg"):
                nseg = int(kind[3:])
                sel = int(round(v * (nseg - 1)))
                top = seg_top(y, nseg)
                for i in range(nseg):
                    img.alpha_composite(strips["seg_on" if i == sel else "seg_off"], (x + (w - SEG_W) // 2, top + i * SEG_H))
            elif kind == "menu":
                d.text((x + w / 2, y + 88), disp, font=f(22), fill=AMBER, anchor="mm")
        img.convert("RGB").save(os.path.join(PREVIEW, "%02d_%s.png" % (tab_i + 1, tab_name.replace(" ", "_"))))


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Hallz skin: writes skins/ (TUI.json, Q-Links.json, every PNG) from the three baked pages, plus page previews.

HALL, ECHOES and MORE are one rack unit with its ivory remote, rendered in Blender (tools/face3d.py); the four Q-Link columns of
tools/panel_geom.py run down through the remote. This file adds what moves: the slider caps, the red values, lit keys, the algorithm's name, the
picture of the reverb and the input meters on the glass. BENT is the family's circuit board (tools/bent_board.py + bent_spec.py).

Usage:  make_skin.py [<build/params.json> [<out skins dir>]] [--preview <dir>]
After a change to panel_geom.py or panel_paint.py:  python tools/panel_paint.py, then blender -b -P tools/face3d.py
"""
import argparse
import json
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import dyn_skin as D  # noqa: E402
import panel_geom as G  # noqa: E402
import panel_paint as PP  # noqa: E402
import bent_board  # noqa: E402
import bent_spec  # noqa: E402

CHASSIS = os.path.join(HERE, "chassis")
RED, RED_MID, RED_DIM, UNLIT = (255, 92, 66), (214, 52, 36), (206, 74, 58), (58, 13, 10)
FOCUS = (16, 122, 150)
BARS, ROWS, LEDS, CAPS = 48, 16, 8, 121
PX, PY = 8, 7
ALGO_WORDS = ("RANDOM HALL", "HALL", "ROOM", "PLATE", "AMBIENCE")


INIT_BARS = [12] + [16] * 9 + [15] * 4 + [14] * 4 + [13] * 4 + [12] * 4 + [11] * 4 + [10] * 5 + [9] * 4 + [8] * 4 + [7] * 4 + [6]       # what the plugin draws for Init


def demo():
    d = {"Picture %d" % (i + 1): (v / ROWS, None) for i, v in enumerate(INIT_BARS)}
    d.update({"In Level L": (6 / 8, None), "In Level R": (5 / 8, None), "Echo L>L": (0.77, "-7.0 dB"), "Echo R>R": (0.77, "-7.0 dB"), "Echo L>R": (0.5, "-15.5 dB")})
    return d


def bar_strip():
    fr = []
    for f in range(ROWS + 1):
        im = Image.new("RGBA", (PX, ROWS * PY), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        for r in range(f):
            y = (ROWS - 1 - r) * PY
            t = 0.55 + 0.45 * (r + 1) / f
            c = RED if r == f - 1 else tuple(int(a * t) for a in RED_MID)
            d.rectangle([1, y + 1, PX - 2, y + PY - 2], fill=c + (255,))
        fr.append(im)
    return D.strip_of(fr)


def meter_strip():
    """eight lamps in a row, stored small"""
    fr = []
    for f in range(LEDS + 1):
        im = Image.new("RGBA", (LEDS * 26, 18), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        for i in range(f):
            c = (255, 176, 70) if i in (5, 6) else (255, 236, 214) if i == 7 else RED
            d.rounded_rectangle([i * 26 + 3, 2, i * 26 + 22, 15], radius=3, fill=c + (255,))
        fr.append(im)
    return D.strip_of(fr)


def words_strip(size, words, height, kind="black", colour=RED, glow=True, faint=None, anchor="lm"):
    """one line of print per frame; faint = colours per frame"""
    fr = []
    save, PP.S = PP.S, 3
    for i, w in enumerate(words):
        im = Image.new("RGBA", (size[0] * 3, size[1] * 3), (faint[i] if faint else colour) + (0,))
        PP.text(ImageDraw.Draw(im), 0 if anchor[0] == "l" else size[0] / 2, size[1] / 2, w, height, faint[i] if faint else colour, anchor, track=0.6, kind=kind)
        if glow:
            a = im.getchannel("A").filter(ImageFilter.GaussianBlur(9)).point(lambda v: int(v * 0.42))
            g = Image.new("RGBA", im.size, colour + (0,))
            g.putalpha(a)
            im = Image.alpha_composite(g, im)
        fr.append(im.resize(size, Image.LANCZOS))
    PP.S = save
    return D.strip_of(fr)


def slider_strip(size):
    """the cap at 121 places over a clear ground; its shadow comes with it"""
    cap = Image.open(os.path.join(CHASSIS, "cap.png")).convert("RGBA")
    # the shadow lies on a wide, faint veil: take the veil away, and let the rest fade out before the edge of the picture
    a = np.asarray(cap.getchannel("A"), np.float32)
    ys, xs = np.where(a > 250)
    mid = int(round((ys.min() + ys.max()) / 2.0))                         # the middle of the cap as it is seen
    veil = 21.0
    a = np.clip((a - veil) * 255.0 / (255.0 - veil), 0, 255)
    x, y = np.meshgrid(np.arange(192) - 96.0, np.arange(192) - float(mid))
    fade = np.clip((55 - np.abs(x)) / 14, 0, 1) * np.clip((45 - np.abs(y)) / 5, 0, 1)
    cap.putalpha(Image.fromarray(np.where(a > 230, a, a * fade).astype(np.uint8)))
    w, h = size
    fr = []
    x0, x1 = 28, w - 28                                                  # G.parts: travel, from the strip's own left edge
    for f in range(CAPS):
        big = Image.new("RGBA", (w * 2, h * 2), (0, 0, 0, 0))
        cx, cy = round(2 * (x0 + (x1 - x0) * f / (CAPS - 1))), 2 * 24                    # G.parts: mid, from the strip's top
        cut = max(0, 56 - cx)                                             # at the far left the picture's empty edge hangs over
        big.alpha_composite(cap.crop((40 + cut, mid - cy, 152, mid - cy + h * 2)), (cx - 56 + cut, 0))
        fr.append(big.resize(size, Image.LANCZOS))
    return D.strip_of(fr)


def lamp_strip(n=17, box=48):
    fr, K = [], 4
    for f in range(n):
        a = (f / (n - 1)) ** 0.7
        s = box * K
        halo = Image.new("L", (s, s), 0)
        ImageDraw.Draw(halo).ellipse([s / 2 - 12 * K, s / 2 - 12 * K, s / 2 + 12 * K, s / 2 + 12 * K], fill=int(150 * a))
        halo = halo.filter(ImageFilter.GaussianBlur(4.5 * K))
        im = Image.new("RGBA", (s, s), RED + (0,))
        im.putalpha(halo)
        core = Image.new("L", (s, s), 0)
        ImageDraw.Draw(core).ellipse([s / 2 - 9 * K, s / 2 - 9 * K, s / 2 + 9 * K, s / 2 + 9 * K], fill=int(255 * a))
        im.paste(Image.new("RGBA", (s, s), RED + (255,)), (0, 0), core.filter(ImageFilter.GaussianBlur(0.8 * K)))
        hot = Image.new("L", (s, s), 0)
        ImageDraw.Draw(hot).ellipse([s / 2 - 5 * K, s / 2 - 6 * K, s / 2 + 5 * K, s / 2 + 4 * K], fill=int(200 * a * a))
        fr.append(Image.composite(Image.new("RGBA", (s, s), (255, 236, 214, 255)), im, hot.filter(ImageFilter.GaussianBlur(1.6 * K))).resize((box, box), Image.LANCZOS))
    return D.strip_of(fr)


def glass_print(im):
    """what stands behind the glass and never changes: the unlit lamps and the words"""
    big = Image.new("RGBA", (im.width * 2, im.height * 2), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    save, PP.S = PP.S, 2
    x0, y0, x1, y1 = G.BARS
    for i in range(BARS):
        for r in range(ROWS):
            d.rectangle([(x0 + i * PX + 1) * 2, (y0 + r * PY + 1) * 2, (x0 + i * PX + PX - 1) * 2 - 1, (y0 + r * PY + PY - 1) * 2 - 1], fill=UNLIT + (255,))
    for t, w in ((0, "0"), (0.25, ".25"), (0.5, ".5"), (0.75, ".75"), (1.0, "1 s")):
        x = x0 + (x1 - x0) * t
        PP.text(d, x + (1 if t == 0 else 0), y1 + 12, w, 22, RED_DIM, "lm" if t == 0 else "rm" if t == 1 else "mm", track=0)
    mx0, my0, mx1, my1 = G.METER
    for row in range(2):
        for i in range(LEDS):
            x, y = mx0 + i * 26, my0 + row * 30
            d.rounded_rectangle([(x + 3) * 2, (y + 7) * 2, (x + 23) * 2, (y + 22) * 2], radius=6, fill=UNLIT + (255,))
        PP.text(d, mx0 - 12, my0 + row * 30 + 15, "LR"[row], 22, RED_DIM, track=0, kind="bold")
    PP.text(d, (mx0 + mx1) / 2, my0 - 14, "HEADROOM", 22, RED_DIM, track=1.6)
    for i, w in ((0, "-24"), (2, "-12"), (4, "0"), (6, "+12")):
        PP.text(d, mx0 + i * 26 + 13, my1 + 14, w, 22, RED_DIM, track=0)
    PP.text(d, mx0 + 7 * 26 + 16, my1 + 14, "OL", 22, RED_DIM, track=0) if False else None
    PP.S = save
    return Image.alpha_composite(im, big.resize(im.size, Image.LANCZOS))


def lit_over(off, lit, q, box):
    """the lit key on the dark one's picture; its softer shadow fades out before the edge of the picture"""
    im = off.crop(box)
    m = Image.new("L", im.size, 0)
    ImageDraw.Draw(m).rectangle([q[0] - 4 - box[0], q[1] - 4 - box[1], q[2] + 3 - box[0], q[3] + 3 - box[1]], fill=255)
    soft = m.filter(ImageFilter.GaussianBlur(2.0))
    soft.paste(255, (0, 0), m)
    ImageDraw.Draw(soft).rectangle([0, 0, im.width - 1, im.height - 1], outline=0)
    im.paste(lit.crop(box), (0, 0), soft)
    return im


def fader(page, p, q):
    """a slider: its lower half takes the drag, the whole field takes the Q-Link focus, the value stands in its red window"""
    z, sk = G.parts(q), page.s
    rel = lambda b: D.B((b[0] - q[0], b[1] - q[1], b[2] - q[0], b[3] - q[1]))
    win = z["window"]

    def make():
        acts = [D.action("Mouse Down", "Q-Link", "Data", ""), D.action("Double Click", "Show Overlay", "Data", "knob overlay"), D.action("Enter Pressed", "Show Overlay", "Data", "knob overlay")]
        font = D.obj(("version", 1), ("name", D.LIVE_FONT), ("style", "SemiBold"), ("height", 30.0))
        value = D.Obj([("version", 1), ("textStyle", D.obj(("version", 1), ("font", font), ("colour", D.argb(RED)), ("justification", "horizontallyCentred verticallyCentred"), ("case", "Original"))), ("type", "Value"), ("handleName", "Data")])
        return D.component_definition(acts, [
            D.entry("focus", "Focus", D.obj(("version", 1), ("backgroundColour", "14107a96"), ("outlineColour", D.argb(FOCUS)), ("backgroundInset", 1.0), ("outlineThickness", 2.0)), "0 0 %d %d" % (q[2] - q[0], q[3] - q[1]), "No", "Show", "WhenFocussed"),
            D.entry("slider", "Knob", D.knob_filmstrip_data("slider.png", CAPS, drag="Horizontal"), rel(z["strip"]), "No", "Show", "Always"),
            D.entry("value", "Label", value, rel(win), "No", "Show", "Always")], "00000000")
    sk.define("fader", make)
    page.ch.append(D.entry(p, "fader", D.obj(("version", 1), ("handleName", "Data")), D.B(q), "Yes", "Show", "Always", remap=[("Data", sk.H(p))]))

    def go(im):
        a = sk.A["slider.png"]
        h = a.height // CAPS
        k = int(sk.value(p) * (CAPS - 1) + 0.5)
        im.alpha_composite(a.crop((0, k * h, a.width, (k + 1) * h)), (z["strip"][0], z["strip"][1]))
    page.draw.append(go)
    page.draw.append(lambda im: page._text(im, p, win, 30, RED, "horizontallyCentred"))


def key_stack(off, lit, rects, box):
    """a group of keys as one picture per choice: which of them is pressed in"""
    return D.strip_of([lit_over(off, lit, q, box).convert("RGBA") for q in rects])


def build_page(sk, name, tab, cols, fkey):
    off = Image.open(os.path.join(CHASSIS, name + ".png")).convert("RGB")
    lit = Image.open(os.path.join(CHASSIS, name + "_lit.png")).convert("RGB")
    bg = "bg_%s.png" % name
    sk.asset(bg, glass_print(off.convert("RGBA")).convert("RGB"))
    page = sk.page(tab, fkey, bg)
    # the glass
    page.strip("algorithm", "Algorithm", "algorithm.png", G.NAME_BOX)
    page.label("reverb time", "Reverb Time", G.TIME_BOX, 62, RED, just="left", style="Bold")
    for i in range(BARS):
        page.strip("picture %d" % i, "Picture %d" % (i + 1), "bar.png", (G.BARS[0] + i * PX, G.BARS[1], G.BARS[0] + (i + 1) * PX, G.BARS[3]))
    for i, c in enumerate("LR"):
        page.strip("level " + c, "In Level " + c, "meter.png", (G.METER[0], G.METER[1] + i * 30 + 5, G.METER[2], G.METER[1] + i * 30 + 23))
    # the sliders
    for c, col in enumerate(cols):
        for r, (p, words) in enumerate(col):
            q = G.cell(c, r)
            z = G.parts(q)
            if p in G.WORKS:
                a = "name_%s.png" % p.lower().replace(" ", "")
                box = (z["name"][0], z["name"][1] - 15, z["name"][0] + 130, z["name"][1] + 15)
                sk.asset(a, words_strip((130, 30), [words] * 5, 23, "semi", PP.PETROL, False, [(48, 70, 79) if on else (152, 143, 122) for on in G.WORKS[p]]), 5)
                page.strip(p + " name", "Algorithm", a, box)
            fader(page, p, q)
            if p in G.WORKS:                                               # a slider this algorithm does not use: its window goes dark
                a = "shade_%s.png" % "".join(map(str, G.WORKS[p]))
                sk.asset(a, D.strip_of([Image.new("RGBA", (8, 8), (30, 5, 4, 0 if on else 150)) for on in G.WORKS[p]]), 5)
                w = z["window"]
                page.strip(p + " asleep", "Algorithm", a, (w[0] + 3, w[1] + 3, w[2] - 3, w[3] - 3))
            if p == "Predelay":                                            # Sync leads: the window says so
                sk.asset("synced.png", D.strip_of([Image.new("RGBA", (110, 28), (0, 0, 0, 0))] + [synced(t) for t in sk.info["Sync words"]]), 14)
                w = z["window"]
                page.strip("synced", "Sync", "synced.png", (w[0] + 3, w[1] + 2, w[0] + 113, w[1] + 30))
    # the algorithm keys
    ks = G.algo_keys()
    box = (ks[0][0] - 4, ks[0][1] - 4, ks[4][2] + 4, ks[4][3] + 7)
    a = "keys_algo_%s.png" % name
    sk.asset(a, key_stack(off, lit, ks, box), 5)
    page.strip("algorithm keys", "Algorithm", a, box)
    for i, k in enumerate(ks):
        page.pick("Algorithm %d" % i, "Algorithm", i, 5, (k[0] - 4, k[1] - 4, k[2] + 4, k[3] + 4))

    def single(p, q, stem):
        b = (q[0] - 4, q[1] - 4, q[2] + 4, q[3] + 8)
        sk.asset(stem + "_off.png", off.crop(b))
        sk.asset(stem + "_on.png", lit_over(off, lit, q, b))
        page.switch(p, b, stem + "_on.png", stem + "_off.png")
    if name == "hall":
        single("Hold", G.HOLD_KEY, "hold")
    elif name == "echoes":
        for p in G.PATHS:
            x, y = G.lamp_at(p)
            page.strip(p + " lamp", p, "lamp.png", (x - 24, y - 24, x + 24, y + 24))
    else:
        single("Engage", G.ENGAGE_KEY, "engage")
        q = (G.LINK_KEYS[0][0] - 5, G.ROW0 + 1, G.LINK_KEYS[1][2] + 5, G.LINK_KEYS[1][3] + 8)
        sk.asset("keys_link.png", key_stack(off, lit, G.LINK_KEYS, q), 2)
        page.strip("link keys", "Link", "keys_link.png", q)
        for i, k in enumerate(G.LINK_KEYS):
            page.pick("Link %d" % i, "Link", i, 2, (k[0] - 4, k[1] - 5, k[2] + 4, k[3] + 5))
    for col, q in zip(G.columns(name), G.qrects(name)):
        page.column(col, q)


def synced(t):
    im = words_strip((110, 28), [t], 24, "bold", RED, False, anchor="mm")
    ground = Image.new("RGBA", im.size, (32, 5, 4, 255))
    return Image.alpha_composite(ground, im)


def add_bent(sk):
    board = bent_board.render_page(bent_spec.SPEC).convert("RGB")
    sk.asset("bg_bent.png", board)
    made = bent_board.make_assets(bent_spec.SPEC)
    seg = [w for w in bent_board.widgets(bent_spec.SPEC) if w["kind"] == "bseg"]
    row = (seg[0]["x"], seg[0]["y"], seg[-1]["x"] + seg[-1]["w"], seg[0]["y"] + seg[0]["h"])
    fr = []
    for on in range(len(seg)):                                             # Wire: one picture per choice, under finger-sized keys
        im = Image.new("RGBA", (row[2] - row[0], row[3] - row[1]), (0, 0, 0, 0))
        for w in seg:
            im.paste(made[w["img"] + ("_on.png" if w["idx"] == on else "_off.png")], (w["x"] - row[0], 0))
        fr.append(im)
    sk.asset("bend_wire.png", D.strip_of(fr), len(seg))
    for n, im in made.items():
        if not n.startswith("bend_seg_"):
            sk.asset(n, im, 127 if n == "knob_bend.png" else 1)
    defs, ch, rects = bent_board.tui_page(bent_spec.SPEC, sk.H)
    sk.defs.update(defs)
    pg = sk.page("BENT", 3, "bg_bent.png")
    pg.ch, pg.rects, pg.cols = [c for c in ch if '"Wire ' not in json.dumps(c)], list(rects), bent_spec.qlink_columns(bent_spec.SPEC)
    pg.strip("wire keys", "Wire", "bend_wire.png", row)
    for w in seg:
        pg.pick("Wire %d" % w["idx"], "Wire", w["idx"], w["n"], (w["x"] - 2, w["y"] - 8, w["x"] + w["w"] + 2, w["y"] + w["h"] + 6))
    pg.render = lambda: bent_board.page_with_widgets(board.convert("RGBA"), bent_spec.SPEC, dict(sk.A, **made), bent_spec.DEMO).convert("RGBA")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("params", nargs="?", default=os.path.join(PROJ, "build", "params.json"))
    ap.add_argument("out", nargs="?", default=os.path.join(PROJ, "skins"))
    ap.add_argument("--preview", default=os.path.join(PROJ, "docs", "skin-preview"))
    a = ap.parse_args()
    with open(os.path.join(CHASSIS, "scene.json"), encoding="utf-8") as f:
        if json.load(f) != json.loads(json.dumps(PP.scene())):
            sys.exit("make_skin: tools/chassis is out of date: run tools/panel_paint.py, then tools/face3d.py in Blender")
    sk = D.Skin("Hallz", a.params, a.out, demo())
    sk.info["Sync words"] = ["1/64", "1/32T", "1/32", "1/16T", "1/32D", "1/16", "1/8T", "1/16D", "1/8", "1/4T", "1/8D", "1/4", "1/4D"]      # src/hz_params.h, kNotes
    sk.display = [p for p in sk.P if sk.P[p] >= sk.P["Picture 1"]]
    s = G.parts(G.cell(0, 0))["strip"]
    sk.asset("slider.png", slider_strip((s[2] - s[0], s[3] - s[1])), CAPS)
    sk.asset("bar.png", bar_strip(), ROWS + 1)
    sk.asset("meter.png", meter_strip(), LEDS + 1)
    sk.asset("lamp.png", lamp_strip(), 17)
    b = G.NAME_BOX
    sk.asset("algorithm.png", words_strip((b[2] - b[0], b[3] - b[1]), ALGO_WORDS, 32), 5)
    for i, (name, tab, cols) in enumerate(G.PAGES):
        build_page(sk, name, tab, cols, i)
    if hasattr(bent_spec, "SPEC"):
        add_bent(sk)
    words = sk.info.pop("Sync words")
    _ = words
    sk.write(a.preview, G.columns("hall"))


if __name__ == "__main__":
    main()

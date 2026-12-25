"""panel_paint.py - Hallz's print (3x screen pixels) and the list of parts for tools/face3d.py.

    python tools/panel_paint.py          writes build/chassis/print_*.png, the key pictures and scene.json

A black rack unit with one bright blue stripe, and below it the remote that lay on every big desk of the 1980s: warm ivory plastic, petrol
silkscreen, smoked red glass. Our own words and proportions, the Greasy.wtf mark (tools/gc_mark.py), no maker or product name.
"""
import json
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gc_mark  # noqa: E402
import panel_geom as G  # noqa: E402

S = 3
IVORY = (238, 229, 206)
PETROL = (14, 62, 78)
SOFT = (62, 98, 106)
FAINT = (172, 162, 138)
BLUE = (10, 92, 226)
WHITE = (246, 246, 244)
OUT = os.path.join(os.path.dirname(HERE), "build", "chassis")
FONTS = {"semi": "BarlowSemiCondensed-SemiBold.ttf", "medium": "BarlowSemiCondensed-Medium.ttf", "bold": "TitilliumWeb-Bold.ttf",
         "black": "TitilliumWeb-Black.ttf", "italic": "Barlow-BlackItalic.ttf"}


def font(size, kind="semi"):
    return ImageFont.truetype(os.path.join(HERE, "fonts", FONTS[kind]), int(round(size * S)))


def width(s, size, track=0.6, kind="semi"):
    f = font(size, kind)
    return sum(f.getlength(c) for c in s) / S + track * (len(s) - 1)


def text(d, x, y, s, size, fill=PETROL, anchor="mm", track=0.6, kind="semi"):
    f = font(size, kind)
    w = width(s, size, track, kind)
    cx = x - w / 2.0 if anchor[0] == "m" else x - w if anchor[0] == "r" else x
    for c in s:
        d.text((cx * S, y * S), c, font=f, fill=fill, anchor="l" + anchor[1])
        cx += f.getlength(c) / S + track
    return w


def line(d, pts, fill, w):
    d.line([(a * S, b * S) for a, b in pts], fill=fill, width=int(round(w * S)), joint="curve")


def grain(im, amount, seed):
    rng = np.random.default_rng(seed)
    h, w = im.height, im.width
    fine = np.asarray(Image.fromarray((rng.random((h // 2, w // 2)) * 255).astype(np.uint8)).resize((w, h), Image.BILINEAR), np.float32)
    return Image.fromarray(np.clip(np.asarray(im, np.float32) + ((fine - 127) * amount)[..., None], 0, 255).astype(np.uint8))


def rack():
    im = grain(Image.new("RGB", (G.W * S, G.H * S), (22, 22, 24)), 0.05, 7)
    d = ImageDraw.Draw(im)
    x0, x1, y0, y1 = 262, 900, 26, 68
    d.rectangle([x0 * S, y0 * S, x1 * S, y1 * S], fill=BLUE)
    text(d, x0 + 22, 47.5, "HALLZ", 44, WHITE, "lm", track=2.2, kind="italic")
    text(d, x1 - 20, 47.5, "STUDIO HALLS", 24, WHITE, "rm", track=2.4, kind="italic")
    m = gc_mark.mask(132 * S)
    im.paste(Image.new("RGB", m.size, WHITE), (int(1084 * S), int(47 * S - m.height / 2)), m)
    im.save(os.path.join(OUT, "print_rack.png"))


def ticks(d, p):
    a, b = p["travel"]
    for i in range(11):
        x = a + (b - a) * i / 10
        h = 9 if i in (0, 5, 10) else 6
        for y, way in ((p["mid"] - 7, -1), (p["mid"] + 7, 1)):
            line(d, [(x, y), (x, y + way * h)], PETROL if h == 9 else SOFT, 2.0 if h == 9 else 1.4)


def arrow(d, a, b, fill, w=2.4, head=9):
    line(d, [a, b], fill, w)
    t = math.atan2(b[1] - a[1], b[0] - a[0])
    p = [(b[0] - head * math.cos(t + s), b[1] - head * math.sin(t + s)) for s in (0.45, -0.45)]
    d.polygon([(b[0] * S, b[1] * S)] + [(x * S, y * S) for x, y in p], fill=fill)


def print_echoes(d):
    text(d, 945, 297, "FOUR ECHOES, AHEAD OF THE HALL", 24, track=1.2)
    for p in G.PATHS:
        a, b = (G.JACKS[k] for k in G.PATHS[p])
        n = math.hypot(b[0] - a[0], b[1] - a[1])
        u = ((b[0] - a[0]) / n, (b[1] - a[1]) / n)
        arrow(d, (a[0] + u[0] * 28, a[1] + u[1] * 28), (b[0] - u[0] * 30, b[1] - u[1] * 30), PETROL, 2.6, 13)
    for k, (x, y) in G.JACKS.items():
        d.ellipse([(x - 25) * S, (y - 25) * S, (x + 25) * S, (y + 25) * S], fill=PETROL)
        text(d, x, y, k[0].upper(), 28, WHITE, kind="bold", track=0)
    text(d, 700, 436, "IN", 24, SOFT)
    text(d, 1190, 436, "OUT", 24, SOFT)
    text(d, 945, 566, "PREDELAY LEAVES THEM WHERE THEY ARE", 22, SOFT, track=0.5)
    text(d, 945, 593, "DIFFUSION MAKES THEM SOFT", 22, SOFT, track=0.5)


def print_more(d):
    x0, x1 = G.COLS[2]
    text(d, (x0 + x1) / 2, 289, "SIZE LEADS", 23)
    text(d, (x0 + x1) / 2, 384, "THE WHOLE UNIT", 23)
    for i, t in enumerate(("REVERB: TIME AND SPREAD", "GROW WITH THE ROOM", "EFFECTS: EACH ITS OWN WAY")):
        text(d, (x0 + x1) / 2, 498 + i * 31, t, 22, SOFT, track=0.4)
    x, w = 1098, 210
    steps = ["CONVERT", "DIFFUSION", "SHAPE, SPREAD", "THE TANK", "TONE, WIDTH", "DUCK, MIX"]
    for i, t in enumerate(steps):
        y = 294 + i * 56
        d.rounded_rectangle([(x - w / 2) * S, (y - 19) * S, (x + w / 2) * S, (y + 19) * S], radius=7 * S, outline=PETROL, width=int(2.4 * S), fill=PETROL if i == 3 else None)
        text(d, x, y, t, 23, WHITE if i == 3 else PETROL, track=0.6)
        if i:
            arrow(d, (x, y - 37), (x, y - 21), PETROL, 2.4, 9)


def remote(name, cols):
    im = grain(Image.new("RGB", (G.W * S, G.H * S), IVORY), 0.035, 11)
    d = ImageDraw.Draw(im)
    for c, col in enumerate(cols):
        for r, (p, words) in enumerate(col):
            q = G.parts(G.cell(c, r))
            if p not in G.WORKS:                                   # the others: a film strip, bright or faint (make_skin.py)
                text(d, *q["name"], words, 23, anchor="lm", track=0.6)
            ticks(d, q)
        if c and (name == "hall" or c < 3):
            x = (G.COLS[c - 1][1] + G.COLS[c][0]) / 2
            line(d, [(x, G.ROW0 + 4), (x, 608)], FAINT, 1.6)
    if name == "hall":
        text(d, 1098, 463, "FREEZE THE ROOM", 22, track=0.6)
    elif name == "echoes":
        print_echoes(d)
    else:
        print_more(d)
        x = (G.COLS[2][1] + G.COLS[3][0]) / 2
        line(d, [(x, G.ROW0 + 4), (x, 608)], FAINT, 1.6)
    im.save(os.path.join(OUT, "print_%s.png" % name))


def key_face(size, lit, word, petrol=False):
    """a moulded key: its word and a red lamp slit"""
    w, h = int(size[0] * S), int(size[1] * S)
    base = np.array((12, 84, 104) if petrol else (246, 239, 220), np.float32) * (0.92 if lit else 1.0)
    g = np.linspace(1.05, 0.95, h, dtype=np.float32)[:, None, None]
    im = Image.fromarray(np.clip(np.broadcast_to(base * g, (h, w, 3)), 0, 255).astype(np.uint8)).convert("RGB")
    d = ImageDraw.Draw(im)
    big = size[1] > 60
    text(d, size[0] / 2, size[1] / 2 - (8 if big else 5.5), word, 36 if big else 23, WHITE if petrol else PETROL, kind="bold", track=1.0)
    sw, y = min(size[0] - 40, 84), size[1] - (18 if big else 9)
    d.rounded_rectangle([(size[0] / 2 - sw / 2) * S, (y - 2.6) * S, (size[0] / 2 + sw / 2) * S, (y + 2.6) * S], radius=2.6 * S, fill=(255, 66, 40) if lit else (70, 22, 20))
    return im


def keys(name):
    """[(file, rectangle, word, petrol)] of a page"""
    out = [("key_" + w.lower().replace(" ", ""), q, w, False) for w, q in zip(G.ALGOS, G.algo_keys())]
    if name == "hall":
        out.append(("key_hold", G.HOLD_KEY, "HOLD", True))
    if name == "more":
        out += [("key_reverb", G.LINK_KEYS[0], "REVERB", False), ("key_effects", G.LINK_KEYS[1], "EFFECTS", False), ("key_engage", G.ENGAGE_KEY, "ENGAGE", True)]
    return out


def scene():
    pages = []
    for name, _tab, cols in G.PAGES:
        parts = [dict(kind="rack", q=G.RACK), dict(kind="remote", q=G.REMOTE, picture="print_%s.png" % name)]
        parts.append(dict(kind="glass", q=G.GLASS))
        for c, col in enumerate(cols):
            for r, _ in enumerate(col):
                p = G.parts(G.cell(c, r))
                parts += [dict(kind="window", q=p["window"]), dict(kind="slot", q=p["slot"])]
        if name == "echoes":
            parts += [dict(kind="lamp", x=G.lamp_at(p)[0], y=G.lamp_at(p)[1], r=10) for p in G.PATHS]
        parts += [dict(kind="key", q=q, picture=n + ".png", lit=n + "_lit.png", petrol=pet) for n, q, _w, pet in keys(name)]
        pages.append(dict(name=name, parts=parts))
    return dict(pages=pages, cap=dict(size=G.CAP))


def main():
    os.makedirs(OUT, exist_ok=True)
    rack()
    for name, _tab, cols in G.PAGES:
        remote(name, cols)
        for n, q, w, pet in keys(name):
            for lit in (False, True):
                key_face((q[2] - q[0], q[3] - q[1]), lit, w, pet).save(os.path.join(OUT, n + ("_lit" if lit else "") + ".png"))
    with open(os.path.join(OUT, "scene.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(scene(), f, indent=1)
    print("panel_paint: prints, keys and scene.json in build/chassis")


if __name__ == "__main__":
    main()

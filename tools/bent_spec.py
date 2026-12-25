"""bent_spec.py - Hallz's BENT page: the reverb's processor board after a circuit bender got to it (drawn by tools/bent_board.py, the
family's shared board; this file only says what is on this board).

The board: the tap address counter (U1), the two dice that move the taps (U3), the sixteen delay chips in a row (MEM), the crystal (X1), the
long-word multiplier (U5) and the output pair (U6). The bends:
  RING      a tap's address line held down: it hangs in one place and sings
  SPIN OUT  the dice of Spin run dozens of times too fast
  BACKWARD  the address counter wired upside down: the hall swells towards you and stops dead
  CLOCK     the crystal starved: the room slows, sags and grows
  BIT ROT   words cut short inside the loop
  SOLDER    bad joints under the memory: lines drop out and come back
  WIRE      Norm (stock), Cross (the hall answers from the other side), Hot (the loop is driven)
  BEND      the toggle that switches all of it in (down = the stock unit)
Ivory solder mask with petrol print, a barn owl in the copper, REV GC-137.

The two Q-Link columns stand at the edges of the board (Limitz's layout). Layout, mask and mascot are registered here at import, so
bent_board.py stays identical to the master.
"""
import bent_board as bb

bb.MASKS.setdefault("ivory", dict(sub=(196, 182, 150), pour=(226, 214, 186), hi=(236, 226, 202), hi2=(206, 190, 152), hatch=(214, 200, 168),
                                  panel=(10, 44, 56), line=(12, 58, 74), dim=(26, 76, 90), edge=(150, 134, 100), bevel=(250, 244, 228)))

PETROL, INK = (12, 58, 74), (18, 82, 104)                                      # print and marker pen: the board is light, so both are dark
bb.SILK, bb.PAINT = PETROL, INK
for _f in (bb.silk_text, bb.silk_rect):
    _f.__defaults__ = tuple(PETROL if v == (232, 238, 230) else v for v in _f.__defaults__)

_mascot_mask = bb.mascot_mask


def _owl_mask(kind, x, y, s=1.0):
    """A barn owl on a branch: the heart of its face, two dark eyes, folded wings, specks down the front."""
    if kind != "barn owl":
        return _mascot_mask(kind, x, y, s)
    from PIL import Image, ImageDraw
    m = Image.new("L", (bb.W * bb.K, bb.H * bb.K), 0)
    d = ImageDraw.Draw(m)
    extras, dots = [], []

    def T(px, py):
        return (x + px * s, y + py * s)

    def ell(cx, cy, rx, ry, fill=255):
        a, b = T(cx, cy)
        bb._ell(d, a, b, rx * s, ry * s, fill)

    def curve(p0, p1, p2, p3, w0, w1, n=50, fill=255):
        pts = bb.bezier(T(*p0), T(*p1), T(*p2), T(*p3), n)
        for i, (a, b) in enumerate(pts):
            r = (w0 + (w1 - w0) * i / (len(pts) - 1)) * s / 2
            bb._ell(d, a, b, r, r, fill)

    ell(80, 124, 42, 62)                                                        # the body
    ell(80, 56, 47, 42)                                                         # the head
    for e in (-1, 1):                                                           # wings folded along the sides, tips crossing below
        curve((80 + e * 38, 92), (80 + e * 62, 122), (80 + e * 48, 168), (80 + e * 12, 200), 26, 8)
        extras.append((bb.bezier(T(80 + e * 27, 98), T(80 + e * 40, 128), T(80 + e * 34, 160), T(80 + e * 14, 186), 40), 2.2))
    heart = bb.bezier(T(80, 34), T(66, 14), T(36, 26), T(40, 56), 40) + bb.bezier(T(40, 56), T(44, 78), T(68, 86), T(80, 95), 40)
    extras.append((heart, 3.0))
    extras.append(([(2 * T(80, 0)[0] - a, b) for a, b in heart], 3.0))
    for e in (-1, 1):
        ell(80 + e * 19, 56, 8.5, 9.5, 0)                                       # the eyes
        dots.append(T(80 + e * 19 + 2, 53) + (2.0 * s,))
    extras.append((bb.bezier(T(80, 62), T(77, 68), T(78, 74), T(80, 79), 16), 3.4))                                                           # the beak
    for i, (px, py) in enumerate(((70, 112), (88, 118), (76, 130), (92, 136), (68, 144), (84, 150), (74, 162), (88, 168))):
        dots.append(T(px, py) + ((2.4 if i % 2 else 1.9) * s,))
    curve((6, 196), (50, 190), (110, 202), (158, 192), 10, 6)                   # the branch
    for fx in (62, 98):
        for t in (-1, 0, 1):
            ell(fx + t * 7, 190, 3.2, 8)
    return m, extras, dots


bb.mascot_mask = _owl_mask

COL_X = (40, 962)
ROW_Y = (44, 186, 328, 470)
SLOT_HH = bb.SLOT_H


def _slot_box(row, col):
    return COL_X[row], ROW_Y[col], bb.SLOT_W, SLOT_HH


def _qlink_rects():
    return ["%d %d %d %d" % (x - 6, ROW_Y[0] - 6, bb.SLOT_W + 12, ROW_Y[3] + SLOT_HH - ROW_Y[0] + 12) for x in COL_X]


bb.slot_box = _slot_box
bb.qlink_rects = _qlink_rects
bb.SLOT_X = list(COL_X)


def qlink_columns(spec):
    return [[c["param"] for c in spec["top"]], [c["param"] for c in spec["bottom"]]]


LPAD, RPAD = bb.SLOT_W + 14, -14


def lpad(k):
    return (COL_X[0] + LPAD, ROW_Y[k] + SLOT_HH - 18)


def rpad(k):
    return (COL_X[1] + RPAD, ROW_Y[k] + 18)


U1 = (450, 92)           # the tap address counter (RING, BACKWARD)
U3 = (450, 234)          # the dice (SPIN OUT)
U4 = (440, 376)          # the direction of the counter (BACKWARD)
X1 = (420, 516)          # the crystal (CLOCK)
U5 = (840, 92)           # the multiplier (BIT ROT)
MEM = (720, 330)         # the memory (SOLDER)
U6 = (850, 524)          # the output pair (WIRE)


def parts(d, lyr):
    _ = lyr
    bb.dip(d, U1[0], U1[1], 16, 150, 44, ["TAP", "ADDRESS"], print_size=14)
    bb.silk_text(d, (U1[0] - 75, U1[1] - 58), "U1", 13)
    bb.dip(d, U3[0], U3[1], 16, 150, 44, ["DICE", "x2"], print_size=14)
    bb.silk_text(d, (U3[0] - 75, U3[1] - 58), "U3", 13)
    bb.dip(d, U4[0], U4[1], 14, 134, 44, ["UP / DOWN", "COUNTER"], print_size=13)
    bb.silk_text(d, (U4[0] - 67, U4[1] - 58), "U4", 13)
    bb.film_box(d, X1[0], X1[1], 66, 28, "18.4 MHz")
    bb.silk_text(d, (X1[0] - 32, X1[1] - 40), "X1", 13)
    bb.resistor(d, X1[0] + 62, X1[0] + 134, X1[1])
    bb.silk_text(d, (X1[0] + 78, X1[1] - 28), "R 1M", 13)
    bb.dip(d, U5[0], U5[1], 16, 140, 44, ["MULTIPLY", "16 BIT"], print_size=14)
    bb.silk_text(d, (U5[0] - 70, U5[1] - 58), "U5", 13)
    for r in range(2):
        for c in range(4):
            bb.dip(d, MEM[0] - 100 + c * 66, MEM[1] - 34 + r * 84, 8, 54, 34, ["64K"], print_size=12)
    bb.silk_text(d, (MEM[0] - 126, MEM[1] - 84), "MEM", 13)
    bb.dip(d, U6[0], U6[1], 8, 96, 36, ["OUT", "L + R"], print_size=12)
    bb.silk_text(d, (U6[0] - 48, U6[1] - 54), "U6", 13)


def on_tape(d, lyr):
    _ = d, lyr


PRODUCT = "Hallz"
DEMO = {"Ring": (0.35, "35 %"), "Spin Out": (0.2, "20 %"), "Backward": (0.6, "60 %"), "Clock": (0.0, "Off"), "Bit Rot": (0.0, "Off"),
        "Solder": (0.4, "40 %"), "Wire": (1, ""), "Bend": (1, "")}


def _k(name, pad, to, dx):
    return dict(kind="knob", param=name, name=name, pad_dx=dx, to=to, path=bb.route_hv(pad, to))


SPEC = dict(
    mask="ivory", title="HALLZ", rev="REV GC-137", mascot=("barn owl", 590, 40, 1.0), seed=137,
    top=[_k("Ring", lpad(0), (U1[0] - 56, U1[1] + 26), LPAD), _k("Spin Out", lpad(1), (U3[0] - 56, U3[1] + 26), LPAD),
         _k("Backward", lpad(2), (U4[0] - 48, U4[1] + 26), LPAD), _k("Clock", lpad(3), (X1[0] - 24, X1[1] + 18), LPAD)],
    bottom=[_k("Bit Rot", rpad(0), (U5[0] + 60, U5[1] - 26), RPAD), _k("Solder", rpad(1), (MEM[0] + 118, MEM[1] - 54), RPAD),
            dict(kind="seg", param="Wire", name="Wire", options=["Norm", "Cross", "Hot"]),
            dict(kind="toggle", param="Bend", name="BEND")],
    traces=[
        [(U1[0], U1[1] + 24), (U1[0], U3[1] - 24)],
        [(U3[0] + 20, U3[1] + 24), (U3[0] + 20, U4[1] - 24)],
        [(U4[0], U4[1] + 24), (U4[0], 450), (X1[0] + 20, 450), (X1[0] + 20, X1[1] - 16)],
        [(U4[0] + 60, U4[1] + 24), (U4[0] + 60, 428), (MEM[0] - 110, 428), (MEM[0] - 110, MEM[1] + 70)],
        [(U5[0], U5[1] + 24), (U5[0], 200), (MEM[0] + 80, 200), (MEM[0] + 80, MEM[1] - 54)],
        [(MEM[0] + 90, MEM[1] + 70), (MEM[0] + 90, 470), (U6[0] - 20, 470), (U6[0] - 20, U6[1] - 20)],
    ],
    parts=parts,
    tape=[],
    on_tape=on_tape,
    wires=[
        ((U1[0] + 56, U1[1] - 20), (556, 40), (560, 120), (U1[0] + 56, U1[1] + 22), (226, 60, 60)),        # RING
        ((U4[0] - 40, U4[1] - 20), (396, 318), (500, 322), (U4[0] + 52, U4[1] - 20), (30, 120, 220)),      # BACKWARD
        ((U6[0] - 34, U6[1] - 16), (800, 470), (900, 474), (U6[0] + 36, U6[1] - 16), (250, 190, 40)),      # WIRE
        ((MEM[0] - 80, MEM[1] - 14), (660, 330), (700, 350), (MEM[0] - 10, MEM[1] + 32), (40, 170, 90)),   # SOLDER
    ],
    leads=[],
    glue=[(X1[0] + 2, X1[1] + 18, 26, 9)],
    kapton=[(U5[0] - 24, U5[1] + 42, 60, 13, -3, 23)],
    notes=[
        (452, 22, "stuck here", 17, -2),
        (346, 292, "far too fast", 17, 2),
        (346, 432, "wrong way up", 17, -2),
        (346, 574, "starve it", 17, 2),
        (836, 160, "short words", 17, 2),
        (606, 468, "wiggle me", 17, -3),
        (908, 478, "flip it", 19, -4),
    ],
    arrows=[[(926, 508), (936, 520), (954, 528)]],
    skulls=[(744, 540, 9)],
    stars=[(560, 300), (560, 470)],
    tag=(612, 500),
    legend=(536, 570),
)

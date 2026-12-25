"""panel_geom.py - where everything sits on Hallz's three pages, in final screen pixels (1280 x 628). The painter, the Blender bake and
the skin all read this one file.

    ear | vents   ===== blue stripe: HALLZ =====   slot  rocker  mark | ear       the rack unit
    +---------------------------------------------------------------------+
    |  smoked glass: what runs, how it starts, how loud  |  R HALL  HALL  |      the ivory remote
    |                                                    |  ROOM   PLATE  |
    |                                                    |  AMBIENCE      |
    |  name  [red]  | name  [red]  | name  [red]  | name  [red]           |
    |  ---[]------  | -----[]----  | --[]-------  | -------[]--           |      four sliders a Q-Link column
    +---------------------------------------------------------------------+
"""
W, H = 1280, 628
RACK = (4, 4, 1276, 90)
REMOTE = (10, 97, 1270, 625)
COLS = [(34, 330), (339, 635), (644, 940), (950, 1246)]
ROW0, ROW_H = 272, 86
GLASS = (42, 112, 928, 258)
BARS = (292, 122, 676, 234)                      # 48 bars x 8, 16 rows x 7
METER = (706, 146, 914, 206)                     # 8 lamps x 26, two rows of 30
NAME_BOX = (52, 124, 276, 164)
TIME_BOX = (52, 168, 276, 226)
CAP = (34, 35)
MOVES = ("Spin", "Wander")
ALGOS = ("R HALL", "HALL", "ROOM", "PLATE", "AMBIENCE")


def cell(c, r, rows=1):
    x0, x1 = COLS[c]
    return (x0, ROW0 + r * ROW_H, x1, ROW0 + (r + rows) * ROW_H - 4)


def parts(q):
    x0, y0, x1, _ = q
    return dict(name=(x0 + 10, y0 + 18), window=(x1 - 124, y0 + 3, x1 - 8, y0 + 35), slot=(x0 + 12, y0 + 57, x1 - 12, y0 + 63),
                strip=(x0 + 2, y0 + 36, x1 - 2, y0 + 84), travel=(x0 + 30, x1 - 30), mid=y0 + 60)


def algo_keys():
    """five keys, the last one twice as wide"""
    x0, x1 = COLS[3]
    w, out = (x1 - x0 - 8) // 2, []
    for i in range(4):
        x, y = x0 + (i % 2) * (w + 8), 107 + (i // 2) * 52
        out.append((x, y, x + w, y + 44))
    return out + [(x0, 211, x1, 257)]


# what stands where: (parameter, words)
HALL = [
    [("Reverb Time", "REVERB TIME"), ("Size", "SIZE"), ("Predelay", "PREDELAY"), ("Mix", "MIX")],
    [("Shape", "SHAPE"), ("Spread", "SPREAD"), ("Diffusion", "DIFFUSION"), ("Duck", "DUCK")],
    [("HF Cutoff", "HF CUTOFF"), ("RT HF Cut", "RT HF CUT"), ("Bass Mult", "BASS MULT"), ("Crossover", "CROSSOVER")],
    [("Spin", "SPIN"), ("Wander", "WANDER")],
]
ECHOES = [
    [("Echo L>L", "L > L  LEVEL"), ("Delay L>L", "L > L  DELAY"), ("Echo R>R", "R > R  LEVEL"), ("Delay R>R", "R > R  DELAY")],
    [("Echo R>L", "R > L  LEVEL"), ("Delay R>L", "R > L  DELAY"), ("Echo L>R", "L > R  LEVEL"), ("Delay L>R", "L > R  DELAY")],
    [], [],
]
MORE = [
    [("Low Cut", "LOW CUT"), ("Shelf", "SHELF"), ("Width", "WIDTH"), ("Output", "OUTPUT")],
    [("Tail Level", "TAIL LEVEL"), ("Decay Opt", "DECAY OPT"), ("Convert", "CONVERT"), ("Sync", "SYNC")],
    [], [],
]
PAGES = [("hall", "HALL", HALL), ("echoes", "ECHOES", ECHOES), ("more", "MORE", MORE)]
HOLD_KEY = (964, 484, 1232, 592)
LINK_KEYS = [(652, 306, 788, 356), (796, 306, 932, 356)]
ENGAGE_KEY = (652, 402, 932, 452)

# in which algorithms a slider does something (R HALL, HALL, ROOM, PLATE, AMBIENCE); all others: everywhere
WORKS = {"Shape": (1, 1, 1, 1, 0), "Spread": (1, 1, 1, 1, 0), "Spin": (1, 0, 0, 0, 1), "Wander": (1, 0, 0, 0, 1), "Tail Level": (0, 0, 0, 0, 1), "Decay Opt": (0, 1, 1, 1, 0)}

# the four echo paths on ECHOES: in and out jacks, a lamp on each line
JACKS = dict(li=(700, 352), ri=(700, 520), lo=(1190, 352), ro=(1190, 520))
PATHS = {"Echo L>L": ("li", "lo"), "Echo R>R": ("ri", "ro"), "Echo R>L": ("ri", "lo"), "Echo L>R": ("li", "ro")}


def lamp_at(p):
    (x0, y0), (x1, y1) = JACKS[PATHS[p][0]], JACKS[PATHS[p][1]]
    t = 0.5 if y0 == y1 else 0.27
    return (round(x0 + (x1 - x0) * t), round(y0 + (y1 - y0) * t))


def columns(name):
    c = [[p for p, _ in col] for col in {n: g for n, _t, g in PAGES}[name]]
    if name == "hall":
        c[3] = ["Algorithm"] + c[3] + ["Hold"]
    if name == "more":
        c[2] = ["Link", "Engage"]
    if name != "hall":
        c[3] = ["Algorithm"]                     # its keys are on every page, so its Q-Link is too
    return [q for q in c if q]


def qrects(name):
    out = []
    for col in columns(name):
        c = 3 if "Algorithm" in col else len(out)
        x0, x1 = COLS[c]
        y0, y1 = ROW0 - 3, 617
        if name == "hall" and c == 3:
            y0, y1 = 101, 602
        elif c == 3:
            y0, y1 = 101, 266
        elif name == "more" and c == 2:
            y1 = 462
        out.append((x0 - 4, y0, x1 + 4, y1))
    return out

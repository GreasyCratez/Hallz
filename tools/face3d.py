"""face3d.py - bakes the three pages of Hallz in Blender 5.x (Cycles) from build/chassis/scene.json.

    python tools/panel_paint.py                       the print and the list of parts
    blender -b -P tools/face3d.py -- [--draft] [--page=hall]     writes tools/chassis/<page>.png, <page>_lit.png, cap.png, scene.json

The camera, the slabs, the lathe and the projected print come from our own rack kit (Limitz / Mutantz, tools/dyn_plates.py); the remote, the
sliders and the rack unit are made here. Orthographic camera tilted 15 degrees: rectangles stay rectangles, so painter, bake and skin share one
set of screen coordinates. The slider cap is rendered alone on a shadow catcher: one picture with alpha that slides over the baked slots.
"""
import json
import math
import shutil
import sys
from pathlib import Path

import bmesh
import bpy
from mathutils import Vector

TOOLS = Path(__file__).resolve().parent
PRINTS = TOOLS.parent / "build" / "chassis"
OUT = TOOLS / "chassis"
ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
DRAFT = "--draft" in ARGS
W, H, PPU = 1280, 628, 100.0
T = math.radians(15.0)
ST, CT = math.sin(T), math.cos(T)
Z = 0.42                                          # the top of the remote
ZR = 0.30                                         # the top of the rack unit


def wx(px):
    return (px - W / 2.0) / PPU


def wy(py, z):
    return ((H / 2.0 - py) / PPU - z * ST) / CT


def srgb(c):
    return tuple(((v / 255.0) / 12.92) if v / 255.0 <= 0.04045 else (((v / 255.0) + 0.055) / 1.055) ** 2.4 for v in c[:3])


def setup_scene(look):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 40 if DRAFT else 192
    scene.cycles.use_denoising = True
    prefs = bpy.context.preferences.addons["cycles"].preferences
    for backend in ("OPTIX", "CUDA", "HIP", "METAL"):
        try:
            prefs.compute_device_type = backend
            prefs.refresh_devices()
            if any(dev.type == backend for dev in prefs.devices):
                for dev in prefs.devices:
                    dev.use = dev.type == backend
                scene.cycles.device = "GPU"
                break
        except (TypeError, RuntimeError):
            continue
    scene.render.resolution_x, scene.render.resolution_y = W, H
    scene.render.resolution_percentage = 100
    scene.render.image_settings.color_mode = "RGB"
    scene.world = bpy.data.worlds.new("Studio")
    scene.world.use_nodes = True
    bg = scene.world.node_tree.nodes["Background"]
    bg.inputs[0].default_value = (*look["sky"], 1)
    bg.inputs[1].default_value = look["sky_power"]
    scene.view_settings.view_transform = "Standard"
    scene.view_settings.look = "None"
    scene.view_settings.exposure = look["exposure"]
    return scene


class Stuff:
    """named materials, made when first used"""

    def __init__(self):
        self.m = {}

    def make(self, name, color, metal=0.0, rough=0.4, coat=0.0, spec=None, aniso=0.0, bump=None):
        m = bpy.data.materials.new(name)
        m.use_nodes = True
        nt = m.node_tree
        p = nt.nodes["Principled BSDF"]
        p.inputs["Base Color"].default_value = (*color, 1)
        p.inputs["Metallic"].default_value = metal
        p.inputs["Roughness"].default_value = rough
        if coat:
            p.inputs["Coat Weight"].default_value = coat
            p.inputs["Coat Roughness"].default_value = 0.08
        if spec is not None:
            p.inputs["Specular IOR Level"].default_value = spec
        if aniso:                                                 # spun metal: the grain runs round the knob
            p.inputs["Anisotropic"].default_value = aniso
            t = nt.nodes.new("ShaderNodeTangent")
            t.direction_type, t.axis = "RADIAL", "Z"
            nt.links.new(t.outputs["Tangent"], p.inputs["Tangent"])
        if bump:
            noise = nt.nodes.new("ShaderNodeTexNoise")
            noise.inputs["Scale"].default_value = bump[0]
            b = nt.nodes.new("ShaderNodeBump")
            b.inputs["Strength"].default_value = bump[1]
            b.inputs["Distance"].default_value = 0.01
            nt.links.new(noise.outputs["Fac"], b.inputs["Height"])
            nt.links.new(b.outputs["Normal"], p.inputs["Normal"])
        return m

    LIB = dict(
        base=dict(color=(0.030, 0.022, 0.017), rough=0.55),
        slot=dict(color=(0.004, 0.004, 0.005), rough=0.7),
        glass=dict(color=(0.020, 0.0012, 0.0010), rough=0.42, spec=0.10),
        rim=dict(color=(0.018, 0.017, 0.017), rough=0.34, coat=0.3),
        lip=dict(color=(0.42, 0.375, 0.285), rough=0.45, spec=0.3),
        cap=dict(color=(0.90, 0.86, 0.76), rough=0.38, spec=0.4, coat=0.15),
        groove=dict(color=(0.006, 0.052, 0.078), rough=0.5),
        steel=dict(color=(0.60, 0.58, 0.54), metal=1.0, rough=0.34),
        black=dict(color=(0.012, 0.012, 0.013), rough=0.40, coat=0.2),
        rocker=dict(color=(0.020, 0.020, 0.022), rough=0.28, coat=0.5),
        lens=dict(color=(0.10, 0.008, 0.006), rough=0.15, coat=0.8),
    )

    def __getitem__(self, name):
        if name not in self.m:
            self.m[name] = self.make(name, **self.LIB[name])
        return self.m[name]

    def projected(self, picture, q, z, side=None, emit=0.0, **kw):
        """a picture laid flat on whatever carries it: q = its rectangle on the screen at height z"""
        x0, y0, x1, y1 = q
        w, h = x1 - x0, y1 - y0
        m = self.make("Print " + picture, **{**dict(color=(0.5, 0.5, 0.5), rough=0.6, spec=0.15), **kw})
        nt = m.node_tree
        bsdf = nt.nodes["Principled BSDF"]
        geo = nt.nodes.new("ShaderNodeNewGeometry")
        mp = nt.nodes.new("ShaderNodeMapping")
        mp.inputs["Scale"].default_value = (PPU / w, PPU * CT / h, 1)
        mp.inputs["Location"].default_value = ((W / 2.0 - x0) / w, 1.0 - (H / 2.0 - y0) / h + z * ST * PPU / h, 0)
        tex = nt.nodes.new("ShaderNodeTexImage")
        tex.image = bpy.data.images.load(str(PRINTS / picture))
        tex.extension, tex.interpolation = "EXTEND", "Cubic"
        nt.links.new(geo.outputs["Position"], mp.inputs["Vector"])
        nt.links.new(mp.outputs["Vector"], tex.inputs["Vector"])
        out = tex.outputs["Color"]
        if side is not None:                                       # the picture on top, a plain colour down the sides
            sep = nt.nodes.new("ShaderNodeSeparateXYZ")
            top = nt.nodes.new("ShaderNodeMapRange")
            top.inputs["From Min"].default_value, top.inputs["From Max"].default_value = 0.55, 0.90
            mix = nt.nodes.new("ShaderNodeMix")
            mix.data_type = "RGBA"
            mix.inputs["A"].default_value = (*srgb(side), 1)
            nt.links.new(geo.outputs["Normal"], sep.inputs["Vector"])
            nt.links.new(sep.outputs["Z"], top.inputs["Value"])
            nt.links.new(top.outputs["Result"], mix.inputs["Factor"])
            nt.links.new(out, mix.inputs["B"])
            out = mix.outputs["Result"]
        nt.links.new(out, bsdf.inputs["Base Color"])
        if emit:
            nt.links.new(out, bsdf.inputs["Emission Color"])
            bsdf.inputs["Emission Strength"].default_value = emit
        return m


def finish(o, name, mat, bevel=0.0, segments=4):
    o.name = name
    o.data.materials.append(mat)
    if bevel:
        mod = o.modifiers.new("Rolled edge", "BEVEL")
        mod.width, mod.segments = bevel, segments
        o.modifiers.new("Machined normals", "WEIGHTED_NORMAL").keep_sharp = True
    return o


def slab(name, q, z1, h, mat, bevel=0.03, segments=4):
    x0, y0, x1, y1 = q
    ya, yb = wy(y0, z1), wy(y1, z1)
    bpy.ops.mesh.primitive_cube_add(size=1, location=(wx((x0 + x1) / 2.0), (ya + yb) / 2.0, z1 - h / 2.0))
    o = bpy.context.object
    o.dimensions = ((x1 - x0) / PPU, ya - yb, h)
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    return finish(o, name, mat, bevel, segments)


def lathe(name, x, y, z0, profile, mat, flutes=0, depth=0.0, seg=200):
    bm = bmesh.new()
    loops = []
    for zf, rf, kw in profile:
        loop = []
        for i in range(seg):
            a = i * math.tau / seg
            g = (0.5 - 0.5 * math.cos(flutes * a)) ** 1.6 if flutes else 0.0
            r = rf * (1.0 - depth * kw * g)
            loop.append(bm.verts.new((r * math.cos(a), r * math.sin(a), zf)))
        loops.append(loop)
    for la, lb in zip(loops, loops[1:]):
        for i in range(seg):
            j = (i + 1) % seg
            bm.faces.new((la[i], la[j], lb[j], lb[i]))
    bm.faces.new(loops[-1])
    bm.faces.new(list(reversed(loops[0])))
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    for f in me.polygons:
        f.use_smooth = len(f.vertices) == 4
    o = bpy.data.objects.new(name, me)
    o.location = (x, y, z0)
    bpy.context.scene.collection.objects.link(o)
    me.materials.append(mat)
    return o


def rounded(name, q, z1, h, mat, radius, bevel=0.05, segments=6):
    """a plate with round corners: q on the screen at height z1"""
    x0, y0, x1, y1 = wx(q[0]), wy(q[3], z1), wx(q[2]), wy(q[1], z1)
    r, pts = radius / PPU, []
    for cx, cy, a0 in ((x1 - r, y1 - r, 0), (x0 + r, y1 - r, 90), (x0 + r, y0 + r, 180), (x1 - r, y0 + r, 270)):
        for i in range(13):
            a = math.radians(a0 + 90.0 * i / 12)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    bm = bmesh.new()
    top = bm.faces.new([bm.verts.new((x, y, z1)) for x, y in pts])
    ext = bmesh.ops.extrude_face_region(bm, geom=[top])
    for v in ext["geom"]:
        if isinstance(v, bmesh.types.BMVert):
            v.co.z = z1 - h
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    o = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(o)
    me.materials.append(mat)
    if bevel:
        mod = o.modifiers.new("Rolled edge", "BEVEL")
        mod.width, mod.segments, mod.limit_method, mod.angle_limit = bevel, segments, "ANGLE", math.radians(50)
    for f in me.polygons:
        f.use_smooth = True
    o.modifiers.new("Machined normals", "WEIGHTED_NORMAL").keep_sharp = False
    return o


def screw(M, px, py, r, z):
    x, y = wx(px), wy(py, z)
    lathe("Screw", x, y, z, [(0, r, 0), (0.02, r, 0), (0.05, 0.86 * r, 0), (0.06, 0.6 * r, 0), (0.06, 0.01, 0)], M["steel"], seg=64)
    for a in (0.4, 0.4 + math.pi / 2):
        bpy.ops.mesh.primitive_cube_add(size=1, location=(x, y, z + 0.062), rotation=(0, 0, a))
        o = bpy.context.object
        o.dimensions = (1.15 * r, 0.24 * r, 0.02)
        o.data.materials.append(M["slot"])


def rack(M, q):
    m = M.projected("print_rack.png", (0, 0, W, H), ZR, side=(20, 20, 22), bump=(300.0, 0.10), rough=0.48, spec=0.3)
    slab("Rack", q, ZR, 0.25, m, 0.03, 4)
    for x in (30, W - 30):
        for y in (26, 68):
            slab("Ear hole", (x - 13, y - 7, x + 13, y + 7), ZR + 0.004, 0.02, M["slot"], 0)
            screw(M, x, y, 0.09, ZR)
    for i in range(13):                                           # vents
        x = 66 + i * 14
        rounded("Vent", (x, 24, x + 7, 70), ZR + 0.004, 0.02, M["slot"], 3.4, 0)
    slab("Slot frame", (924, 34, 996, 60), ZR + 0.03, 0.05, M["black"], 0.012, 3)
    slab("Slot", (930, 44, 990, 50), ZR + 0.034, 0.02, M["slot"], 0)
    slab("Rocker frame", (1014, 24, 1056, 70), ZR + 0.05, 0.08, M["black"], 0.02, 3)
    slab("Rocker well", (1019, 29, 1051, 65), ZR + 0.054, 0.02, M["slot"], 0)
    o = slab("Rocker", (1020, 30, 1050, 64), ZR + 0.10, 0.10, M["rocker"], 0.03, 4)
    o.rotation_euler = (math.radians(9), 0, 0)


def window(M, q, deep):
    x0, y0, x1, y1 = q
    b = 7 if deep else 3
    rounded("Frame", (x0 - b, y0 - b, x1 + b, y1 + b), Z + (0.05 if deep else 0.018), 0.1, M["rim"], 10 if deep else 6, 0.02 if deep else 0.01, 4)
    rounded("Pane", q, Z + (0.054 if deep else 0.022), 0.02, M["glass"], 7 if deep else 4, 0.004, 2)


def cap(M, px, py, size, z):
    """a slider's cap: a low block with a waist to put a finger in, and a petrol line across its back"""
    w, h = size[0] / PPU, size[1] / PPU / CT
    x, y = wx(px), wy(py, z)
    prof = [(-0.50, 0.0), (-0.50, 0.20), (-0.44, 0.27), (-0.30, 0.255), (-0.14, 0.195), (0.0, 0.18), (0.14, 0.195), (0.30, 0.255), (0.44, 0.27), (0.50, 0.20), (0.50, 0.0)]
    bm = bmesh.new()
    rows = [[bm.verts.new((x + a * w, y + s * h / 2, z + b)) for a, b in prof] for s in (-1, 1)]
    for i in range(len(prof) - 1):
        bm.faces.new((rows[0][i], rows[0][i + 1], rows[1][i + 1], rows[1][i]))
    bm.faces.new(rows[0][::-1])
    bm.faces.new(rows[1])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new("Cap")
    bm.to_mesh(me)
    bm.free()
    o = bpy.data.objects.new("Cap", me)
    bpy.context.scene.collection.objects.link(o)
    me.materials.append(M["cap"])
    mod = o.modifiers.new("Rolled edge", "BEVEL")
    mod.width, mod.segments, mod.limit_method, mod.angle_limit = 0.022, 4, "ANGLE", math.radians(24)
    o.modifiers.new("Machined normals", "WEIGHTED_NORMAL").keep_sharp = False
    bpy.ops.mesh.primitive_cube_add(size=1, location=(x, y, z + 0.184))
    o = bpy.context.object
    o.dimensions = (0.030, h * 0.985, 0.014)
    o.data.materials.append(M["groove"])


def area(loc, power, color, size, height, aim=(0, 0, 0.3)):
    bpy.ops.object.light_add(type="AREA", location=loc)
    o = bpy.context.object
    o.rotation_euler = (Vector(aim) - o.location).to_track_quat("-Z", "Y").to_euler()
    o.data.energy, o.data.color = power, color
    o.data.shape = "RECTANGLE"
    o.data.size, o.data.size_y = size, height


LOOK = dict(sky=(0.21, 0.20, 0.20), sky_power=0.72, exposure=0.52)
LIGHTS = [((-8, 6, 15), 820, (1.0, 0.95, 0.88), 9, 6), ((2, -12, 9), 330, (1.0, 0.97, 0.93), 14, 4), ((12, 2, 7), 210, (0.90, 0.94, 1.0), 4, 8), ((0, 10, 7), 230, (1.0, 0.96, 0.92), 13, 1.2)]


def camera():
    for a in LIGHTS:
        area(*a)
    bpy.ops.object.camera_add(location=(0, -ST * 40, CT * 40), rotation=(T, 0, 0))
    cam = bpy.context.object
    cam.data.type, cam.data.ortho_scale, cam.data.clip_end = "ORTHO", W / PPU, 500
    bpy.context.scene.camera = cam
    return cam


def build(page, lit, target):
    setup_scene(LOOK)
    M = Stuff()
    slab("Desk", (-120, -120, W + 120, H + 160), 0.04, 0.4, M["base"], 0)
    for p in page["parts"]:
        k, q = p["kind"], p.get("q")
        if k == "rack":
            rack(M, q)
        elif k == "remote":
            m = M.projected(p["picture"], (0, 0, W, H), Z, side=(196, 184, 158), bump=(240.0, 0.06), rough=0.46, spec=0.3)
            rounded("Remote", q, Z, 0.36, m, 20, 0.075, 8)
        elif k in ("glass", "window"):
            window(M, q, k == "glass")
        elif k == "slot":
            x0, y0, x1, y1 = q
            rounded("Slot lip", (x0 - 3, y0 - 3, x1 + 3, y1 + 3), Z + 0.010, 0.05, M["lip"], 6, 0.006, 2)
            rounded("Slot", q, Z + 0.013, 0.02, M["slot"], 2.9, 0)
        elif k == "lamp":
            x, y, r = wx(p["x"]), wy(p["y"], Z), p["r"] / PPU
            lathe("Collar", x, y, Z, [(0, 1.42 * r, 0), (0.035, 1.42 * r, 0), (0.05, 1.28 * r, 0), (0.05, 1.05 * r, 0), (0.0, 1.0 * r, 0)], M["rim"], seg=80)
            lathe("Lens", x, y, Z, [(0.0, 1.0 * r, 0), (0.035, 0.98 * r, 0), (0.07, 0.72 * r, 0), (0.085, 0.40 * r, 0), (0.09, 0.01 * r, 0)], M["lens"], seg=80)
        elif k == "key":                                           # lit = pressed in; its lamp slit glows
            x0, y0, x1, y1 = q
            rounded("Key well", (x0 - 3, y0 - 3, x1 + 3, y1 + 3), Z + 0.004, 0.02, M["slot"], 7, 0)
            zt = Z + (0.05 if lit else 0.13)
            m = M.projected(p["lit" if lit else "picture"], q, zt, side=(8, 58, 74) if p["petrol"] else (204, 193, 168), emit=0.10 if lit else 0.0, rough=0.42, spec=0.3)
            rounded("Key", q, zt, 0.13, m, 6, 0.028, 5)
    camera()
    bpy.context.scene.render.filepath = str(target)
    bpy.ops.render.render(write_still=True)


def build_cap(size, target):
    """the cap in the middle of a 96 x 96 picture, with its shadow as alpha"""
    scene = setup_scene(LOOK)
    M = Stuff()
    o = slab("Catcher", (-200, -200, W + 200, H + 200), Z, 0.02, M["lip"], 0)
    o.is_shadow_catcher = True
    cap(M, 640, 314, size, Z)
    cam = camera()
    scene.render.film_transparent = True
    scene.render.image_settings.color_mode = "RGBA"
    scene.render.resolution_x = scene.render.resolution_y = 96 * 2
    cam.data.ortho_scale = 96 / PPU
    scene.render.filepath = str(target)
    bpy.ops.render.render(write_still=True)


OUT.mkdir(parents=True, exist_ok=True)
spec = json.loads((PRINTS / "scene.json").read_text(encoding="utf-8"))
only = [a[7:] for a in ARGS if a.startswith("--page=")]
if not only or "cap" in only:
    build_cap(spec["cap"]["size"], OUT / "cap.png")
for pg in spec["pages"]:
    if only and pg["name"] not in only:
        continue
    print("Rendering", pg["name"], flush=True)
    build(pg, False, OUT / (pg["name"] + ".png"))
    build(pg, True, OUT / (pg["name"] + "_lit.png"))
if not only:
    shutil.copyfile(PRINTS / "scene.json", OUT / "scene.json")

# Max Match window mockup as a 3D render (TODO 376): our own hardware unit modelled and lit, rendered straight-on.
# Tool: Blender as a Python module (pip "bpy", GPL - a drawing tool only; no Blender code goes into the app).
# Run:  <venv>/bin/python scene.py <out.png> [plate: gun|blue|silver] [percent] [samples]
import bpy, bmesh, math, sys, os
from mathutils import Vector
OUT = sys.argv[1]; PLATE = sys.argv[2] if len(sys.argv) > 2 else "gun"; PCT = int(sys.argv[3]) if len(sys.argv) > 3 else 100; SMP = int(sys.argv[4]) if len(sys.argv) > 4 else 96
HERE = os.path.dirname(os.path.abspath(__file__))
bpy.ops.wm.read_factory_settings(use_empty=True)
S = bpy.context.scene
F_B = bpy.data.fonts.load("/usr/share/fonts/opentype/inter/Inter-Bold.otf")
F_M = bpy.data.fonts.load("/usr/share/fonts/truetype/liberation/LiberationMono-BoldItalic.ttf")
PI = math.pi
def P(px, py): return ((px - 680) / 100.0, (300 - py) / 100.0)

# ---------- materials ----------
def mat(name, col, metal=0.0, rough=0.5, aniso=0.0, emit=None, strength=0.0, coat=0.0):
    m = bpy.data.materials.new(name); m.use_nodes = True; b = m.node_tree.nodes["Principled BSDF"]
    def setv(k, v):
        if k in b.inputs: b.inputs[k].default_value = v
    setv("Base Color", (*col, 1)); setv("Metallic", metal); setv("Roughness", rough); setv("Anisotropic", aniso); setv("Coat Weight", coat); setv("Coat Roughness", 0.05)
    if emit: setv("Emission Color", (*emit, 1)); setv("Emission Strength", strength)
    return m
def brushed(name, col, rough=0.32, scale=(0.4, 1, 260)):
    m = mat(name, col, 1.0, rough); nt = m.node_tree; b = nt.nodes["Principled BSDF"]
    tc = nt.nodes.new("ShaderNodeTexCoord"); mp = nt.nodes.new("ShaderNodeMapping"); mp.inputs["Scale"].default_value = scale
    nz = nt.nodes.new("ShaderNodeTexNoise"); nz.inputs["Scale"].default_value = 3.0; nz.inputs["Detail"].default_value = 6.0
    bp = nt.nodes.new("ShaderNodeBump"); bp.inputs["Strength"].default_value = 0.12; bp.inputs["Distance"].default_value = 0.01
    rr = nt.nodes.new("ShaderNodeMapRange"); rr.inputs["To Min"].default_value = rough - 0.08; rr.inputs["To Max"].default_value = rough + 0.10
    nt.links.new(tc.outputs["Object"], mp.inputs["Vector"]); nt.links.new(mp.outputs["Vector"], nz.inputs["Vector"])
    nt.links.new(nz.outputs[0], bp.inputs["Height"]); nt.links.new(bp.outputs["Normal"], b.inputs["Normal"]); nt.links.new(nz.outputs[0], rr.inputs["Value"]); nt.links.new(rr.outputs[0], b.inputs["Roughness"])
    return m
def textured(name, path, strength=0.0, rough=0.6):
    m = mat(name, (1, 1, 1), 0.0, rough); nt = m.node_tree; b = nt.nodes["Principled BSDF"]
    t = nt.nodes.new("ShaderNodeTexImage"); t.image = bpy.data.images.load(path)
    nt.links.new(t.outputs["Color"], b.inputs["Base Color"])
    if strength: nt.links.new(t.outputs["Color"], b.inputs["Emission Color"]); b.inputs["Emission Strength"].default_value = strength
    return m
PLATES = {"gun": ((0.055, 0.058, 0.066), (0.93, 0.91, 0.86)), "blue": ((0.012, 0.075, 0.42), (0.97, 0.97, 0.97)), "silver": ((0.72, 0.73, 0.75), (0.02, 0.02, 0.022))}
pc, ink = PLATES[PLATE]
M_PLATE = brushed("plate", pc, 0.34)
M_EAR = brushed("ear", (0.75, 0.76, 0.78), 0.26)
M_INK = mat("ink", ink, 0.0, 0.55)
M_DARKINK = mat("darkink", (0.02, 0.02, 0.022), 0.0, 0.5)
M_BLACK = mat("black", (0.012, 0.012, 0.014), 0.0, 0.28, coat=0.6)
M_HOLE = mat("hole", (0.0, 0.0, 0.0), 0.0, 0.9)
M_STEEL = mat("steel", (0.80, 0.81, 0.83), 1.0, 0.16, aniso=0.75)
M_KNURL = mat("knurl", (0.62, 0.63, 0.66), 1.0, 0.30)
M_CHROME = mat("chrome", (0.9, 0.9, 0.92), 1.0, 0.06)
M_BEZEL = mat("bezel", (0.20, 0.20, 0.21), 1.0, 0.22, aniso=0.5)
M_WHITE = mat("white", (1, 1, 1), 0, 0.5, emit=(1, 1, 1), strength=1.2)
M_GREY = mat("greybtn", (0.80, 0.80, 0.78), 0.0, 0.30, coat=0.5)
M_OFFBTN = mat("offbtn", (0.06, 0.06, 0.065), 0.0, 0.25, coat=0.8)
M_LEDWIN = mat("ledwin", (0.006, 0.0, 0.0), 0.0, 0.45)
M_RED = mat("red", (1.0, 0.05, 0.02), 0, 0.4, emit=(1.0, 0.06, 0.02), strength=3.2)
M_REDDIM = mat("reddim", (0.12, 0.01, 0.0), 0, 0.4)
M_GREEN = mat("green", (0.0, 0.5, 0.08), 0, 0.3, emit=(0.0, 1.0, 0.12), strength=2.0)
M_GREENOFF = mat("greenoff", (0.01, 0.05, 0.015), 0, 0.2, coat=1.0)
def lampmat(c, s=1.0): return mat("lamp", tuple(v * 0.25 for v in c), 0, 0.25, emit=c, strength=s, coat=1.0)
M_GLASS = bpy.data.materials.new("glass"); M_GLASS.use_nodes = True
nt = M_GLASS.node_tree; nt.nodes.clear(); o = nt.nodes.new("ShaderNodeOutputMaterial"); mx = nt.nodes.new("ShaderNodeMixShader"); tr = nt.nodes.new("ShaderNodeBsdfTransparent"); gl = nt.nodes.new("ShaderNodeBsdfGlossy")
gl.inputs["Roughness"].default_value = 0.02; fr = nt.nodes.new("ShaderNodeFresnel"); fr.inputs["IOR"].default_value = 1.22
nt.links.new(fr.outputs[0], mx.inputs[0]); nt.links.new(tr.outputs[0], mx.inputs[1]); nt.links.new(gl.outputs[0], mx.inputs[2]); nt.links.new(mx.outputs[0], o.inputs["Surface"])

# ---------- builders (y = 0 is the plate's front; things stand out towards -y) ----------
def fin(ob, m, bevel=0.0, smooth=False):
    ob.data.materials.append(m)
    if bevel: md = ob.modifiers.new("b", "BEVEL"); md.width = bevel; md.segments = 3; md.limit_method = "ANGLE"
    if smooth:
        for p in ob.data.polygons: p.use_smooth = True
    return ob
def box(px, py, w, h, depth, m, back=0.0, bevel=0.0, rot=0.0):
    x, z = P(px, py); bpy.ops.mesh.primitive_cube_add(size=1, location=(x, back - depth / 2, z), rotation=(0, rot, 0)); ob = bpy.context.object
    ob.scale = (w / 100, depth, h / 100); bpy.ops.object.transform_apply(scale=True); return fin(ob, m, bevel)
def cyl(px, py, r, depth, m, back=0.0, verts=64, bevel=0.0, smooth=True):
    x, z = P(px, py); bpy.ops.mesh.primitive_cylinder_add(vertices=verts, radius=r / 100, depth=depth, location=(x, back - depth / 2, z), rotation=(PI / 2, 0, 0))
    ob = fin(bpy.context.object, m, bevel, smooth)
    if smooth and bevel == 0:
        md = ob.modifiers.new("e", "EDGE_SPLIT"); md.split_angle = math.radians(40)
    return ob
def text(s, px, py, size, m=None, align="CENTER", font=None, spacing=1.0, back=-0.002, rot=0.0):
    x, z = P(px, py); bpy.ops.object.text_add(location=(x, back, z), rotation=(PI / 2, rot, 0)); ob = bpy.context.object
    d = ob.data; d.body = s; d.size = size; d.align_x = align; d.align_y = "CENTER"; d.font = font or F_B; d.space_character = spacing; d.extrude = 0.0008
    ob.data.materials.append(m or M_INK); return ob
def outline(x0, y0, x1, y1, r=10, gap=None, width=0.008):
    pts = []
    def arcp(cx, cy, a0, a1):
        for i in range(9): a = math.radians(a0 + (a1 - a0) * i / 8); pts.append((cx + r * math.cos(a), cy - r * math.sin(a)))
    g0, g1 = gap if gap else (None, None)
    pts.append((x0 + (g1 if gap else r), y0)); pts.append((x1 - r, y0)); arcp(x1 - r, y0 + r, 90, 0); pts.append((x1, y1 - r)); arcp(x1 - r, y1 - r, 0, -90)
    pts.append((x0 + r, y1)); arcp(x0 + r, y1 - r, -90, -180); pts.append((x0, y0 + r)); arcp(x0 + r, y0 + r, 180, 90)
    if gap: pts.append((x0 + g0, y0))
    cu = bpy.data.curves.new("o", "CURVE"); cu.dimensions = "3D"; sp = cu.splines.new("POLY"); sp.points.add(len(pts) - 1)
    for p, (px, py) in zip(sp.points, pts): x, z = P(px, py); p.co = (x, -0.002, z, 1)
    sp.use_cyclic_u = not gap; cu.bevel_depth = width; cu.bevel_resolution = 2
    ob = bpy.data.objects.new("o", cu); S.collection.objects.link(ob); ob.data.materials.append(M_INK); return ob
def screw(px, py, a=0.5):
    cyl(px, py, 7, 0.035, M_CHROME, bevel=0.008); box(px, py, 11, 1.6, 0.012, M_HOLE, back=-0.030, rot=a)
def knob(px, py, r, frac, big=False):
    av = math.radians(-135 + 270 * frac)
    for i in range(51):                                             # the printed scale
        a = math.radians(-135 + 270 * i / 50); m5 = i % 5 == 0; r0, r1 = r + 9, r + (17 if m5 else 13); rm = (r0 + r1) / 2
        box(px + rm * math.sin(a), py - rm * math.cos(a), 1.6 if m5 else 1.0, r1 - r0, 0.0015, M_INK, rot=a)
        if m5: text(str(i // 5), px + (r + 27) * math.sin(a), py - (r + 27) * math.cos(a), 0.095)
    cyl(px, py, r + 4, 0.035, M_BLACK, bevel=0.008)                 # the skirt
    x, z = P(px, py); n = 72; h = 0.30 if big else 0.26
    bpy.ops.mesh.primitive_cone_add(vertices=n * 2, radius1=r / 100, radius2=r * 0.84 / 100, depth=h, location=(x, -0.03 - h / 2, z), rotation=(PI / 2, 0, 0)); ob = bpy.context.object
    for v in ob.data.vertices:                                      # knurling: every other edge a little lower
        k = round(math.atan2(v.co.y, v.co.x) / (PI / n)) % 2
        if k: v.co.x *= 0.955; v.co.y *= 0.955
    fin(ob, M_KNURL)
    cyl(px, py, r * 0.84 - 1.5, 0.02, M_STEEL, back=-0.03 - h, bevel=0.006)   # the cap, radially brushed
    rr = r * 0.50; box(px + rr * math.sin(av), py - rr * math.cos(av), 3.4, r * 0.62, 0.006, M_DARKINK, back=-0.05 - h, rot=av)
def vu(bx, by, face, db):
    pos = {-20: 0, -10: .22, -7: .34, -5: .44, -3: .56, -2: .63, -1: .71, 0: .80, 1: .87, 2: .94, 3: 1}
    W, Hh, d = 278, 190, 0.17
    box(bx + W / 2, by + 7, W, 14, d, M_BEZEL, bevel=0.02); box(bx + W / 2, by + Hh - 10.5, W, 21, d, M_BEZEL, bevel=0.02)
    box(bx + 7, by + Hh / 2, 14, Hh, d, M_BEZEL, bevel=0.02); box(bx + W - 7, by + Hh / 2, 14, Hh, d, M_BEZEL, bevel=0.02)
    x, z = P(bx + W / 2, by + 14 + 77.5); bpy.ops.mesh.primitive_plane_add(size=1, location=(x, -0.02, z), rotation=(PI / 2, 0, 0)); f = bpy.context.object
    f.scale = (2.5, 1.55, 1); f.data.materials.append(textured("vuface", os.path.join(HERE, face), 0.42, 0.7))
    ks = sorted(pos); lo = max(k for k in ks if k <= db); hi = min(k for k in ks if k >= db); t = pos[lo] if hi == lo else pos[lo] + (pos[hi] - pos[lo]) * (db - lo) / (hi - lo)
    a = math.radians(-40 + 80 * t); pvx, pvy = bx + 14 + 125, by + 14 + 190; rm = 107
    box(pvx + rm * math.sin(a), pvy - rm * math.cos(a), 1.5, 112, 0.006, M_DARKINK, back=-0.07, rot=a)
    cyl(pvx, by + 14 + 150, 26, 0.07, M_BLACK, back=-0.025, bevel=0.01)
    x, z = P(bx + W / 2, by + Hh / 2); bpy.ops.mesh.primitive_plane_add(size=1, location=(x, -0.15, z), rotation=(PI / 2, 0, 0)); g = bpy.context.object; g.scale = (2.52, 1.6, 1); g.data.materials.append(M_GLASS)
def lamp(px, py, col, on):
    box(px, py, 40, 31, 0.05, M_BLACK, bevel=0.01); box(px, py, 31, 22, 0.05, lampmat(col) if on else M_OFFBTN, back=-0.05, bevel=0.018)
def seg(px, py, s, on=True, w=64):
    box(px, py, w, 25, 0.02, M_LEDWIN, bevel=0.004); text(s, px, py, 0.17, M_RED if on else M_REDDIM, font=F_M, back=-0.021)
def leds(px, py, n):
    for i in range(5):
        x, z = P(px + (i - 2) * 12, py); bpy.ops.mesh.primitive_uv_sphere_add(radius=0.038, location=(x, -0.012, z), segments=24, ring_count=12); o = bpy.context.object; o.scale = (1, 0.55, 1)
        fin(o, M_GREEN if i < n else M_GREENOFF, smooth=True)

# ---------- the unit ----------
box(680, 300, 1272, 600, 0.12, M_PLATE, back=0.12, bevel=0.012)
for ex in (22, 1338):
    box(ex, 300, 44, 600, 0.15, M_EAR, back=0.12, bevel=0.012)
    for ey in (62, 538): box(ex, ey, 17, 30, 0.004, M_HOLE, back=-0.03, bevel=0.085)
for sx, sy, a in ((60, 15, .5), (1300, 15, 1.2), (60, 585, 1.9), (1300, 585, .2)): screw(sx, sy, a)
text("MAX MATCH", 74, 34, 0.235, align="LEFT", spacing=1.32); text("VOCAL MATCHING PROCESSOR", 76, 60, 0.07, align="LEFT", spacing=1.5)
box(1024, 38, 524, 26, 0.02, M_LEDWIN, bevel=0.004); text("NOT MATCHED   REF IS MONO - NO WIDTH   16 KHZ: 8.7 DB OFF, 6 DB APPLIED", 1024, 38, 0.092, M_RED, font=F_M, back=-0.021)
# reference
outline(74, 84, 374, 290, gap=(16, 118)); text("REFERENCE", 141, 84, 0.085, spacing=1.35)
x, z = P(224, 130); bpy.ops.mesh.primitive_plane_add(size=1, location=(x, -0.003, z), rotation=(PI / 2, 0.012, 0)); tp = bpy.context.object; tp.scale = (2.6, 0.5, 1); tp.data.materials.append(textured("tape", os.path.join(HERE, "tape.png"), 0.0, 0.8))
box(170, 204, 114, 68, 0.05, M_BLACK, bevel=0.012); box(170, 204, 100, 54, 0.06, lampmat((1.0, 0.03, 0.01), 0.75), back=-0.05, bevel=0.02); text("MATCH", 170, 204, 0.15, M_WHITE, spacing=1.35, back=-0.118)
for by, s in ((187, "LOAD"), (221, "CLEAR")): box(288, by, 92, 26, 0.06, M_GREY, bevel=0.012); text(s, 288, by, 0.08, M_DARKINK, spacing=1.3, back=-0.061)
# meters
vu(394, 92, "vu_input.png", -4); vu(690, 92, "vu_output.png", -2)
# master
outline(986, 84, 1286, 290, gap=(16, 92)); text("MASTER", 1040, 84, 0.085, spacing=1.35)
knob(1066, 164, 42, 1.0, big=True); text("MATCH", 1066, 243, 0.105, spacing=1.3)
text("YOURS", 1158, 137, 0.07, spacing=1.3); text("MATCHED", 1258, 137, 0.07, spacing=1.3)
cyl(1205, 137, 10, 0.03, M_CHROME, verts=6, smooth=False)
x, z = P(1205, 137); tl = 0.62; bpy.ops.mesh.primitive_cylinder_add(vertices=32, radius=0.036, depth=0.36, location=(x + 0.18 * math.sin(tl), -0.03 - 0.18 * math.cos(tl), z), rotation=(PI / 2, 0, tl)); fin(bpy.context.object, M_CHROME, smooth=True)
bpy.ops.mesh.primitive_uv_sphere_add(radius=0.06, location=(x + 0.36 * math.sin(tl), -0.03 - 0.36 * math.cos(tl), z)); fin(bpy.context.object, M_CHROME, smooth=True)
seg(1212, 180, "+4.0"); text("OUTPUT dB", 1212, 204, 0.07, spacing=1.3)
# rule and the six sections
box(680, 317, 1212, 1.8, 0.0015, M_INK)
outline(74, 338, 1286, 578, gap=(16, 150)); text("MATCH SECTIONS", 157, 338, 0.085, spacing=1.35)
SEC = [("TONE", (0.0, 0.42, 1.0), 1.0, "1.1", "dB OFF", 4, True), ("DYNAMICS", (0.0, 0.85, 0.16), 1.0, "4.1", "dB SPREAD", 4, True), ("DE-ESS", (1, 1, 1), 0.0, "- -", "NOT NEEDED", 0, False),
       ("DELAY", (1.0, 0.02, 0.30), 1.0, "375", "MS", 5, True), ("REVERB", (0.02, 0.12, 1.0), 1.0, "1.2", "SEC", 5, True), ("WIDTH", (1, 1, 1), 0.0, "- -", "REF MONO", 0, False)]
for i, (n, c, fr, v, u, k, on) in enumerate(SEC):
    cx = 180 + i * 200
    lamp(cx, 364, c, on); text(n, cx, 390, 0.105, spacing=1.3); knob(cx, 466, 34, fr); seg(cx, 528, v, on); text(u, cx, 549, 0.066, spacing=1.3); leds(cx, 564, k)
x, z = P(1240, 587); bpy.ops.mesh.primitive_uv_sphere_add(radius=0.04, location=(x, -0.012, z)); o = bpy.context.object; o.scale = (1, 0.55, 1); fin(o, M_RED, smooth=True); text("POWER", 1268, 587, 0.06, spacing=1.3)

# ---------- light, camera, render ----------
def area(loc, size, energy, col=(1, 1, 1)):
    l = bpy.data.lights.new("a", "AREA"); l.size = size; l.energy = energy; l.color = col; o = bpy.data.objects.new("a", l); S.collection.objects.link(o); o.location = loc
    o.rotation_euler = (Vector((0, 0, 0)) - Vector(loc)).to_track_quat("-Z", "Y").to_euler(); return o
area((-6.0, -7.0, 8.5), 9.0, 950); area((7.5, -8.0, -4.0), 8.0, 160, (0.85, 0.92, 1.0)); area((1.5, -6, 9.5), 7.0, 260); area((-3.0, -15, 4.0), 14.0, 230)
w = bpy.data.worlds.new("w"); S.world = w; w.use_nodes = True; w.node_tree.nodes["Background"].inputs[0].default_value = (0.20, 0.205, 0.22, 1); w.node_tree.nodes["Background"].inputs[1].default_value = 1.0
cam = bpy.data.cameras.new("c"); cam.type = "ORTHO"; cam.ortho_scale = 13.6; co = bpy.data.objects.new("c", cam); S.collection.objects.link(co); co.location = (0, -12, 0); co.rotation_euler = (PI / 2, 0, 0); S.camera = co
S.render.engine = "CYCLES"; S.cycles.device = "CPU"; S.cycles.samples = SMP; S.cycles.use_denoising = True
S.render.resolution_x = 2720; S.render.resolution_y = 1200; S.render.resolution_percentage = PCT; S.render.film_transparent = False
S.view_settings.exposure = 0.25; S.view_settings.view_transform = "Standard"; S.view_settings.look = "None"
S.render.filepath = OUT; bpy.ops.render.render(write_still=True)

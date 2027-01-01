# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only
"""The interface's pictures, rendered with Blender 4.5 (Cycles). No outside images, textures or fonts.

    <blender> -b --factory-startup --python tools/ui/render_ui.py -- --out Resources/ui [--preview] [--only panel|knobs|drawer]

The whole front is one scene, so shadows, bounced light and the lamps' glow fall where they would. It is rendered from
straight above; every part is sheared, y' = y + LEAN z, so that a little of its lower side shows while its top stays true
to shape. The editor draws everything that moves or is lettered: needle, scales, pointers, text. Positions are those of
Source/PluginLayout.h, in the editor's units; SCALE pixels each.

  panel.jpg       the front, all buttons dark
  panel_lit.jpg   the same with every button lit: the editor copies the lit ones from here
  knob_<n>.jpg    Gain's surroundings (KNOB_CROP square) with the grip turned by n / KNOB_STEPS of one flute. The flutes
                  repeat, so these few pictures are a full turn. Peak Reduction's: peak_<n>.jpg
  drawer.jpg      the analysis panel's frame and screen
  glass.png       the meter's cover glass, laid over the needle

The helpers (mesh, PNG and material basics) come from the sister project Eburklang Opto.
"""
import argparse, math, os, struct, sys, tempfile, time, zlib
import bmesh, bpy
import numpy as np
from mathutils import Matrix, Vector

# ----------------------------------------------------------------------------- layout: keep equal to Source/PluginLayout.h
WIDTH, HEIGHT, DRAWER = 800, 400, 230
SCALE = 3
UNITS = 50.0                         # editor units per Blender unit
LEAN = 0.20
KNOBS = {'knob': (130, 216), 'peak': (670, 216)}   # the centre of the cap's top
KNOB_CROP, KNOB_STEPS, FLUTES = 148, 8, 32
METER = (250, 62, 300, 176)
METER_FRAME = 17                     # the bezel's width
BADGE = (34, 15, 230, 30)
BUTTONS = [(330 + 110 * i, y, 110, 28) for y in (256, 328) for i in range(2)] + \
          [(330, 292, 66, 28), (396, 292, 88, 28), (484, 292, 66, 28)] + \
          [(596 + 56 * i, 16, 56, 28) for i in range(3)] + \
          [(46, 354, 168, 28), (678, 354, 76, 28)]  # Tolerance, a bar that is lit as far as it is set, and REDRAW
SCREWS = [(15, 15), (785, 15), (15, 385), (785, 385)]
SCREEN = (26, 14, 748, 198)          # in the drawer
TAB = (368, 381, 64, 40)             # opens the drawer; runs on below the front's edge


def srgb_to_lin(c):
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def hex_lin(h, mult=1.0):
    h = h.lstrip('#')
    return tuple(srgb_to_lin(int(h[i:i + 2], 16) / 255.0) * mult for i in (0, 2, 4)) + (1.0,)


def png_read(path):
    data = open(path, 'rb').read()
    assert data[:8] == b'\x89PNG\r\n\x1a\n'
    pos, idat, w = 8, b'', 0
    while pos < len(data):
        ln, = struct.unpack('>I', data[pos:pos + 4]); typ = data[pos + 4:pos + 8]
        body = data[pos + 8:pos + 8 + ln]; pos += 12 + ln
        if typ == b'IHDR':
            w, h, bd, ct = struct.unpack('>IIBB', body[:10]); assert bd == 8 and ct in (2, 6) and body[12] == 0
        elif typ == b'IDAT':
            idat += body
    ch = 4 if ct == 6 else 3
    raw = np.frombuffer(zlib.decompress(idat), np.uint8)
    stride = w * ch
    out = np.zeros((h, stride), np.uint8)
    prev = np.zeros(stride, np.int32)
    for y in range(h):
        row = raw[y * (stride + 1):(y + 1) * (stride + 1)]
        f = row[0]; cur = row[1:].astype(np.int32)
        if f == 1:
            for i in range(ch, stride):
                cur[i] = (cur[i] + cur[i - ch]) & 255
        elif f == 2:
            cur = (cur + prev) & 255
        elif f == 3:
            for i in range(stride):
                l = cur[i - ch] if i >= ch else 0
                cur[i] = (cur[i] + ((l + prev[i]) >> 1)) & 255
        elif f == 4:
            for i in range(stride):
                a = cur[i - ch] if i >= ch else 0; b = prev[i]; c = prev[i - ch] if i >= ch else 0
                p = a + b - c; pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                cur[i] = (cur[i] + pr) & 255
        out[y] = cur; prev = cur
    img = out.reshape(h, w, ch)
    if ch == 3:
        img = np.concatenate([img, np.full((h, w, 1), 255, np.uint8)], axis=2)
    return img


def png_write(path, img):
    h, w, ch = img.shape
    ct = 6 if ch == 4 else 2
    raw = b''.join(b'\x00' + img[y].tobytes() for y in range(h))
    def chunk(t, b):
        c = struct.pack('>I', len(b)) + t + b
        return c + struct.pack('>I', zlib.crc32(t + b) & 0xffffffff)
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, ct, 0, 0, 0)) +
                chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


def add_area(sc, name, direction, power, size, dist=30.0):
    d = Vector(direction).normalized()
    ld = bpy.data.lights.new(name, 'AREA'); ld.shape = 'SQUARE'; ld.size = size; ld.energy = power
    ob = bpy.data.objects.new(name, ld); ob.location = d * dist
    ob.rotation_euler = (-d).to_track_quat('-Z', 'Y').to_euler()
    sc.collection.objects.link(ob)
    return ob


def render_to(sc, path):
    sc.render.filepath = path
    bpy.ops.render.render(write_still=True)


def new_mat(name):
    m = bpy.data.materials.new(name); m.use_nodes = True
    nt = m.node_tree
    for n in list(nt.nodes):
        if n.type != 'OUTPUT_MATERIAL':
            nt.nodes.remove(n)
    return m, nt, nt.nodes['Material Output']


def principled(nt):
    return nt.nodes.new('ShaderNodeBsdfPrincipled')


def flat_mat(name, rgba, rough=0.8, spec=0.0):
    m, nt, out = new_mat(name); b = principled(nt); b.inputs['Base Color'].default_value = rgba
    b.inputs['Roughness'].default_value = rough; b.inputs['Specular IOR Level'].default_value = spec
    nt.links.new(b.outputs[0], out.inputs[0]); return m


def metal_mat(name, lin, rough, metallic=1.0):
    m, nt, out = new_mat(name); b = principled(nt); b.inputs['Base Color'].default_value = (lin[0], lin[1], lin[2], 1)
    b.inputs['Metallic'].default_value = metallic; b.inputs['Roughness'].default_value = rough
    nt.links.new(b.outputs[0], out.inputs[0]); return m


def lathe(name, profile, mat_ids, nseg=360, sharp_rings=True, smooth_rings=()):
    """Solid of revolution about Z. profile = [(r, z), ...]; mat_ids[i] for the band from point i to i + 1."""
    verts, rings = [], []
    for (r, z) in profile:
        if r < 1e-9:
            rings.append([len(verts)]); verts.append((0.0, 0.0, z))
        else:
            idx = []
            for j in range(nseg):
                a = 2 * math.pi * j / nseg; idx.append(len(verts)); verts.append((r * math.cos(a), r * math.sin(a), z))
            rings.append(idx)
    faces, fm = [], []
    for i in range(len(profile) - 1):
        A, B = rings[i], rings[i + 1]
        for j in range(nseg):
            j1 = (j + 1) % nseg
            if len(A) == 1:
                faces.append((A[0], B[j], B[j1]))
            elif len(B) == 1:
                faces.append((A[j], B[0], A[j1]))
            else:
                faces.append((A[j], B[j], B[j1], A[j1]))
            fm.append(mat_ids[i])
    me = bpy.data.meshes.new(name); me.from_pydata(verts, [], faces)
    me.update()
    me.polygons.foreach_set('use_smooth', [True] * len(me.polygons))
    me.polygons.foreach_set('material_index', fm)
    if sharp_rings:
        ringof = {}
        for ri, idx in enumerate(rings):
            for v in idx:
                ringof[v] = ri
        for e in me.edges:
            a, b = e.vertices
            if ringof[a] == ringof[b] and len(rings[ringof[a]]) > 1 and ringof[a] not in smooth_rings:
                e.use_edge_sharp = True
    me.update()
    return me, rings


def link(sc, name, me, loc=(0, 0, 0), mats=()):
    ob = bpy.data.objects.new(name, me); ob.location = loc
    for m in mats:
        me.materials.append(m)
    sc.collection.objects.link(ob)
    return ob


def box_mesh(name, x0, x1, y0, y1, z0, z1):
    v = [(x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0), (x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)]
    f = [(0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)]
    me = bpy.data.meshes.new(name); me.from_pydata(v, [], f); me.update(); return me


def prism_mesh(name, poly, z0, z1):
    bm = bmesh.new()
    vs = [bm.verts.new((x, y, z0)) for x, y in poly]
    fc = bm.faces.new(vs)
    r = bmesh.ops.extrude_face_region(bm, geom=[fc])
    for ve in [e for e in r['geom'] if isinstance(e, bmesh.types.BMVert)]:
        ve.co.z = z1
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new(name); bm.to_mesh(me); bm.free(); return me


def rounded_rect_poly(w, h, r, n=12):
    pts = []
    for cx, cy, a0 in ((w / 2 - r, h / 2 - r, 0), (-w / 2 + r, h / 2 - r, 90), (-w / 2 + r, -h / 2 + r, 180),
                       (w / 2 - r, -h / 2 + r, 270)):
        for i in range(n + 1):
            a = math.radians(a0 + 90.0 * i / n)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def screw_head_mesh(sc, name, dia, mat):
    """Pan-head cross-recess screw, base at z = 0: built, cross cut with a boolean, baked."""
    R = dia / 2; H = 0.42 * dia; zw = 0.22 * H; n = 2.6
    prof = [(0, H)]
    for k in range(1, 22):
        t = k / 21.0
        prof.append((R * t, zw + (H - zw) * (1 - t ** n) ** (1 / n)))
    prof.append((R, 0.0))
    me, _ = lathe(name, prof, [0] * (len(prof) - 1), nseg=48, sharp_rings=False)
    ob = link(sc, name, me, mats=[mat])
    cut = bpy.data.collections.new('cross_' + name); sc.collection.children.link(cut)
    L = 0.64 * dia; W = 0.15 * dia
    for i, (sx, sy) in enumerate(((L, W), (W, L))):
        bm = box_mesh('c%d' % i, -sx / 2, sx / 2, -sy / 2, sy / 2, H * 0.5, H + 0.1)
        co = bpy.data.objects.new('c%d' % i, bm); cut.objects.link(co); co.hide_render = True
    md = ob.modifiers.new('cross', 'BOOLEAN'); md.operation = 'DIFFERENCE'; md.operand_type = 'COLLECTION'
    md.collection = cut; md.solver = 'EXACT'
    dg = bpy.context.evaluated_depsgraph_get()
    baked = bpy.data.meshes.new_from_object(ob.evaluated_get(dg))
    for o in list(cut.objects):
        bpy.data.objects.remove(o)
    bpy.data.collections.remove(cut)
    bpy.data.objects.remove(ob)
    baked.name = name + '_baked'
    return baked


# ----------------------------------------------------------------------------- scene
def at(x, y, height=HEIGHT):
    """Editor units (y down) to Blender units, the picture's middle at 0."""
    return (x - WIDTH / 2) / UNITS, (height / 2 - y) / UNITS


def new_scene(height, samples, scale):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.render.engine = 'CYCLES'
    cy = sc.cycles
    try:
        prefs = bpy.context.preferences.addons['cycles'].preferences
        prefs.compute_device_type = 'METAL'
        prefs.get_devices()
        for d in prefs.devices:
            d.use = d.type != 'CPU'
        cy.device = 'GPU' if any(d.use for d in prefs.devices) else 'CPU'
    except Exception as e:
        print('no GPU:', e)
    cy.samples = samples
    cy.use_adaptive_sampling = True
    cy.adaptive_threshold = 0.006
    cy.use_denoising = True
    cy.denoiser = 'OPENIMAGEDENOISE'
    cy.denoising_input_passes = 'RGB_ALBEDO_NORMAL'
    cy.max_bounces = 8
    cy.sample_clamp_indirect = 4.0
    cy.seed = 1
    r = sc.render
    r.resolution_x, r.resolution_y, r.resolution_percentage = WIDTH * scale, height * scale, 100
    r.filter_size = 1.2
    r.image_settings.file_format = 'PNG'
    r.image_settings.color_mode = 'RGB'
    sc.view_settings.view_transform = 'Standard'
    sc.display_settings.display_device = 'sRGB'
    cam = bpy.data.cameras.new('cam')
    cam.type, cam.ortho_scale, cam.clip_end = 'ORTHO', max(WIDTH, height) / UNITS, 100
    ob = bpy.data.objects.new('cam', cam)
    ob.location = (0, 0, 20)
    sc.collection.objects.link(ob)
    sc.camera = ob
    # A window at the upper left, a weak fill from the lower right, and two bright strips that only metal shows.
    add_area(sc, 'key', (-0.66, 0.86, 0.95), 5600, 6)
    add_area(sc, 'fill', (0.9, -0.5, 0.9), 260, 20)
    add_area(sc, 'strip1', (-1.0, 0.25, 0.55), 1100, 4)
    add_area(sc, 'strip2', (0.9, 0.9, 0.7), 900, 3)
    add_area(sc, 'softbox', (-0.30, 0.42, 1.0), 620, 9, 17)
    world = bpy.data.worlds.new('w')
    world.use_nodes = True
    sc.world = world
    nt = world.node_tree
    nt.nodes.clear()
    N, L = nt.nodes.new, nt.links.new
    tc, sep, ramp, bg, out = (N('ShaderNode' + k) for k in ('TexCoord', 'SeparateXYZ', 'ValToRGB', 'Background', 'OutputWorld'))
    el = ramp.color_ramp.elements
    el[0].position, el[0].color = 0.0, (0.02, 0.02, 0.022, 1)
    el[1].position, el[1].color = 1.0, (0.20, 0.205, 0.215, 1)
    mid = el.new(0.45)
    mid.color = (0.10, 0.10, 0.105, 1)
    L(tc.outputs['Generated'], sep.inputs[0])
    L(sep.outputs['Z'], ramp.inputs['Fac'])
    L(ramp.outputs['Color'], bg.inputs['Color'])
    L(bg.outputs[0], out.inputs[0])
    return sc


def lean(sc):
    em = bpy.data.objects.new('lean', None)
    sc.collection.objects.link(em)
    shear = Matrix.Identity(4)
    shear[1][2] = LEAN
    for ob in list(sc.objects):
        if ob.type == 'MESH' and ob.parent is None:
            ob.parent, ob.matrix_parent_inverse = em, shear


def bevel(ob, width, segments=3):
    m = ob.modifiers.new('bevel', 'BEVEL')
    m.width, m.segments, m.limit_method, m.angle_limit = width, segments, 'ANGLE', math.radians(35)
    m.harden_normals = False


def cut_out(ob, mesh, loc=(0, 0, 0)):
    tool = bpy.data.objects.new('cut', mesh)
    tool.location = loc
    bpy.context.scene.collection.objects.link(tool)
    tool.hide_render = True
    m = ob.modifiers.new('cut', 'BOOLEAN')
    m.operation, m.object, m.solver = 'DIFFERENCE', tool, 'EXACT'


# ----------------------------------------------------------------------------- materials
class Nodes:
    """A material's nodes with less ceremony: numbers and sockets alike as inputs."""

    def __init__(self, name):
        self.material, self.nt, self.out = new_mat(name)
        self.surface = principled(self.nt)
        self.nt.links.new(self.surface.outputs[0], self.out.inputs[0])
        self.place = self.nt.nodes.new('ShaderNodeTexCoord').outputs['Object']

    def put(self, socket, value):
        if isinstance(value, bpy.types.NodeSocket):
            self.nt.links.new(value, socket)
        else:
            socket.default_value = value

    def set(self, **values):
        for name, value in values.items():
            self.put(self.surface.inputs[name.replace('_', ' ')], value)

    def math(self, op, *args):
        n = self.nt.nodes.new('ShaderNodeMath')
        n.operation = op
        for socket, value in zip(n.inputs, args):
            self.put(socket, value)
        return n.outputs[0]

    def noise(self, scale, detail=2, vector=None):
        n = self.nt.nodes.new('ShaderNodeTexNoise')
        n.inputs['Scale'].default_value, n.inputs['Detail'].default_value = scale, detail
        self.put(n.inputs['Vector'], vector or self.place)
        return n.outputs['Fac']

    def xyz(self):
        s = self.nt.nodes.new('ShaderNodeSeparateXYZ')
        self.put(s.inputs[0], self.place)
        return s.outputs

    def vector(self, x=0.0, y=0.0, z=0.0):
        c = self.nt.nodes.new('ShaderNodeCombineXYZ')
        for socket, value in zip(c.inputs, (x, y, z)):
            self.put(socket, value)
        return c.outputs[0]

    def mix(self, a, b, amount):
        n = self.nt.nodes.new('ShaderNodeMix')
        n.data_type = 'RGBA'
        self.put(n.inputs['Factor'], amount)
        self.put(n.inputs['A'], a)
        self.put(n.inputs['B'], b)
        return n.outputs['Result']

    def bump(self, height, strength, distance):
        n = self.nt.nodes.new('ShaderNodeBump')
        n.inputs['Strength'].default_value, n.inputs['Distance'].default_value = strength, distance
        self.put(n.inputs['Height'], height)
        self.put(self.surface.inputs['Normal'], n.outputs[0])


def powder_coat():
    """Green powder coat on steel: a fine, sandy relief over a slight orange peel, with a few grains that catch the light."""
    m = Nodes('powder coat')
    sand, grit, peel, broad = m.noise(34, 3), m.noise(85, 2), m.noise(5.0, 2), m.noise(0.45, 4)
    relief = m.math('ADD', m.math('MULTIPLY', sand, 1.0), m.math('MULTIPLY', grit, 0.45))
    shade = m.math('ADD', m.math('MULTIPLY_ADD', relief, 1.1, -0.42), m.math('MULTIPLY', broad, 0.22))
    m.set(Base_Color=m.mix(hex_lin('#12261f'), hex_lin('#2f5446'), shade), Metallic=0.30,
          Roughness=m.math('MULTIPLY_ADD', broad, 0.14, 0.36), Specular_IOR_Level=0.5)
    m.bump(m.math('MULTIPLY_ADD', peel, 1.5, relief), 0.42, 0.022)
    return m.material


def phenolic(name, rough=0.32, worn=0.0):
    """Moulded black phenolic: faintly mottled, a little greyer where fingers have been."""
    m = Nodes(name)
    fine, patches = m.noise(70, 4), m.noise(3.0, 4)
    m.set(Base_Color=m.mix(hex_lin('#070708'), hex_lin('#171513'), m.math('MULTIPLY', patches, 0.6 + worn)),
          Roughness=m.math('ADD', m.math('MULTIPLY_ADD', fine, 0.10, rough - 0.08), m.math('MULTIPLY', patches, 0.10)),
          Specular_IOR_Level=0.55)
    m.bump(fine, 0.05, 0.01)
    return m.material


def spun(name, colour=(0.80, 0.80, 0.79)):
    """Aluminium turned on a lathe: fine rings, and the highlight that runs out from the middle both ways."""
    m = Nodes(name)
    x, y, _ = m.xyz()
    r = m.math('SQRT', m.math('ADD', m.math('MULTIPLY', x, x), m.math('MULTIPLY', y, y)))
    rings = m.noise(1.0, 3, m.vector(m.math('MULTIPLY', r, 95.0)))
    tangent = m.nt.nodes.new('ShaderNodeTangent')
    tangent.direction_type, tangent.axis = 'RADIAL', 'Z'
    m.set(Base_Color=(*colour, 1), Metallic=1.0, Roughness=m.math('MULTIPLY_ADD', rings, 0.16, 0.20), Anisotropic=0.80)
    m.put(m.surface.inputs['Tangent'], tangent.outputs[0])
    m.bump(rings, 0.10, 0.006)
    return m.material


def brushed(name, colour=(0.55, 0.38, 0.16), rough=0.36):
    """Metal brushed along x."""
    m = Nodes(name)
    x, y, _ = m.xyz()
    lines = m.noise(1.0, 4, m.vector(m.math('MULTIPLY', x, 1.3), m.math('MULTIPLY', y, 90.0)))
    m.set(Base_Color=(*colour, 1), Metallic=1.0, Roughness=m.math('MULTIPLY_ADD', lines, 0.20, rough - 0.08), Anisotropic=0.5)
    m.bump(lines, 0.16, 0.006)
    return m.material


def lamp_cap(lit):
    """A button's translucent cap. Lit: a small lamp behind its middle."""
    m = Nodes('cap')
    x, y, _ = m.xyz()
    far = m.math('ADD', m.math('POWER', m.math('DIVIDE', x, 1.15), 2.0), m.math('POWER', m.math('DIVIDE', y, 0.40), 2.0))
    glow = m.math('EXPONENT', m.math('MULTIPLY', far, -1.0))
    m.set(Base_Color=hex_lin('#b06f1c' if lit else '#2b2721'), Roughness=m.math('MULTIPLY_ADD', m.noise(60, 3), 0.1, 0.24),
          Specular_IOR_Level=0.5, Coat_Weight=0.3, Coat_Roughness=0.1)
    if lit:
        m.set(Emission_Color=m.mix(hex_lin('#f07a12'), hex_lin('#ffc35e'), glow), Emission_Strength=m.math('MULTIPLY_ADD', glow, 0.50, 0.14))
    return m.material


def meter_face():
    """Cream card, lit by a warm lamp below its middle."""
    m = Nodes('face')
    x, y, _ = m.xyz()
    dx, dy = m.math('DIVIDE', x, 2.9), m.math('DIVIDE', m.math('ADD', y, 1.5), 2.0)
    glow = m.math('EXPONENT', m.math('MULTIPLY', m.math('ADD', m.math('MULTIPLY', dx, dx), m.math('MULTIPLY', dy, dy)), -1.0))
    paper = m.noise(90, 6)
    m.set(Base_Color=m.mix(hex_lin('#e3d5b0'), hex_lin('#f0e6ca'), paper), Roughness=0.75, Specular_IOR_Level=0.2,
          Emission_Color=hex_lin('#ffcf88'), Emission_Strength=m.math('MULTIPLY_ADD', glow, 0.40, 0.07))
    m.bump(paper, 0.08, 0.005)
    return m.material


def screen_material():
    m = Nodes('screen')
    m.set(Base_Color=hex_lin('#050808'), Roughness=0.30, Specular_IOR_Level=0.14)
    return m.material


# ----------------------------------------------------------------------------- parts
def plate(sc, height, holes=()):
    ob = link(sc, 'plate', box_mesh('plate', -WIDTH / 2 / UNITS + 0.02, WIDTH / 2 / UNITS - 0.02, -height / 2 / UNITS + 0.02,
                                    height / 2 / UNITS - 0.02, -0.3, 0.0), mats=[powder_coat()])
    for x, y, w, h, radius in holes:
        cx, cy = at(x + w / 2, y + h / 2, height)
        cut_out(ob, prism_mesh('hole', rounded_rect_poly(w / UNITS, h / UNITS, radius / UNITS), -1, 1), (cx, cy, 0))
    bevel(ob, 0.05, 4)
    return ob


def screws(sc, places, height):
    steel = brushed('steel', (0.62, 0.61, 0.58), 0.30)
    head = screw_head_mesh(sc, 'screw', 0.25, steel)
    washer, _ = lathe('washer', [(0.0, 0.03), (0.165, 0.03), (0.18, 0.015), (0.18, 0.0)], [0] * 3, 96)
    washer.materials.append(steel)
    for i, (x, y) in enumerate(places):
        px, py = at(x, y, height)
        link(sc, 'washer', washer, (px, py, 0))
        link(sc, 'screw', head, (px, py, 0.03)).rotation_euler = (0, 0, math.radians(20 + 47 * i))


def knob(sc, x, y, turned):
    """A fluted black cap on a skirt, with a turned aluminium plate in its top. (x, y): the plate's middle."""
    grip, skirt, low, high, edge = 0.84, 1.16, 0.12, 0.62, 0.05
    px, py = at(x, y)
    py -= LEAN * high
    profile = [(0.0, high), (0.62, high)] + [(0.62, high + 0.022)] + [(grip - edge, high + 0.022)]
    top = high + 0.022
    profile += [(grip - edge + edge * math.sin(math.radians(t)), top - edge + edge * math.cos(math.radians(t))) for t in (18, 36, 54, 72)]
    walls = len(profile)
    steps = 10
    profile += [(grip + 0.15 * k / steps, top - edge - (top - edge - low) * k / steps) for k in range(steps + 1)]
    me, rings = lathe('grip', profile, [0] * (len(profile) - 1), 768, smooth_rings=set(range(4, len(profile) - 1)))
    for ring in range(walls, len(rings)):
        depth = 0.075 * min(1.0, (ring - walls + 1) / 2.5)
        for i in rings[ring]:
            v = me.vertices[i].co
            a, r = math.atan2(v.y, v.x), math.hypot(v.x, v.y)
            r -= depth * (0.5 + 0.5 * math.cos(FLUTES * (a - turned))) ** 1.5
            v.x, v.y = r * math.cos(a), r * math.sin(a)
    me.update()
    link(sc, 'grip', me, (px, py, 0), [phenolic('grip', 0.30, 0.25)])
    metal, _ = lathe('inlay', [(0.0, high + 0.014), (0.585, high + 0.014), (0.61, high - 0.002), (0.61, high - 0.02)], [0] * 3, 360)
    link(sc, 'inlay', metal, (px, py, 0), [spun('inlay')])
    base, _ = lathe('skirt', [(0.8, low), (skirt - 0.06, low), (skirt - 0.02, low - 0.018), (skirt, low - 0.06), (skirt, 0.0)], [0] * 4, 360, smooth_rings={2})
    link(sc, 'skirt', base, (px, py, 0), [phenolic('skirt', 0.24)])


def meter(sc):
    x, y, w, h = METER
    px, py = at(x + w / 2, y + h / 2)
    ww, wh, tall = (w - 2 * METER_FRAME) / UNITS, (h - 2 * METER_FRAME) / UNITS, 0.26
    link(sc, 'face', prism_mesh('face', rounded_rect_poly(ww + 0.3, wh + 0.3, 0.15), -0.16, -0.10), (px, py, 0), [meter_face()])
    frame = link(sc, 'frame', prism_mesh('frame', rounded_rect_poly(w / UNITS, h / UNITS, 0.20), -0.2, tall), (px, py, 0), [phenolic('frame', 0.27)])
    cut_out(frame, prism_mesh('window', rounded_rect_poly(ww, wh, 0.10), -1, 1), (px, py, 0))
    bevel(frame, 0.045, 4)
    steel = brushed('small', (0.62, 0.61, 0.58), 0.30)
    head = screw_head_mesh(sc, 'small', 0.13, steel)
    for i, (sx, sy) in enumerate(((-1, 1), (1, 1), (-1, -1), (1, -1))):
        link(sc, 'small', head, (px + sx * (w / 2 - 8.5) / UNITS, py + sy * (h / 2 - 8.5) / UNITS, tall)).rotation_euler = (0, 0, 0.5 + i)


def badge(sc):
    x, y, w, h = BADGE
    px, py = at(x + w / 2, y + h / 2)
    ob = link(sc, 'badge', prism_mesh('badge', rounded_rect_poly(w / UNITS, h / UNITS, 0.06), 0, 0.05), (px, py, 0), [brushed('brass')])
    bevel(ob, 0.018, 3)


def button(sc, x, y, w, h, lit):
    px, py = at(x + w / 2, y + h / 2)
    frame = link(sc, 'bezel', prism_mesh('bezel', rounded_rect_poly((w - 2) / UNITS, h / UNITS, 0.07), -0.1, 0.06), (px, py, 0), [phenolic('bezel', 0.35)])
    cut_out(frame, prism_mesh('hole', rounded_rect_poly((w - 8) / UNITS, (h - 6) / UNITS, 0.05), -1, 1), (px, py, 0))
    bevel(frame, 0.015, 2)
    cap = link(sc, 'cap', prism_mesh('cap', rounded_rect_poly((w - 9.5) / UNITS, (h - 7.5) / UNITS, 0.045), -0.1, 0.12), (px, py, 0), [lamp_cap(lit)])
    bevel(cap, 0.03, 4)


def tab(sc):
    """The drawer's tab: of the drawer's own material, so that the two look like one piece."""
    x, y, w, h = TAB
    px, py = at(x + w / 2, y + h / 2)
    ob = link(sc, 'tab', prism_mesh('tab', rounded_rect_poly(w / UNITS, h / UNITS, 0.11), -0.1, 0.10), (px, py, 0), [phenolic('tab', 0.27)])
    bevel(ob, 0.025, 4)


def front(sc, lit, turned=0.0):
    x, y, w, h = METER
    holes = [(x + 4, y + 4, w - 8, h - 8, 6)] + [(bx + 3, by + 2, bw - 6, bh - 4, 3) for bx, by, bw, bh in BUTTONS]
    plate(sc, HEIGHT, holes)
    screws(sc, SCREWS, HEIGHT)
    meter(sc)
    badge(sc)
    tab(sc)
    for place in KNOBS.values():
        knob(sc, *place, turned)
    for place in BUTTONS:
        button(sc, *place, lit)
    lean(sc)


def drawer(sc):
    """A phenolic frame that comes out from under the front (so it has no upper edge of its own), with a screen behind glass."""
    x, y, w, h = SCREEN
    above = 40
    px, py = at(x + w / 2, y + h / 2, DRAWER)
    fx, fy = at(WIDTH / 2, (DRAWER - above) / 2, DRAWER)
    frame = link(sc, 'frame', prism_mesh('frame', rounded_rect_poly((WIDTH - 1) / UNITS, (DRAWER + above - 1) / UNITS, 0.10), -0.2, 0.10),
                 (fx, fy, 0), [phenolic('frame', 0.27)])
    cut_out(frame, prism_mesh('window', rounded_rect_poly(w / UNITS, h / UNITS, 0.12), -1, 1), (px, py, 0))
    bevel(frame, 0.03, 4)
    link(sc, 'screen', prism_mesh('screen', rounded_rect_poly((w + 8) / UNITS, (h + 8) / UNITS, 0.1), -0.16, -0.08), (px, py, 0), [screen_material()])
    steel = brushed('small', (0.62, 0.61, 0.58), 0.30)
    head = screw_head_mesh(sc, 'small', 0.15, steel)
    for i, (sx, sy) in enumerate(((13, 16), (WIDTH - 13, 16), (13, DRAWER - 12), (WIDTH - 13, DRAWER - 12))):
        link(sc, 'small', head, (*at(sx, sy, DRAWER), 0.10)).rotation_euler = (0, 0, 0.4 + 1.3 * i)
    lean(sc)


# ----------------------------------------------------------------------------- pictures
def save(sc, path, quality=92):
    """Renders, and saves as JPEG with the colours untouched."""
    bpy.ops.render.render()
    st = sc.render.image_settings
    st.file_format, st.quality = 'JPEG', quality
    bpy.data.images['Render Result'].save_render(path, scene=sc)
    print('saved', os.path.basename(path), os.path.getsize(path) // 1024, 'kB')


def glass(path, scale):
    """Light on the meter's cover glass: a soft slanting band, a second thin one, and a haze towards the top."""
    w, h = (METER[2] - 2 * METER_FRAME) * scale, (METER[3] - 2 * METER_FRAME) * scale
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float64)
    u, v = xx / w, yy / h
    d = u * 0.75 + v * 0.55 - 0.34
    wide = 1 / (1 + np.exp((np.abs(d) - 0.13) / 0.012)) * (1 - 0.75 * v)
    thin = 1 / (1 + np.exp((np.abs(d - 0.24) - 0.022) / 0.008)) * (1 - 0.75 * v)
    a = np.clip(0.105 * wide + 0.06 * thin + 0.05 * (1 - v) ** 2, 0, 1)
    out = np.full((h, w, 4), 255, np.uint8)
    out[..., 3] = np.floor(a * 255 + np.random.default_rng(3).random(a.shape)).clip(0, 255)
    png_write(path, out)


def main():
    argv = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', default='Resources/ui')
    ap.add_argument('--only', choices=['panel', 'knobs', 'drawer'])
    ap.add_argument('--preview', action='store_true')
    args = ap.parse_args(argv)
    out = os.path.abspath(args.out)
    os.makedirs(out, exist_ok=True)
    scale, samples = (2, 48) if args.preview else (SCALE, 400)
    begun = time.time()

    if args.only in (None, 'panel'):
        for name, lit in (('panel', False), ('panel_lit', True)):
            sc = new_scene(HEIGHT, samples, scale)
            front(sc, lit)
            save(sc, os.path.join(out, name + '.jpg'))
        glass(os.path.join(out, 'glass.png'), scale)
    if args.only in (None, 'knobs') and not args.preview:
        for n in range(KNOB_STEPS):
            # Clockwise, as the dial turns; only the knob's own square is rendered.
            turned = -2 * math.pi / FLUTES * n / KNOB_STEPS
            sc = new_scene(HEIGHT, samples, scale)
            front(sc, False, turned)
            r = sc.render
            r.use_border = r.use_crop_to_border = True
            for name, (x, y) in KNOBS.items():
                r.border_min_x, r.border_max_x = (x - KNOB_CROP / 2) / WIDTH, (x + KNOB_CROP / 2) / WIDTH
                r.border_min_y, r.border_max_y = 1 - (y + KNOB_CROP / 2) / HEIGHT, 1 - (y - KNOB_CROP / 2) / HEIGHT
                save(sc, os.path.join(out, '%s_%d.jpg' % (name, n)))
    if args.only in (None, 'drawer'):
        sc = new_scene(DRAWER, samples, scale)
        drawer(sc)
        save(sc, os.path.join(out, 'drawer.jpg'))
    print('%.0f s' % (time.time() - begun))


main()

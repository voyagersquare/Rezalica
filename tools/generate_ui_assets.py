"""Generate 3D hardware UI assets for Rezalica using Blender 4.x (Cycles CPU).

Usage:
    blender --background --python tools/generate_ui_assets.py -- Resources

Produces:
    rocker_red_off.png   (320x128 RGBA) - matte black bezel + red concave rocker tilted OFF
    rocker_red_on.png    (320x128 RGBA) - matte black bezel + vivid red concave rocker tilted ON
    rocker_dark_off.png  (320x128 RGBA) - matte black bezel + dark gunmetal concave rocker tilted OFF
    rocker_dark_on.png   (320x128 RGBA) - matte black bezel + lit steel-grey concave rocker tilted ON
    knob_metal.png       (256x256 RGBA) - machined brushed aluminum rotary knob with knurled skirt
    chassis_screw.png    (96x96 RGBA)   - countersunk stainless steel Phillips chassis screw
    metal_plate.png      (512x512 RGB)  - seamless brushed anodized metal enclosure texture
"""

import math
import os
import sys
import bpy
import bmesh
from mathutils import Vector, Matrix


def parse_out_dir():
    argv = sys.argv
    if "--" in argv:
        idx = argv.index("--")
        if idx + 1 < len(argv):
            return os.path.abspath(argv[idx + 1])
    return os.path.abspath("Resources")


def clear_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)


def setup_cycles(scene, width, height, samples=48, transparent=True):
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = samples
    scene.cycles.use_adaptive_sampling = True
    scene.cycles.adaptive_threshold = 0.02
    scene.cycles.use_denoising = False  # keep sharp edges without oidn dependency issues
    scene.cycles.max_bounces = 6
    scene.cycles.diffuse_bounces = 3
    scene.cycles.glossy_bounces = 4
    scene.cycles.transparent_max_bounces = 4

    scene.render.resolution_x = width
    scene.render.resolution_y = height
    scene.render.resolution_percentage = 100
    scene.render.film_transparent = transparent
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGBA" if transparent else "RGB"
    scene.render.image_settings.compression = 15

    # AgX or Standard color management (Standard gives punchier UI red matching reference)
    scene.view_settings.view_transform = "Standard"
    scene.view_settings.look = "None"
    scene.view_settings.exposure = 0.0
    scene.view_settings.gamma = 1.0


def set_world_hdri_gradient(scene, top_color=(0.35, 0.37, 0.42, 1.0), bottom_color=(0.06, 0.06, 0.07, 1.0), strength=1.0):
    world = bpy.data.worlds.new("StudioWorld")
    scene.world = world
    world.use_nodes = True
    nt = world.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputWorld")
    bg = nt.nodes.new("ShaderNodeBackground")
    bg.inputs["Strength"].default_value = strength
    tex_coord = nt.nodes.new("ShaderNodeTexCoord")
    sep = nt.nodes.new("ShaderNodeSeparateXYZ")
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    ramp.color_ramp.elements[0].position = 0.0
    ramp.color_ramp.elements[0].color = bottom_color
    ramp.color_ramp.elements[1].position = 1.0
    ramp.color_ramp.elements[1].color = top_color
    nt.links.new(tex_coord.outputs["Generated"], sep.inputs["Vector"])
    nt.links.new(sep.outputs["Z"], ramp.inputs["Fac"])
    nt.links.new(ramp.outputs["Color"], bg.inputs["Color"])
    nt.links.new(bg.outputs["Background"], out.inputs["Surface"])


def add_area_light(name, location, target, energy, size_x, size_y, color=(1.0, 1.0, 1.0)):
    light_data = bpy.data.lights.new(name=name, type="AREA")
    light_data.energy = energy
    light_data.shape = "RECTANGLE"
    light_data.size = size_x
    light_data.size_y = size_y
    light_data.color = color
    light_obj = bpy.data.objects.new(name=name, object_data=light_data)
    bpy.context.collection.objects.link(light_obj)
    light_obj.location = Vector(location)
    direction = Vector(target) - light_obj.location
    light_obj.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()
    return light_obj


def add_ortho_camera(scene, ortho_scale, height=6.0):
    cam_data = bpy.data.cameras.new("OrthoCam")
    cam_data.type = "ORTHO"
    cam_data.ortho_scale = ortho_scale
    cam_data.clip_start = 0.1
    cam_data.clip_end = 100.0
    cam_obj = bpy.data.objects.new("OrthoCam", cam_data)
    bpy.context.collection.objects.link(cam_obj)
    cam_obj.location = (0.0, 0.0, height)
    cam_obj.rotation_euler = (0.0, 0.0, 0.0)
    scene.camera = cam_obj
    return cam_obj


def make_bezel_material():
    mat = bpy.data.materials.new("RockerBezel")
    mat.use_nodes = True
    nt = mat.node_tree
    bsdf = nt.nodes["Principled BSDF"]
    bsdf.inputs["Base Color"].default_value = (0.025, 0.026, 0.030, 1.0)
    bsdf.inputs["Metallic"].default_value = 0.12
    bsdf.inputs["Roughness"].default_value = 0.42
    bsdf.inputs["Specular IOR Level"].default_value = 0.55

    # Fine molded plastic grain bump
    tc = nt.nodes.new("ShaderNodeTexCoord")
    noise = nt.nodes.new("ShaderNodeTexNoise")
    noise.inputs["Scale"].default_value = 180.0
    noise.inputs["Detail"].default_value = 6.0
    noise.inputs["Roughness"].default_value = 0.65
    bump = nt.nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = 0.06
    bump.inputs["Distance"].default_value = 0.01
    nt.links.new(tc.outputs["Object"], noise.inputs["Vector"])
    nt.links.new(noise.outputs["Fac"], bump.inputs["Height"])
    nt.links.new(bump.outputs["Normal"], bsdf.inputs["Normal"])
    return mat


def make_cavity_material():
    mat = bpy.data.materials.new("Cavity")
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes["Principled BSDF"]
    bsdf.inputs["Base Color"].default_value = (0.005, 0.005, 0.006, 1.0)
    bsdf.inputs["Roughness"].default_value = 0.9
    bsdf.inputs["Specular IOR Level"].default_value = 0.1
    return mat


def make_rocker_material(base_rgb, roughness=0.28, emission_rgb=None, emission_strength=0.0):
    mat = bpy.data.materials.new("RockerActuator")
    mat.use_nodes = True
    nt = mat.node_tree
    bsdf = nt.nodes["Principled BSDF"]
    bsdf.inputs["Base Color"].default_value = (*base_rgb, 1.0)
    bsdf.inputs["Metallic"].default_value = 0.04
    bsdf.inputs["Roughness"].default_value = roughness
    bsdf.inputs["Specular IOR Level"].default_value = 0.65
    bsdf.inputs["Coat Weight"].default_value = 0.35
    bsdf.inputs["Coat Roughness"].default_value = 0.18
    if emission_rgb and emission_strength > 0.0:
        bsdf.inputs["Emission Color"].default_value = (*emission_rgb, 1.0)
        bsdf.inputs["Emission Strength"].default_value = emission_strength

    # Very subtle molded ABS micro-texture
    tc = nt.nodes.new("ShaderNodeTexCoord")
    noise = nt.nodes.new("ShaderNodeTexNoise")
    noise.inputs["Scale"].default_value = 140.0
    noise.inputs["Detail"].default_value = 4.0
    bump = nt.nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = 0.03
    bump.inputs["Distance"].default_value = 0.005
    nt.links.new(tc.outputs["Object"], noise.inputs["Vector"])
    nt.links.new(noise.outputs["Fac"], bump.inputs["Height"])
    nt.links.new(bump.outputs["Normal"], bsdf.inputs["Normal"])
    return mat


def create_beveled_frame(name, outer_w, outer_h, inner_w, inner_h, thickness, bevel_w=0.045):
    """Create a 3D molded rectangular rocker switch bezel with sloped outer rim and hollow inner cavity."""
    mesh = bpy.data.meshes.new(name)
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    bm = bmesh.new()

    def rect_loop(w, h, z):
        hx, hy = w * 0.5, h * 0.5
        return [
            bm.verts.new((-hx, -hy, z)),
            bm.verts.new((hx, -hy, z)),
            bm.verts.new((hx, hy, z)),
            bm.verts.new((-hx, hy, z)),
        ]

    # Bottom outer, stepped top outer (slightly tapered like real rocker housing), top inner, bottom inner
    b_out = rect_loop(outer_w, outer_h, 0.0)
    t_out = rect_loop(outer_w - 0.06, outer_h - 0.06, thickness)
    t_in = rect_loop(inner_w, inner_h, thickness)
    b_in = rect_loop(inner_w - 0.03, inner_h - 0.03, -0.05)

    for i in range(4):
        ni = (i + 1) % 4
        bm.faces.new((b_out[i], b_out[ni], t_out[ni], t_out[i]))
        bm.faces.new((t_out[i], t_out[ni], t_in[ni], t_in[i]))
        bm.faces.new((t_in[i], t_in[ni], b_in[ni], b_in[i]))

    bm.faces.new(tuple(reversed(b_out)))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(mesh)
    bm.free()

    bev = obj.modifiers.new("Bevel", "BEVEL")
    bev.width = bevel_w
    bev.segments = 4
    bev.limit_method = "ANGLE"
    bev.angle_limit = math.radians(30.0)

    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.shade_smooth()
    obj.select_set(False)
    return obj


def create_concave_rocker(name, width, height, depth, tilt_deg, curve_depth=0.055):
    """Create a classic concave curved rocker switch paddle matching the hardware reference image."""
    mesh = bpy.data.meshes.new(name)
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    bm = bmesh.new()

    nx = 20
    ny = 12
    hx, hy = width * 0.5, height * 0.5
    top_grid = []
    bot_grid = []
    for j in range(ny + 1):
        v = j / ny
        y = -hy + v * height
        # Subtle crosswise crown so highlights wrap gently around edges
        y_norm = (v - 0.5) * 2.0
        crown = 0.008 * (1.0 - y_norm * y_norm)
        t_row = []
        b_row = []
        for i in range(nx + 1):
            u = i / nx
            x = -hx + u * width
            # Parabolic concave saddle along X (classic O/I rocker switch feel!)
            x_norm = (u - 0.5) * 2.0
            saddle = curve_depth * (x_norm * x_norm)
            z_top = depth + saddle + crown
            z_bot = -0.18
            t_row.append(bm.verts.new((x, y, z_top)))
            b_row.append(bm.verts.new((x, y, z_bot)))
        top_grid.append(t_row)
        bot_grid.append(b_row)

    for j in range(ny):
        for i in range(nx):
            bm.faces.new((top_grid[j][i], top_grid[j][i + 1], top_grid[j + 1][i + 1], top_grid[j + 1][i]))
            bm.faces.new((bot_grid[j][i], bot_grid[j + 1][i], bot_grid[j + 1][i + 1], bot_grid[j][i + 1]))

    # Side walls
    for i in range(nx):
        bm.faces.new((bot_grid[0][i], bot_grid[0][i + 1], top_grid[0][i + 1], top_grid[0][i]))
        bm.faces.new((top_grid[ny][i], top_grid[ny][i + 1], bot_grid[ny][i + 1], bot_grid[ny][i]))
    for j in range(ny):
        bm.faces.new((bot_grid[j + 1][0], bot_grid[j][0], top_grid[j][0], top_grid[j + 1][0]))
        bm.faces.new((top_grid[j + 1][nx], top_grid[j][nx], bot_grid[j][nx], bot_grid[j + 1][nx]))

    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(mesh)
    bm.free()

    bev = obj.modifiers.new("Bevel", "BEVEL")
    bev.width = 0.022
    bev.segments = 3
    bev.limit_method = "ANGLE"
    bev.angle_limit = math.radians(35.0)

    obj.rotation_euler = (0.0, math.radians(tilt_deg), 0.0)
    obj.location = (0.0, 0.0, 0.14)

    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.shade_smooth()
    obj.select_set(False)
    return obj


def render_rocker_switch(out_path, actuator_rgb, is_on, is_red):
    clear_scene()
    scene = bpy.context.scene
    setup_cycles(scene, 320, 128, samples=64, transparent=True)
    set_world_hdri_gradient(scene, (0.28, 0.30, 0.34, 1.0), (0.04, 0.04, 0.05, 1.0), strength=0.65)
    add_ortho_camera(scene, ortho_scale=3.26, height=5.0)

    # Balanced upper-left studio lighting so red stays rich crimson (not salmon/coral)
    add_area_light("Key", (-2.6, 2.2, 4.2), (0.0, 0.0, 0.2), energy=95.0, size_x=3.2, size_y=2.2)
    add_area_light("Fill", (2.8, -1.5, 3.0), (0.0, 0.0, 0.15), energy=32.0, size_x=3.0, size_y=2.0, color=(0.90, 0.94, 1.0))
    add_area_light("TopRim", (-0.3, 2.8, 1.9), (0.0, 0.2, 0.2), energy=42.0, size_x=3.5, size_y=0.6)

    # Black recessed cavity floor under the rocker so deep gaps read cleanly
    bpy.ops.mesh.primitive_plane_add(size=1.0, location=(0.0, 0.0, 0.02))
    cav = bpy.context.active_object
    cav.scale = (2.75, 0.95, 1.0)
    cav.data.materials.append(make_cavity_material())

    # Matte black outer housing bezel
    bezel = create_beveled_frame("Bezel", outer_w=3.14, outer_h=1.20, inner_w=2.66, inner_h=0.84, thickness=0.22, bevel_w=0.042)
    bezel.data.materials.append(make_bezel_material())

    # Concave rocker paddle: tilts left-up when OFF (-7 deg), right-up / pressed-left when ON (+7 deg)
    tilt = 6.5 if is_on else -6.5
    rocker = create_concave_rocker("Rocker", width=2.56, height=0.77, depth=0.19, tilt_deg=tilt, curve_depth=0.068)
    em_rgb = (0.90, 0.04, 0.02) if (is_on and is_red) else None
    em_str = 0.28 if (is_on and is_red) else 0.0
    rocker.data.materials.append(make_rocker_material(actuator_rgb, roughness=0.26 if is_on else 0.36, emission_rgb=em_rgb, emission_strength=em_str))

    # Molded subtle O/I indicator marks on the far left / right edges of the red rocker switches only
    # (keeps small utility switches like M, S, A, B, C, D clean and legible)
    if is_red:
        mark_mat = bpy.data.materials.new("MarkWhite")
        mark_mat.use_nodes = True
        m_bsdf = mark_mat.node_tree.nodes["Principled BSDF"]
        m_bsdf.inputs["Base Color"].default_value = (0.97, 0.95, 0.92, 1.0)
        m_bsdf.inputs["Roughness"].default_value = 0.45
        if is_on:
            m_bsdf.inputs["Emission Color"].default_value = (1.0, 0.96, 0.92, 1.0)
            m_bsdf.inputs["Emission Strength"].default_value = 0.75
            bpy.ops.mesh.primitive_cube_add(size=1.0, location=(-1.10, 0.0, 0.272))
            bar = bpy.context.active_object
            bar.scale = (0.042, 0.22, 0.014)
            bar.parent = rocker
            bar.data.materials.append(mark_mat)
        else:
            bpy.ops.mesh.primitive_torus_add(major_radius=0.058, minor_radius=0.015, major_segments=24, minor_segments=10, location=(1.10, 0.0, 0.274))
            ring = bpy.context.active_object
            ring.scale = (0.82, 1.12, 0.45)
            ring.parent = rocker
            ring.data.materials.append(mark_mat)

    scene.render.filepath = out_path
    bpy.ops.render.render(write_still=True)


def make_anisotropic_metal_material(name, base_rgb=(0.56, 0.58, 0.61), roughness=0.28, metallic=0.96, radial=True):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nt = mat.node_tree
    bsdf = nt.nodes["Principled BSDF"]
    bsdf.inputs["Base Color"].default_value = (*base_rgb, 1.0)
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Roughness"].default_value = roughness
    bsdf.inputs["Anisotropic"].default_value = 0.78 if radial else 0.4

    tc = nt.nodes.new("ShaderNodeTexCoord")
    mp = nt.nodes.new("ShaderNodeMapping")
    if radial:
        wave = nt.nodes.new("ShaderNodeTexWave")
        wave.wave_type = "RINGS"
        wave.rings_direction = "Z"
        wave.inputs["Scale"].default_value = 54.0
        wave.inputs["Distortion"].default_value = 0.35
        wave.inputs["Detail"].default_value = 4.0
        nt.links.new(tc.outputs["Object"], mp.inputs["Vector"])
        nt.links.new(mp.outputs["Vector"], wave.inputs["Vector"])
        src_out = wave.outputs["Fac"]
    else:
        mp.inputs["Scale"].default_value = (1.5, 48.0, 1.0)
        noise = nt.nodes.new("ShaderNodeTexNoise")
        noise.inputs["Scale"].default_value = 9.0
        noise.inputs["Detail"].default_value = 8.0
        noise.inputs["Roughness"].default_value = 0.6
        nt.links.new(tc.outputs["Object"], mp.inputs["Vector"])
        nt.links.new(mp.outputs["Vector"], noise.inputs["Vector"])
        src_out = noise.outputs["Fac"]

    mr_rough = nt.nodes.new("ShaderNodeMapRange")
    mr_rough.inputs["To Min"].default_value = max(0.14, roughness - 0.08)
    mr_rough.inputs["To Max"].default_value = min(0.62, roughness + 0.10)
    nt.links.new(src_out, mr_rough.inputs["Value"])
    nt.links.new(mr_rough.outputs["Result"], bsdf.inputs["Roughness"])

    bump = nt.nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = 0.055 if radial else 0.04
    bump.inputs["Distance"].default_value = 0.008
    nt.links.new(src_out, bump.inputs["Height"])
    nt.links.new(bump.outputs["Normal"], bsdf.inputs["Normal"])
    return mat


def create_knurled_metal_knob():
    """Create a realistic machined metal rotary knob: knurled dark skirt, chamfered chrome rim, brushed aluminum top cap."""
    mesh = bpy.data.meshes.new("MetalKnob")
    obj = bpy.data.objects.new("MetalKnob", mesh)
    bpy.context.collection.objects.link(obj)
    bm = bmesh.new()

    segs = 96  # 48 crisp knurl flutes
    rings_def = [
        (1.00, 0.00, True),
        (0.99, 0.30, True),
        (0.93, 0.44, False),   # chamfered steel bevel
        (0.84, 0.54, False),   # outer polished lip
        (0.79, 0.58, False),   # top rim
        (0.75, 0.555, False),  # machined step groove
        (0.70, 0.58, False),   # brushed aluminum cap edge
        (0.28, 0.565, False),  # slight dished top
    ]

    rings = []
    for r, z, knurl in rings_def:
        ring = []
        for s in range(segs):
            ang = (2.0 * math.pi * s) / segs
            rr = r + (0.028 if (knurl and s % 2 == 0) else 0.0)
            ring.append(bm.verts.new((rr * math.cos(ang), rr * math.sin(ang), z)))
        rings.append(ring)

    # Material indices: 0 = brushed steel cap, 1 = dark knurled skirt, 2 = bright bevel rim
    for ri in range(len(rings) - 1):
        r0 = rings[ri]
        r1 = rings[ri + 1]
        if ri == 0:
            mat_idx = 1  # knurled dark steel skirt
        elif ri in (1, 2, 3, 4):
            mat_idx = 2  # machined steel chamfer
        else:
            mat_idx = 0  # radial brushed steel/aluminum cap
        for s in range(segs):
            ns = (s + 1) % segs
            f = bm.faces.new((r0[s], r0[ns], r1[ns], r1[s]))
            f.material_index = mat_idx

    center = bm.verts.new((0.0, 0.0, 0.560))
    last = rings[-1]
    for s in range(segs):
        ns = (s + 1) % segs
        f = bm.faces.new((last[s], last[ns], center))
        f.material_index = 0

    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(mesh)
    bm.free()

    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.shade_smooth()
    obj.select_set(False)
    return obj


def render_metal_knob(out_path):
    clear_scene()
    scene = bpy.context.scene
    setup_cycles(scene, 256, 256, samples=72, transparent=True)
    set_world_hdri_gradient(scene, (0.26, 0.28, 0.32, 1.0), (0.04, 0.04, 0.05, 1.0), strength=0.75)
    add_ortho_camera(scene, ortho_scale=2.45, height=5.0)

    # Controlled directional studio lighting (no clipping!)
    add_area_light("Key", (-2.9, 3.0, 3.4), (0.0, 0.0, 0.35), energy=58.0, size_x=2.2, size_y=2.2)
    add_area_light("RimLeft", (-3.2, 0.6, 1.8), (0.0, 0.0, 0.3), energy=36.0, size_x=1.0, size_y=2.6, color=(0.94, 0.97, 1.0))
    add_area_light("FillRight", (2.8, -2.4, 2.2), (0.0, 0.0, 0.25), energy=22.0, size_x=2.4, size_y=2.4, color=(0.76, 0.82, 0.92))
    add_area_light("BackStrip", (1.6, 2.6, 3.2), (0.0, 0.0, 0.52), energy=26.0, size_x=2.0, size_y=0.5)

    # Dark anodized base collar under the knob
    bpy.ops.mesh.primitive_torus_add(major_radius=1.02, minor_radius=0.055, major_segments=96, minor_segments=16, location=(0.0, 0.0, 0.03))
    collar = bpy.context.active_object
    bpy.ops.object.shade_smooth()
    collar.data.materials.append(make_anisotropic_metal_material("DarkCollar", base_rgb=(0.08, 0.085, 0.095), roughness=0.38, metallic=0.92, radial=True))

    knob = create_knurled_metal_knob()
    knob.data.materials.append(make_anisotropic_metal_material("BrushedCap", base_rgb=(0.38, 0.40, 0.43), roughness=0.28, metallic=0.96, radial=True))
    knob.data.materials.append(make_anisotropic_metal_material("KnurlSkirt", base_rgb=(0.14, 0.15, 0.17), roughness=0.34, metallic=0.94, radial=False))
    knob.data.materials.append(make_anisotropic_metal_material("ChromeRim", base_rgb=(0.56, 0.59, 0.63), roughness=0.18, metallic=0.98, radial=True))

    scene.render.filepath = out_path
    bpy.ops.render.render(write_still=True)


def render_chassis_screw(out_path):
    clear_scene()
    scene = bpy.context.scene
    setup_cycles(scene, 96, 96, samples=64, transparent=True)
    set_world_hdri_gradient(scene, (0.34, 0.36, 0.40, 1.0), (0.05, 0.05, 0.06, 1.0), strength=0.75)
    add_ortho_camera(scene, ortho_scale=2.45, height=4.0)

    add_area_light("Key", (-2.2, 2.4, 3.0), (0.0, 0.0, 0.1), energy=52.0, size_x=2.0, size_y=2.0)
    add_area_light("Fill", (2.4, -1.8, 2.2), (0.0, 0.0, 0.1), energy=18.0, size_x=2.0, size_y=2.0)

    # Dark countersunk hole ring
    bpy.ops.mesh.primitive_cylinder_add(vertices=64, radius=1.06, depth=0.05, location=(0.0, 0.0, 0.02))
    well = bpy.context.active_object
    well.data.materials.append(make_cavity_material())

    # Domed stainless screw head
    bpy.ops.mesh.primitive_uv_sphere_add(segments=48, ring_count=24, radius=0.92, location=(0.0, 0.0, 0.0))
    head = bpy.context.active_object
    head.scale = (1.0, 1.0, 0.28)
    bpy.ops.object.shade_smooth()
    head.data.materials.append(make_anisotropic_metal_material("ScrewSteel", base_rgb=(0.48, 0.50, 0.54), roughness=0.26, metallic=0.96, radial=True))

    # Recessed dark Phillips cross slot
    dark_slot = make_cavity_material()
    for rot_z in (math.radians(24), math.radians(114)):
        bpy.ops.mesh.primitive_cube_add(size=1.0, location=(0.0, 0.0, 0.24))
        slot = bpy.context.active_object
        slot.scale = (0.98, 0.19, 0.14)
        slot.rotation_euler = (0.0, 0.0, rot_z)
        slot.data.materials.append(dark_slot)

    scene.render.filepath = out_path
    bpy.ops.render.render(write_still=True)


def render_metal_plate_texture(out_path):
    """Render a realistic horizontal brushed anodized silver-grey metal plate texture in Blender Cycles."""
    clear_scene()
    scene = bpy.context.scene
    setup_cycles(scene, 512, 512, samples=32, transparent=False)
    set_world_hdri_gradient(scene, (0.58, 0.60, 0.63, 1.0), (0.48, 0.50, 0.53, 1.0), strength=1.0)
    add_ortho_camera(scene, ortho_scale=4.0, height=4.0)

    # Angled side lights (never straight overhead) so fine brushed grooves catch realistic metallic sheen
    add_area_light("SideKey", (-4.5, 3.0, 3.2), (0.0, 0.0, 0.0), energy=120.0, size_x=5.0, size_y=5.0)
    add_area_light("SideFill", (4.5, -2.5, 3.6), (0.0, 0.0, 0.0), energy=75.0, size_x=5.0, size_y=5.0)

    bpy.ops.mesh.primitive_plane_add(size=4.2, location=(0.0, 0.0, 0.0))
    plate = bpy.context.active_object

    mat = bpy.data.materials.new("BrushedEnclosure")
    mat.use_nodes = True
    nt = mat.node_tree
    bsdf = nt.nodes["Principled BSDF"]
    bsdf.inputs["Metallic"].default_value = 0.65
    bsdf.inputs["Roughness"].default_value = 0.44
    bsdf.inputs["Anisotropic"].default_value = 0.0 # linear brushing via bump+albedo (avoids radial center pinch)

    tc = nt.nodes.new("ShaderNodeTexCoord")
    mp = nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (0.7, 95.0, 1.0)

    noise_brush = nt.nodes.new("ShaderNodeTexNoise")
    noise_brush.inputs["Scale"].default_value = 12.0
    noise_brush.inputs["Detail"].default_value = 12.0
    noise_brush.inputs["Roughness"].default_value = 0.72

    noise_fine = nt.nodes.new("ShaderNodeTexNoise")
    noise_fine.inputs["Scale"].default_value = 45.0
    noise_fine.inputs["Detail"].default_value = 8.0
    noise_fine.inputs["Roughness"].default_value = 0.6

    mix_tex = nt.nodes.new("ShaderNodeMix")
    mix_tex.data_type = "FLOAT"
    mix_tex.inputs["Factor"].default_value = 0.35
    nt.links.new(tc.outputs["Object"], mp.inputs["Vector"])
    nt.links.new(mp.outputs["Vector"], noise_brush.inputs["Vector"])
    nt.links.new(mp.outputs["Vector"], noise_fine.inputs["Vector"])
    nt.links.new(noise_brush.outputs["Fac"], mix_tex.inputs["A"])
    nt.links.new(noise_fine.outputs["Fac"], mix_tex.inputs["B"])

    ramp = nt.nodes.new("ShaderNodeValToRGB")
    ramp.color_ramp.elements[0].position = 0.32
    ramp.color_ramp.elements[0].color = (0.30, 0.315, 0.34, 1.0)
    ramp.color_ramp.elements[1].position = 0.68
    ramp.color_ramp.elements[1].color = (0.56, 0.575, 0.60, 1.0)
    nt.links.new(mix_tex.outputs["Result"], ramp.inputs["Fac"])
    nt.links.new(ramp.outputs["Color"], bsdf.inputs["Base Color"])

    bump = nt.nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = 0.14
    bump.inputs["Distance"].default_value = 0.015
    nt.links.new(mix_tex.outputs["Result"], bump.inputs["Height"])
    nt.links.new(bump.outputs["Normal"], bsdf.inputs["Normal"])

    plate.data.materials.append(mat)
    scene.render.filepath = out_path
    bpy.ops.render.render(write_still=True)


def main():
    out_dir = parse_out_dir()
    os.makedirs(out_dir, exist_ok=True)
    print(f"[generate_ui_assets] Rendering Blender assets into: {out_dir}")

    # Rich crimson hardware red rocker switches (matching user reference image)
    render_rocker_switch(os.path.join(out_dir, "rocker_red_off.png"), (0.42, 0.016, 0.013), is_on=False, is_red=True)
    render_rocker_switch(os.path.join(out_dir, "rocker_red_on.png"),  (0.76, 0.024, 0.016), is_on=True,  is_red=True)

    # Secondary charcoal / gunmetal rocker switches (same molded housing, clean face)
    render_rocker_switch(os.path.join(out_dir, "rocker_dark_off.png"), (0.11, 0.115, 0.128), is_on=False, is_red=False)
    render_rocker_switch(os.path.join(out_dir, "rocker_dark_on.png"),  (0.20, 0.21, 0.232), is_on=True,  is_red=False)

    # Brushed metal rotary knob + stainless steel chassis screw + brushed metal plate texture
    render_metal_knob(os.path.join(out_dir, "knob_metal.png"))
    render_chassis_screw(os.path.join(out_dir, "chassis_screw.png"))
    render_metal_plate_texture(os.path.join(out_dir, "metal_plate.png"))

    print("[generate_ui_assets] Done.")


if __name__ == "__main__":
    main()

"""Builds the parts Hypermachines bolts onto the vanilla miner and smelter, one set per tier, and the build menu icons.
Headless Blender 4.3:

    blender -b --factory-startup --python scripts/make-models.py [-- preview-dir [machine tier ...]]

Output: assets/SM_Hyper{miner,smelter}{Mk1..Mk6,Flux}.obj (imported by make-assets.py), assets/T_HypermachinesLight*.png
and assets/icons/. Authoring only: the OBJs are committed, so a build needs none of this. It needs the shared parts kit
(../tools/blender-parts, in the satisfactory folder) and the game's meshes (tools/asset-export/export.sh hypermachines/vanilla
Buildable/Factory/MinerMk3 Buildable/Factory/SmelterMk1; Coffee Stain's, kept out of git): parts are fitted to sections of
them.

Every tier glows in its Hyperbelt colour and adds an upgrade to the one before. Places measured with tools/model-survey
(cm, the game's mesh as Blender imports it):
  miner: truss column x -80..70, y -70..60, z 1100..1600, two pipes on its front at x +-17; hoist box behind it x -120..12,
         y 55..320; head z 1600..1760, x +-150, y -85..350; deck z 808 for |x| < 250, y -380..300 (narrower further out)
  smelter: roof z 360 for |x| < 160, y -160..0 (a ladder past x 150); back block |x| < 120, y 200..360, z 280; tower
           y -400..-200 z 436; chimney at (-217, -283): pipe radius 18 under bellows up to z 524
"""
import json
import math
import sys
from pathlib import Path

import bpy

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT.parent / "tools/blender-parts"))
from parts import *  # noqa: E402,F403

VANILLA = ROOT / "vanilla/Exports/FactoryGame/Content/FactoryGame/Buildable/Factory"
TIERS = ["Mk%d" % n for n in range(1, 7)] + ["Flux"]
FLUX = 7


def miner(tier, game):
    head = [section(game, z) for z in (1625, 1700)]
    for shape, z in zip(head, (1625, 1700)):  # every tier: two light rings round the head
        hug(shape, z)
    # Glowing columns up the truss, standing off its corners.
    truss = grow(section(game, 1300, lambda x, y: abs(x) < 95 and -85 < y < 75), 16)
    spots = [(-90, -80), (80, -80)]  # the front corners
    if tier >= 3:
        spots += [(80, 70)]  # the open side's back corner
    if tier >= 5:
        spots += [(-90, 70), (80, -5)]
    placed = []
    for spot in spots:  # each at its own corner: two spots may share the nearest one
        x, y = nearest(truss, *spot)
        if all(math.hypot(x - px, y - py) > 90 for px, py in placed):
            placed.append((x, y))
            column(x, y, 1110, 1590 if tier < FLUX else 1550, 13 if tier < FLUX else 15)  # Flux: under its 1570 ring
    if tier >= 2:  # a ring round the truss foot
        hug(section(game, 960, lambda x, y: abs(x) < 130 and -160 < y < 180), 960, 10)
    if tier >= 4:  # and round the top of the head
        hug(section(game, 1745), 1745, 8)
    if tier >= 6:  # a beacon on top
        crown(0, 135, 1762, 34)
    if tier == FLUX:  # a third ring under the head, beacons on the deck and a taller crown
        hug(section(game, 1570), 1570)
        for x, y in ((-205, -195), (205, -195), (-205, 195), (205, 195)):  # beacons at the square deck's corners
            beacon(x, y, ground(x, y, 900))
        crown(0, 135, 1800, 52)
        lathe(0, 135, [(0, 1838), (40, 1838), (28, 1870), (0, 1880)], "glow", 32)


def smelter(tier, game):
    # Every tier: the chimney grows, one glowing segment on its top (z 524) for each tier.
    cx, cy, _ = circle(section(game, 500, lambda x, y: math.hypot(x + 217, y + 283) < 40))
    segments = tier if tier < FLUX else 8
    for i in range(segments):
        z = 524 + i * 14
        ring(cx, cy, 12, 27, z, z + 5, "steel", 24, 1)
        ring(cx, cy, 12, 25, z + 5, z + 14, "glow", 24, 1)
    top = 524 + segments * 14
    ring(cx, cy, 12, 27, top, top + 5, "steel", 24, 1)
    if tier >= 2:  # a band round the roof's edge, just above it
        hug(section(game, 355, lambda x, y: abs(x) < 150 and -165 < y < 5), 366, 8)
    if tier >= 3:  # and round the back block
        hug(section(game, 262, lambda x, y: abs(x) < 130 and 190 < y < 370), 262, 8)
    if tier >= 4:  # columns at the back block's back corners
        block = grow(section(game, 262, lambda x, y: abs(x) < 130 and 190 < y < 370), 14)
        for spot in ((-120, 370), (120, 370)):
            column(*nearest(block, *spot), 130, 268, 10, 2)
    if tier >= 5:  # a band round the tower top
        hug(section(game, 420, lambda x, y: y < -190 and abs(x) < 200), 420, 10)
    if tier >= 6:  # the chimney crowned
        crown(cx, cy, top + 5, 22)
    if tier == FLUX:  # a band round the body's shoulders too
        hug(section(game, 300, lambda x, y: abs(x) < 215 and -180 < y < 20), 300, 8)


MACHINES = {"miner": (miner, "MinerMk3/Mesh/Miner_Mk3_Static.glb", "MinerMk3/UI/IconDesc_MinerMk3_512.png"),
            "smelter": (smelter, "SmelterMk1/Mesh/SmelterMk1_static.glb", "SmelterMk1/UI/IconDesc_SmelterMk1_512.png")}
# Parts may stand above the game's building, but not out to the sides or below it (they have no collision).
LIMITS = {"miner": ((-332, -948, -165), (332, 482, 2000)), "smelter": ((-262, -472, 0), (228, 434, 700))}  # the smelter's chimney crown overhangs its edge


def icon(machine, stock, tier):
    """The game's icon with a tier badge in the tier's colour, at 256 and 512."""
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_EEVEE_NEXT"
    scene.render.film_transparent = True
    scene.view_settings.view_transform = "Standard"

    def flat(name, colour=None, image=None):
        material = bpy.data.materials.new(name)
        material.use_nodes = True
        material.surface_render_method = "BLENDED"
        nodes, links = material.node_tree.nodes, material.node_tree.links
        nodes.clear()
        out, emit, mix, clear = (nodes.new(t) for t in ("ShaderNodeOutputMaterial", "ShaderNodeEmission", "ShaderNodeMixShader",
                                                         "ShaderNodeBsdfTransparent"))
        links.new(mix.outputs[0], out.inputs[0])
        links.new(clear.outputs[0], mix.inputs[1])
        links.new(emit.outputs[0], mix.inputs[2])
        if image:
            texture = nodes.new("ShaderNodeTexImage")
            texture.image = bpy.data.images.load(str(image))
            links.new(texture.outputs[0], emit.inputs[0])
            links.new(texture.outputs[1], mix.inputs[0])
        else:
            emit.inputs[0].default_value = (*colour, 1)
            mix.inputs[0].default_value = 1
        return material

    def plane(at, size, material, z=0.0):
        bpy.ops.mesh.primitive_plane_add(size=1, location=(*at, z))
        obj = bpy.context.object
        obj.scale = (*size, 1)
        obj.data.materials.append(material)

    plane((0, 0), (1, 1), flat("stock", image=VANILLA / stock))
    label = "FLUX" if tier == FLUX else "Mk.%d" % tier
    width = .085 * len(label) + .06
    at = (.5 - width / 2 - .02, -.5 + .1)
    plane(at, (width + .02, .18), flat("rim", (.02, .02, .03)), .005)
    plane(at, (width, .16), flat("badge", linear(TIER_COLOURS[tier - 1])), .01)
    bpy.ops.object.text_add(location=(*at, .02))
    text = bpy.context.object
    text.data.body = label
    text.data.font = bpy.data.fonts.load("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf")
    text.data.size, text.data.align_x, text.data.align_y = .13, "CENTER", "CENTER"
    text.data.materials.append(flat("text", (.01, .01, .012)))
    camera = bpy.data.objects.new("camera", bpy.data.cameras.new("camera"))
    camera.data.type, camera.data.ortho_scale = "ORTHO", 1
    camera.location = (0, 0, 5)
    scene.collection.objects.link(camera)
    scene.camera = camera
    for size in (256, 512):
        scene.render.resolution_x = scene.render.resolution_y = size
        scene.render.filepath = str(ROOT / "assets/icons" / ("T_Hyper%s%s_%d.png" % (machine, TIERS[tier - 1], size)))
        bpy.ops.render.render(write_still=True)


args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
previews = Path(args[0]) if args else None
only = set(args[1:])  # e.g. "miner Flux": preview just those
(ROOT / "assets/icons").mkdir(parents=True, exist_ok=True)
light_textures(ROOT / "assets", "T_HypermachinesLight", TIERS)
bounds = {}
for machine, (build, mesh, stock) in MACHINES.items():
    for tier, name in enumerate(TIERS, 1):
        if only and not ({machine, name} <= only or (machine in only and not only & set(TIERS))):
            continue
        bpy.ops.wm.read_factory_settings(use_empty=True)
        game = import_game_mesh(VANILLA / mesh)
        build(tier, game)
        full = "Hyper%s%s" % (machine, name)
        low, high = export(ROOT / "assets" / ("SM_%s.obj" % full), [o for o in bpy.data.objects if o.type == "MESH" and o not in game])
        if any(a < b for a, b in zip(low, LIMITS[machine][0])) or any(a > b for a, b in zip(high, LIMITS[machine][1])):
            raise RuntimeError("%s sticks out of the game's building: %s %s" % (full, low, high))
        bounds[full] = [[round(v, 1) for v in low], [round(v, 1) for v in high]]
        if previews:
            shade_ours(linear(TIER_COLOURS[tier - 1]))
            preview(previews / full)
            ours = [o for o in bpy.data.objects if o.type == "MESH" and o not in game]
            preview(previews / (full + "_close"), ((1, -1, .5), (-1, 1, .5), (1, 1, .3), (-1, -1, .3)), focus=ours, distance=.9)
        icon(machine, stock, tier)
if not only:
    (ROOT / "assets/bounds.json").write_text(json.dumps(bounds, indent=1))

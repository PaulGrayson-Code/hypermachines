"""Renders each tier as it looks in game: the game's mesh and our parts (assets/SM_*.obj), with the factory material's
colours, decals and glow. Headless Blender 4.3, after make-models.py:

    blender -b --factory-startup --python scripts/render-looks.py -- <out dir> [machine tier ...]

Writes <out>/Hyper<machine><tier>_<view>.png: a whole-building view and two close-ups of the parts. "vanilla" as the tier
renders the game's building alone, to hold against its icon.
"""
import sys
from pathlib import Path

import bpy

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT.parent / "tools/blender-parts"))
from parts import *  # noqa: E402,F403

EXPORTS = ROOT / "vanilla/Exports/FactoryGame/Content/FactoryGame"
VANILLA = EXPORTS / "Buildable/Factory"
TIERS = ["Mk%d" % n for n in range(1, 7)] + ["Flux"]
MESHES = {"miner": "MinerMk3/Mesh/Miner_Mk3_Static.glb", "smelter": "SmelterMk1/Mesh/SmelterMk1_static.glb"}
# Whole building from the front corner, then the parts close up from two sides.
VIEWS = {"miner": [((1, -1.1, .55), None, 1.05), ((1.2, -1, .35), "parts", .75), ((-1, 1.1, .5), "parts", .8),
                   ((-1, 1.2, .45), None, 1.05), ((1.1, 1, .3), None, 1.05)],
         "smelter": [((1, -1.2, .7), None, 1.0), ((-1.2, -.8, .8), "parts", .9), ((1, 1.2, .9), "parts", .9)]}

args = sys.argv[sys.argv.index("--") + 1:]
out, only = Path(args[0]), set(args[1:])
out.mkdir(parents=True, exist_ok=True)
for machine, mesh in MESHES.items():
    for tier in TIERS + ["vanilla"]:
        if only and not ({machine, tier} <= only or (machine in only and not only & set(TIERS + ["vanilla"]))):
            continue
        if tier == "vanilla" and not only:
            continue
        bpy.ops.wm.read_factory_settings(use_empty=True)
        game = [o for o in import_game_mesh(VANILLA / mesh)]
        ours = []
        if tier != "vanilla":
            before = set(bpy.data.objects)
            bpy.ops.wm.obj_import(filepath=str(ROOT / "assets" / ("SM_Hyper%s%s.obj" % (machine, tier))), forward_axis="Y", up_axis="Z")
            ours = [o for o in set(bpy.data.objects) - before if o.type == "MESH"]
            # One object with two slots: split so each slot gets its look.
            for obj in ours:
                for slot in obj.material_slots:
                    if slot.material and slot.material.name.startswith("light"):
                        slot.material.name = "glow"
        # Re-import the game mesh with its own material slots (import_game_mesh replaced them with grey).
        for obj in game:
            bpy.data.objects.remove(obj, do_unlink=True)
        before = set(bpy.data.objects)
        bpy.ops.import_scene.gltf(filepath=str(VANILLA / mesh))
        game = [o for o in set(bpy.data.objects) - before if o.type == "MESH"]
        for obj in game:
            obj.scale = (100,) * 3
        bpy.context.view_layer.update()
        colour = linear(TIER_COLOURS[TIERS.index(tier)]) if tier != "vanilla" else (1, 1, 1)
        game_look(game, [], colour, EXPORTS)
        light, factory = game_material("glow_look", glow=colour), bpy.data.materials["factory_look"]
        for obj in ours:
            for slot in obj.material_slots:
                slot.material = light if slot.material and slot.material.name.startswith("glow") else factory
        for i, (direction, focus, distance) in enumerate(VIEWS[machine] if tier != "vanilla" else VIEWS[machine][:1]):
            render_look(str(out / "rendering"), [direction], 1024, ours if focus else None, distance)
            (out / "rendering_0.png").rename(out / ("Hyper%s%s_%d.png" % (machine, tier, i)))

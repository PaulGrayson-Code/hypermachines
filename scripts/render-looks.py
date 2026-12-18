"""Renders each tier as it looks in game: the game's mesh and our parts (assets/SM_*.obj), with the factory material's
colours, decals and glow. Headless Blender 4.3, after make-models.py:

    blender -b --factory-startup --python scripts/render-looks.py -- <out dir> [--first] [machine tier ...]

Writes <out>/<machine><tier>_<view>.png: a whole-building view and close-ups of the parts (machines.py's views); with --first
only the whole-building view (view 0, for contact sheets); --clear is --first on a transparent background (logo art). machine is a machines.py name (Hyperminer); "vanilla" as the tier
renders the game's building alone, to hold against its icon.
"""
import sys
from pathlib import Path

import bpy

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT.parent / "tools/blender-parts"))
sys.path.insert(0, str(ROOT / "scripts"))
from machines import MACHINES, TIERS  # noqa: E402
from parts import *  # noqa: E402,F403

EXPORTS = ROOT / "vanilla/Exports/FactoryGame/Content/FactoryGame"
VANILLA = EXPORTS / "Buildable/Factory"

args = sys.argv[sys.argv.index("--") + 1:]
first = "--first" in args or "--clear" in args
clear = "--clear" in args
args = [a for a in args if a not in ("--first", "--clear")]
out, only = Path(args[0]), set(args[1:])
out.mkdir(parents=True, exist_ok=True)
for machine, row in MACHINES.items():
    mesh = "%s/%s" % (row["folder"], row["mesh"])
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
            bpy.ops.wm.obj_import(filepath=str(ROOT / "assets" / ("SM_%s%s.obj" % (machine, tier))), forward_axis="Y", up_axis="Z")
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
        if "animated" in row:
            bpy.ops.import_scene.gltf(filepath=str(VANILLA / row["folder"] / row["animated"]))
        game = [o for o in set(bpy.data.objects) - before if o.type == "MESH"]
        for obj in game:
            obj.scale = (100,) * 3
        one = list(game)
        for x, y in row.get("copies", {}).get(tier, []):  # power storage: the game's battery again at each copy's centre (Unreal axes)
            for obj in one:
                copy = obj.copy()
                bpy.context.collection.objects.link(copy)
                copy.location = (obj.location.x + x, obj.location.y - y, obj.location.z)
                game.append(copy)
        bpy.context.view_layer.update()
        colour = linear(TIER_COLOURS[TIERS.index(tier)]) if tier != "vanilla" else (1, 1, 1)
        game_look(game, [], colour, EXPORTS)
        light, factory = game_material("glow_look", glow=colour), bpy.data.materials["factory_look"]
        for obj in ours:
            for slot in obj.material_slots:
                slot.material = light if slot.material and slot.material.name.startswith("glow") else factory
        for i, (direction, focus, distance) in enumerate(row["views"] if tier != "vanilla" and not first else row["views"][:1]):
            # --clear pulls back (1.6x) at 1600px so nothing touches the frame edge, for trimming into logo art
            render_look(str(out / "rendering"), [direction], 1600 if clear else 1024, ours if focus else None,
                        distance * (1.6 if clear else 1), clear=clear)
            (out / "rendering_0.png").rename(out / ("%s%s_%d.png" % (machine, tier, i)))

"""Run inside the CSS Unreal Editor: creates Hypermachines' Blueprint classes, models and icons.

Each building is a child of its vanilla one (so it keeps the hologram, model, UI and behaviour) with its tier's parts
bolted on (scripts/make-models.py), plus a build menu descriptor and a recipe. Names, costs, rates and the unlock are set
at runtime (Hypermachines.cpp).
"""
import json
from pathlib import Path

import unreal

tools = unreal.AssetToolsHelpers.get_asset_tools()
base = "/Game/FactoryGame/Buildable/Factory/"


def blueprint(name, parent_class):
    if parent_class is None:
        raise RuntimeError("Missing parent class for " + name)
    factory = unreal.BlueprintFactory()
    factory.set_editor_property("parent_class", parent_class)
    asset = tools.create_asset(name, "/Hypermachines", unreal.Blueprint, factory)
    if asset is None:
        raise RuntimeError("Could not create " + name)
    unreal.BlueprintEditorLibrary.compile_blueprint(asset)
    if not unreal.EditorAssetLibrary.save_loaded_asset(asset):
        raise RuntimeError("Could not save " + name)
    return asset


MACHINES = [("Hyperminer", "MinerMk3/Build_MinerMk3"), ("Hypersmelter", "SmelterMk1/Build_SmelterMk1")]
TIERS = ["Mk%d" % n for n in range(1, 7)] + ["Flux"]
for name, parent in MACHINES:
    parent_class = unreal.EditorAssetLibrary.load_blueprint_class(base + parent)
    for tier in TIERS:
        blueprint("Build_" + name + tier, parent_class)
        blueprint("Desc_" + name + tier, unreal.load_class(None, "/Script/Hypermachines.HypermachinesDescriptor"))
        blueprint("Recipe_" + name + tier, unreal.load_class(None, "/Script/Hypermachines.HypermachinesRecipe"))

# Models. Ours are drawn beside the game's own mesh (as Hyperdepot's make-assets.py).
assets = Path(__file__).resolve().parents[1] / "assets"
L = unreal.MaterialEditingLibrary
# make-models.py's TIER_COLOURS (Hyperbelt's), linear; at or below 1, brighter washes out.
TIER_COLOURS = [(40, 215, 255), (255, 170, 30), (255, 50, 200), (70, 255, 90), (255, 60, 45), (150, 90, 255), (255, 255, 255)]


def save(asset):
    if not unreal.EditorAssetLibrary.save_loaded_asset(asset, False):
        raise RuntimeError("Could not save " + asset.get_name())
    return asset


def vanilla(path):
    asset = unreal.EditorAssetLibrary.load_asset(path)
    if asset is None:
        raise RuntimeError("Missing game asset: " + path)
    return asset


def import_file(path, folder, options=None):
    task = unreal.AssetImportTask()
    task.filename, task.destination_path = str(assets / path), "/Hypermachines/" + folder
    task.automated = task.replace_existing = True
    if options:
        task.options, task.factory = options, unreal.FbxFactory()
    tools.import_asset_tasks([task])
    asset = unreal.EditorAssetLibrary.load_asset("/Hypermachines/%s/%s" % (folder, Path(path).stem))
    if asset is None:
        raise RuntimeError("Import failed: " + path)
    return asset


def light(tier, colour):
    """The game's central storage material with our flat textures, glowing in the tier's colour. Every inherited parameter
    is set on the instance itself: the build gun's materialise effect copies only an instance's own."""
    textures = {}
    for parameter, kind, compression in (("Albedo", "BC", None), ("ReflectionMap", "Refl", unreal.TextureCompressionSettings.TC_MASKS),
                                         ("AOMasks", "AOMasks", unreal.TextureCompressionSettings.TC_MASKS),
                                         ("Normal", "N", unreal.TextureCompressionSettings.TC_NORMALMAP)):
        texture = import_file("T_HypermachinesLight%s_%s.png" % (tier, kind), "Models")
        if compression:
            texture.set_editor_property("srgb", False)
            texture.set_editor_property("compression_settings", compression)
        textures[parameter] = save(texture)
    material = tools.create_asset("MI_HypermachinesLight" + tier, "/Hypermachines/Models", unreal.MaterialInstanceConstant,
                                  unreal.MaterialInstanceConstantFactoryNew())
    parent = vanilla(base + "CentralStorage/Material/MI_CentralStorage_01")
    L.set_material_instance_parent(material, parent)
    for kind in ("texture", "scalar", "vector"):
        get = getattr(L, "get_material_instance_%s_parameter_value" % kind)
        put = getattr(L, "set_material_instance_%s_parameter_value" % kind)
        for parameter in getattr(L, "get_%s_parameter_names" % kind)(parent):
            put(material, parameter, get(material, parameter))
    for parameter, texture in textures.items():
        L.set_material_instance_texture_parameter_value(material, parameter, texture)
    L.set_material_instance_vector_parameter_value(material, "Emissive Color", unreal.LinearColor(*((c / 255) ** 2.2 for c in colour), 1.0))
    L.update_material_instance(material)
    return save(material)


factory_material = vanilla("/Game/FactoryGame/-Shared/Material/MI_Factory_Base_01")
lights = {tier: light(tier, colour) for tier, colour in zip(TIERS, TIER_COLOURS)}
options = unreal.FbxImportUI()
options.import_mesh = True
options.import_as_skeletal = options.import_materials = options.import_textures = False
options.mesh_type_to_import = unreal.FBXImportType.FBXIT_STATIC_MESH
options.static_mesh_import_data.combine_meshes = True
options.static_mesh_import_data.auto_generate_collision = False
options.static_mesh_import_data.generate_lightmap_u_vs = False
options.static_mesh_import_data.normal_import_method = unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS
editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem) or unreal.new_object(unreal.StaticMeshEditorSubsystem)
reduction = unreal.StaticMeshReductionOptions()
reduction.set_editor_property("auto_compute_lod_screen_size", False)
levels = []
for triangles, screen in ((1.0, 1.0), (0.5, 0.2), (0.2, 0.07)):
    level = unreal.StaticMeshReductionSettings()
    level.set_editor_property("percent_triangles", triangles)
    level.set_editor_property("screen_size", screen)
    levels.append(level)
reduction.set_editor_property("reduction_settings", levels)
bounds = json.loads((assets / "bounds.json").read_text())


def model(name, tier):
    """Imports make-models.py's OBJ and checks it landed where make-models.py built it: the parts' bounds, in the axes of
    the game's mesh (Blender's Y is Unreal's -Y)."""
    mesh = import_file("SM_%s.obj" % name, "Models", options)
    slots = {"factory": factory_material, "light": lights[tier]}
    for index, slot in enumerate(mesh.static_materials):
        mesh.set_material(index, slots[str(slot.material_slot_name)])
    got = mesh.get_bounds()
    low, high = bounds[name]
    want = [(a + b) / 2 for a, b in zip(low, high)], [(b - a) / 2 for a, b in zip(low, high)]
    want[0][1] = -want[0][1]
    for g, w in ((got.origin, want[0]), (got.box_extent, want[1])):
        if max(abs(a - b) for a, b in zip((g.x, g.y, g.z), w)) > 3:
            raise RuntimeError("%s was imported with the wrong size or axes: %s, wanted centre %s extent %s" % (name, got, *want))
    if editor.set_lods(mesh, reduction) != len(levels):
        raise RuntimeError("Could not make LODs for " + name)
    return save(mesh)


subobjects = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
S = unreal.SubobjectDataBlueprintFunctionLibrary


def component(blueprint, name):
    for handle in subobjects.k2_gather_subobject_data_for_blueprint(blueprint):
        data = subobjects.k2_find_subobject_data_from_handle(handle)
        if str(S.get_variable_name(data)) == name:
            return handle, S.get_object_for_blueprint(data, blueprint)
    return None, None


def root(blueprint):
    for handle in subobjects.k2_gather_subobject_data_for_blueprint(blueprint):
        if S.is_root_component(subobjects.k2_find_subobject_data_from_handle(handle)):
            return handle
    raise RuntimeError(blueprint.get_name() + " has no root component")


# Where each machine's own mesh sits in its actor (its FGColoredInstanceMeshProxy, from the client's Blueprint): ours
# goes there too.
# Named angles: a bare list's order is not (roll, pitch, yaw) everywhere, and [0, 0, 180] once rolled the smelter's
# parts upside down under the floor.
PLACES = {"Hyperminer": (unreal.Vector(0, 0, 0), unreal.Rotator(roll=0, pitch=0, yaw=0)),
          "Hypersmelter": (unreal.Vector(0, -30, 0), unreal.Rotator(roll=0, pitch=0, yaw=180))}
for name, _ in MACHINES:
    for tier in TIERS:
        mesh = model(name + tier, tier)
        building = unreal.EditorAssetLibrary.load_asset("/Hypermachines/Build_" + name + tier)
        handle, reason = subobjects.add_new_subobject(unreal.AddNewSubobjectParams(
            parent_handle=root(building), new_class=unreal.StaticMeshComponent, blueprint_context=building))
        if not S.is_handle_valid(handle):
            raise RuntimeError("Could not add %s%s's parts: %s" % (name, tier, reason))
        subobjects.rename_subobject(handle, "HypermachinesParts")
        parts = component(building, "HypermachinesParts")[1]
        parts.set_editor_property("static_mesh", mesh)
        parts.set_editor_property("mobility", unreal.ComponentMobility.STATIC)
        parts.set_collision_profile_name("NoCollision")
        parts.set_editor_property("relative_location", PLACES[name][0])
        parts.set_editor_property("relative_rotation", PLACES[name][1])
        unreal.BlueprintEditorLibrary.compile_blueprint(building)
        save(building)
        kept = component(building, "HypermachinesParts")[1]
        if kept.static_mesh != mesh:
            raise RuntimeError("Build_%s%s did not keep its parts" % (name, tier))
        turn, want = kept.get_editor_property("relative_rotation"), PLACES[name][1]
        if any(abs((a - b + 180) % 360 - 180) > .1 for a, b in ((turn.roll, want.roll), (turn.pitch, want.pitch), (turn.yaw, want.yaw))):
            raise RuntimeError("Build_%s%s's parts turned %s, not %s" % (name, tier, turn, want))


# Build menu icons: the game's, with a tier badge (make-models.py).
def ui_icon(name):
    icon = import_file("icons/T_%s.png" % name, "Icons")
    icon.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
    icon.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
    icon.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
    icon.set_editor_property("never_stream", True)
    return save(icon)


for name, _ in MACHINES:
    for tier in TIERS:
        descriptor = unreal.EditorAssetLibrary.load_asset("/Hypermachines/Desc_" + name + tier)
        for size, field in ((256, "mSmallIcon"), (512, "mPersistentBigIcon")):
            unreal.get_default_object(descriptor.generated_class()).set_editor_property(field, ui_icon("%s%s_%d" % (name, tier, size)))
        unreal.BlueprintEditorLibrary.compile_blueprint(descriptor)
        save(descriptor)
        if unreal.get_default_object(descriptor.generated_class()).get_editor_property("mSmallIcon") is None:
            raise RuntimeError("Desc_%s%s did not keep its icon" % (name, tier))
unreal.log("Hypermachines: classes, models and icons created")

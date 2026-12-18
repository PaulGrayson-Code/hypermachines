"""Hypermachines' machines, one row each, for the authoring scripts (make-assets.py, make-models.py, render-looks.py,
build.sh). The game-side half of each row (kind, power, name) is Machines() in Hypermachines.cpp: keep the two in step.

    folder  the vanilla building: Buildable/Factory/<folder>/Build_<folder>, with its icon UI/<icon> as tools/asset-export
            exports it (icon: IconDesc_<folder>_512.png unless given)
    mesh    the game's static mesh under that folder (.glb, exported)
    place   where the game's mesh sits in its actor (its FGColoredInstanceMeshProxy, from the Blueprint JSON): our parts
            go there too. (x, y, z) cm and a yaw in degrees
    limits  how far our parts may reach, (low, high) corners in the game mesh's Blender axes: above the building, but
            not out to the sides or below it (they have no collision)
    views   render-looks.py's cameras: (direction, "parts" to frame only ours or None, distance)

A plain manufacturer (or pump) is a row here, one in Hypermachines.cpp, a parts function in make-models.py and its name in
translations/*.po.
"""
TIERS = ["Mk%d" % n for n in range(1, 7)] + ["Flux"]

MACHINES = {
    "Hyperminer": dict(
        folder="MinerMk3", mesh="Mesh/Miner_Mk3_Static.glb", place=((0, 0, 0), 0),
        limits=((-332, -948, -165), (332, 482, 2000)),
        views=[((1, -1.1, .55), None, 1.05), ((1.2, -1, .35), "parts", .75), ((-1, 1.1, .5), "parts", .8),
               ((-1, 1.2, .45), None, 1.05), ((1.1, 1, .3), None, 1.05)]),
    "Hypersmelter": dict(
        folder="SmelterMk1", mesh="Mesh/SmelterMk1_static.glb", place=((0, -30, 0), 180),
        limits=((-262, -472, 0), (228, 434, 700)),  # the chimney crown overhangs the building's edge
        views=[((1, -1.2, .7), None, 1.0), ((-1.2, -.8, .8), "parts", .9), ((1, 1.2, .9), "parts", .9)]),
    "Hyperconstructor": dict(
        folder="ConstructorMk1", mesh="Mesh/ConstructorMk1_static.glb", place=((0, 0, 0), 0),
        limits=((-379, -466, 0), (379, 497, 1000)),
        views=[((1, -1.2, .7), None, 1.0), ((-1.2, -.8, .8), "parts", .9), ((1, 1.2, .9), "parts", .9)]),
    "Hyperassembler": dict(
        folder="AssemblerMk1", mesh="Mesh/AssemblerMk1_static.glb", place=((0, -50, -20), 0),
        limits=((-455, -726, 0), (504, 726, 1200)),
        views=[((1, -1.2, .7), None, 1.0), ((-1.2, -.8, .8), "parts", .9), ((1, 1.2, .9), "parts", .9)]),
    "Hyperfoundry": dict(
        folder="FoundryMk1", mesh="Mesh/FoundryMk1_static.glb", place=((0, -40, 0), 180), icon="IconDesc_Foundry_512.png",
        limits=((-448, -533, 0), (409, 435, 1200)),
        views=[((1, -1.2, .7), None, 1.0), ((-1.2, -.8, .8), "parts", .9), ((1, 1.2, .9), "parts", .9)]),
    "Hypermanufacturer": dict(
        folder="ManufacturerMk1", mesh="Mesh/SM_Manufacturer.glb", place=((0, 0, 0), 0), icon="IconDesc_Manufacturer_512.png",
        limits=((-873, -910, 0), (872, 968, 1500)),
        views=[((1, -1.2, .7), None, 1.0), ((-1.2, -.8, .8), "parts", .9), ((1, 1.2, .9), "parts", .9)]),
    # Pumps: the water one floats (its tubes' tops at z 350, the hull below the water); the oil one stands on its node.
    "HyperWaterExtractor": dict(
        folder="WaterPump", mesh="Mesh/SM_WaterPump_01.glb", place=((0, 0, 0), 0), icon="Waterpump_512.png",
        limits=((-990, -1324, 0), (990, 545, 1700)),
        views=[((1, -1.2, .7), None, 1.0), ((-1.2, -.8, .8), "parts", .9), ((1, 1.2, .9), "parts", .9)]),
    "HyperOilExtractor": dict(
        folder="OilPump", mesh="Mesh/OilPump_static.glb", place=((0, 110, 0), 0), icon="OilPump_512.png",
        limits=((-381, -709, 0), (381, 608, 1850)),
        views=[((1, -1.2, .7), None, 1.0), ((-1.2, -.8, .8), "parts", .9), ((1, 1.2, .9), "parts", .9)]),
    # Fluid manufacturers.
    "Hyperrefinery": dict(
        folder="OilRefinery", mesh="Mesh/SM_OilRefinery_01.glb", place=((0, 0, 0), 180),
        limits=((-510, -1040, 0), (510, 1080, 3200)),  # the crown rings the chimney at the end
        views=[((1, -1.2, .5), None, 1.0), ((-1.2, -.8, .6), "parts", .9), ((1, 1.2, .7), "parts", .9)]),
    "Hyperpackager": dict(
        folder="Packager", mesh="Mesh/SM_Packager_01.glb", place=((0, 0, 0), 180),
        limits=((-410, -450, 0), (400, 445, 1300)),
        views=[((1, -1.2, .7), None, 1.0), ((-1.2, -.8, .8), "parts", .9), ((1, 1.2, .9), "parts", .9)]),
    # Collectors: the Packager with a water or nitrogen kit on its roof.
    "HyperWaterCollector": dict(
        folder="Packager", mesh="Mesh/SM_Packager_01.glb", place=((0, 0, 0), 180),
        limits=((-410, -450, 0), (400, 445, 1300)),
        views=[((1, -1.2, .7), None, 1.0), ((-1.2, -.8, .8), "parts", .9), ((1, 1.2, .9), "parts", .9)]),
    "HyperNitrogenCollector": dict(
        folder="Packager", mesh="Mesh/SM_Packager_01.glb", place=((0, 0, 0), 180),
        limits=((-410, -450, 0), (400, 445, 1300)),
        views=[((1, -1.2, .7), None, 1.0), ((-1.2, -.8, .8), "parts", .9), ((1, 1.2, .9), "parts", .9)]),
    "Hyperblender": dict(
        folder="Blender", mesh="Mesh/SM_Blender_01.glb", place=((0, 0, 0), 0),
        limits=((-880, -800, 0), (880, 800, 1500)),
        views=[((1, -1.2, .7), None, 1.0), ((-1.2, -.8, .8), "parts", .9), ((1, 1.2, .9), "parts", .9)]),
    # Variable power.
    "Hyperconverter": dict(
        folder="Converter", mesh="Mesh/SM_Converter_01.glb", place=((0, 0, 0), 0),
        limits=((-800, -800, 0), (800, 800, 1850)),
        views=[((1, -1.2, .6), None, 1.0), ((-1.2, -.8, .8), "parts", .9), ((1, 1.2, .9), "parts", .9)]),
    "HyperParticleAccelerator": dict(
        folder="HadronCollider", mesh="Mesh/SM_HadronCollider_01.glb", place=((1000, -200, 0), 180),
        limits=((-900, -1010, 0), (2830, 1420, 3300)),
        views=[((1, -1.2, .5), None, 1.0), ((-1.2, -.8, .6), "parts", .9), ((-1, 1.2, .7), "parts", .9)]),
    "HyperQuantumEncoder": dict(
        folder="QuantumEncoder", mesh="Mesh/SM_QuantumEncoder_01.glb", place=((0, 0, 0), 0),
        limits=((-1100, -2240, 0), (1100, 2600, 900)),
        views=[((1, -1.2, .6), None, 1.0), ((-1.2, -.8, .8), "parts", .9), ((1, 1.2, .9), "parts", .9)]),
    # Generators.
    "HyperCoalGenerator": dict(
        folder="GeneratorCoal", mesh="Mesh/GeneratorCoal_static.glb", place=((0, -30, 0), 0), icon="IconDesc_CoalGenerator_512.png",
        limits=((-481, -1244, 0), (481, 1305, 3700)),
        views=[((1, -1.2, .6), None, 1.0), ((-1.2, -.8, .9), "parts", .9), ((1, 1.2, .8), "parts", .9)]),
    "HyperFuelGenerator": dict(
        folder="GeneratorFuel", mesh="Mesh/SM_GeneratorFuel_01.glb", place=((0, 0, 0), 0), icon="FuelGenerator_512.png",
        limits=((-1008, -988, 0), (1008, 988, 2750)),
        views=[((1, -1.2, .6), None, 1.0), ((-1.2, -.8, .8), "parts", .9), ((1, 1.2, .8), "parts", .9)]),
    "HyperNuclearPowerPlant": dict(
        folder="GeneratorNuclear", mesh="Mesh/SM_Generator_Nuclear.glb", place=((0, 0, 0), 0), icon="NuclearPowerplant_512.png",
        limits=((-1727, -2403, 0), (1727, 2034, 3950)),
        views=[((1, -1.2, .6), None, 1.0), ((-1.2, -.8, .9), "parts", .9), ((1, 1.2, .9), "parts", .9)]),
    "HyperGeothermalGenerator": dict(
        folder="GeneratorGeoThermal", mesh="Mesh/SM_GeneratorGeoThermal_01.glb", place=((0, 0, 0), 0), icon="GeoThermalPowerGenerator_512.png",
        limits=((-695, -925, 0), (854, 925, 3300)),
        views=[((1, -1.2, .6), None, 1.0), ((-1.2, -.8, .8), "parts", .9), ((1, 1.2, .8), "parts", .9)]),
    # The Resource Well Pressurizer on a well's core (the extractors on its satellites stay the game's). Its three pistons
    # (SK_Fracker_01, animated) rise through the body's roof up to z 2218: keep clear of them.
    "HyperResourceWellPressurizer": dict(
        folder="FrackingSmasher", mesh="Mesh/SM_Fracker_01.glb", place=((0, 0, 0), 0), icon="IconDesc_Smasher_512.png",
        limits=((-977, -660, 0), (977, 1060, 1500)),
        views=[((1, -1.2, .6), None, 1.0), ((-1.2, -.8, .8), "parts", .9), ((1, 1.2, .9), "parts", .9)]),
}


def assets():
    """Every generated building asset's name, as build.sh checks them."""
    return ["%s_%s%s" % (kind, name, tier) for kind in ("Build", "Desc", "Recipe") for name in MACHINES for tier in TIERS]


if __name__ == "__main__":
    print(" ".join(assets()))

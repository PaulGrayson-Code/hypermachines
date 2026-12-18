"""Builds the parts Hypermachines bolts onto each vanilla machine (scripts/machines.py), one set per tier, and the build
menu icons. Headless Blender 4.3:

    blender -b --factory-startup --python scripts/make-models.py [-- preview-dir [machine tier ...]]

machine is a machines.py name (Hyperminer). Output: assets/SM_<machine><tier>.obj (imported by make-assets.py),
assets/T_HypermachinesLight*.png and assets/icons/. Authoring only: the OBJs are committed, so a build needs none of this. It
needs the shared parts kit (../tools/blender-parts, in the satisfactory folder) and the game's meshes
(tools/asset-export/export.sh hypermachines/vanilla Buildable/Factory/<folder> for each machine; Coffee Stain's, kept out of
git): parts are fitted to sections of them. A new machine is a parts function below, named in PARTS.

Every tier glows in its Hyperbelt colour and adds an upgrade to the one before. Places measured with tools/model-survey
(cm, the game's mesh as Blender imports it):
  miner: truss column x -80..70, y -70..60, z 1100..1600, two pipes on its front at x +-17; hoist box behind it x -120..12,
         y 55..320; head z 1600..1760, x +-150, y -85..350; deck z 808 for |x| < 250, y -380..300 (narrower further out)
  smelter: roof z 360 for |x| < 160, y -160..0 (a ladder past x 150); back block |x| < 120, y 200..360, z 280; tower
           y -400..-200 z 436; chimney at (-217, -283): pipe radius 18 under bellows up to z 524
  constructor: four towers radius 35 at (+-147, +-176), z 300..555, each on a pedestal (z 290: 150 x 150 round it); roof
           frame z 560..620; the frame's feet x +-345, y +-290
  assembler: arch legs x +-(229..418), |y| < 146, up to z 600; head |x| < 151, |y| < 134 at z 780, top z 800; end blocks'
           roofs z 297 at |x| < 250, |y| 470..580
  foundry: stack x -209..-137, y -347..-158, z 450..869 (slanted); high block x -30..365, y -400..306 (open at the back above
           z 260), the stack's block x < -30, y < -150; roof z 445..456
  manufacturer: two exhaust stacks (two pipes each) at x -538 and -658, y -598..-442, up to z 1211; tanks at (+-290, -560)
           radius ~150 to z 470; roof ridge z 1128 at y -550; side blocks' roofs z 311..325; open bay under the front roof
  water pump: stack at (-412, -322) radius ~85 from z 600 to its cap's top z 1530 (flange z 900, a nozzle out to x -580 at
           z 1030..1080, the vented cap from z 1250); wheel x -260..410, y -520..430, top z 1400; float tubes' tops z 350 at
           x +-600 (y -500..400) and round the front (y -800..-900); the hull is under the water
  oil pump: tanks at (+-208, -433) radius 136 from z 400 to their lids at z 894; tower x -130..198, y 100..455 for z
           1150..1550; head z 1600..1690 over x +-256, y -417..538
  refinery: chimney at (0, 960) radius ~52 from z 1550 to 3020 (flanges at z ~2000 and ~2300, its wide top z 2620..3020);
           upper tank x +-220, y -450..-900, z 1400..2120 (flat top); vessel y 380..850 from z 400 to 1560; pipe bridge z 1850..1950
  packager: tank at (-225, 205) radius 175, z 530..1150 (a handle over its top, feet down to z ~1080); base block |x| < 360,
           |y| < 395 up to z 540, inside a frame of posts at |y| ~430
  (the collectors: the packager's roof is not flat; see water_collector for the measured spots)
  blender: bowl round (-250, 0) under a lid, rim radius 475..490 at z 1300..1377 (two lips; the lid flush with the top), centred (-259, 0), wall z
           1130..1300, cone down to z 650 (the deck's slanted truss comes within its reach below z ~1000); base
           block z 60..380, x -800..830, |y| < 780; side frames up to z 1050 at |y| ~720
  coal generator: chimney at (-290, -900) radius ~100 from z 1450 to 2700 (wider, ~125, from z 900; a flange at 2700..2800,
           then radius ~77 to its two prongs at z 3578); generator housing |x| < 300, y -100..1250, roof z ~870 between side
           frames at |x| 340..470; boiler block y -1150..-380
  fuel generator: two stacks at y ~-90 and ~80 radius ~30 from the deck (z 1640) to z 2640, collars z 2230..2420; a truss
           |y| < 120 from z 1000 to the deck; body block |x| < 520, y -500..620 at z 600..750
  nuclear plant: cooling tower round (0, 0), radius ~930 at its rim (z 3600), flaring from its waist (r ~770, z 2600..3200,
           vent slats at z 3030..3200 and 2550..2640); the back block x +-540, y -2300..-750 up to z 3420 meets it below
           z 3430; a front box x +-600, y 1550..2000 up to z ~800
  converter: glass crystal from its bottom vertex (z 600) to its top one (z 1748), widest (r ~790, a diamond from above)
           at z 1100, its top a square pyramid from z 1610; base block |x|, |y| < 720 up to z ~460 (pipes on top), in a rail
           frame out to 800 at z 0..100; the animated panels (SM_VAT_Converter) stay inside the glass
  particle accelerator (the mesh's own axes: its actor turns it 180 and moves it to (1000, -200)): control block x -880..-290,
           a cage y 500..1400 at z 900..1520 under a core box (y 680..1180) to z 1840; a low deck y -960..500, its roof z 509 at x -650..-300 (lower outside that)
           (~700 under the cage); the big ring in the plane y ~950 round (1000, z 1700), r ~1500, meets the core's top at x
           ~-280; the middle and small rings stand on diagonals across the deck, out to x 2820
  quantum encoder: round housing r ~1000 round (0, 0) up to z 450 under the animated arm (SK_QuantumEncoder_01, separate,
           sweeps |x| < 935 up to z 1400: keep clear); back block y 1300..2600, |x| < 800, up to z ~600 (railings on top);
           chimney at (-830, 1880) r ~45 to z 726; narrow end y -2150..-1450 up to z ~420; rail frame out to |x| 1100 at z < 120
  pressurizer: body round (0, 0) r ~360 from the ground to its roof's lip (z 1210..1240), a nozzle r ~70 on the roof to z
           1337; three exhaust tubes slant out of it below z ~1000 at (0, 650) and (+-560, -300); the pistons (SK_Fracker_01,
           animated) rise through the roof at (+-200, 140) and (0, -220) up to z 2218; a triangle frame on the ground with tips
           at (0, 1050) and (+-900, -520), the pistons' arms (also animated) on its sides; a spring at (0, 430) z 1050..1180
  geothermal: a spine |y| < 110 bare from the body's roof (z 1350) to the first pods (z 1650); pods at (+-500, +-200) in three
           rows to z 3170; a cap on the spine at z 3170..3230; body roof z 1340 at |y| < 330
  AWESOME sink: tower x 320..831, y -98..638 (upper box z ~1000..1397, its roof z 1397..1405; its -x wall at x 333..350, a
           ladder's rails in front of it at x <= 320, z 800..1400); a dish block on the roof x 500..660, y 68..582 to z
           1500; the antenna mast at (581, 110) r 6 from z ~1830 to its tip at 2344, its foot on a pedestal (top z 1506),
           r 40 at z 1512, under the dish's arms (z 1550); the tower's +x face x ~800 for y 160..480 between a ledge (z
           ~525) and a mid box (x to 831, y 114..650, z 801..~970); the grinder drum and its arms (SK_ResourceSink,
           animated, separate) turn in the hopper, |x| < 433, y -470..214, z 100..953: keep clear; the front block over
           the belt's mouth x -307..307, its face y -516..-521, its top lip z 358 (behind the lip it slopes down into the
           hopper); skids, top z ~25, ends at (-490, -585), (-490, 640), (500, -585), (880, 640)
  power storage: one battery's body |x|, |y| <= 277 at z 820 (above the charge display, z 558..765 on the +-y faces), 253
           at z 450 (under it); its base plate +-290 from z ~45 to 130, the body within 250 below z 30; the lid (SK, animated)
           r < 290 above z 930; the mast round (0, 321), r 18 at z 1150 under its connector (z 1130..1200), a bracket out to
           y 347 below z 1110. The batteries of a cluster stand 800 apart, so 220 between collars and bases
"""
import json
import math
import sys
from pathlib import Path

import bpy

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT.parent / "tools/blender-parts"))
sys.path.insert(0, str(ROOT / "scripts"))
from machines import MACHINES, TIERS  # noqa: E402
from parts import *  # noqa: E402,F403

VANILLA = ROOT / "vanilla/Exports/FactoryGame/Content/FactoryGame/Buildable/Factory"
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


def constructor(tier, game):
    # Every tier: a light ring round each of the four towers, more rings as the tiers go up.
    towers = [section(game, 450, lambda x, y, cx=cx, cy=cy: math.hypot(x - cx, y - cy) < 60) for cx in (-147, 147) for cy in (-176, 176)]
    rings = (470,) + ((395,) if tier >= 3 else ()) + ((520,) if tier >= 5 else ()) + ((345,) if tier == FLUX else ())
    for shape in towers:
        for z in rings:
            hug(shape, z, 12)
    if tier >= 2:  # a band round each tower's pedestal
        for cx in (-147, 147):
            for cy in (-176, 176):
                hug(section(game, 290, lambda x, y: abs(x - cx) < 90 and abs(y - cy) < 100), 290, 10)
    if tier >= 4:  # columns at the body's corners
        body = grow(section(game, 280, lambda x, y: abs(x) < 230 and abs(y) < 330), 14)
        for spot in ((-215, -320), (215, -320), (-215, 320), (215, 320)):
            x, y = nearest(body, *spot)
            column(x, y, ground(x, y, 250), 330, 9, 2)
    if tier >= 6:  # beacons on the frame's feet
        for x, y in ((-345, -290), (345, -290), (-345, 290), (345, 290)):
            beacon(x, y, ground(x, y, 400))
    if tier == FLUX:  # a band round the roof frame
        hug(section(game, 580, lambda x, y: abs(x) < 250 and -200 < y < 200), 580, 8)



def assembler(tier, game):
    # Every tier: a band round the head on top of the arch.
    head = section(game, 780, lambda x, y: abs(x) < 160 and abs(y) < 160)
    hug(head, 780, 12)
    legs = [z for z, t in ((420, 2), (300, 3), (540, 5)) if tier >= t]
    for side in (-1, 1):  # bands round each leg of the arch
        for z in legs:
            hug(section(game, z, lambda x, y: side * x > 225 and abs(y) < 150 and abs(x) < 425), z, 10)
    if tier >= 4:  # beacons on the end blocks' roofs
        for x, y in ((-200, -530), (200, -530), (-200, 530), (200, 530)):
            beacon(x, y, ground(x, y, 600))
    if tier >= 6:  # the head crowned
        crown(0, 0, ground(0, -100, 1000), 120)
    if tier == FLUX:  # a second band round the head
        hug(section(game, 800, lambda x, y: abs(x) < 160 and abs(y) < 160), 806, 8)



def foundry(tier, game):
    # Every tier: light bands up the stack, one more each tier (as the smelter's chimney).
    for i in range(tier):
        z = 545 + i * 45
        hug(section(game, z, lambda x, y: -230 < x < -120 and -370 < y < -140), z, 12)
    # Bands round the two high blocks, the stack's and the one under the long roof; the body between them is low, and the long
    # roof's block is open at the back above z 260.
    stack, block = (lambda x, y: -370 < x < -30 and -400 < y < -140), (lambda x, y: -30 < x < 370 and -400 < y < 320)
    for keep, z, t in ((stack, 380, 2), (block, 250, 2), (stack, 300, 4), (block, 200, 4)):
        if tier >= t:
            hug(section(game, z, keep), z, 10)
    if tier >= 3:  # beacons on the high roof's corners
        for x, y in ((60, -330), (290, -330), (60, 280), (290, 280)):
            beacon(x, y, ground(x, y, 600))
    if tier >= 6:  # a beacon on the stack
        beacon(-173, -300, ground(-173, -300, 1000), 16, 80)



def manufacturer(tier, game):
    # Every tier: light bands down the two exhaust stacks (each two pipes side by side), one more each tier. The main block is
    # open at the front under its roof and its tanks sit inside its walls, so nothing goes round them.
    stacks = (-538, -658)
    for cx in stacks:
        for i in range(tier if tier < FLUX else 8):
            z = 1150 - i * 50
            hug(section(game, z, lambda x, y: abs(x - cx) < 45 and abs(y + 519) < 80), z, 12)
    if tier >= 2:  # beacons on the roof's ridge
        for x in (-300, 300):
            beacon(x, -550, ground(x, -550, 1500), 16, 80)
    if tier >= 4:  # and on the side blocks
        for x, y in ((-620, 650), (620, 650), (-620, 250), (620, 250)):
            beacon(x, y, ground(x, y, 1500))
    if tier >= 6:  # a wide band round both stacks under the others
        hug(section(game, 750, lambda x, y: -705 < x < -490 and abs(y + 519) < 80), 750, 16)
    if tier == FLUX:  # and a beacon on each stack
        for cx in stacks:
            beacon(cx, -519, ground(cx, -519, 1500), 16, 70)


def water_pump(tier, game):
    # Every tier: light rings up the stack, one more each tier, clear of its flange (z 900) and nozzle (z 1030..1080).
    stack = lambda x, y: math.hypot(x + 412, y + 322) < 120
    for z in (1180, 1130, 980, 850, 800, 750, 700)[:tier]:
        hug(section(game, z, stack), z, 12)
    wheel = lambda x, y: -280 < x < 420 and -600 < y < 520
    for z, t in ((1300, 2), (1200, 4), (1350, FLUX)):  # bands round the wheel
        if tier >= t:
            hug(section(game, z, wheel), z, 10)
    if tier >= 3:  # beacons on the float tubes
        for x, y in ((-600, 250), (600, 250), (-600, -150), (600, -150)):
            beacon(x, y, ground(x, y, 600))
    if tier >= 5:  # and round the front of the U
        for x, y in ((-400, -800), (400, -800)):
            beacon(x, y, ground(x, y, 600))
    if tier >= 6:  # the stack crowned
        crown(-412, -322, ground(-412, -322, 2000), 70)
    if tier == FLUX:
        beacon(0, -900, ground(0, -900, 600), 16, 80)


def oil_pump(tier, game):
    # Every tier: light bands down both tanks, one more each tier.
    tanks = [lambda x, y, side=side: side * x > 40 and y < -250 for side in (-1, 1)]
    for z in (840, 780, 720, 660, 600, 540, 480)[:tier]:
        for keep in tanks:
            hug(section(game, z, keep), z, 12)
    tower = lambda x, y: y > -100
    for z, t in ((1300, 2), (1200, 4)):  # bands round the tower
        if tier >= t:
            hug(section(game, z, tower), z, 10)
    if tier >= 3:  # beacons on the tank tops, beside their lids
        for x in (-208, 208):
            beacon(x, -525, ground(x, -525, 1000))
    if tier >= 5:  # and on the head's corners
        for x, y in ((-120, -280), (120, -280), (-120, 380), (120, 380)):
            beacon(x, y, ground(x, y, 2000))
    if tier >= 6:  # a band round the head
        hug(section(game, 1630, lambda x, y: True), 1630, 10)
    if tier == FLUX:  # the tank lids crowned
        for x in (-208, 208):
            crown(x, -433, ground(x, -433, 1000), 60)


def refinery(tier, game):
    # Every tier: light rings up the chimney, one more each tier, clear of its flanges.
    chimney = lambda x, y: math.hypot(x, y - 1000) < 110
    for z in (2450, 2150, 1850, 2400, 2100, 1800, 2520)[:tier]:
        hug(section(game, z, chimney), z, 12)
    tank = lambda x, y: y < -400
    for z, t in ((1800, 2), (1600, 3), (2000, 5)):  # bands round the upper tank (the vessel is walled in)
        if tier >= t:
            hug(section(game, z, tank), z, 12)
    if tier >= 4:  # beacons on the upper tank's flat top
        for x, y in ((-130, -520), (130, -520), (-130, -830), (130, -830)):
            beacon(x, y, ground(x, y, 2500))
    if tier >= 6:  # the chimney's wide top crowned (it is open: ground() would find its inside)
        cx, cy, r = circle(section(game, 2800, chimney))
        crown(cx, cy, 2900, r + 2)
    if tier == FLUX:  # and a band round the base
        hug(section(game, 250, lambda x, y: abs(x) < 440 and abs(y) < 1000), 250, 10)  # inside the ladders


def packager(tier, game, bands=True):
    # Every tier: light bands down the tank, one more each tier.
    tank = lambda x, y: math.hypot(x + 225, y - 205) < 200
    for z in (1020, 950, 880, 810, 740, 670, 600)[:tier]:  # under the handle's feet
        hug(section(game, z, tank), z, 12)
    base = lambda x, y: abs(x) < 360 and abs(y) < 395  # inside the frame's posts
    if tier >= 2 and bands:  # a band round the base block's top (not on the collectors: it would run through their kits)
        hug(section(game, 450, base), 450, 10)
    if tier >= 3:  # beacons on the base's open corners
        for x, y in ((300, 300), (300, -330)):
            beacon(x, y, ground(x, y, 1500))
    if tier >= 6:  # the tank crowned
        crown(-225, 205, ground(-225, 205, 1500), 90)
    if tier == FLUX and bands:  # and a second band round the base
        hug(section(game, 300, base), 300, 10)


def water_collector(tier, game):
    # The Packager's tier lights, then the same kit at every tier: two intake fans on the right deck, a condenser stack in
    # the pit beside the tank. Spots from a height map of the roof (it is not flat): the deck x 180..300 at z 400 for y
    # -290..-180 and -10..100 (pipes rise to z ~510 between); the pit x -300..-210, y -160..-60 at z ~310.
    packager(tier, game, bands=False)
    water_kit()


def water_kit():
    for y in (-235, 45):  # intake fans: a drum, a chrome grille ring, spokes and a glowing hub
        g = max(ground(240 + dx, y + dy, 1500) for dx, dy in ((0, 0), (50, 0), (-50, 0), (0, 50), (0, -50)))
        lathe(240, y, [(0, g), (55, g), (55, g + 110), (50, g + 118), (0, g + 118)], "secondary")
        ring(240, y, 42, 57, g + 118, g + 128, "chrome")
        for i in range(6):
            a = i * math.tau / 6
            box((240 + 22 * math.cos(a), y + 22 * math.sin(a), g + 123), (40, 6, 4), "grey", 1, a)
        ring(240, y, 0, 13, g + 118, g + 130, "glow", 16)
    g = ground(-255, -110, 1500)  # condenser: chrome fins round a glowing core
    column(-255, -110, g, g + 420, 14, 0)
    for z in range(int(g) + 30, int(g) + 400, 26):
        ring(-255, -110, 16, 40, z, z + 9, "chrome", 24, 1)


def nitrogen_collector(tier, game):
    # The Packager's tier lights, then at every tier: two gas bottles with a glowing band each on the right deck, and a
    # compressor in the pit beside the tank (spots as water_collector's).
    packager(tier, game, bands=False)
    nitrogen_kit()


def nitrogen_kit():
    for y in (-235, 45):
        g = max(ground(240 + dx, y + dy, 1500) for dx, dy in ((0, 0), (50, 0), (-50, 0), (0, 50), (0, -50)))
        lathe(240, y, [(0, g), (52, g), (55, g + 8), (55, g + 360), (51, g + 385), (42, g + 405), (28, g + 420), (14, g + 427), (0, g + 429)], "primary")
        ring(240, y, 50, 59, g + 240, g + 258, "glow")
        ring(240, y, 0, 14, g + 427, g + 452, "steel", 16)  # the valve
    g = ground(-245, -110, 1500)  # between the tank's leg (-225, -45) and the pit's sloped corner
    box((-245, -110, g + 70), (60, 60, 140), "secondary", 3)
    band((-275, -140), (-215, -80), g + 100, 12)
    lathe(-245, -110, [(0, g + 140), (26, g + 140), (26, g + 240), (0, g + 240)], "grey")  # the motor


def blender(tier, game):
    # Every tier: a band round the bowl's wall, then a second and bands down its cone.
    bowl = lambda x, y: math.hypot(x + 250, y) < 560
    for z, t in ((1270, 1), (1210, 2), (1060, 3), (1150, 5)):  # the wall z 1130..1300, then the cone (lower, the deck's truss)
        if tier >= t:
            hug(section(game, z, bowl), z, 12)
    if tier >= 4:  # beacons on the base's far end
        for x, y in ((760, -650), (760, 650)):
            beacon(x, y, ground(x, y, 1500))
    if tier >= 6:  # a crown round the rim's upper lip, flush with the lid (z 1377; only the ladder's hooks stand above it)
        shape = section(game, 1350, bowl)
        xs, ys = [p[0] for p in shape], [p[1] for p in shape]
        crown((min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2, 1339, (max(xs) - min(xs)) / 2 + 2)
    if tier == FLUX:  # and a band round the base
        hug(section(game, 300, lambda x, y: abs(x) < 900 and abs(y) < 800), 300, 10)


def coal_generator(tier, game):
    # Every tier: light rings up the chimney, one more each tier, clear of its flange (z 2700..2800).
    chimney = lambda x, y: math.hypot(x + 290, y + 900) < 170
    for z in (2550, 2250, 1950, 2400, 2100, 1800, 1650)[:tier]:
        hug(section(game, z, chimney), z, 12)
    if tier >= 2:  # a band round the housing's roof
        hug(section(game, 800, lambda x, y: abs(x) < 330 and -90 < y < 1240), 800, 10)
    if tier >= 3:  # beacons on the housing's far corners
        for x in (-200, 200):
            beacon(x, 1100, ground(x, 1100, 1500))
    if tier >= 4:  # a band round the chimney's wide foot
        hug(section(game, 1300, lambda x, y: math.hypot(x + 290, y + 900) < 200), 1300, 10)
    if tier >= 5:  # and on its near corners
        for x in (-200, 200):
            beacon(x, 100, ground(x, 100, 1500))
    if tier >= 6:  # the chimney's top crowned, under its prongs
        cx, cy, r = circle(section(game, 3300, chimney))
        crown(cx, cy, 3450, r + 2)
    if tier == FLUX:  # beacons on the boiler's roof
        for y in (-500, -1100):
            beacon(0, y, ground(0, y, 1500))


def fuel_generator(tier, game):
    # Every tier: light rings up both stacks, one more each tier, clear of their collars (z 2230..2420).
    stacks = [lambda x, y, side=side: side * y > 0 for side in (-1, 1)]  # only the stacks rise above the deck
    for z in (2550, 2100, 1950, 1800, 2490, 2025, 1875)[:tier]:
        for keep in stacks:
            hug(section(game, z, keep), z, 12)
    if tier >= 2:  # a band round the body block
        hug(section(game, 650, lambda x, y: abs(x) < 520 and abs(y) < 560), 650, 10)
    if tier >= 3:  # beacons on the deck
        for x in (-250, 250):
            beacon(x, 250, ground(x, 250, 2000))
    if tier >= 5:  # two more
        for x in (-250, 250):
            beacon(x, -250, ground(x, -250, 2000))
    if tier >= 6:  # the stacks crowned
        for keep in stacks:
            cx, cy, r = circle(section(game, 2600, keep))
            crown(cx, cy, 2600, r + 2)
    if tier == FLUX:  # a band round the truss under the deck
        hug(section(game, 1300, lambda x, y: abs(x) < 200 and abs(y) < 200), 1300, 10)


def nuclear(tier, game):
    # Every tier: a band round the tower's flared top, above the back block (z 3420).
    tower = lambda x, y: math.hypot(x, y) < 1100
    for z, t in ((3540, 1), (3470, 2)):
        if tier >= t:
            hug(section(game, z, tower), z, 14)
    if tier >= 3:  # beacons on the back block's roof
        for x in (-300, 300):
            beacon(x, -1900, ground(x, -1900, 4000))
    if tier >= 4:  # and on the front box
        for x in (-200, 200):
            beacon(x, 1850, ground(x, 1850, 1500))
    if tier >= 5:  # two more on the back block
        for x in (-300, 300):
            beacon(x, -1300, ground(x, -1300, 4000))
    if tier >= 6:  # the rim crowned
        cx, cy, r = circle(section(game, 3580, tower))
        crown(cx, cy, 3600, r + 2)
    if tier == FLUX:  # a third band on the flare
        hug(section(game, 3505, tower), 3505, 10)


def geothermal(tier, game):
    # Every tier up to Mk.3: a band round the spine's bare stretch, one more each tier.
    spine = lambda x, y: abs(x) < 250 and abs(y) < 250
    for z in (1480, 1410, 1550)[:tier]:
        hug(section(game, z, spine), z, 10)
    if tier >= 4:  # beacons on the body's roof beside the spine
        for y in (-260, 260):
            beacon(-150, y, ground(-150, y, 1600))
    if tier >= 5:  # two more
        for y in (-260, 260):
            beacon(150, y, ground(150, y, 1600))
    if tier >= 6:  # the spine's cap crowned
        cx, cy, r = circle(section(game, 3200, lambda x, y: abs(x) < 200 and abs(y) < 200))
        crown(cx, cy, 3200, r + 2)
    if tier == FLUX:  # a band round the base block
        hug(section(game, 500, lambda x, y: abs(x) < 350 and abs(y) < 300), 500, 10)


def converter(tier, game):
    # Every tier: a band round the crystal just over its waist, then more up and down it.
    crystal = lambda x, y: abs(x) < 900 and abs(y) < 900
    for z, t in ((1180, 1), (1020, 2), (1400, 5), (1560, 6)):
        if tier >= t:
            hug(section(game, z, crystal), z, 12)
    if tier >= 3:  # a band round the base's walls (above z ~330 pipes stand out past them)
        hug(section(game, 290, lambda x, y: abs(x) < 760 and abs(y) < 760), 290, 10)
    if tier >= 4:  # beacons on the base's corners, clear of the crystal
        for x, y in ((-680, -680), (680, -680), (-680, 680), (680, 680)):
            beacon(x, y, ground(x, y, 560))
    if tier == FLUX:  # a crown on the top vertex and a band low on the base
        crown(0, 0, 1700, 70)
        hug(section(game, 190, lambda x, y: abs(x) < 760 and abs(y) < 760), 190, 10)


def particle_accelerator(tier, game):
    # Every tier: a band round the control block's cage top, then more down it (the mesh's own axes).
    cage = lambda x, y: x < -250 and y > 480
    for z, t in ((1470, 1), (960, 2), (1220, 5)):
        if tier >= t:
            hug(section(game, z, cage), z, 12)
    if tier >= 3:  # a band round the core box over the cage
        hug(section(game, 1760, lambda x, y: x < -270 and 600 < y < 1250), 1760, 10)
    if tier >= 4:  # beacons on the low deck's roof panels
        for x, y in ((-640, -250), (-380, -250)):
            beacon(x, y, ground(x, y, 1000))
    if tier >= 6:  # beacons on the core box's roof, by the big ring's foot
        for x, y in ((-640, 760), (-640, 1100)):
            beacon(x, y, ground(x, y, 2000))
    if tier == FLUX:  # two more on the deck
        for x, y in ((-640, -600), (-380, -600)):
            beacon(x, y, ground(x, y, 1000))


def quantum_encoder(tier, game):
    # Every tier: a band round the arm's round housing (outside the arm's sweep), then round each end block.
    housing = lambda x, y: math.hypot(x, y) < 1080
    hug(section(game, 400, housing), 400, 12)
    if tier >= 2:  # round the narrow end
        hug(section(game, 340, lambda x, y: y < -1450), 340, 10)
    if tier >= 3:  # round the back block
        hug(section(game, 420, lambda x, y: y > 1350), 420, 10)
    if tier >= 4:  # beacons on the narrow end
        for x, y in ((-330, -1650), (330, -1650)):
            beacon(x, y, ground(x, y, 900))
    if tier >= 5:  # a second band on the housing's wall (r ~910: past that, the pipes to the narrow end)
        hug(section(game, 280, lambda x, y: math.hypot(x, y) < 960), 280, 10)
    chimney = section(game, 700, lambda x, y: math.hypot(x + 830, y - 1880) < 120)
    if tier >= 6:  # the chimney crowned
        cx, cy, r = circle(chimney)
        crown(cx, cy, 724, r + 2)
    if tier == FLUX:  # and banded
        hug(chimney, 650, 10)


def pressurizer(tier, game):
    # Every tier: light bands round the body under its roof, one more each tier, above where the exhaust tubes meet it (z ~960).
    body = lambda x, y: math.hypot(x, y) < 385
    for z in (1170, 1110, 1050, 990)[:tier]:
        hug(section(game, z, body), z, 12)
    if tier >= 2:  # beacons on the frame's three tips (the pistons' arms stand between them)
        for x, y in ((0, 950), (-823, -475), (823, -475)):
            beacon(x, y, ground(x, y, 600))
    nozzle = lambda x, y: math.hypot(x, y) < 150
    if tier >= 3:  # a crown round the roof's nozzle (the pistons rise ~190 out from it)
        cx, cy, r = circle(section(game, 1265, nozzle))
        crown(cx, cy, 1265, r + 2)
    if tier >= 5:  # beacons on the roof between the pistons
        for x, y in ((0, 300), (-260, -150), (260, -150)):
            beacon(x, y, ground(x, y, 1400))
    if tier >= 6:  # a band low on the body's roof part, between the tubes
        hug(section(game, 930, body), 930, 10)
    if tier == FLUX:  # and the nozzle's top crowned too
        cx, cy, r = circle(section(game, 1320, nozzle))
        crown(cx, cy, 1320, r + 2)


def ceiling(x, y, above):
    """Height of the first surface straight up from (x, y, above): where a column standing there must stop."""
    hit, where, *_ = bpy.context.scene.ray_cast(bpy.context.view_layer.depsgraph, Vector((x, y, above)), Vector((0, 0, 1)))
    if not hit:
        raise ValueError("nothing over (%g, %g) from z %g" % (x, y, above))
    return where.z


def sink(tier, game):
    # Every tier: glowing segments up the antenna mast from its tip down, one more each tier, as the smelter's chimney.
    for i in range(tier if tier < FLUX else 8):
        z = 2290 - i * 45
        ring(581, 110, 5, 14, z, z + 4, "steel", 16, 1)
        ring(581, 110, 5, 12, z + 4, z + 30, "glow", 16, 1)
    # The tower, not the ladder's rails in front of its -x wall (wall x 333..350, rails x <= 320 from z 800 to 1400): bands
    # that pass between them are 6 deep, to clear the rails.
    tower = lambda x, y: x > 325
    hug(section(game, 1370, tower), 1370, 12)  # and a band round the tower's upper box, under the roof
    if tier >= 2:  # a second band on the box, over the screen recess (z 1000..1120)
        hug(section(game, 1180, tower), 1180, 10, depth=6)
    if tier >= 3:  # a strip across the front block over the belt's mouth, under its top lip (z 358); only the front, as
        # behind the lip the block slopes down into the hopper under the drum
        hug(section(game, 335, lambda x, y: y < -505 and abs(x) < 330), 335, 8)
    if tier >= 4:  # columns on the tower's +x face, from its ledge (z ~525) up to the mid box (z 801)
        for spot in (200, 440):
            x = max(p[0] for p in section(game, 700, lambda x, y: x > 700 and abs(y - spot) < 20)) + 16
            column(x, spot, ground(x, spot, 790), ceiling(x, spot, 700), 10, 2)
    if tier >= 5:  # beacons on the skids' ends and the tower's roof, each foot (r 20) wholly on flat steel: the skids are about
        # 44 wide (centres x -490, 490 and 890) and end in a chamfer; the roof is flat only on two pairs of rails, z 1397 at x
        # 410..420 and 750 and z 1388 at x 470..500 and 660..680, from y 70 to 240 (the dish arm's turntable between them)
        for x, y in ((-490, -555), (-490, 640), (490, -555), (890, 610)):
            beacon(x, y, ground(x, y, 500))
        for x, y in ((420, 100), (750, 100), (420, 220), (750, 220)):
            beacon(x, y, ground(x, y, 3000))
    if tier >= 6:  # a crown round the mast's foot (r 40 at z 1512), on its pedestal (z 1506) and under the dish's arms (z 1550)
        crown(581, 110, ground(581, 152, 1700), 42, 24)
    if tier == FLUX:  # a lens on the mast's tip and a band round the mid box over the columns
        lathe(581, 110, [(0, 2338), (16, 2338), (24, 2360), (16, 2384), (0, 2390)], "glow", 16)
        hug(section(game, 945, tower), 945, 10, depth=6)  # near its top, where its -y face is flattest

def storage(tier, game):
    # A cluster of the game's batteries, 800 apart (machines.py's copies, in Unreal's axes: Blender's y is Unreal's -y), the
    # game's own in the middle; the scene has the game's mesh at every centre (cluster()). Every battery gets the same bands.
    centres = [(0, 0)] + [(x, -y) for x, y in MACHINES["HyperPowerStorage"]["copies"][TIERS[tier - 1]]]
    middle = lambda x, y: math.hypot(x, y) < 300
    collar, shoulder = section(game, 820, middle), section(game, 450, middle)
    for cx, cy in centres:
        hug([(x + cx, y + cy) for x, y in collar], 820, 12)  # above the charge display (z 558..765 on the +-y faces)
        if tier >= 2:
            hug([(x + cx, y + cy) for x, y in shoulder], 450, 10)  # under it
    # The live power connection's mast, ringed under its connector: the middle battery's, from Mk.3 the (0, -800) copy's (Unreal),
    # as make-assets.py moves it there. Round (0, 321) the mast is r 25 up to z 1104 (a bracket to r 26 on its +y side), a collar
    # r 27 to 28.7 from 1104 to 1125, then an insulator stack, r 18 with discs to r 29.4 every 12 from z 1132, to its top at
    # 1185. The ring sleeves the collar, clear of it (16 sides: flats at 98% of the radius) and under the first disc.
    live = 800 if (0, 800) in centres else 0
    ring(0, 321 + live, 29.5, 37, 1110, 1122, "glow", 16, 1)
    for low in (1106, 1122):
        ring(0, 321 + live, 29.5, 39, low, low + 4, "steel", 16, 1)
    # Between neighbours, two each gap at +-150 off the line of centres (clear of the masts at x 0): bus ducts from body to
    # body and rails on the ground between the base plates (+-290 from z ~45 up; the body is within 250 below z 30, so a
    # rail's ends tuck under the plates). The body is round there (r 276 at z 792..848, alike on all four faces), so at 150
    # off the line it is only `reach` out, under the collar: each duct runs to the body and is flanged on a plate tangent to
    # it, sunk 2 into it (the body falls away from the plate by under 1 cm across its 44).
    pitch, side_ = 800, 150
    reach = max(p[0] + (q[0] - p[0]) * (side_ - p[1]) / (q[1] - p[1]) for p, q in zip(collar, collar[1:] + collar[:1]) if (p[1] - side_) * (q[1] - side_) < 0)
    radius, slope = math.hypot(reach, side_), side_ / reach
    clear = 15 * slope + 14 * radius / reach + 2  # how far past the duct's end the plate stands out at the strip's edge, and 2
    for cx, cy in centres:
        for dx, dy in ((1, 0), (0, 1)):
            if (cx + dx * pitch, cy + dy * pitch) not in centres:
                continue
            for side in (-side_, side_):
                x, y = cx + dx * pitch / 2 + dy * side, cy + dy * pitch / 2 + dx * side
                span = lambda length, width: (length, width) if dx else (width, length)
                gap = pitch - 2 * reach
                box((x, y, 820), (*span(gap, 26), 40), "steel", 2)  # a duct, a glowing strip round its middle
                box((x, y, 820), (*span(gap - 2 * clear, 30), 10), "glow", .5)
                for end in (-1, 1):  # flanged onto the bodies: the plate's normal points from its battery's centre through (reach, side)
                    nx, ny = (-end * dx * reach + dy * side) / radius, (-end * dy * reach + dx * side) / radius
                    bx, by = x + end * dx * pitch / 2 - dy * side, y + end * dy * pitch / 2 - dx * side  # that battery's centre
                    box((bx + nx * (radius + 6), by + ny * (radius + 6), 820), (16, 44, 56), "steel", 2, math.atan2(ny, nx))
                box((x, y, 20), (*span(pitch - 2 * 280, 34), 40), "steel", 3)
                box((x, y, 41), (*span(pitch - 2 * 290 - 20, 10), 4), "glow", .5)
    if tier >= 5:  # capacitor columns in the four inner crossings, wired to the four collars round them
        cap = {5: 1460, 6: 1860, FLUX: 2260}[tier]
        for x, y in ((-400, -400), (-400, 400), (400, -400), (400, 400)):
            lathe(x, y, [(0, 0), (110, 0), (110, 30), (80, 50), (80, 90), (0, 90)], "steel", 24)
            lathe(x, y, [(0, 90), (45, 90), (45, cap), (0, cap)], "steel", 16)
            for z in range(160, cap - 100, 110):
                ring(x, y, 40, 70, z, z + 30, "steel", 16, 2)
                ring(x, y, 40, 62, z + 30, z + 50, "glow", 16, 2)
            ring(x, y, 40, 72, cap - 30, cap, "steel", 16, 2)
            for sx in (-1, 1):
                for sy in (-1, 1):  # a strut toward each battery, from the column's ring to the collar (566 - 290 out)
                    a = math.atan2(sy, sx)
                    mid = (70 + 276) / 2
                    box((x + sx * mid / math.sqrt(2), y + sy * mid / math.sqrt(2), 835), (276 - 70, 12, 12), "glow", 1, a)
            if tier >= 6:
                crown(x, y, cap, 50, 24)
            if tier == FLUX:  # a lens in the crown, to z 2350
                lathe(x, y, [(0, cap), (34, cap), (40, cap + 50), (22, cap + 82), (0, cap + 90)], "glow", 24)


PARTS = {"Hyperminer": miner, "Hypersmelter": smelter, "Hyperconstructor": constructor, "Hyperassembler": assembler, "Hyperfoundry": foundry,
         "Hypermanufacturer": manufacturer, "HyperWaterExtractor": water_pump, "HyperOilExtractor": oil_pump,
         "Hyperrefinery": refinery, "Hyperpackager": packager, "Hyperblender": blender,
         "Hyperconverter": converter, "HyperParticleAccelerator": particle_accelerator, "HyperQuantumEncoder": quantum_encoder,
         "HyperCoalGenerator": coal_generator, "HyperFuelGenerator": fuel_generator, "HyperNuclearPowerPlant": nuclear,
         "HyperGeothermalGenerator": geothermal, "HyperResourceWellPressurizer": pressurizer,
         "HyperWaterCollector": water_collector, "HyperNitrogenCollector": nitrogen_collector,
         "HyperAwesomeSink": sink, "HyperPowerStorage": storage}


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
        scene.render.filepath = str(ROOT / "assets/icons" / ("T_%s%s_%d.png" % (machine, TIERS[tier - 1], size)))
        bpy.ops.render.render(write_still=True)


def cluster(game, lid, copies):
    """Power storage's scene: the game's lid, then the game's battery again at each copy's centre (Unreal (x, y), so Blender
    (x, -y)). In game they are components on the Build_ Blueprint (make-assets.py), not in our OBJ; here they are for
    ground() and the previews."""
    game = game + import_game_mesh(lid)
    one = list(game)
    for x, y in copies:
        for obj in one:
            copy = obj.copy()
            bpy.context.collection.objects.link(copy)
            copy.location = (obj.location.x + x, obj.location.y - y, obj.location.z)
            game.append(copy)
    bpy.context.view_layer.update()
    return game


args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
previews = Path(args[0]) if args else None
only = set(args[1:])  # e.g. "Hyperminer Flux": preview just those
(ROOT / "assets/icons").mkdir(parents=True, exist_ok=True)
light_textures(ROOT / "assets", "T_HypermachinesLight", TIERS)
bounds = json.loads((ROOT / "assets/bounds.json").read_text()) if only else {}  # a partial run keeps the others'
for machine, row in MACHINES.items():
    mesh, stock = "%s/%s" % (row["folder"], row["mesh"]), "%s/UI/%s" % (row["folder"], row.get("icon", "IconDesc_%s_512.png" % row["folder"]))
    for tier, name in enumerate(TIERS, 1):
        if only and not ({machine, name} <= only or (machine in only and not only & set(TIERS))):
            continue
        bpy.ops.wm.read_factory_settings(use_empty=True)
        game = import_game_mesh(VANILLA / mesh)
        if "copies" in row:
            game = cluster(game, VANILLA / row["folder"] / row["animated"], row["copies"][name])
        PARTS[machine](tier, game)
        full = machine + name
        low, high = export(ROOT / "assets" / ("SM_%s.obj" % full), [o for o in bpy.data.objects if o.type == "MESH" and o not in game])
        limits = row["limits"][name] if isinstance(row["limits"], dict) else row["limits"]
        if any(a < b for a, b in zip(low, limits[0])) or any(a > b for a, b in zip(high, limits[1])):
            raise RuntimeError("%s sticks out of the game's building: %s %s" % (full, low, high))
        bounds[full] = [[round(v, 1) for v in low], [round(v, 1) for v in high]]
        if previews:
            shade_ours(linear(TIER_COLOURS[tier - 1]))
            preview(previews / full)
            ours = [o for o in bpy.data.objects if o.type == "MESH" and o not in game]
            preview(previews / (full + "_close"), ((1, -1, .5), (-1, 1, .5), (1, 1, .3), (-1, -1, .3)), focus=ours, distance=.9)
        icon(machine, stock, tier)
(ROOT / "assets/bounds.json").write_text(json.dumps(bounds, indent=1))

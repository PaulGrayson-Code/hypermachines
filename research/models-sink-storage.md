# Models: Hyper AWESOME Sink and Hyper Power Storage (plan, 2026-12-18)

How the two new families get their tier looks, done the way `../tools/blender-parts/README.md` describes: the game draws
its own mesh, ours is a second collision-free mesh of glowing parts on the same Blueprint, one set per tier, fitted with
`section()`/`hug()`/`ground()` from `scripts/make-models.py`. The sink follows that method unchanged. The power storage
also needs more batteries per building, which the method doesn't cover: see "Power storage" below.

Both are built: `sink()` and `storage()` in `make-models.py`, their OBJs and icons in `assets/` (below, as built). The
first drafts, with renders, were
`/tmp/claude-1002/-home-dev-development-satisfactory/bbb26d4b-af24-41db-a73c-e9c5dcaf9e38/scratchpad/models-proto/proto.py`.
For the storage, `make-models.py` and `render-looks.py` draw the game's battery and lid again at each copy's centre
(`cluster()`; machines.py's `copies` and `animated`), so `ground()` and the renders see the whole cluster.

## Exports and surveys

```sh
tools/asset-export/export.sh --json hypermachines/vanilla Buildable/Factory/ResourceSink Buildable/Factory/PowerStorage
```

Survey pictures (`tools/model-survey/survey.sh`), in the scratchpad
`/tmp/claude-1002/-home-dev-development-satisfactory/bbb26d4b-af24-41db-a73c-e9c5dcaf9e38/scratchpad/models-survey/`:

| Folder | Mesh | Cuts |
| --- | --- | --- |
| `sink/` | `ResourceSink/Mesh/SM_ResourceSink.glb`, bounds (-522, -608, 0) to (923, 697, 2344) | 300 600 900 1200 1500 |
| `sink-x1/` | the same at `SURVEY_SCALE=1`; `tower_minus_y.png` etc. are crops of the tower (1 px = 1 cm, red lines every 100) | 1000 1440 |
| `sink-sk/` | `SK_ResourceSink.glb` (the grinder drum and its arms, animated), bounds (-433, -528, -100) to (433, 224, 953) | |
| `storage/` | `PowerStorage/Mesh/SM_PowerStorage_01.glb`, bounds (-300, -300, 0) to (300, 351, 1185) | 200 600 1000 1150 |
| `storage-sk/` | `SK_PowerStorage_01.glb` (the lid; bones `root`, `top`, `rotator`), bounds (-277, -277, -100) to (277, 275, 1045) | |

`measure.py`, `slots.py` and `front.py` beside them print the sections, `ground()` heights and material-slot boxes quoted
below. Draft renders and contact sheets: `.../scratchpad/models-proto/renders/` (`sheet-sink-0.png`, `sheet-sink-1.png`,
`sheet-storage-0.png`, `sheet-storage-1.png`; Mk.1 to Mk.6 then Flux, two views each).

**Axes.** As for every machine, Blender's Y is Unreal's -Y. Checked on both: the sink's belt input is at Unreal
(0, 500, 100), and the mesh's input face is at Blender y -608; the storage's power connection is at Unreal (0, -321, 1150),
and its mast is at Blender (0, 321). All coordinates below are Blender's (cm).

## Vanilla facts the models depend on (checked against the exported Blueprints)

| | AWESOME Sink (`Build_ResourceSink`) | Power Storage (`Build_PowerStorageMk1`) |
| --- | --- | --- |
| Game mesh | `MainMeshInst` (`FGColoredInstanceMeshProxy`, `SM_ResourceSink`) and `SK_ResourceSink`, both at the origin, no turn: `place=((0, 0, 0), 0)` | `MainMesh` (`FGColoredInstanceMeshProxy`, `SM_PowerStorage_01`, the class's `mMeshMesh`) and `SK_PowerStorage_01` (anim `BPA_PowerStorage`), both at the origin, no turn |
| Clearance (Unreal axes) | (-600, -700, 0) to (1000, 700, 950), plus a box (-300, -400, 0) to (300, 400, 870) at (575, -250, 950), `ExcludeForSnapping` | (-300, -300, 0) to (300, 300, 1200): 6 × 6 m, 12 m tall |
| Connections (Unreal) | belt input (0, 500, 100) yaw 90; power (-361, -321, 898) | power (0, -321.5, 1150) |
| Ladders (Unreal, box half-size) | (-340, -457, 430) 40 × 40 × 400; (322.5, -287, 1100) 40 × 40 × 300 | none |
| Other | `mPowerConsumption` 30 | `mPowerStoreCapacity` 100, `mPowerInputCapacity` 100, `mIndicatorLevelMax` 5 |

The storage's charge display is the mesh's `Display` slot (`MM_PowerStorage_Indicator`): two strips at x -28..27,
y +-256, z 558..765, one on each +-Y face. The material reads custom primitive data 13 (status) and 14 (charge),
`mStatusPrimitiveID` 2 and `mChargePrimitiveID` 3 plus 11 (`FGBuildablePowerStorage.h`); they reach it as the
`ExtraData` of the buildable's customization data (`FGFactoryColoringTypes.h`). `BPA_PowerStorage` reads the battery
status from `GetOwningActor()` cast to the power storage (`kismet.py BPA_PowerStorage.json`), so any copy of the lid on
the same actor animates in step with it.

Not read: how far the storage lid (`top` bone) and the sink's drum and arms move in their animations (the tracks are
compressed in the export). Parts keep clear of the whole space they could reach, as listed under each building.

## AWESOME Sink

### The mesh (measured)

- **Tower** (static): x 320..831, y -98..638 from z ~1000 to 1350 (the upper box; at z 1350 y -29..619), roof z 1397..1405
  (`ground` at (420, 100), (740, 100), (420, 560)); the back-right corner drops to z 974 at (760, 580). Under the box
  the screen recess on the -Y face, z 1000..1120. Lower tower at z 600..800: x 340..804, y -44..625; a round back drum
  centred about (670, 450), r ~210, z 450..950.
- **Dish block** on the roof: x 500..660, y 68..582, z 1400..1500; the mast's foot x 549..613, y 81..141 at z 1510.
- **Antenna mast:** (581, 110), r 6, from ~1830 to its tip at z 2344.
- **Hopper** (static walls) x -335..320, its front stepping back as it rises: y -489 at z 420, -350 at 500, -93 at 600,
  -4 at 700; nothing of it above z ~800 but the power connector. Its top is the **grinder drum** (`SK_ResourceSink`,
  animated): |x| < 272, y -470..214, z 300..953, with arms at |x| 330..433, y -410..120, z 100..650.
- **Front block** under the drum, over the belt's mouth: x -307..307, y -572..-310 at z 150..250 (y -521..-309 at 300).
  It is open in the middle (`ground(200, -560)` finds nothing); the belt input is at (0, -500, 100).
- **Skids** on the ground, top z 22..25: ends at (-490, -585), (-490, 640), (500, -585), (880, 640).
- **Keep clear:** the drum and arms (above), the power connector post x -389..-330, y 289..495, z 720..930 (connection
  (-361, 321, 898)), the two ladders ((-340, 457) z 30..830; (322, 287) z 800..1400, rails at x ~310..318 on the tower's
  -X face) and the small screen on the back face (`ResourceSink` material, x 550..614, y 692, z 162..194).

`limits` for `machines.py`: ((-522, -608, 0), (923, 697, 2400)), the mesh's sides and the Flux lens over the mast.
Bounds as built: Mk.1 (337, -12, 1360) to (828, 632, 2320); Flux (-510, -605, 25) to (900, 660, 2390).

### Parts by tier

The signature is the antenna: it beams the points out, and gains a glowing segment each tier, as the smelter's chimney
does. Everything else sits on the static tower, the skids and the front block, away from the animated drum.

| Tier | Adds | Where |
| --- | --- | --- |
| Mk.1 | glowing segments on the mast, one a tier (Flux 8); a band round the tower's upper box | segments `ring(581, 110, 5, 12, ...)` 26 cm tall in steel collars, from z 2290 down every 45; band `hug(section(game, 1370, x > 325), 1370, 12)`, under the roof |
| Mk.2 | a second band on the box, over the screen recess | `hug(section(game, 1180, x > 325), 1180, 10, depth=6)` |
| Mk.3 | a strip across the front block over the belt's mouth, under its top lip (z 358) | `hug(section(game, 335, y < -505 and abs(x) < 330), 335, 8)`: the front 15 cm of the block only, as behind its lip it slopes down into the hopper under the drum |
| Mk.4 | glowing columns on the tower's +x face, either side of its truss panel | `column` at y 200 and 440, 16 out from the face (x ~800), from its ledge (`ground`, z ~525) up to the mid box's underside (a ray up, z 801) |
| Mk.5 | beacons on the four skid ends and four on the roof | skids (-490, -555), (-490, 640), (490, -555), (890, 610); roof rails (420, 100), (750, 100), (420, 220), (750, 220) |
| Mk.6 | a crown round the mast's foot, on its pedestal | `crown(581, 110, 1506, 42, 24)`, z from `ground`: the foot is r 40 at z 1512, the dish's arms start at z 1550 |
| Flux | a lens on the mast's tip; a band round the mid box over the columns | `lathe` (0, 2338)..(24, 2360)..(0, 2390); `hug(section(game, 945, x > 325), 945, 10, depth=6)`, where the box's -y face is flattest (within 14 cm of the hull) |

`x > 325` takes the tower's -x wall (x 333..350) but not the ladder's rails in front of it (x <= 320, z 800..1400); the
bands passing between them are 6 deep, so their lips stop at x 322. Changed from the draft after close renders: the
draft's Mk.3 band at z 250 crossed the belt's mouth at a slant and its back ran through the chute; its Mk.4 columns
stood one in the air in front of the back drum and one inside the lower tower; its Flux band at z 800 ran along the
mid box's underside, mostly hidden; its crown (r 30) cut into the mast's foot (r 40) and the `x > 340` outline put the
-x side of the bands inside the wall. Still to check in game: a conveyor lift into the input (the Mk.3 strip's front is at
y -534, 74 cm behind the input's face at y -608, from z 327 to 343). `section()` reads the static mesh only; the drum and arms stay
clear by position (no part comes into their box, |x| < 433, y -470..214, z 100..953).

Skipped: bands round the hopper. Its walls are low and the drum stands out past them (at z 700 the walls' outline
starts at y -4 but the drum reaches y -470), so any band there cuts through the drum.

## Power Storage

### The plan: a cluster of the game's batteries, one a foundation

Each tier is more batteries in one building, linked by glowing bus bars, with tier bands on every battery and, from
Mk.5, capacitor columns of our own between them. The batteries stand 800 cm apart, one centred on each foundation, so
the gap between neighbours (2 m between their feet, 2.5 m between their collars) carries the bus bars.

The middle battery is the game's own, left where the Blueprint has it: `MainMesh`, the lid, the display, the power
connection and the hologram's origin all stay vanilla. The layouts have an odd count so the cluster is centred on it,
and it turns about its own centre. The others are copies of the game's meshes as more components on our Build_
Blueprint (below), not geometry in our OBJ: we draw the game's battery by reference, and our OBJ holds only the parts.

| Tier | Batteries (centres, cm, Unreal = Blender here) | Foundations | Clearance (Unreal) | Height |
| --- | --- | --- | --- | --- |
| Mk.1 | 1: (0, 0) | 1 × 1 | vanilla, (-300, -300, 0) to (300, 300, 1200) | 12 m |
| Mk.2 | 3 in a row: (-800, 0), (0, 0), (800, 0) | 3 × 1 | (-1100, -300, 0) to (1100, 300, 1200): 22 × 6 m | 12 m |
| Mk.3 | 5 in a plus: Mk.2 and (0, +-800) | 3 × 3, corners free | two boxes, (-1100, -300) to (1100, 300) and (-300, -1100) to (300, 1100), z 0..1200 | 12 m |
| Mk.4 | 9, 3 × 3 at -800 / 0 / 800 | 3 × 3 | (-1100, -1100, 0) to (1100, 1100, 1200): 22 × 22 m | 12 m |
| Mk.5 | 9, and four capacitor columns to z 1460 | 3 × 3 | as Mk.4, z to 1500 | 15 m |
| Mk.6 | 9, columns to z 1900 with crowns | 3 × 3 | z to 1900 | 19 m |
| Flux | 9, columns to z 2350 with crowns and lenses | 3 × 3 | z to 2400 | 24 m |

The count is a look, not the capacity: `power-storage.md` scales capacity by the generators' k (1,000 to 50,000 MWh),
and 1 / 3 / 5 / 9 batteries plus columns reads as that growth. The 2 m gaps are inside the clearance, so nothing else
can be built in them; the columns and bars stand there.

One power connection: the middle battery's own, on its mast at (0, -321, 1150), at Mk.1 and Mk.2; from Mk.3 the (0, -800)
copy's, at (0, -1121.5, 1150) (`docs/roadmap.md`, Models step 5). The live mast is ringed (below).

### Parts by tier (as built, `storage()`)

Per battery, at its centre (cx, cy):

- **Every tier:** a collar band at z 820, `hug` of the body's section at z 820 (+-277), above the display (top z 765) and
  under the mast's foot (the mast leaves the body at z ~880 on its +Y side). On the live mast only, a glowing ring under
  its connector, r 29.5..37 at z 1110..1122 between steel lips to r 39, round (0, 321): it sleeves the mast's collar (r 27
  to 28.7, z 1104..1125), under the insulator stack (r 18, discs to r 29.4 every 12 cm from z 1132 to the top at 1185).
- **Mk.2 up:** a shoulder band at z 450 (+-253), under the display (bottom z 558).

Between batteries:

- **Mk.2 up: bus ducts and ground rails.** Two a gap, at +-150 off the line of centres so they pass beside the masts
  (x +-25) and above the displays. At z 820 a steel duct 26 × 40 cm from body to body (the body
  is round there, r 276, so at 150 off the line it is 232 out, under the collar: 232 to 568), a glowing strip round its
  middle and a flange plate at each end tangent to the body; on the ground a steel rail 34 × 40 cm from 280 to 520, its ends tucked
  under the base plates (+-290 from z ~45; the body is within 250 below z 30), a glowing strip along its top. The
  ground rails tie the batteries together where the player stands; the ducts where the bands are.
- **Mk.5 up: capacitor columns** in the four inner crossings, (+-400, +-400): a steel foot (r 110, z 0..90), a steel core
  (r 45) and glowing rings (r 62, 20 cm tall) between steel rings every 110 cm, a steel cap at z 1460 (Mk.5), 1860
  (Mk.6) or 2260 (Flux). Four glowing struts at z 835 from each column's ring to the collars round it (70 to 276 out
  along the diagonals). The free space there is about r 225 (each battery's octagonal corner comes within ~340 of its own
  centre, 566 from the crossing).
- **Mk.6 up:** a `crown` on each column's cap (to z 1898). **Flux:** a glowing lens in each crown, to z 2350.

`limits` is per tier in `machines.py`: the clearance's sides, out to the masts on the +Y side as the game's mesh reaches
(y 351, 1151 from Mk.3) and the live mast's ring 10 past them, up to the tier's top. Bounds as built (Blender axes): Mk.1
(-290, -290, 810) to (290, 359, 1126); Mk.2 (-1090, -290, 0) to (1090, 359, 1126); Mk.3 and Mk.4 (-1090, -1090, 0) to
(1090, 1159, 1126); Mk.5 to z 1460, Mk.6 to 1898, Flux to 2350, all inside their clearance (Mk.3's parts stay on the
plus's arms; the +Y reach past 1100 is the live mast's ring, round the mast the game's mesh puts there too). Faces: 624 (Mk.1) to 28,352 (Flux, mostly the
columns' rings).

**Keep clear on every battery:** the lid space (r < 290 above z 930; the lid rests at z 940..1045 and its travel is
unread), the displays (above), and the mast (0, 321), r 18..37, z 880..1185.

### What the cluster needs outside make-models.py

These are build-side, listed because the models depend on them; none is tried yet.

1. **The other batteries.** For each extra centre, on the tier's Build_ Blueprint (a child of `Build_PowerStorageMk1`, as
   the other machines' are of their vanilla Build_): an `FGColoredInstanceMeshProxy` with `SM_PowerStorage_01` (the same
   class as `MainMesh`, so the player's paint should reach it; a plain `StaticMeshComponent` may not take it) with the
   mesh's own collision, and a `SkeletalMeshComponent` with `SK_PowerStorage_01` and anim class `BPA_PowerStorage`, both at
   (x, y, 0). `make-assets.py` already adds a component per Build_ Blueprint; this is the same call in a loop.
2. **Their displays.** The status and charge arrive as customization `ExtraData`. If the buildable applies customization
   data to every colored mesh proxy it has, the copies' displays follow for free; if only `mMeshMesh` gets it, the hook
   that sets the tier's capacity can copy custom primitive data 13 and 14 onto the copies when they change. **The first
   in-game check:** a Mk.2 with one copy, charging, both displays counting up. If neither works, the copies show an empty
   display (cosmetic).
3. **Clearance per tier** (table above), set on the class default object where the capacity is set, or in the Blueprint.
4. **The hologram:** check the build hologram shows the copies (it is built from the class's components) and that a
   cluster snaps to the foundation grid with each battery centred on a foundation. Unverified: where a 6 × 6 m vanilla
   battery's origin snaps on a foundation (`AFGBuildableHologram::mGridSnapSize`, not read).
5. **Cost:** a Mk.4 draws 9 battery meshes and animates 9 lids, about what 9 vanilla batteries cost, which players
   build anyway.

### Alternatives considered

- **2 / 4 / 6 / 9 batteries** (the first idea): an even count puts the actor's origin between batteries, so either the
  middle of the cluster isn't the building's centre (it turns about a corner battery and the cluster grows away from the
  aim point) or `MainMesh`, the lid and the power connection must move in the child Blueprint (inherited component
  overrides). The odd layouts avoid both.
- **A custom core for Mk.6 and Flux** (a tall glowing pillar in place of the middle battery): set `MainMesh`'s mesh to our
  core in the child Blueprint, hide the inherited lid and move the power connection to the core's top. The core then has
  the collision, paint and, with a strip in `MM_PowerStorage_Indicator`, the charge display natively. More striking, but
  it overrides three inherited components and needs a collision mesh of our own; the columns give the custom look
  without either. Worth it if Josh wants one big centrepiece.
- **One OBJ with the batteries in it:** would put Coffee Stain's geometry in our public repo and lose the lid animation.
  No.

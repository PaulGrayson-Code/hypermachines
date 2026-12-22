# Adding a machine family

How a new machine family (Mk.1 to Mk.6 and a Flux of one vanilla building) is added to Hypermachines, end to end, as a
checklist. Line numbers are as of commit `27db95d`. Every machine came in one commit (`af9b44a`, after the Hyperminer and
Hypersmelter in `9288aca`), so there is no per-machine commit to copy: section 4 lists every place the two newest new kinds,
the Geothermal Generator and the Resource Well Pressurizer, touch.

Written for the Hyper AWESOME Sink and Hyper Power Storage; section 3 is what those two do differently from every machine so
far.

## 1. A row or a new kind?

| What the vanilla building is | What it takes |
| --- | --- |
| Another `AFGBuildableManufacturer` (or `...VariablePower`), miner or pump | A row in `Machines()` and in `machines.py`, a parts function in `make-models.py`, its name in `translations/*.po`. Nothing else (`Hypermachines.cpp:85-86`, `machines.py:13-14`). |
| Anything else | All of that, plus a new `EMachine` value and a case in each switch on it (`Configure`, `Describe`, the rate box), any hooks the building needs, and self-test rigs of its own. |

Both new families are new kinds: `AFGBuildableResourceSink` and `AFGBuildablePowerStorage` are plain `AFGBuildableFactory`
children (SML headers `Buildables/FGBuildableResourceSink.h:14`, `Buildables/FGBuildablePowerStorage.h:24`), outside every
code path the mod has.

## 2. The checklist

### 2.1 Export and check the vanilla building

- `tools/asset-export/export.sh hypermachines/vanilla Buildable/Factory/<Folder> --json` (already done for `ResourceSink` and
  `PowerStorage`: `vanilla/Exports/FactoryGame/Content/FactoryGame/Buildable/Factory/`).
- From `Build_*.json`: the class (`SuperStruct`), the class default object's numbers, the `FGColoredInstanceMeshProxy`
  that draws the mesh and its transform (that is `place` in `machines.py`), any animated `SkeletalMeshComponent` the parts
  must stay clear of, the ports.
- Blueprint logic: `tools/asset-export/kismet.py <package.json> [function ...]`. Native logic: the SML headers in
  `.toolchains/sml-project/Source/FactoryGame/Public`, and for bodies the server binary's disassembly (`findings.md`
  sections 6, 9-11 did this).
- Record each figure the code uses in `docs/roadmap.md` "Vanilla numbers checked against exports" (`roadmap.md:100-141`).
- Survey the mesh: `tools/model-survey/survey.sh <mesh.glb> <out> [cut heights]`; the places you use go in
  `make-models.py`'s docstring (`make-models.py:12-61`).

### 2.2 `scripts/machines.py`

Add a row to `MACHINES` (`machines.py:18-102`). Copy the Geothermal one (`machines.py:92-95`) or the Pressurizer
(`machines.py:96-101`, with its note about the animated pistons):

```python
"HyperGeothermalGenerator": dict(
    folder="GeneratorGeoThermal", mesh="Mesh/SM_GeneratorGeoThermal_01.glb", place=((0, 0, 0), 0), icon="GeoThermalPowerGenerator_512.png",
    limits=((-695, -925, 0), (854, 925, 3300)),
    views=[((1, -1.2, .6), None, 1.0), ((-1.2, -.8, .8), "parts", .9), ((1, 1.2, .8), "parts", .8)]),
```

- The key is the asset name, the same string as `FMachine::Asset` in C++.
- `folder` is used as both the folder and the building's name: `Buildable/Factory/<folder>/Build_<folder>`
  (`make-assets.py:36`). `icon` defaults to `UI/IconDesc_<folder>_512.png` (`make-models.py:552`).
- `limits` is the box the parts must stay in (`make-models.py:561`): the building's footprint, as high as you like.
- `assets()` (`machines.py:105-107`) lists every `Build_`/`Desc_`/`Recipe_` asset; `build.sh:135-139` fails if one is
  missing, so a new row is checked for free.

### 2.3 `Machines()` in `Hypermachines.cpp`

Add a row (`Hypermachines.cpp:106-148`). Fields (`FMachine`, `:97-105`): `Asset`, `Folder`, `Kind`, `MW`, `Rate`, `Name`,
`MaxMW`.

```cpp
// MW on average on a normal geyser, both figures: its Flux is typed in MW.
{TEXT("HyperGeothermalGenerator"), TEXT("GeneratorGeoThermal"), EMachine::Geothermal, 200.f, 200.f, NSLOCTEXT("Hypermachines", "GeothermalGenerator", "Hyper Geothermal Generator")},
```

- `MW` and `Rate` feed `PowerFor` (`:169-172`): draw = MW × (rate / Rate)^0.6. For a generator they are its vanilla MW and
  fuel a minute, and `GeneratorMW` (`:188`) is linear in them. Write in a comment where each figure comes from.
- `Folder` is used again at runtime: the vanilla descriptor `<Folder>/Desc_<Folder>` (`:1103`), which places the build
  menu entry, and for generators `<Folder>/Build_<Folder>` (`FuelName`, `:982`).
- Keep the two tables in step: the self-test's research check (`SelfTest.inl:320-321`) and `build.sh` find a mismatch.

### 2.4 A new kind in the C++

Each step below is one place in `Hypermachines.cpp`. With an `EMachine` value added, clang warns at each `switch` that
misses it (`Configure`, `Describe`), but the rate box uses `?:` chains, so check that one by hand.

1. **`EMachine`** (`:87-96`): add the value with a one-line comment saying what it is rated by.
2. **`FKind` predicates** (`:150-161`): `IsMiner`, `IsPump` (rated by pipe, in m³), `IsGenerator` (makes power, draws none).
   They decide `RateOf` and `Most` (`:185-186`): belts' `TierRates` (`:72`), `PipeRates` (`:75`) for a pump, or
   `GeneratorScale` × the row's `Rate` (`:78`) for a generator. A new kind either fits one of these (the Pressurizer is a
   pump here, `:155`) or gets its own branch in `RateOf` and `Most`. `Most` is also the Flux's cap in `SetFluxRate`
   (`:1298`) and the rate box (`:1525`).
3. **Power draw.** `Configure` sets `mPowerConsumption = PowerFor(...)` for every kind that is not `IsGenerator()`
   (`:355-356`), and `SetDefaultPower` does the same on the class default object for the build menu (`:570-583`). A
   building that must not draw (a generator, a battery) has to be kept out of both, and out of the self-test's draw check
   (`SelfTest.inl:1139-1154`).
4. **`Configure`** (`:339-387`), every frame on server and clients. The shared part before the `switch`: minimum producing
   and stopped times to 0, no clock (potential pinned at 1), Somersloops only where `TakesSloops` says so (Mk.1 to Mk.4 of a manufacturer whose vanilla
   class takes them; else the boost is pinned at its least), power, wider pipe ports.
   Then add a `case` calling a `ConfigureX(Cast<AFGThatClass>(Machine), Kind, Rate)`. Copy `ConfigureGeothermal`
   (`:511-527`): read the vanilla figure from `GetDefault<...>(G->GetClass())`, set ours as k × that with `Update` (`:300-306`,
   writes only when it moved), and set any window range figures with it. Set what is not saved or replicated here, every
   frame, so clients and loaded saves work it out again.
5. **Hooks**, in `Install` (`:702-904`), only if the game's own code caps or caches something (findings sections 6, 8, 9).
   Each hook's lambda starts with `KindOf(Self)` (`:173`) so vanilla buildings are untouched. `SUBSCRIBE_METHOD_VIRTUAL`
   needs a sample object whose vtable entry is the body to patch (`GetMutableDefault<...>()`); a short or empty body can't be
   hooked (the generator note at `:759-764`). A hook on an interface method gets the interface's `this`: use `Real<...>()`
   (`:318-331`). The whole block is `#if !WITH_EDITOR` (`:704`, `:903`).
6. **Private fields.** `FHypermachinesHooks` is a friend of the factory classes through `Config/AccessTransformers.ini`;
   add a `Friend=` line for each new class whose protected or private fields you set (`AccessTransformers.ini:1-12`).
   `self-test.sh:16` notes that adding one recompiles the whole game, so expect a long first compile.
7. **`Describe`** (`:989-1039`): the build menu text, one `case` with a Flux and a tier sentence. Copy the Geothermal case
   (`:1033-1036`). New `NSLOCTEXT` keys: `"<Kind>Info"` and `"<Kind>FluxInfo"`.
8. **Rate box** (`UHypermachinesRateWidget::RebuildWidget`, `:1427-1500`): the unit on the current rate (`:1443-1445`,
   `BoxRate` "/ MIN" or `BoxRateMW` "MW", picked for Geothermal only), the hint (`:1461-1469`, a `BoxHint<Kind>` line) and the
   label (`:1470-1473`, `BoxLabel...`). The presets come from `RateOf`/`Most` by themselves (`:1448-1457`).
9. **Research text** (`SetUp`, `:1066-1096`): the machine list in "Unlocks Mk.N of the ..." is built from every row's `Name`
   (`:1067-1070`), and every research adds the generators' sentence (`:1072-1077`). The tier sentence speaks of belts and
   pipes (`:1093-1095`); a building that moves neither may want its own sentence here.
10. **Nothing else to wire.** `SetUp` (`:1098-1122`) loads `Build_`, `Desc_`, `Recipe_<Asset><Tier>` for every row, sets
    names, descriptions, the tier's build cost (the same for every machine, `:1057-1065`) and adds the recipe to its tier's
    research (`:1120-1121`). The subsystem's `Tick` (`:1311-1335`) finds every built one by class with
    `TActorIterator<AFGBuildableFactory>` and calls `Configure`; any `AFGBuildableFactory` child is covered.

### 2.5 The Flux: rate, last rate, copy and paste, save

All generic, keyed by the row's `Asset`; a new kind needs only its unit right.

- A Flux's typed rate lives in `AHypermachinesSubsystem::Rates` (`Hypermachines.h:114-115`, `SaveGame, Replicated`), set
  by `SetFluxRate` (`.cpp:1294-1309`), which clamps to `FluxMin` (1, `:79`) and `Most()`.
- `LastRates` (`.h:116-118`) keeps the last rate set on a Flux of each machine; `StartRate` (`.cpp:219-223`) gives a new Flux
  that, else its Mk.1 rate. `Tick` adds a new Flux to `Rates` at that rate (`:1329-1330`) and keeps the Flux's build menu
  figure current (`:1322-1323`). The rate is in the kind's own units (items, m³, fuel, MW): `findings.md` section 12 is why
  it is per machine.
- Using a Flux opens the rate box: the `OnUse` hook (`:890-902`) patches `AFGBuildable::OnUse_Implementation`, so it covers
  any class that does not override `OnUse` (neither the sink nor power storage does, per their headers).
- Copy and paste: hooked per clipboard family, manufacturers (`:844-859`), extractors, generators (`:860-867`); `Paste`
  (`:907-919`) only onto a Flux of the same machine; the vanilla clipboard's clock and shards are dropped by the
  `Server_PasteSettings` hooks (`:869-886`), and its Somersloops kept where `TakesSloops`. A class with no clipboard of its own gets no copy and paste.
- Typed in the box: `Apply` (`:1516-1539`) sends `Server_SetRate` through the remote call object (`:1343-1347`).

### 2.6 `scripts/make-assets.py`

Nothing per machine: it loops `MACHINES`. For each row and tier it makes `Build_` (a Blueprint child of the vanilla
`Build_<folder>`, `:35-40`), `Desc_` (`UHypermachinesDescriptor`) and `Recipe_` (`UHypermachinesRecipe`), imports
`assets/SM_<name><tier>.obj` as a `StaticMeshComponent` named `HypermachinesParts` on the root at `place` (`:209-231`, with
the bounds check against `assets/bounds.json`, `:167-183`), and the icons (`:244-252`).

- Build menu placement is at runtime, not here: `UHypermachinesDescriptor::Setup` (`.cpp:1127-1144`) copies `mCategory`,
  `mSubCategories`, `mMenuPriority` and the vanilla icons from `<Folder>/Desc_<Folder>`, then adds `.01 × (tier + 1)` to the
  priority, so the tiers sit just after the vanilla building.
- MAM research is also at runtime (`.cpp:1120-1121`); `make-assets.py` only makes the seven `Research_Hypermachines<Tier>`
  and the tree (`:41-81`).
- It runs only inside `build.sh` (`:132-133`), writing into the shared `sml-project/Mods/Hypermachines`, so it can't be
  tried on its own here. `python3 -m py_compile scripts/make-assets.py` checks syntax only.

### 2.7 Models: `scripts/make-models.py` and `assets/`

1. Write a parts function `def thing(tier, game):` (copy `geothermal`, `make-models.py:383-398`, or `pressurizer`,
   `:457-476`): every tier something, and each higher tier adds to the last (bands with `hug(section(game, z, keep), z)`,
   `beacon`, `crown`, `column`; the kit is `tools/blender-parts/parts.py`, its README the method). `tier` is 1-6, 7 for the
   Flux (`FLUX`, `:77`).
2. Name it in `PARTS` (`:479-484`).
3. Note the places you measured in the docstring (`:12-61`).
4. Run it for that machine only, with previews:
   `blender -b --factory-startup --python scripts/make-models.py -- <scratch>/previews HyperX [Mk1 ...]`.
   A partial run keeps every other machine's entry in `bounds.json` (`:550`); a full run regenerates every OBJ and icon.
   Outputs: `assets/SM_<name><tier>.obj` and `.mtl`, the `assets/bounds.json` entry, `assets/icons/T_<name><tier>_{256,512}.png`
   (the game's icon with a tier badge, `icon()`, `:487-542`).
5. Parts are drawn beside the game's mesh, with no collision (`make-assets.py:221`), so the footprint, clearance, ports and
   hologram stay the vanilla building's. Anything outside the footprint is a ghost: that is what `limits` stops.

### 2.8 Icons

- Build menu icons: from `make-models.py` (above). The stock icon must exist in the export (`row["icon"]`).
- The MAM research and tree icons are the Hyperminer's (`.cpp:956-960`); nothing per machine.
- `scripts/make-icon.py` draws only the mod's pause-menu icon (`Hypermachines/Resources/Icon128.png`); no change.

### 2.9 Renders and listing art

- `blender -b --factory-startup --python scripts/render-looks.py -- <out> [--first|--clear] <machine> [tier ...]` renders the
  game's mesh with our parts in game colours (`render-looks.py:1-8`); `vanilla` as the tier renders the plain building.
  Contact sheets: `.toolchains/py/bin/python` with Pillow.
- `scripts/make-banner.mjs` builds the lineups from `docs/media/render-<machine><tier>.png` (`--clear` renders, trimmed):
  groups at `:23-33`, pages at `:38-57`. A new family needs a card in a group, or a new group and page, and its image in the
  README.

### 2.10 Translations

1. Write English only in the C++ (`NSLOCTEXT("Hypermachines", Key, "...")`).
2. `python3 scripts/localize.py` refreshes all 13 `.po` files from the source (`localize.py:1-9`). It runs the editor's
   `GatherText` with no project, so it neither needs a built plugin nor touches the shared `Mods` folder (`:196`); without
   `--install` it writes only `translations/`.
3. Fill every new `msgstr` in the 12 languages (`de es-ES fr it ja ko pl pt-BR ru uk zh-Hans zh-Hant`). Machine names stay
   English in every language (all 12 keep "Hyper Resource Well Pressurizer"); descriptions, hints and labels are
   translated. Placeholders must match the English: `localize.py:223-225` fails otherwise.
4. Run it again: each language should report every string done.

New keys for a new kind: the name, `<Kind>Info`, `<Kind>FluxInfo`, `BoxHint<Kind>`, and any new label or unit.

### 2.11 Self-test rigs (`Private/SelfTest.inl`)

Compiled only with `HYPERMACHINES_SELFTEST=1` (`Hypermachines.Build.cs:17-19`); `Run` starts 20 s after the world does
(`.cpp:1251-1255`). Do not run `self-test.sh` in this workflow; write the rigs so the next self-test covers them.

- **Free checks.** `Research` (`:296-339`) checks every row's seven recipes are in their research. `CheckPower`
  (`:1079-1155`) checks each `FRig` machine's draw against `PowerFor` (`:1139-1154`): a kind that draws nothing must be kept
  out of `Rigs` or that loop, as generators are (they live in `Gens`).
- **A plain rig** (`FRig`, `:33-46`): `Machine(World, Asset, At, Node, Recipe)` (`:229-243`) spawns one, `AddRig(Name, M,
  Target)` (`:245-250`) counts its output inventory every frame and checks the rate over a 60 s window after a 30 s warm-up
  (`Tick`, `:1281-1426`). Smallest example, the water pumps (`:652-669`):
  `AddRig(TEXT("Hyper Water Extractor Mk.1"), Machine(World, TEXT("HyperWaterExtractorMk1"), Pumps + FVector(3000, 0, 0), Lake, nullptr), 1200);`
  A Flux rig calls `SetRate(Store, M, Rate)` (`:101-106`) so the rate is checked again after a save and load (`:439-453`).
- **Generator rigs on a real circuit** (`FGenRig`, `:50-78`; the `Gen` lambda, `:864-899`): the generator and a vanilla
  Constructor as its load, joined by a hidden power connection so they are a grid of their own
  (`To->SetIsHidden(true); To->AddHiddenConnection(From);`, `:889-895`). The load draws 1 MW until the generator makes its
  full figure, then 99.9 % of it (`TickGenerators`, `:1190-1203`); energy is summed from the power info every frame
  (`:1204-1205`) and checked at the report (`ReportGenerators`, `:1209-1279`). The server runs with `FG.GameRules.NoPower`,
  which only makes `Factory_HasPower` true: circuits still balance, generators make power and fuses trip (`findings.md`
  section 9). A power storage rig is this pattern with the battery on the same hidden grid.
- **New state across a save.** `Reload` (`:261-292`) finds every rig again by actor name and runs one more window. A new rig
  array needs its own names recorded (as `:1031-1034`) and found again there.
- **Placement.** Rigs are spawned in the air near the first impure iron node (`Up`, `First`), each group at its own offset;
  pick an unused offset.

### 2.12 Docs

- `README.md`: a paragraph and lineup image under "What you get" (`:11-57`), the Flux's units (`:51-57`), the tier table if
  the new kind has its own figures (`:65-73`).
- `docs/roadmap.md`: status and counts (`:12-18`, "19 machines", "133 buildables"; `:97`), the "At a glance" table
  (`:41-64`), vanilla numbers checked (`:100-141`), a section of its own as the others (for example `:211-234`).
- `research/findings.md`: a numbered section for whatever was read from the binary or measured (as sections 9-11).
- Public text, shown to Josh as a draft first (top-level `CLAUDE.md` rule): `docs/publishing/listing.md`, the
  `Description` in `Hypermachines/Hypermachines.uplugin` (`:7`, "every production machine, extractor and generator").

### 2.13 Checking it compiles

Only `compile.sh` (the editor compile under the shared build lock) in this workflow. It builds `FactoryEditor`, where
`WITH_EDITOR` is 1 and `HYPERMACHINES_SELFTEST` is 0, so **it does not compile the hooks in `Install` (`.cpp:704-903`) or
`SelfTest.inl`**. Errors there show only in the next `build.sh` or `self-test.sh`. Keep new hook code small and in the
style of the hooks beside it, and read it twice.

## 3. What the sink and power storage do differently

Checked against the exports and headers unless marked.

| | AWESOME Sink | Power Storage |
| --- | --- | --- |
| Class | `AFGBuildableResourceSink` (`Build_ResourceSink.json` `SuperStruct`) | `AFGBuildablePowerStorage` |
| Folder / building / descriptor | `ResourceSink` / `Build_ResourceSink` / `Desc_ResourceSink` | `PowerStorage` / `Build_PowerStorageMk1` / `Desc_PowerStorageMk1` |
| Vanilla figures (class default) | 30 MW draw, `mMinimumProducingTime` 20 s | `mPowerStoreCapacity` 100 MWh, `mPowerInputCapacity` 100 MW; output uncapped (header comment) |
| Mesh | `SM_ResourceSink` on `MainMeshInst`, no relative transform; animated `SK_ResourceSink` too | `SM_PowerStorage_01` on `MainMesh`, no relative transform; animated `SK_PowerStorage_01` (Charge, Discharge) |
| Stock icon | `UI/ResourceSink_512.png` (not `IconDesc_...`) | `UI/IconDesc_PowerStorage_512.png` (the default) |
| Ports | one belt input, `Input0` at (0, 500, 100) | power connection only (2 links) |
| Clearance | box (-600, -700, 0) to (1000, 700, 950) | box (-300, -300, 0) to (300, 300, 1200) |

Where they break the checklist:

1. **Power Storage breaks the `Folder` rule.** Its building is `PowerStorage/Build_PowerStorageMk1`, but both scripts and
   C++ build the path from one name: `make-assets.py:36` (`Build_<folder>`), `.cpp:1103` (`Desc_<Folder>`), and
   `make-models.py`/`render-looks.py` take only the folder. With `folder="PowerStorageMk1"` the mesh and icon paths break;
   with `folder="PowerStorage"` the parent class and descriptor do. `.cpp:1133-1134` returns early on a missing vanilla
   descriptor, so the entries would get **no build menu category** and never show. Needs a building name beside the folder
   in both tables (for example `building="PowerStorageMk1"` in `machines.py` and a field in `FMachine`, defaulting to the
   folder).
2. **The sink's icon** needs `icon="ResourceSink_512.png"`.
3. **A battery must not draw.** `Configure` (`.cpp:355`) and `SetDefaultPower` (`:575-576`) give every non-generator kind
   `mPowerConsumption`; the power storage must be kept out (as `IsGenerator`), and out of `CheckPower`'s rig loop.
4. **Battery capacity is cached.** `UFGPowerInfoComponent::InitializeBatteryInfo(store, input)` copies both capacities
   into a `UFGBatteryInfo` whose fields are private, friends only of `UFGPowerInfoComponent` and `UFGPowerCircuitGroup`
   (`FGPowerInfoComponent.h:14-37`, `:193`). Changing `mPowerStoreCapacity` on a built one does not reach the circuit by
   itself. Options: set the tier's figures on the class default object in `SetUp` before any is spawned (as
   `SetDefaultPower` does for draw), which suits fixed tiers; a Flux whose capacity follows its rate needs a `Friend=` for
   `UFGBatteryInfo` (or `AFGBuildablePowerStorage`, whose fields are private too) and setting both. Unverified: where
   `InitializeBatteryInfo` is called, and whether a loaded `mPowerStore` (`SaveGame`) above the vanilla 100 MWh is clamped
   on load before our first `Configure`.
5. **No copy and paste.** Neither class declares `CanUseFactoryClipboard`/`CopySettings` (only generators, manufacturers and
   extractors do, and `AFGBuildable` doesn't), so a Flux rate on these can't be copied as the others are. Unverified in game.
   Say so in the README rather than build a clipboard.
6. **The sink may already keep up.** Hyperbelt's fast pass calls the end building's `Factory_CollectInput` after each of its
   steps, and the AWESOME Sink has its own `Factory_CollectInput_Implementation` (header `:28`;
   `hyperbelt/research/belt-only-ticks.md` points 5 and 6). So a vanilla sink on a Hyperbelt Flux may already take far more
   than 1 item a step. Unverified: measure a vanilla sink on a Hyperbelt Flux first, then decide what a tier changes (rate
   cap, points, draw).
7. **Rates and units.** Neither fits belts, pipes or fuel. The sink is rated by items a minute in (belt rates fit); the
   battery by MWh stored or MW in, which needs its own branch in `RateOf`/`Most`, its own unit in the rate box (as
   `BoxRateMW`), and its own sentence in `Describe` and in the research text.
8. **Larger or custom models.** The pipeline only adds parts beside the vanilla mesh, inside `limits`, with no collision. A
   bigger battery cluster outside the 600 × 600 footprint would be walked and built through. Doing it properly means, per
   tier: a new `mClearanceData` on our `Build_` class default object (`EditDefaultsOnly`, `FGBuildable.h:1020-1022`; settable
   from `make-assets.py`, unverified), collision on the imported mesh (`make-assets.py:151` turns it off), and either hiding
   or swapping the vanilla `MainMesh`. None of that exists yet; staying in the footprint (taller clusters, stacked cells)
   keeps to the method as it is.
9. **Animated parts.** Both have a skeletal mesh that moves (the sink's grinder, the battery's charge animation): survey it
   and keep the parts clear, as the Pressurizer's pistons (`machines.py:96-97`).

## 4. The two newest new kinds, every place they touch

### Geothermal Generator (`EMachine::Geothermal`)

| File | Lines | What |
| --- | --- | --- |
| `Hypermachines.cpp` | 94 | enum value |
| | 140-141 | `Machines()` row, both figures 200 (MW on a normal geyser) |
| | 156, 185-188 | counts as a generator: k-scaled `RateOf`, no draw, `GeneratorMW` |
| | 380-382, 511-527 | `Configure` case and `ConfigureGeothermal` (factor and constant k × vanilla, window range) |
| | 572-575 | `SetDefaultPower`: menu figure left to the vanilla curve |
| | 1033-1036 | `Describe` |
| | 1443-1444, 1463, 1471 | rate box: MW unit, hint, label |
| `AccessTransformers.ini` | 9 | `Friend` for `AFGBuildableGeneratorGeoThermal` |
| `machines.py` | 92-95 | row |
| `make-models.py` | 60-61, 383-398, 484 | survey notes, `geothermal`, `PARTS` |
| `SelfTest.inl` | 234-235 | `Machine` sets its geyser |
| | 918-927 | rigs on the nearest free geysers (Mk.1, Mk.6, Flux at 15,000 MW) |
| | 1229-1247 | report: factor, average MW by purity, constant |
| | 1117 | `CheckPower`: MW per tier |
| `.po` | | `GeothermalGenerator`, `GeothermalInfo`, `GeothermalFluxInfo`, `BoxHintGeothermal`, `BoxLabelGeothermal`, `BoxRateMW` |
| Docs | | `roadmap.md:59`, `:281-316`; `findings.md:264-269`; `README.md:41-45` |

### Resource Well Pressurizer (`EMachine::Pressurizer`)

| File | Lines | What |
| --- | --- | --- |
| `Hypermachines.cpp` | 9-10, 25-26 | includes for the activator, extractor and well nodes |
| | 95 | enum value |
| | 142-145 | row (150 MW at 60 m³, with its ponytail note) |
| | 155 | counts as a pump: pipe rates, in m³ |
| | 383-384, 404-450 | `Configure` case; `ConfigureWell` runs the game's extractors on its well, `Unboost` gives one back, `WellOf` for the hook |
| | 691-700, 1318-1319, 1334 | `Forget` unboosts extractors no Hyper pressurizer ran this frame (`Boosted` swapped each `Tick`) |
| | 822 | the pipe push hook also scales an extractor on a Hyper well |
| | 1026-1032 | `Describe` |
| | 1464 | rate box hint (label and unit as a pump's) |
| `machines.py` | 96-101 | row, with the pistons' clearance |
| `make-models.py` | 56-59, 457-476, 484 | survey notes, `pressurizer`, `PARTS` |
| `SelfTest.inl` | 89-92 | the swap rig's state |
| | 958-1029 | rigs on the nearest wells and a nitrogen well, Flux clamped then set, a well swapped back to vanilla |
| | 1316-1330, 1416-1418 | the swap: dismantle, build the game's own, slot back to 50 m³ |
| | 1091-1092 | `CheckPower` |
| `.po` | | `ResourceWellPressurizer`, `PressurizerInfo`, `PressurizerFluxInfo`, `BoxHintPressurizer` |
| Docs | | `roadmap.md:58`, `:211-234`; `findings.md` section 11; `README.md:31-39` |

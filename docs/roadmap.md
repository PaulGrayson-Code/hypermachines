# Hypermachines roadmap

Goal: for every base-game production machine, take its **top vanilla tier** and make Mk.1 to Mk.6 plus a Flux, built
the way the Hyperminer and Hypersmelter were: export and survey the vanilla mesh, fit tier parts with
`../tools/blender-parts` (its README is the method), get the rate from batch production (`research/findings.md`
section 6), and prove it with self-test rigs (`SelfTest.inl`). Then Hyper generators to power it all.

Every vanilla figure the code uses was checked against the exported Blueprint JSON (`export.sh --json`,
`../tools/asset-export/kismet.py`) or the server binary; they are listed under "checked against exports" and in
`research/findings.md`.

## Status (2026-12-17): every machine done

All 19 machines in the table below (G4 parked) come in Mk.1 to Mk.6 and a Flux: 133 buildables, 7 MAM researches (each
unlocks its tier of all 19), power at rate^0.6 (generators linear k), models for every tier, 12 languages. The last
self-test run passed 539 checks with 0 failed, then 1,049 with 0 failed after a save and load (the loaded save now runs a
full report window over every rig again, not just the Flux rates). The full build (`scripts/build hypermachines`)
succeeds. Contact sheets of every machine's tiers: `~/scratch/hypermachines-test/sheets/`.

Fixed after the final review:

- **A new Flux starts at its own machine's last rate**, else its Mk.1's (`LastRates`, per machine). One shared figure
  across items, m³, rods and MW made a fresh Nuclear Flux start at 625 GW. Copy and paste carry a Flux rate only to a Flux
  of the same machine. (`findings.md` section 12.)
- **The generator belt hook skips the game's own factory tick**, flagged around `AFGBuildableSubsystem::TickFactory`:
  `ParallelFor` also runs chains on the game thread, so `IsInGameThread()` alone let vanilla-speed chains call
  `CollectFuel` while the generator ticked on a worker.
- **A pump is held to one Mk.6 pipe** (60,000 m³), so a Mk.6 on a pure node no longer pumps 120,000 into one port that
  passes 60,000; descriptions say "(at most 60,000)".
- **Generator fuel slots** hold 20 s of fuel or a stack (were 10,000: 83 hours of rods in a Mk.1 plant).
- **A swapped-back Resource Well Extractor** gets its 50 m³ slot and port flow back (the grown slot was saved).
- Self-test: geothermal MW against the tier's figure by purity, a Coal Flux changed while it runs, the loaded-save
  window, the build menu of generator Flux, paste across machines, a new Nuclear Flux's start. `build.sh` fails if
  `machines.py` lists nothing.

Still open (none blocks a release): the window's progress bar at batch rates and multiplayer client windows, power
following the belt rate where a pipe binds (ponytail), the pressurizer's draw ignoring its extractor count (as vanilla),
the Nuclear Flux's least of 1 rod (12,500 MW), the circuit UI with a 625 GW plant, and `Hypermachines.uplugin`'s
description (public text, for Josh to redraft). Nothing here was tried with a game client yet.

## At a glance

| Order | Machine (vanilla source) | Kind / code path | Ports in → out | Effort (h) |
| --- | --- | --- | --- | --- |
| 0 | Core generalisation (below), **done** | shared | | 10 |
| 1 | Constructor (`ConstructorMk1`), **done** | manufacturer batch, as is | 1 solid → 1 solid | 6 |
| 2 | Assembler (`AssemblerMk1`), **done** | manufacturer batch | 2 solid → 1 solid | 6 |
| 3 | Foundry (`FoundryMk1`), **done** | manufacturer batch | 2 solid → 1 solid | 6 |
| 4 | Manufacturer (`ManufacturerMk1`), **done** | manufacturer batch | 3-4 solid → 1 solid | 8 |
| 5 | Water Extractor (`WaterPump`), **done** | **fluid extractor (new)** | node-free → 1 fluid | 10 |
| 6 | Oil Extractor (`OilPump`), **done** | fluid extractor | node → 1 fluid | 5 |
| 7 | Refinery (`OilRefinery`), **done** | manufacturer batch + fluids | 1 solid + 1 fluid → 1 solid + 1 fluid | 12 |
| 8 | Packager (`Packager`), **done** | manufacturer batch + fluids | 1+1 → 1+1 | 6 |
| 9 | Blender (`Blender`), **done** | manufacturer batch + fluids | 2 solid + 2 fluid → 1 solid + 1 fluid | 8 |
| 10 | Converter (`Converter`), **done** | **variable power** manufacturer | 2 solid → 1 solid + 1 fluid (one recipe has no inputs) | 12 |
| 11 | Particle Accelerator (`HadronCollider`), **done** | variable power manufacturer | 3 solid + 1 fluid → 1 solid | 12 |
| 12 | Quantum Encoder (`QuantumEncoder`), **done** | variable power manufacturer | 3 solid + 1 fluid → 1 solid + 1 fluid | 12 |
| 13 | Resource Well Pressurizer (`FrackingSmasher` + `FrackingExtractor`), **done** | **pressurizer (new)**: runs the game's extractors | well → N fluid/gas | 16 |
| G1 | Geothermal Generator (`GeneratorGeoThermal`), **done** | **geothermal (new)**, no fuel | none | 10 |
| G2 | Coal / Fuel Generator (`GeneratorCoal`, `GeneratorFuel`), **done** | **generator (new)** | solid or fluid (+ water) | 12 |
| G3 | Nuclear Power Plant (`GeneratorNuclear`), **done** | generator + waste | rods + water → waste | 10 |
| G4 | Alien Power Augmenter | power booster | Alien Power Matrix | park it |
| S1 | AWESOME Sink (`ResourceSink`), **written, not yet built or self-tested** | **sink (new)**: a capped collect hook | 1 solid → points | 16 |
| S2 | Power Storage (`PowerStorage`, assets `PowerStorageMk1`), **written, not yet built or self-tested** | **storage (new)**: capacity per tier, a battery tick hook, battery clusters | power in and out | 31 |

Total about 170 h, plus 47 h for S1 and S2 (the Effort table below). A plain manufacturer after the core work is mostly model time (about 4 h of the 6).

## 0. Core generalisation (done 2026-12-17)

What a new machine builds on, all in place and covered by the self-test:

- **Machine table.** `Machines()` in `Hypermachines.cpp` (asset name, vanilla folder, kind, vanilla MW and its busiest
  port's rate for `PowerFor`, name) and `scripts/machines.py` (vanilla folder, mesh, where the mesh sits, part limits,
  render views). `SetUp`, `KindName`, `Describe`, the research text ("Unlocks Mk.1 of the Hyperminer and Hypersmelter"),
  the self-test's research check, `make-assets.py`, `make-models.py`, `render-looks.py` and `build.sh`'s asset check all
  loop over them. **A plain manufacturer is a row in each table, a parts function in `make-models.py` (named in
  `PARTS`) and its name in `translations/*.po`**; nothing else. A new kind (fluid extractor, generator, pressurizer) adds
  an `EMachine` value, a `Configure` case and a `Describe` case, and the compiler points at each switch.
- **Busiest-port rate (decision 1).** `CyclesPerMinute`: cycles a minute = least over ingredients and products of (port
  limit / amount a cycle), a belt port at the tier's belt rate, a fluid port at its Hyperpipes rate (`PipeRates`:
  1,200 / 2,400 / 6,000 / 15,000 / 30,000 / 60,000 m³). A Flux's typed rate is its busiest port's: items for a belt, m³
  for a pipe, a pipe capped at 60,000. Smelter on Caterium (3 ore → 1 ingot): Mk.1 800 ingots, Mk.6 40,000, Flux at
  240,000 80,000. Iron and copper (1:1) unchanged. Power still follows the tier rate (rate^0.6, decision 2).
- **Fluid units.** `IsFluid` (`GetForm` liquid or gas) and `Units` turn thousandths into m³ in the rate rule and the
  self-test's counts and window figures.
- **Fluid slots** grow to 2,500 m³ (50 × the game's 50 m³), item slots to 10,000; told apart by size, never shrunk,
  idempotent (checked on a vanilla refinery).
- **No-ingredient recipes** run (`CyclesPossible` no longer returns 0 for an empty ingredient list), limited by output
  room only.
- **Slot = recipe index holds for mixed recipes.** On vanilla refineries the game itself puts ingredient I in input slot
  I and product I in output slot I, solid-first (Plastic) and fluid-first (Alumina Solution) alike, and points each pipe
  at its fluid's slot. So `BatchTick`'s `AddStackToIndex(I, ...)` and the collect hook's slot choice are safe.
- Rate box hint and descriptions are per kind ("its busiest input or output moves 2,400 a minute"), research text lists
  every machine, all 12 languages translated.

Still open: the window's progress bar at batch rates, multiplayer client windows. (Real pipes into a machine and the fluid
wording landed with the fluid machines, below; save and load of grown slots is covered by the loaded-save window.)

Build menu: 19 machines × 7 = 133 entries. Each vanilla building's entries sort after it; check the menu stays usable with a
client.

### Vanilla numbers checked against exports (2026-12-17)

| Asset | Figure |
| --- | --- |
| `Build_SmelterMk1` | 4 MW |
| `Build_MinerMk3` | 45 MW, extract cycle 0.25 s, 1 item (240/min on a normal node) |
| `Build_OilRefinery` | 30 MW |
| `Recipe_IngotIron` | 1 ore → 1 ingot, 2 s |
| `Recipe_IngotCaterium` | 3 ore → 1 ingot, 4 s |
| `Recipe_Plastic` | 3 m³ crude → 2 plastic + 1 m³ heavy oil residue, 6 s |
| `Recipe_AluminaSolution` | 12 bauxite + 18 m³ water → 12 m³ alumina solution + 5 silica, 6 s (fluid first product) |
| `Recipe_UnpackageWater` | 2 packaged water → 2 m³ water + 2 canisters, default duration |
| `Build_ConstructorMk1` | 4 MW; mesh `ConstructorMk1_static` at the actor's origin |
| `Build_AssemblerMk1` | 15 MW; mesh `AssemblerMk1_static` at (0, -50, -20) |
| `Build_FoundryMk1` | 16 MW; mesh `FoundryMk1_static` at (0, -40, 0), yaw 180; icon `IconDesc_Foundry_512` |
| `Build_ManufacturerMk1` | 55 MW; mesh `SM_Manufacturer` at the origin; icon `IconDesc_Manufacturer_512`; 4 inputs |
| `Recipe_IronPlate` | 3 ingots → 2 plates, 6 s (30 ingots/min: the Hyperconstructor's power reference) |
| `Recipe_Screw` | 1 rod → 4 screws, 6 s |
| `Recipe_IronPlateReinforced` | 6 plates + 12 screws → 1, 12 s (60 screws/min: the Hyperassembler's reference) |
| `Recipe_IngotSteel` (in `Recipes/Smelter/`) | 3 iron ore + 3 coal → 3 steel, 4 s (45/min: the Hyperfoundry's reference) |
| `Recipe_Computer` | 4 circuit boards + 8 cable + 16 plastic → 1, 24 s (40 plastic/min: the Hypermanufacturer's reference) |
| `Recipe_ModularFrameHeavy` | 5 modular frames + 20 steel pipe + 5 encased beams + 120 screws → 1, 30 s |
| `Recipe_SpaceElevatorPart_5` (Adaptive Control Unit) | 5 automated wiring + 5 circuit boards + 1 heavy frame + 2 computers → 1, 60 s |
| `Build_WaterPump` | 20 MW; `AFGBuildableWaterPump`; 2,000 (2 m³) a 1 s cycle = 120 m³/min; `mFluidStackSizeMultiplier` 4; startup 10 s; mesh `SM_WaterPump_01` at the origin; pipe port at (0, -460, 240); icon `UI/Waterpump_512` |
| `Build_OilPump` | 40 MW; 2,000 a 1 s cycle = 120 m³/min on a normal node (60 impure: a 2 s cycle); mesh `OilPump_static` at (0, 110, 0); icon `UI/OilPump_512` |
| Pipe ports (`UFGPipeConnectionFactory`) | each its own fluid box at `FFluidBox::DEFAULT_FLOW_LIMIT` (10 m³/s = 600/min); a building pushes at most `mInventoryStackToFluidRate` (10,000 thousandths a second = 600/min) into it and pulls at most `mFluidToInventoryStackRate` (also 600/min) out of it |
| `Build_OilRefinery` | 30 MW; mesh `SM_OilRefinery_01` at the origin, yaw 180; belt in (200, 900, 100), out (200, -900, 100); pipe in (-200, 900, 175), out (-200, -900, 175) |
| `Build_Packager` | 10 MW; mesh `SM_Packager_01` at the origin, yaw 540 (180); belt in (0, -300, 100), out (0, 300, 100); pipe in (0, -380, 375), out (0, 350, 375); also an animated `SK_Packager_01` |
| `Build_Blender` | 75 MW; mesh `SM_Blender_01` at the origin (plus its mixer and liquid meshes at (-255, -3, 1200)); belts in (200 and 600, -700, 100), out (-200, 700, 100); pipes in (-200 and -600, -700, 175), out (-600, 740, 175) |
| `Recipe_Rubber` | 3 m³ crude → 2 rubber + 2 m³ heavy oil residue, 6 s |
| `Recipe_LiquidFuel` | 6 m³ crude → 4 m³ fuel + 3 polymer resin, 6 s (fluid first product) |
| `Recipe_PetroleumCoke` | 4 m³ heavy oil residue → 12 coke, 6 s |
| `Recipe_PackagedWater` (in `Recipes/OilRefinery/`, made in the Packager) | 2 m³ water + 2 canisters → 2 packaged water, 2 s (60 m³ a minute: the Hyperpackager's reference) |
| `Recipe_NitricAcid` | 12 m³ nitrogen + 3 m³ water + 1 iron plate → 3 m³ nitric acid, 6 s (120 m³ of nitrogen a minute: the Hyperblender's reference) |
| `Recipe_NonFissileUranium` | 15 uranium waste + 10 silica + 6 m³ nitric + 6 m³ sulfuric acid → 20 + 6 m³ water, 24 s |
| `Recipe_RocketFuel` | 6 m³ turbofuel + 1 m³ nitric acid → 10 m³ rocket fuel + 1 compacted coal, 6 s |
| `Build_Converter` | `AFGBuildableManufacturerVariablePower`, menu 100-400 MW; curve cubic through (0, .5), (.25, 1), (.5, .5), (.75, 0), (1, .5); mesh `SM_Converter_01` at the origin (animated panels `SM_VAT_Converter` inside its glass); belts in (+-200, -680, 100), out (200, 660, 100); pipe out (-200, 700, 175) |
| `Build_HadronCollider` (Particle Accelerator) | variable power, menu 250-1,500 MW; curve linear 0 to 1; mesh `SM_HadronCollider_01` at (1000, -200, 0), yaw 180; belts in (-600 and -200, 900, 100), out (-400, -1310, 100); pipe in (200, 990, 175) |
| `Build_QuantumEncoder` | variable power, menu 0-2,000 MW; curve ten flat steps averaging 0.5; `mFluidStackSizeMultiplier` 2; mesh `SM_QuantumEncoder_01` at the origin plus the animated arm `SK_QuantumEncoder_01`; belts in (+-200, -2460, 100) and (-600, -2100, 100), out (-200, 2100, 100); pipe in (600, -2090, 175), out (200, 2160, 175) |
| Converter recipes | all 100 + 300 MW (250 on average): `Converter/Recipe_QuantumEnergy` nothing → 10 m³ Excited Photonic Matter, 3 s; `Recipe_DarkEnergy` 5 SAM → 10 m³ Dark Matter Residue, 6 s; `Recipe_FicsiteIngot_Iron` 4 SAM + 24 iron ingots → 1, 6 s (the Hyperconverter's reference); `ResourceConversion/Recipe_Iron_Limestone` 1 SAM + 24 limestone → 12 iron ore, 6 s; `Alt_Tier9/Recipe_Alternate_IonizedFuel_Dark` 12 packaged rocket fuel + 4 dark matter → 10 m³ ionized fuel + 2 compacted coal, 3 s |
| Particle Accelerator recipes | `HadronCollider/Recipe_Diamond` 20 coal → 1, 2 s, 250 + 500 MW (the reference); `Recipe_Plutonium` 250 + 500; `HadronCollider/Recipe_DarkMatter` 1 diamond + 5 m³ residue → 1, 2 s, 500 + 1,000; `Converter/Recipe_Ficsonium` 1 plutonium waste + 1 singularity cell + 20 m³ residue → 1, 6 s, 500 + 1,000; `SpaceElevatorPart_9` (Nuclear Pasta) 200 copper powder + 1 cube → 1, 120 s, 500 + 1,000 |
| Quantum Encoder recipes | all 0 + 2,000 MW (1,000): `Recipe_TemporalProcessor` 5 time crystals + 1 supercomputer + 15 ficsite mesh + 25 m³ photonic → 1 + 25 m³ residue, 20 s; `Recipe_SuperpositionOscillator` 6 dark matter + 1 crystal oscillator + 9 alclad sheets + 25 m³ → 1 + 25 m³, 12 s (the reference); `Recipe_SyntheticPowerShard` 2 time crystals + 2 dark matter + 12 quartz + 12 m³ → 1 + 12 m³, 12 s; `Recipe_AlienPowerFuel` 5 SAM fluctuators + 3 shards + 3 superposition oscillators + 24 m³ → 1 + 24 m³, 24 s |

## Manufacturer batch machines (Constructor, Assembler, Foundry, Manufacturer): done 2026-12-17

Hyperconstructor, Hyperassembler, Hyperfoundry and Hypermanufacturer are rows in `Machines()` and `machines.py`, a parts
function each in `make-models.py` and their names in the `.po` files; no other code. Power at rate^0.6 from each one's
vanilla MW and a staple recipe's busiest port (table above): Mk.1 55 / 137 / 174 / 642 MW, Mk.6 580 / 1,435 / 1,818 /
6,709 MW, Flux at 240,000 879 / 2,174 / 2,756 / 10,168 MW. Self-test rigs (section 14 of `SelfTest.inl`): Mk.1, Mk.6 and
Flux of each on 1-, 2-, 3- and 4-ingredient recipes stocked by hand (Iron Plate, Screw, Reinforced Iron Plate, Steel Ingot,
Adaptive Control Unit, Computer, Heavy Modular Frame), plus a Hypermanufacturer Mk.6 on Heavy Modular Frames fed by four
Flux belts from four Flux machines (section 15). Mk.1 Heavy Modular Frames would be only 20 a minute, under the self-test's
1% resolution, so Mk.1 runs the Adaptive Control Unit (5 a cycle at most, 480 a minute) and Computer instead.

Same path as the Hypersmelter: Blueprint child of the vanilla `Build_`, `mManufacturingSpeed` from the rate, batch tick,
`CanProduce` worked out fresh, collect-input hook that keeps pulling into the grown slots. The hooks sit on
`AFGBuildableManufacturer` and these are all that native class, so no new C++ beyond the table.

- **Multi-input batching** is general (`CyclesPossible` loops every ingredient). The collect hook loops every input port ×
  every ingredient slot, one `Factory_GrabOutput` per item: a Mk.6 Hypermanufacturer on four Flux belts (150,000 items a
  minute in) kept its rate and its slots full (`findings.md`, multi-input machines).
- An input that arrives unevenly (one belt starved) just lowers N; nothing new. Alternate recipes change the per-cycle
  amounts; the busiest-port rule handles it.
- Rigs: Mk.1, Mk.6 and Flux per machine with ingredients by hand, and one four-belt chain (the Manufacturer's); the
  Constructor, Assembler and Foundry have no belt chain of their own, as the four-belt one covers the same hook.

## Fluid machines (Refinery, Packager, Blender): done 2026-12-17

Hyperrefinery, Hyperpackager and Hyperblender are `EMachine::FluidManufacturer` rows: the manufacturer's batch path
exactly (`Configure` treats both kinds alike), only their text differs ("... {0} a minute on a belt, or {1} m³ on a pipe",
a rate box hint and label in items or m³). A fluid port runs at the tier's Hyperpipes rate (decision 1), so Plastic on a
Mk.1 is 400 cycles (1,200 m³ of oil) and 800 plastic, not the belt's 2,400. Power at rate^0.6 of the tier's belt rate from
30 / 10 / 75 MW at Plastic's 30 m³ of oil, Packaged Water's 60 m³ and Nitric Acid's 120 m³ of nitrogen: Mk.1 416 / 91 /
453 MW, Mk.6 4,349 / 956 / 4,732 MW, Flux at 240,000 6,591 / 1,450 / 7,173 MW. (Power follows the belt rate even where a
pipe binds; marked ponytail.)

- **Pipe input had the extractors' two caps** (`findings.md` section 8): the pull out of a port (`mFluidToInventoryStackRate`,
  600 m³ a minute) and the port's own box. The box fix already covered every Hypermachine port; a hook on
  `UFGPipeConnectionComponent::Factory_PullPipeInput` now scales a Hypermachine port's pull time as the push hook does.
  The manufacturer pulls up to its slot's room (`GetSlotSize`), so the grown 2,500 m³ slots fill.
- Fluid output is the pumps' push, unchanged: 40,000 m³ a minute of Alumina Solution left a Hyperrefinery Mk.6 through
  Hyperpipes Mk.6.
- Byproducts must still be drained (as vanilla); the rigs empty every output but the one a pipe takes.
- Self-test (sections 19 and 20 of `SelfTest.inl`): Mk.1, Mk.6 and Flux of each, stocked by hand, on Plastic, Fuel (fluid
  first product), Alumina Solution, Petroleum Coke, Rubber, Packaged and Unpackaged Water, Nitric Acid, Non-Fissile
  Uranium (four ingredients, two of them fluids, two products) and Rocket Fuel; every one within 0.1%. Then real pipes:
  Water Extractor Mk.1 > Hyperpipes Mk.1 > Hyperpackager Mk.1 (1,198 packaged water a minute of 1,200), Water Extractor
  Mk.6 > Hyperpipes Mk.6 > Hyperrefinery Mk.6 on Alumina Solution, its product out through three Hyperpipes Mk.6 (40,000
  m³ of 40,000), and the same into one of a Hyperblender Mk.6's two pipe inputs on Nitric Acid, out by pipe (15,000 of
  15,000). `Stock` leaves out a fluid whose pipe is connected, so the piped water is all the machine gets.

## Extractors (Water Extractor, Oil Extractor, Resource Well Pressurizer)

### Water and Oil Extractor: done 2026-12-17

Hyper Water Extractor and Hyper Oil Extractor are `EMachine::FluidExtractor` rows: rates are Hyperpipes' (1,200 /
2,400 / 6,000 / 15,000 / 30,000 / 60,000 m³/min, Flux up to 60,000; by purity on a node, but never over 60,000, all one port
can pass), power at rate^0.6 from 20 / 40 MW at 120 m³ (Mk.1 80 /
159 MW, Mk.6 833 / 1,665 MW). The rate box, presets and texts switch to m³ for them (`FKind::Rates()`/`Most()`).

- **No new tick.** The game's own extractor tick already runs every cycle due in a step and fills up to the slot, for
  fluids too (the Hyperminer's hook still leaves fluids to it). `ConfigureMiner` gives a pump the miner's numbers in
  thousandths (up to 100 m³ a cycle, cycles of 0.1 s or more); `GrowSlots` grows the fluid slot. `AFGBuildableWaterPump`
  overrides nothing of the tick. Water has no purity; oil is as the Hyperminer (Flux undoes it).
- **Ports were the cap, twice** (`findings.md`, section 8): the push into a port (600/min) and the port's own fluid box
  (600/min). Both widened for Hypermachines only; vanilla buildings and pipes are untouched.
- Self-test (sections 16-18): vanilla pump at 120, Mk.1, Mk.6 and Flux on a lake (a pump placed in the air with its water
  volume set), a Flux typed 240,000 clamped to 60,000, Mk.1 into Hyperpipes Mk.1 (1,199) and Mk.6 into Hyperpipes Mk.6
  (60,000) emptied at the far end, and vanilla, Mk.1, Mk.6 and a Flux on oil nodes. The test server needs Hyperpipes in
  its `Mods` for the pipe rigs.

### Resource Well Pressurizer: done 2026-12-17

Hyper Resource Well Pressurizer is one new building, an `EMachine::Pressurizer` row on `FrackingSmasher`; the Resource Well
Extractors on its well stay the game's own buildings (`findings.md`, section 11).

- **Rates.** Each extractor on its well pumps the tier's pipe rate from a normal satellite (1,200 / 2,400 / 6,000 / 15,000 /
  30,000 / 60,000 m³/min), half impure, double pure, at most one Mk.6 pipe's 60,000 (its one port); a Flux's extractors pump
  its typed rate (up to 60,000) on any satellite.
  Vanilla, checked: 1 m³ a 1 s cycle per extractor on a normal satellite (60 m³/min; 30 impure, 120 pure).
- **Power** at rate^0.6 from 150 MW at 60 m³: Mk.1 905 MW, Mk.6 9,464, a Flux at 45,000 7,964. ponytail: as vanilla, the
  draw ignores how many extractors the well has.
- **Code.** `ConfigureWell` runs every frame from `Configure`: for each extractor on the well, `ConfigureMiner` (the pump
  numbers), its slot grown and its port widened; the push hook lets an extractor on a Hyper well push past 600/min
  (`WellOf`). An extractor no Hyper pressurizer ran this frame gets the game's numbers back (`Unboost`), so swapping the
  pressurizer for the game's own, or dismantling it, restores vanilla. The activator's clock is pinned to 100 %, and the
  extractors copy it.
- Self-test (section 23): Mk.1 on the nearest water/oil well (two extractors emptied by hand at 2,400 each on pure
  satellites, one into Hyperpipes Mk.1 at 1,200), Mk.6 on the nearest nitrogen well (60,000 each on pure: one pipe's most), a Flux typed
  240,000 clamped to 60,000 then set to 45,000 (impure and pure at 45,000, one into Hyperpipes Mk.6 at 45,000), and a Mk.1
  swapped for the game's pressurizer 5 s in, whose extractor is back at 60 with its 50 m³ slot. Draws and unlocks checked; the
  Flux keeps its rate over a save and load.
- Model: light bands round the body under its roof (one a tier, up to four), beacons on the frame's tips from Mk.2, a
  crown round the roof's nozzle from Mk.3, roof beacons between the pistons from Mk.5, a band low on the roof part at Mk.6
  and a second crown on the Flux. The pistons (`SK_Fracker_01`, animated) rise to z 2,218 through the roof; parts stay clear.

## Variable power machines (Converter, Particle Accelerator, Quantum Encoder): done 2026-12-17

Hyperconverter, Hyper Particle Accelerator and Hyper Quantum Encoder are `EMachine::FluidManufacturer` rows (the batch path
fires for `AFGBuildableManufacturerVariablePower`: `findings.md` section 10). Rates from a staple recipe's busiest port:
Ficsite Ingot's 24 iron ingots (and the ore conversions' 24), Diamonds' 20 coal, Superposition Oscillator's 25 m³ of Excited
Photonic Matter a cycle, so 240, 600 and 125 a minute.

**Power: the recipe's average, steadily, at rate^0.6.** The game draws a curve over each cycle (Converter 100-400 MW,
Accelerator 250-750 or 500-1,500 by recipe, Encoder 0-2,000); every curve averages half its range, so 250, 500 or 1,000 and
1,000 MW. Ours draw `PowerFor(rate, that average)` flat: peak = average, the grid's most is the same figure, and the build
menu shows the least and the most over the machine's recipes.

| Machine | Mk.1 (2,400) | Mk.6 (120,000) | Flux 240,000 |
| --- | --- | --- | --- |
| Hyperconverter (250 MW recipes) | 995 MW | 10,407 MW | 15,774 MW |
| Hyper Particle Accelerator, 500 MW recipes | 1,149 MW | 12,011 MW | 18,206 MW |
| Hyper Particle Accelerator, 1,000 MW recipes | 2,297 MW | 24,022 MW | 36,411 MW |
| Hyper Quantum Encoder (1,000 MW) | 5,888 MW | 61,569 MW | 93,321 MW |

Sensible per tier: each tier is cheaper per item than the vanilla buildings it replaces (a Mk.6 Accelerator on Dark Matter
makes 12,000 a minute, 400 vanilla Accelerators' worth, for 24 GW against their 400 GW). The Quantum Encoder is always held
back by its pipe (25 m³ of photonic matter a cycle), so with the belt-rate ponytail it pays as if it ran at the belt rate:
Mk.1 makes 48 cycles a minute (9.6 vanilla) for 5,888 MW (5.9 vanilla's power). Still under vanilla per item at every
tier; if balance asks, follow the binding port (one change in `PowerFor`'s caller).

- Excited Photonic Matter (no ingredients) runs on the batch path unchanged: 120 cycles a minute at Mk.1, its pipe out bound.
- Byproducts must still go: the Quantum Encoder's Dark Matter Residue stops it when its slot fills, as vanilla.
- Self-test (section 22 of `SelfTest.inl`): Mk.1, Mk.6 and Flux of each stocked by hand, every one within 0.03% and drawing
  one figure all minute (its average = its peak = the grid's most): Excited Photonic Matter from nothing (1,200 m³ at Mk.1,
  60,000 at Mk.6), Iron Ore from Limestone (1,200 / 60,000), Dark Matter Residue at 30,000, Ionized Fuel (Dark) at 240,000
  (60,000 m³: its pipe), Diamonds (120 / 6,000 / 1,200 at 24,000), Dark Matter Crystals (240 / 12,000), Nuclear Pasta (600),
  Ficsonium (3,000), Synthetic Power Shards (100), Temporal Processors and Superposition Oscillators (2,400), Alien Power
  Matrix (2,500) and Oscillators at 12,000 (480). The game's own three over a minute: 250.0, 499.7 and 1,000.1 MW on
  average (100-400, 250-749, 0-2,000), each at its vanilla rate. A real chain on Hyperpipes Mk.6: Hyperconverter Mk.6 >
  Hyper Quantum Encoder Mk.6 (2,400 Temporal Processors, all 60,000 m³ of photonic matter) > its Dark Matter Residue >
  Hyper Particle Accelerator Mk.6 (12,000 Dark Matter Crystals). The build menu's ranges, `PowerFor` figures and the
  no-ingredient cycle rule checked too; 480 checks pass, 0 fail (518 with the loaded save's).
- Models: bands round the Converter's crystal and base, the Accelerator's control-block cage and core with beacons on its
  deck, the Encoder's arm housing (clear of the animated arm's sweep), end blocks and chimney.

## Power generation

Hypermachines already draw serious power (`findings.md` section 7): a Mk.6 miner + smelter is 2.5 GW, a Flux pair 3.7 GW,
and a Hyper Manufacturer line will be tens of GW. Vanilla generators can't keep up without thousands of buildings.

### Done (2026-12-17): Hyper Coal Generator, Hyper Fuel Generator, Hyper Nuclear Power Plant, Hyper Geothermal Generator

Two kinds in the machine table: `EMachine::Generator` (coal, fuel, nuclear) and `EMachine::Geothermal`. A row's MW and
rate are the vanilla building's MW and its first fuel a minute (15 coal, 20 m³ of Fuel, 0.2 rods); geothermal's are both
200 (MW on average on a normal geyser), so its Flux is typed in MW. A tier's rate is k × the row's rate (k = 10, 25, 50,
100, 175, 250 for Mk.1 to Mk.6), the Flux's at most k = 250; MW are linear in the rate (`GeneratorMW`). Each frame
`Configure` sets `mPowerProduction` (and pushes a changed figure to the grid while it runs, as the game only does on
start), grows the fuel slot (fluid or not by `mUsesFluidsAsFuel`), the water slot and the waste slot; for geothermal it
sets the curve's factor and constant to k × the vanilla ones. Generators draw nothing (`PowerFor` skipped). No fuel batch
tick was needed (findings section 9): two hooks instead, the fuel collect and the Nuclear reload.

Verified vanilla numbers (exports): Coal 75 MW on Coal / Compacted Coal / Petroleum Coke (300 MJ coal, 15 a minute), water
10 L a MJ (45 m³ a minute); Fuel 250 MW on Fuel, Turbofuel, Biofuel, Rocket Fuel, Ionized Fuel (0.75 MJ a litre, 20 m³ a
minute), `mFuelLoadAmount` 1,000 L; Nuclear 2,500 MW on Uranium, Plutonium and Ficsonium rods (750,000 MJ, 50 waste a
rod: 0.2 rods and 10 waste a minute), water 1.6 L a MJ (240 m³ a minute); Geothermal constant 0, factor 200 (the C++
default), 60 s cycle, so 100/200/400 MW on average by purity. All four are full blast.

Self-test (all within 0.1% of the want, on grids of their own with a vanilla Constructor drawing 99.9% as the load):

| Rig | MW | Fuel a minute | Water m³/min | Waste/min |
| --- | --- | --- | --- | --- |
| Coal Mk.1 / Mk.6 / Flux at 1,000 | 750 / 18,750 / 5,000 | 150 / 3,750 / 1,000 | 450 / 11,250 / 3,000 | |
| Fuel Mk.1 / Mk.6 / Flux at 2,000 | 2,500 / 62,500 / 25,000 | 200 / 5,000 / 2,000 m³ | | |
| Nuclear Mk.1 / Mk.6 / Flux at 7 | 25,000 / 625,000 / 87,500 | 2 / 50 / 7 | 2,400 / 60,000 / 8,400 | 100 / 2,500 / 350 |
| Geothermal Mk.1 (impure) / Mk.6 (normal) / Flux 15,000 (impure) | 1,000 / 49,993 / 7,501 | | | |
| Hyperminer Flux > Hyperbelt Flux at 3,750 > Coal Mk.6 | 18,750 | 3,750 by belt | 11,250 | |
| Water Extractor Mk.6 > Hyperpipe Mk.6 > Nuclear Mk.5 | 437,500 | 35 | 42,000 by pipe | 1,749 |

Since the final review: a solid fuel slot holds 20 s of fuel or a stack (not 10,000), a new Flux starts at its own
machine's last rate (Mk.1's if none), the Flux build-menu MW are checked (Coal 10,000, Fuel 25,000, Nuclear 87,500 at
their last rates), geothermal MW are checked against the tier's figure by purity, a Coal Flux changed from 1,000 to 2,000
while running made 10,000 MW on 2,000 coal, and every generator rig passes again after a save and load.

Open: the Flux's lowest rate is the shared 1 a minute, so a Nuclear Flux can't go under 1 rod (12,500 MW, 5× vanilla).
The circuit UI with a 625 GW plant is not looked at by hand yet (float precision pitfall below).

### What vanilla allows

- `AFGBuildableGenerator::mPowerProduction` (MW) and the potential (clock) are plain fields; the burn rate follows the MW
  (energy per second / fuel's energy value).
- `AFGBuildableGeneratorFuel`: `mFuelLoadAmount` (1,000 for fluids = 1 m³), supplemental water (`mSupplementalToPowerRatio`),
  `LoadFuel` / `Factory_TickPowerProduction`. Checked (findings section 9): the power tick loads as many pieces as a step
  burns, so there is **no** one-load-per-step cap; the belt collect is the cap (one item a step).
- `AFGBuildableGeneratorNuclear`: waste goes to `mOutputInventory`, one piece a tick, and it loads no rod while the last
  one's waste is still owed (findings section 9).
- `AFGBuildableGeneratorGeoThermal`: no fuel; MW from `mVariablePowerProductionConstant/Factor/CycleLength` and node purity.
- `AFGBuildablePowerBooster` (Alien Power Augmenter): `mBasePowerProduction` plus a % boost of the circuit
  (`mBaseBoostPercentage`, more while fuelled with Alien Power Matrix).

### Scaling per tier

Generators are rated by **power**, and their fuel and water must fit one belt/pipe of the tier. Proposed: tier multiplier
k on vanilla, linear (k× fuel, k× MW, no efficiency bonus, so Hyper power stays as costly per MJ as vanilla), k chosen
so Nuclear's water (240 m³/min × k) fits Hyperpipes Mk.6 at the top:

| k | Mk.1 ×10 | Mk.2 ×25 | Mk.3 ×50 | Mk.4 ×100 | Mk.5 ×175 | Mk.6 ×250 | Flux typed, ≤ ×250 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Coal (75 MW, 15 coal + 45 m³ water/min) | 0.75 GW | 1.9 GW | 3.75 GW | 7.5 GW | 13 GW | 19 GW (3,750 coal, 11,250 m³) |
| Fuel (250 MW, 20 m³ fuel/min) | 2.5 GW | 6.3 GW | 12.5 GW | 25 GW | 44 GW | 63 GW (5,000 m³ fuel) |
| Nuclear (2,500 MW, 0.2 rods + 240 m³ water, 10 waste/min) | 25 GW | 63 GW | 125 GW | 250 GW | 438 GW | 625 GW (50 rods, 60,000 m³, 2,500 waste) |
| Geothermal (avg 100/200/400 MW by purity) | 2 GW | 5 GW | 10 GW | 20 GW | 35 GW | 50 GW (normal node) |

A fuel batch tick turned out unneeded: the game's power tick already loads as many pieces as a step burns. What capped
coal was the belt (one item a step, 1,800 a minute at 30 Hz) and what stalled Nuclear was its waste (findings section 9).

### Higher-tier fuels instead?

A denser fuel (more MJ per item) only makes a **vanilla** generator burn fewer items at the same MW; it adds no power. So
new fuels are not a substitute for Hyper generators. Worth it only to cut logistics (e.g. a dense rod for Hyper Nuclear
so it isn't 2,500 waste/min). Suggest: no new fuels in the first pass.

### Pitfalls

- **One building, one grid.** A Mk.6 Nuclear is 625 GW. If it starves for one step the fuse trips the whole grid.
  Power Storage (100 MWh each) lasts under a second at that draw. The generator's batch tick must never stall on a
  stale cached `CanProduce`-style flag (the bug class in findings section 5).
- **Float precision.** Circuit totals are float MW: 625,000 MW is fine, but small consumers vanish into rounding next to
  it, and the power graph/UI may show odd numbers. Check the circuit UI with one Mk.6 plant.
- **Waste.** Nuclear at ×250 makes 2,500 waste/min that must leave on a belt or the plant stops (and trips the grid).
- **Geothermal** is the cheapest win (no fuel, no slicing) but geysers are few; it's the right first generator to prove
  the generator plumbing (table row, power fields, model, rigs on a real grid, not `NoPower`).
- **Alien Power Augmenter**: a % boost of the whole circuit compounds with Hyper generators (10% of 625 GW is 62 GW per
  augmenter). A Hyper version is a balance trap; park it, or give it a flat MW only.
- Self-test runs with `FG.GameRules.NoPower`; generator rigs need a real circuit and a measured production figure. Done:
  `NoPower` only makes `Factory_HasPower` true, circuits still run (findings section 9), so each rig is a generator and a
  vanilla Constructor load on a grid of their own.

## Hyper AWESOME Sink and Hyper Power Storage (written 2026-12-18, not yet built or self-tested)

Two new kinds, both plain `AFGBuildableFactory` children outside every code path the mod has (SML headers
`FGBuildableResourceSink.h:14`, `FGBuildablePowerStorage.h:24`). From the research in `research/sink.md`,
`research/power-storage.md`, `research/models-sink-storage.md` and the checklist with line anchors in
`research/adding-a-machine.md`. Nothing here is built or measured yet: every vanilla figure was read from the exports
(`export.sh --json`), the SML headers or the Linux server binary, and what wasn't is marked unverified.

Both follow the decisions above: Mk.1 to Mk.6 and a Flux, each tier unlocked by the existing research of that tier, the
same build cost table as every Hypermachine (`SetUp`), no clock or Somersloops (these two take none in any tier).

### Vanilla numbers checked (2026-12-18)

| Asset | Figure |
| --- | --- |
| `Build_ResourceSink` | `AFGBuildableResourceSink` (the Blueprint adds effects only, no `Factory_CollectInput`); 30 MW; `mMinimumProducingTime` 20 s; `mProcessingTime` 3 s (the C++ default, from the constructor); one belt input `Input0` at (0, 500, 100), yaw 90, no pipe port, no output, **no input buffer**; power connection (-361, -321, 898); meshes `SM_ResourceSink` and the animated grinder `SK_ResourceSink`, both at the origin; clearance (-600, -700, 0) to (1000, 700, 950) plus a tower box; icon `UI/ResourceSink_512`; menu sub-category `SC_AWESOME`, priority 2; window `BPW_ResourceSink` (global figures and coupon printing only) |
| `Recipe_ResourceSink` | 15 Reinforced Iron Plate, 30 Cable, 45 Concrete (ours cost the Hypermachines table instead) |
| `DT_ResourceSinkPoints` | 391 rows, 173 sinkable: Iron Ore 1, Iron Ingot 2, up to Ballistic Warp Drive 2,895,334. A row worth 0 is refused (Uranium and Plutonium Waste, Plutonium Pellet and Cell, Non-Fissile Uranium, Ficsonium and its rod, Somersloop, Power Slugs and Shards, Hard Drive, ...) |
| `DT_ResourceSinkRewardLevels` | 3,000 coupons for 249,628,123,500 points, then 249,501,250 points a coupon |
| `AFGResourceSinkSubsystem` (binary) | points queued per item (two 16-byte allocations), drained once a frame; total points int64, the points-a-minute figure int32 (saturates), coupons and levels int32. No rate limit anywhere |
| `Build_PowerStorageMk1` (folder `PowerStorage`) | `AFGBuildablePowerStorage`; `mPowerStoreCapacity` 100 MWh and `mPowerInputCapacity` 100 MW, both private `EditDefaultsOnly`; no output cap (header comment and binary); `mIndicatorLevelMax` 5; power connection (0, -321.5, 1150), 2 links; clearance (-300, -300, 0) to (300, 300, 1200); `MainMesh` `SM_PowerStorage_01` and the animated lid `SK_PowerStorage_01` (`BPA_PowerStorage`) at the origin; the display reads custom primitive data 13 (status) and 14 (charge); icon `UI/IconDesc_PowerStorage_512`; window `BPW_PowerStorage` |
| `Recipe_PowerStorageMk1` | 5 Encased Industrial Beam, 10 Modular Frame, 100 Wire; menu Power, sub-category Power Poles, priority 10. Which milestone unlocks it: not exported, unverified |
| `UFGBatteryInfo` | made by `InitializeBatteryInfo` in `BeginPlay` (authority) from the actor's two figures; the circuit uses only it from then on. `SetPowerStore` is public, the capacities private (friends `UFGPowerInfoComponent`, `UFGPowerCircuitGroup`) |
| `UFGPowerCircuitGroup::TickBatteries` (binary) | discharge: every battery gives in proportion to what it holds, no cap. Charge: the surplus split equally among the active batteries not full, each capped at **the first active, non-full battery's** input capacity (0x1b8252c-0x1b82555), found in `mCircuits` order, then each circuit's `mPowerInfos`: the order `AFGCircuitSubsystem::RebuildCircuit` walks the graph in ("in the order they should be updated", `FGPowerCircuit.h:300`), not build order. Store and every step's energy are 32-bit floats, `MW × dt / 3600` a step. Private, not inlined (Linux through the PLT; the Windows DLL exports it, RVA `0x9333e0`) |
| What charges a battery (binary) | `PreTickCircuitGroup` (0x1b80f40) adds a power info's dynamic capacity to the group's **base** production when it is full blast (bit 2 of `+0x138`), else to its dynamic capacity. `TickPowerCircuitGroup` (0x1b81a20) asks dynamic producers only for the shortfall of consumption over base, so `net` (what `TickBatteries` gets) is positive only from base production. Vanilla Coal, Fuel and Nuclear set `mIsFullBlast` (exports; `AFGBuildableGeneratorFuel::BeginPlay` calls `SetFullBlast`, 0x17146a8), and ours are their children (`research/findings.md`, full blast measured): their whole capacity is base, and the surplus over the load charges batteries |
| `AFGBuildableFactory::Factory_HasPower` (0x16ff540) | true under `GNoPower` (`FG.GameRules.NoPower`); else **false when there is no power info** (`+0x6f8`), else the power info's has-power bit and no blown fuse. Storage containers, the Space Elevator and Hyperdepot's ports have no power info. `AFGBuildablePowerStorage` overrides it |
| The sink's `mProducingTimer` | counted down only in `AFGBuildableResourceSink::Tick` (0x1766e20), with no condition in the body; the header (above `mProducingTimer`) says it "will only count down if we have significance", so a sink out of significance stays producing |
| The battery's display (binary) | `UpdateExtraCustomizationData` (0x1743590) writes the status (a table indexed by `mBatteryStatus`) and charge = `mIndicatorLevel / mIndicatorLevelMax` (the 5-block level, not `mPowerStore`) into `mCustomizationData.ExtraData` and calls `SetCustomizationData` on `mMeshMesh` (`+0x7c8`) only. `GainedSignificance_Implementation` (0x17434a0) does the same inline, without calling it |
| Saves | only the actor's float `mPowerStore`; `BeginPlay` clamps it to the class default's capacity |

### Tiers

**Hyper AWESOME Sink.** Its belt input takes up to the tier's Hyperbelt rate, for the same points an item as the
vanilla sink. Power is `PowerFor` from 30 MW at 1,200 a minute (a Mk.6 vanilla belt, the most vanilla belts feed a sink;
the sink has no recipe to take a staple rate from, so this reference is a choice), drawn only while it sinks (until 3 s
after the last item, as vanilla).

| | Mk.1 | Mk.2 | Mk.3 | Mk.4 | Mk.5 | Mk.6 | Flux |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Most it takes, items a minute | 2,400 | 10,000 | 30,000 | 60,000 | 90,000 | 120,000 | typed, 1 to 240,000 |
| Power, MW: 30 × (rate / 1,200)^0.6 | 45 | 107 | 207 | 314 | 400 | 475 | 646 at 200,000, 721 at 240,000 |
| Points | as vanilla | | | | | | |

**Hyper Power Storage.** Capacity and charge cap are both the generators' k times vanilla's 100 MWh and 100 MW, so every
tier fills in an hour, and one Mk.n battery covers a Mk.n Nuclear Power Plant (k × 2,500 MW) for 144 s, as one vanilla
battery covers a vanilla plant. Output has no cap, as vanilla. It draws nothing.

| | Mk.1 | Mk.2 | Mk.3 | Mk.4 | Mk.5 | Mk.6 | Flux |
| --- | --- | --- | --- | --- | --- | --- | --- |
| k | 10 | 25 | 50 | 100 | 175 | 250 | typed |
| Capacity, MWh | 1,000 | 2,500 | 5,000 | 10,000 | 17,500 | 25,000 | typed, 1 to 25,000 |
| Charge cap, MW | 1,000 | 2,500 | 5,000 | 10,000 | 17,500 | 25,000 | the typed figure |
| Covers a Mk.6 Nuclear (625,000 MW) for | 5.8 s | 14 s | 29 s | 58 s | 101 s | 144 s | up to 144 s |
| Batteries in the model | 1 | 3 in a row | 5 in a plus | 9 (3 × 3) | 9 and 4 columns | 9, taller columns, crowns | 9, columns, crowns and lenses |
| Footprint (foundations) / height | 1 × 1 / 12 m | 3 × 1 / 12 m | 3 × 3 without corners / 12 m | 3 × 3 / 12 m | 3 × 3 / 15 m | 3 × 3 / 19 m | 3 × 3 / 24 m |

The Flux is typed in MWh (its charge cap in MW is the same figure), up to 250×, as the generators' Flux. The research
proposed a fixed Flux (k = 500, no rate window) instead, since a battery has nothing to match a typed figure to; that is
open question 2 below.

### Hyper AWESOME Sink: what a tier can change

By reading, a **vanilla** sink already takes a whole Hyperbelt (`research/sink.md` section 2): it takes one item per input
per `Factory_CollectInput` call, a belt offers one item a call (its lead item), and Hyperbelt's fast pass calls the end
building's collect after each of its rounds, each of which brings at most one item. Its points path has no cap. So a Hyper
Sink has nothing to add to reach 240,000 a minute, and the tier is a cap, the house rule ("its busiest input moves the
tier's belt rate"). On Hyperbelt that makes a Hyper Sink a vanilla sink with a cap and a bigger draw (open question 1).
The first rig (S1 below) checks the claim before anything else is built on it.

### Hyper AWESOME Sink: code

- **Kind.** `EMachine::Sink`, rated by belt in items a minute: `RateOf` and `Most` take the belt branch unchanged (`TierRates`,
  `FluxMax`). Row in `Machines()`:

  ```cpp
  // The vanilla sink takes whatever its belt brings: 30 MW against a Mk.6 belt's 1,200 a minute, the most vanilla belts feed it.
  {TEXT("HyperAwesomeSink"), TEXT("ResourceSink"), EMachine::Sink, 30.f, 1200.f, NSLOCTEXT("Hypermachines", "AwesomeSink", "Hyper AWESOME Sink")},
  ```

  and in `machines.py`: `folder="ResourceSink"`, `mesh="Mesh/SM_ResourceSink.glb"`, `place=((0, 0, 0), 0)`,
  `icon="ResourceSink_512.png"` (not the `IconDesc_` default), `limits=((-522, -608, 0), (923, 697, 2400))`.
- **`Configure`.** The shared part applies as it is: power from `PowerFor`, `mMinimumProducingTime` 0 (vanilla's 20 s only
  keeps the effects on; `mProducingTimer` still holds them 3 s past the last item). `Configure` has no `dt`, so a
  `ConfigureSink` case reads `Machine->GetWorld()->GetDeltaSeconds()` and, on the server:
  - refills the sink's budget: `Budget = min(Budget + Rate / 60 × dt, max(1, Rate / 60 × 1.0))`, a second's items and at
    least one. A second, not a quarter: after a slow frame Hyperbelt carries up to `MaxCarry` (0.5 s, `Hyperbelt.cpp:482`)
    on top of the frame's own `dt`, all of it delivered that frame, and a smaller cap would drop it and leave the sink
    short of its rate;
  - ends a stale "producing": the sink's `Tick` is the only thing that counts `mProducingTimer` down, and not while the
    sink is out of significance, so on a listen server a Hyper Sink away from the host would keep its full draw (up to
    721 MW) after its belt stops. Each budget keeps its own idle time (`dt` added here, zeroed by the collect on each item);
    once it passes `mProcessingTime`, `mProducingTimer = 0`. This doesn't depend on how significance stops the tick
    (`!IsActorTickEnabled()` was the other idea; unverified that significance works through it).

  A budget is a small struct per sink (`std::atomic<int64>` milli-items and the idle time), held by `TSharedPtr` in a
  `TMap<const AFGBuildableResourceSink *, ...>` behind an `FRWLock` of its own, as `Batches`: added on the game thread, found
  under a read lock and spent with a compare-exchange by the collect, dropped in `Forget`. No write lock per collect call.
- **The collect hook.** `SUBSCRIBE_METHOD_VIRTUAL(AFGBuildableResourceSink::Factory_CollectInput_Implementation,
  GetMutableDefault<AFGBuildableResourceSink>(), ...)`, for Hyper Sinks only (`KindOf`); the game's body is 0x210 bytes,
  long enough to hook. It cancels the game's body and runs vanilla's loop (read from the disassembly) with the budget:
  1. `AFGBuildableFactory::Factory_CollectInput_Implementation()` first, as vanilla does (call at 0x17669d1);
  2. return when `IsProductionPaused() || (GetProducingPowerConsumption() > 0 && !Factory_HasPower())`, the gate of the
     game's own `Factory_Tick` (it matters for Hyperbelt's calls, which skip that gate);
  3. for each connected input while the budget holds an item: peek; `mResourceSinkSubsystem->AddPoints_ThreadSafe`
     (public), returning on a refused item; grab, its result unchecked; spend one, zero the idle time,
     `mProducingTimer = mProcessingTime`. Points before the grab, as vanilla: that order is what keeps a refused item on
     its belt instead of lost.

  A refused item returns, as vanilla: with one input it blocks its belt either way. It catches both callers: the game's
  factory tick (on its workers) and Hyperbelt's fast pass (game thread; for a native class it calls the virtual directly).
- **`AccessTransformers.ini`:** `Friend` for `AFGBuildableResourceSink` (`mFactoryInputConnections`,
  `mResourceSinkSubsystem`, `mProcessingTime`, `mProducingTimer` are private).
- **Flux.** Typed items a minute, 1 to 240,000; `Rates`, `LastRates`, save and the rate box are generic. Using it opens the
  rate box through the existing `OnUse` hook (the sink doesn't override `OnUse`); its "Machine menu" button must still open
  `BPW_ResourceSink`, the only place to print coupons: check by hand. No copy and paste (the sink has no clipboard): say
  so in the README.
- **Text.** `SinkInfo` "Sinks up to {0} items a minute from its belt, for the same points as the AWESOME Sink.",
  `SinkFluxInfo` "Sinks the rate you type, up to {0} a minute, for the same points as the AWESOME Sink. Use it to set the
  rate.", `BoxHintSink`; the unit is `BoxRate` (/ MIN). The research sentence ("{2} a minute through each machine's
  busiest belt") fits it as it is.
- **Ports.** Vanilla's one belt input; no output, no pipe port. Fluids stay out: the point table lists them in an unknown
  unit and vanilla never sinks them.
- **Build menu.** `SC_AWESOME`, just after the vanilla sink (priority 2.01 to 2.07, from `UHypermachinesDescriptor::Setup`).

**Hyperbelt fix (its own repo and commit).** Hyperbelt's fast pass calls `Factory_CollectInput` itself, which skips the
game's standby and power gate in `AFGBuildableFactory::Factory_Tick`: by reading, a vanilla sink that is unpowered or on
standby still sinks a fast belt and scores. `FFactoryInput::Collect()` (`Hyperbelt.cpp:487`) should return when
`IsProductionPaused() || (GetProducingPowerConsumption() > 0 && !Factory_HasPower())`, the vanilla `Factory_Tick` gate,
for every building at a fast belt's end. Not a bare `!Factory_HasPower()`: that is false for any building without a power
info (vanilla table above), so storage containers, the Space Elevator and Hyperdepot's ports would stop taking items from
a fast belt. The test server runs `NoPower`, where `Factory_HasPower` is always true, so the self-test can't see the power
half. Hyperbelt's self-test gets two checks: a vanilla sink on standby at the end of a Flux belt takes nothing, and a
storage container at the end of a Flux belt still fills. The power half is checked by hand on a real grid (an unpowered
sink at a Flux belt's end takes nothing).

### Hyper Power Storage: code

- **Building name.** The assets aren't named after the folder (`PowerStorage/Build_PowerStorageMk1`), and
  `make-assets.py:36` and `.cpp:1103` build both from the folder; a missing vanilla descriptor makes `Setup` return early,
  so every entry would miss the build menu. Add `FMachine::Building` (null: the folder) and `building=` in `machines.py`
  (default the folder), used for the parent `Build_` and the vanilla `Desc_`. The mesh and icon paths take the folder and
  need nothing (`UI/IconDesc_PowerStorage_512.png` is the folder default).
- **Kind.** `EMachine::Storage`, rated in MWh. Row:

  ```cpp
  // 100 MWh, charging at up to 100 MW (output uncapped): a tier is k times both (GeneratorScale), so every tier fills in an hour. It draws none.
  {TEXT("HyperPowerStorage"), TEXT("PowerStorage"), EMachine::Storage, 0.f, 100.f, NSLOCTEXT("Hypermachines", "PowerStorage", "Hyper Power Storage"), 0.f, TEXT("PowerStorageMk1")},
  ```

  `FKind::IsStorage()`; `RateOf` gives generators and storage `GeneratorScale × Rate` (1,000 to 25,000), `Most` their Mk.6
  figure (25,000). A `Draws()` predicate (neither generator nor storage) replaces `!IsGenerator()` in `Configure` (`:355`) and
  `SetDefaultPower` (`:575`), and `CheckPower`'s loop skips storage. The row's `MW` is 0 and `PowerFor` clamps to at least
  1 MW, so any path `Draws()` misses would quietly draw 1 MW: the self-test asserts 0 on both the build menu's default
  and a built battery.
- **Class default, in `SetUp`.** `mPowerStoreCapacity` and `mPowerInputCapacity` = the tier's figure; the Flux's at 25,000,
  so `BeginPlay`'s load clamp never cuts a saved Flux charge. `SetUp` runs at the game instance module's initialization, before
  any world loads, so a saved Mk.6 keeps up to 25,000 MWh.
- **`ConfigureStorage`, every frame.** Capacity and charge cap = the rate (the tier's, or the Flux's typed MWh) on the
  actor, on server and clients (neither is replicated; the window's percentage and the indicator read the actor's). On
  the server also on the battery info, which the circuit reads and nothing updates after `BeginPlay`, with the store
  clamped to the capacity: typing a Flux down loses what it held above the new figure. The battery info is made by
  `InitializeBatteryInfo` in `BeginPlay` on the server only, so `GetPowerInfo()` and `GetBatteryInfo()` are both
  null-checked (null on every client, and on the server before `BeginPlay`). Through `Update`, so it writes only on a change.
  Then the copies' displays (Models, step 3): when the actor's `GetCustomizationData_Native().ExtraData` differs from what
  was last pushed to its copies, push the whole `mCustomizationData` to each copy's `FGColoredInstanceMeshProxy`
  (`SetCustomizationData`, public). On server and clients: the status and indicator level replicate, and both
  `UpdateExtraCustomizationData` and the game's inline copy in `GainedSignificance_Implementation` write `ExtraData`
  first (vanilla table), so comparing it catches every path.
- **The battery hook.** An around-hook (`SUBSCRIBE_METHOD`) on `UFGPowerCircuitGroup::TickBatteries`, game thread
  (`AFGCircuitSubsystem::Tick`). It returns at once unless the group's `mHasBatteries` is set (written by
  `PreTickCircuitGroup` just before, active batteries only). Else **one** walk (`mCircuits`, each circuit's `mPowerInfos`,
  `GetBatteryInfo()`) fills a reused array of the group's battery infos with their owners' kinds (`KindOf(GetOwner())`);
  nothing more unless one is a Hyper battery.
  1. Before the call: raise every battery's input cap to the highest among the **active, non-full** batteries, the
     batteries the game's own rule picks from (it caps all of them at the first active, non-full one's: a vanilla battery
     found first holds a Mk.6 to 100 MW, 250 h to fill). Full batteries don't count: a full Mk.6 beside a charging
     vanilla one changes nothing. Reseed a Hyper battery's double store from its float when the float moved since we
     last wrote it (a load, `BeginPlay`, a Flux clamp).
  2. The game's call.
  3. After, from the same array: put the caps back. For each Hyper battery, `Store += mPowerInput × dt / 3600` in double,
     clamped to 0 and its capacity, written back with `SetPowerStore`. Without it a step's energy smaller than half a float
     step of the store is lost: a full Mk.6 gives up to 105 MW for nothing at 30 Hz, and a half-full one ignores a surplus
     under 53 MW (`research/power-storage.md` section 4).

  The double stores sit in a game-thread map keyed by `TWeakObjectPtr<UFGBatteryInfo>`; `Forget` drops keys whose battery
  info is gone. Vanilla-only grids are untouched. On a grid with a Hyper battery every charging battery takes the equal
  split up to the highest charging cap: a vanilla one, and a lower-tier Hyper one beside a higher (a Mk.1 next to a
  Mk.6 charges at up to 25,000 MW), fill faster than their own cap (open question 4).
  The battery list is walked each frame, not cached: rejected caching until the circuit is rebuilt, as no rebuild signal
  is verified and a stale list would put caps back on the wrong infos; one pointer walk of a grid's infos a frame is
  cheap next to the game's own `PreTick`, which walks them too (measure on a big save, cache if it shows).
- **`AccessTransformers.ini`:** `Friend` for `AFGBuildablePowerStorage`, `UFGBatteryInfo` (capacities), `UFGPowerCircuit`
  (`mPowerInfos`) and `UFGPowerCircuitGroup` (`mCircuits`, `mHasBatteries`, and the private `TickBatteries` to take its
  address). Each `Friend` line recompiles the whole game the first time.
- **Flux.** Typed MWh, 1 to 25,000. A new Flux starts at the last typed figure, else Mk.1's 1,000. Rate box: unit
  `BoxRateMWh` (MWh), label `BoxLabelStorage` (capacity), `BoxHintStorage`. No copy and paste (no clipboard).
- **Text.** `StorageInfo` "Stores {0} MWh and charges at up to {0} MW, {1} times a vanilla Power Storage. It gives out
  power as fast as the grid needs it.", `StorageFluxInfo` "Stores the MWh you type, up to {0}, and charges at up to that
  many MW. Use it to set the size; typing less than it holds loses the rest." Three research keys change, so all 12
  languages again:
  - `ResearchGenerators`: "{0} Its generators make {1} times a vanilla generator's power, and its power storage holds
    {1} times a vanilla Power Storage's charge.";
  - `ResearchGeneratorsFlux`: "{0} Its generators make up to {1} times a vanilla generator's power, and its power storage
    holds up to {1} times a vanilla Power Storage's charge.";
  - `ResearchFluxInfo`: "Unlocks the Flux of the {0}: the rate you type, up to {1} a minute on a belt or {2} m³ on a pipe,
    or up to {3} MWh of power storage." (`{3}` the storage `Most()`, 25,000).
  Public text, drafted for Josh before release: the `.uplugin` `Description` ("every production machine, extractor and
  generator, from the Constructor to the Nuclear Power Plant" leaves out the sink and storage) and the ficsit.app listing
  (`docs/publishing/listing.md`).
- **Ports.** One power connection, 2 links, at every tier: the middle battery's own at Mk.1 and Mk.2, moved out to the -Y
  battery's mast from Mk.3 (Models, step 5). The README says which mast is live.
- **Build menu.** Power, Power Poles, just after the vanilla Power Storage (priority 10.01 to 10.07).

### Models

The method in `../tools/blender-parts/README.md`; the plan, measurements and draft renders are in
`research/models-sink-storage.md`, with a draft `sink()` and `storage()` in `make-models.py`'s style to move in.

**Sink:** the game's mesh with tier parts on its static tower, skids and front block, clear of the animated grinder
drum and arms (|x| < 433, y -470 to 214, z 100 to 953). The antenna beams the points out and gains a glowing segment a
tier, as the smelter's chimney.

| Tier | Adds |
| --- | --- |
| Mk.1 | glowing segments on the antenna mast at (581, 110), one a tier and 8 on the Flux; a band round the tower's upper box at z 1370 |
| Mk.2 | a second band at z 1180, over the screen recess |
| Mk.3 | an intake band round the front block at z 250, over the belt's mouth (its lips 9 cm from the arms' reach: check with a belt connected) |
| Mk.4 | glowing columns up the lower tower's two free corners, z 450 to 960 |
| Mk.5 | beacons on the four skid ends and four on the roof's rails |
| Mk.6 | a crown round the mast's foot on the dish block |
| Flux | a lens on the mast's tip; a band round the back drum at z 800 (its outline reaches into the tower: check) |

No bands round the hopper: the drum stands out past its walls.

**Power Storage:** a cluster of the game's own batteries, one centred on each foundation (800 cm apart), always an odd
count so the middle one is the building's origin. The middle battery is vanilla (`MainMesh`, lid, display, hologram
origin; its power connection only up to Mk.2, step 5); the others are components on our `Build_` that reference the game's meshes, so none of
Coffee Stain's geometry goes into our OBJ and every lid animates. Every battery gets a collar band at z 820 (above the
display), and the live mast a glowing ring under its connector; from Mk.2 a shoulder band at z 450, and two a gap, ±150
off the line so they pass the masts, a glowing bus duct at z 820 and a rail on the ground. Capacitor columns stand in the
four inner crossings (±400, ±400) from Mk.5, wired to the collars round them: tops at z 1460, 1898 (crowns) and 2350
(crowns and lenses). Batteries per tier: the tier table above. Built (`storage()` in `make-models.py`, bounds in
`research/models-sink-storage.md`).

New pipeline work for the clusters, none tried yet:

1. **Extra batteries.** `machines.py` gets per tier the battery centres (`copies`) and `limits` (they grow with the
   footprint: ((-1100, -1100, 0), (1100, 1100, top)), narrower at Mk.1 and Mk.2). `make-assets.py` adds, per centre, an
   `FGColoredInstanceMeshProxy` with `SM_PowerStorage_01` and its collision (the class `MainMesh` is, so paint should reach
   it) and a `SkeletalMeshComponent` with `SK_PowerStorage_01` and anim class `BPA_PowerStorage` (it reads the status from
   `GetOwningActor()`, so the copies' lids move with the real one). Each copy's lid takes the real lid's settings from the
   export: `VisibilityBasedAnimTickOption` `OnlyTickPoseWhenRendered`, `bComponentUseFixedSkelBounds`, max draw distance
   40,000, `bEnablePhysicsOnDedicatedServer` false. `render-looks.py` draws the game's mesh at every centre.
2. **Clearance per tier** on our `Build_` class default (`mClearanceData`, `EditDefaultsOnly`): Mk.1 vanilla's, Mk.2
   (-1100, -300, 0) to (1100, 300, 1200), Mk.3 that and its turn, Mk.4 up (-1100, -1100, 0) to (1100, 1100, 1200), tops
   at 1500 / 1900 / 2400 for Mk.5 / Mk.6 / Flux. Settable from `make-assets.py`: unverified. The hologram keeps a
   `mClearanceData` of its own (`FGHologram.h:675`): unverified that it copies the class default's, so check in game that a
   Mk.4 hologram refuses a pole 7 m from its centre.
3. **The copies' displays.** Ruled out that they follow by themselves: the game writes the status and charge into
   `mCustomizationData.ExtraData` and pushes it to `mMeshMesh` only (vanilla table). `ConfigureStorage` pushes the same
   data to each copy's proxy when `ExtraData` changes (code above). The charge shown is the 5-block indicator level, as on
   the real one. **First in-game check:** a Mk.2 charging, all three displays counting up, on the host and on a client.
4. **The hologram:** that it shows the copies and snaps each battery onto a foundation (`mGridSnapSize` not read):
   unverified.
5. **The live power connection.** The connection sits on the middle battery's -Y mast at (0, -321.5, 1150). From Mk.3 a
   copy stands 800 cm away on that side: the bulge reaches about y -367 and the neighbour's face is at -500, a gap of
   about 1.3 m beside a 12 m wall, inside the clearance, so no pole fits and a wire must thread it. From Mk.3 the
   inherited `PowerConnection` moves to the (0, -800) copy's mast, (0, -1121.5, 1150), facing out: an inherited-component
   override in our `Build_`, set by `make-assets.py` and read back as the parts are. Unverified that the subobject API
   writes the override; if it doesn't, the fallback is a second `UFGPowerConnectionComponent` there, joined to the real
   one by a hidden connection that `ConfigureStorage` re-adds when missing (unverified whether hidden links are saved).
   Every other mast looks like a connector and isn't: the README says which one is live.
6. **Legs.** Only the middle battery has legs (`FGFactoryLegs`, sockets `foot_01` to `foot_04` on `MainMesh`), so on
   uneven ground the copies float or sink. Build on foundations, which the clusters are sized for: the README says so.
   Legs on the copies are left out (the legs component reads the main mesh's sockets; one per copy is untried).

A custom core for Mk.6 and the Flux (a pillar in place of the middle battery) is possible but overrides three inherited
components and needs its own collision mesh; the columns give the custom look without that (open question 3).

### Self-test rigs to add

Sink (a section of `SelfTest.inl` of its own; needs Hyperbelt in the test server's `Mods`, as the demo rig does). Sinks
are a list of their own (`Sinks`), not `Rigs`: `FRig` counts an output inventory and a sink has none. The hook counts each
Hyper Sink's items and points in `std::atomic<int64>` counters (it runs on the factory workers, as `MinerSlices`); a
vanilla sink's are the change in `GetNumTotalPoints(RST_Default)` less every Hyper Sink's. Iron Ore is worth 1 point
(export: `Points` 1, override -1), so points a minute = items a minute. The feeders are Hyperminer Flux on free iron nodes
(any purity) set to the belt's rate.

| Rig | Want |
| --- | --- |
| S1. Vanilla AWESOME Sink at the end of a Hyperbelt Flux at 240,000 | 240,000 a minute. Short of that, no tier above Mk.1 is reachable either (a belt offers one item a call whoever collects): look at Hyperbelt's fast pass before going on |
| S2. Hyper Sink Mk.1 fed by Hyperbelt Mk.2 at 10,000 | 2,400 (the cap; its belt backs up) |
| S3. Mk.6 fed by a Flux belt at 240,000 | 120,000 |
| S4. Flux typed 200,000 on a Flux belt at 240,000 | 200,000, and again after the save and load (`Reload`) |
| S5. Mk.6 on standby (`SetIsProductionPaused(true)`) on a Flux belt | 0, its belt full |
| S6. S3's sink after its feeder stops | `mProducingTimer` 0 and its draw 0 within 3.5 s (the idle countdown; the test server's significance may tick it anyway, so this only checks the countdown doesn't break vanilla's) |
| Free checks | `Research` (all seven); `CheckPower`'s `Spots` table gains the sink, Mk.1 2,400 → 45 MW, Mk.6 120,000 → 475, Flux 200,000 → 646 and 240,000 → 721 |

Power Storage (a section of its own; each rig a grid of its own joined by hidden connections, as the generator rigs, which
works under `FG.GameRules.NoPower`; the store read from the battery info, and from our double store to check the fix).
The rigs are a list of their own (`Batteries`), not `Gens`: `TickGenerators` (`SelfTest.inl:1187-1199`) raises a rig's
load to 0.999 × the generator's output once it is full, which would make B1's 1 MW load 749 MW and leave 0.75 MW to
charge. Each battery rig has a fixed load, set once (`SetLoad`), and its own fuel top-up: the `TopUp` lambda moves out of
`TickGenerators` into a helper both call. The figures assume full blast (vanilla table): a Hyper Coal's whole output is
base production and the surplus over the load reaches `TickBatteries`.

| Rig | Want |
| --- | --- |
| B1. Coal Mk.1 (750 MW), empty Mk.1, load at 1 MW | the store rises 749 MW: 12.48 MWh a minute |
| B1b. Coal Mk.2 (1,875 MW), empty Mk.1, load at 1 MW | held at its 1,000 MW cap: 16.67 MWh a minute |
| B2. A Mk.1 set to 1,000 MWh, load at 10,000 MW, no generator | falls 166.67 MWh a minute, the fuse holds |
| B3. Coal Mk.1, a vanilla Power Storage and a Mk.6, both empty, load at 1 MW, on two grids | every battery 374.5 MW (6.24 MWh a minute) on both grids, not 100 MW (1.67) on the one where the vanilla battery comes first. The rig reads each circuit's `mPowerInfos` (the `Friend` above), logs which battery is first on each grid, and fails if both grids came out in the same order: building vanilla-first doesn't make it first (the order is `RebuildCircuit`'s graph walk). If they keep coming out the same, rebuild one grid with its batteries wired the other way round |
| B4. A full Mk.6 (25,000 MWh), load at 50 MW, no generator | loses 0.833 MWh a minute (without the fix: 0) |
| B4b. A Mk.6 at 12,500 MWh, Coal Mk.1 with load at 700 MW (50 spare) | gains 0.833 MWh a minute (without the fix: 0); with load at 250 MW (500 spare) 8.33, not about 8.8 (each step rounded to whole float steps) |
| B5. Save and load: a Mk.6 at 20,000 MWh, a Flux typed 5,000 at 4,000 MWh, a Flux at 4,000 MWh typed down to 1,000 | 20,000 (not cut to 100); 4,000 and its typed 5,000; 1,000 |
| Free checks | `Research`; draws 0 MW, not `PowerFor`'s floor of 1, on the build menu's class default and on B1's built battery; the actor's and the battery info's capacity and cap are the tier's figure; `CheckPower`'s loop over `Rigs` skips storage |

**Discharge needs `NoPower` off.** Under the rule the game makes up any grid's shortfall itself, so no battery discharges
(research/findings.md, `NoPower`): the normal run skips B2, B4, B6 and the loaded window's discharge checks ("SELFTEST skip").
Check them with one run on a fresh game with `FG.GameRules.NoPower` False (the machine rigs without power lines then fail, as
they should): on 2026-12-18 B2 fell 166.667 MWh a minute, B4 0.834 (want 0.833), and B6's battery gave 75.07 MWh in 15 s
with the fuse held.

By hand, as the self-test can't see them (`NoPower`, a dedicated server, no client):

- Hyperbelt: an unpowered vanilla sink at a Flux belt's end on a real grid takes nothing.
- Sink, on a listen server: a Mk.6 out of the host's significance stops drawing within 3.5 s of its belt stopping (the
  circuit UI's consumption).
- Storage: a Mk.2 and a Mk.4 charging, every display counting up, on the host and on a client; the Mk.4 hologram refuses a
  pole between two of its batteries; a wire reaches the live mast from outside the cluster; the "Machine menu" path
  (rate box) on the sink still opens `BPW_ResourceSink` and prints coupons.

### Pitfalls

- **The sink's claim is unmeasured.** Everything about what a tier changes rests on S1.
- **Points a minute saturate.** The window's points-a-minute history is int32 over every sink together, capped at
  2,147,483,647: one sink passes it with items worth more than 17,895 points at 120,000 a minute (a Fused Modular Frame is
  62,840) or 8,947 at 240,000. Only the graph flattens; totals (int64) and coupons are right. Coupons are int32: 240,000
  Ballistic Warp Drives a minute (about 2,785 coupons a minute past the table) take over a year to overflow.
- **A sink's draw outlives its belt out of significance.** Vanilla counts `mProducingTimer` down only in the sink's
  `Tick`, which stops out of significance: at 30 MW nobody notices, at 475 or 721 MW it is a phantom load on a listen
  server. Hence the idle countdown in `ConfigureSink` (S6 and a hand check). A bursty belt still switches the full draw on
  and off every 3 s, as vanilla's 30 MW does.
- **`Factory_HasPower` is false without a power info.** Any power gate in a path that reaches unpowered buildings
  (Hyperbelt's `Collect`) must be `GetProducingPowerConsumption() > 0 && !Factory_HasPower()`, never the bare call.
- **Sinking costs allocations:** two 16-byte allocations an item, 8,000 a second at 240,000 a minute, and one queue
  drain a frame (unmeasured).
- **Unverified for the sink:** the custom-reward and cyber-coupon config (not exportable): both are game-thread events per
  item class, not per item, so the rate shouldn't matter.
- **Capacity is copied once.** The circuit reads the battery info made at `BeginPlay`; changing the actor's fields alone
  does nothing, hence both are written. A saved store above the class default is cut at `BeginPlay`: lowering a tier's
  capacity in a later version empties the excess from every save (and the Flux class default must stay at 25,000).
- **No output cap.** A full Mk.1 covers a 625 GW deficit for 5.8 s, then the fuse trips in the same tick, as vanilla.
- **Clients** work out a Flux battery's capacity from its replicated typed rate; the window's MWh and percentage depend on
  it (check with a client).
- **Footprint.** From Mk.2 a Hyper battery is 22 m long, from Mk.4 22 × 22 m. Mk.1 stays vanilla's 6 × 6 m. Drawing cost
  at Mk.4 up is that of 9 vanilla batteries (9 meshes, 9 lids, each lid posed only when rendered, as vanilla's).
- **Only the middle battery has legs:** build clusters on foundations.
- **Copies' displays are ours to update.** The game pushes the display data to `mMeshMesh` only; a missed path leaves a
  copy showing an old level (cosmetic).
- **Compile checks miss the hooks.** `compile.sh` builds the editor, where `Install` and `SelfTest.inl` aren't compiled;
  both hooks show their errors only in the next full build or self-test. The new `Friend` lines make that first build long.

### Effort

| Part | Sink (h) | Storage (h) |
| --- | --- | --- |
| Kind, row, `Configure`, Flux, text | 3 | 4 |
| Hook (collect with budget, atomic and idle countdown; `TickBatteries` with caps, double store and pruning) | 2 | 4 |
| Building-name split (`FMachine::Building`, `machines.py`, `make-assets.py`) | | 1 |
| Cluster build-side (components, clearance, live connection, copies' displays, `render-looks.py`, checks in game) | | 10 |
| Models (drafts exist) | 4 | 4 |
| Self-test rigs (own `Sinks` and `Batteries` lists, B3's order check) | 3 | 5 |
| Translations (three research keys too), README, roadmap, public-text drafts | 2 | 3 |
| Hyperbelt standby and power fix and its two self-test checks (hyperbelt repo) | 2 | |
| Total | 16 | 31 |

### Open questions for Josh

1. **What the Hyper Sink is for.** If S1 passes, a Hyper Sink on Hyperbelt is a vanilla sink with a cap and more draw. As
   designed it gives the set its tiers and looks. Alternatives: (a) more belt inputs per tier, one sink per manifold
   (input components and intake parts on the model; a refused item must then `continue`, not stop every input);
   (b) let it take items worth 0 points, such as Uranium and Plutonium Waste, for no points: a way out for a Mk.6 Nuclear's
   2,500 waste a minute, but a change to vanilla's balance; (c) only the Hyperbelt fix and no Hyper Sink.
2. **The storage Flux:** typed MWh up to 25,000 (this design, the default) or the research's fixed top tier (k = 500:
   50,000 MWh and MW, no rate window, no per-building capacity writes).
3. **Battery models:** clusters that outgrow the foundation (22 × 22 m from Mk.4), or stay 6 × 6 m and grow upward only
   (the current method, no clearance or component work: about 6 h less); a custom core for Mk.6 and the Flux.
4. **Mixed grids:** on a grid with any Hyper battery, every charging battery takes the equal split up to the highest
   charging cap: a vanilla battery past its 100 MW, and a lower-tier Hyper one past its own (a Mk.1 beside a charging
   Mk.6 at up to 25,000 MW, filling in under 3 minutes). Acceptable, or give each battery exactly its own cap
   (re-implementing the charge half of `TickBatteries`, and handing the unused share to the others)?
5. **The sink's power reference** (30 MW at 1,200 a minute): Mk.6 475 MW against a vanilla sink's flat 30.

### Review of this plan (2026-12-18)

A review found 14 problems; each was checked against the code, the SML headers or the server binary and fixed above.
Where the fix differs from the review's:

- Copies' displays: not an after-hook on `UpdateExtraCustomizationData`, as `GainedSignificance_Implementation` writes the
  display inline (0x17434a0) and such a hook would miss it; `ConfigureStorage` compares `ExtraData` instead.
- Stale sink draw: an idle countdown of our own, not `!IsActorTickEnabled()`, as how significance stops the sink's tick is unread.
- Battery list: not cached until a rebuild, as no rebuild signal is verified; one walk a frame, only on grids with batteries.
- Copies' lids: no significance switch, as significance doesn't drive the real lid (the Blueprint's significance events
  only stop sounds, by `kismet.py`; the native ones don't touch it); the copies take its `OnlyTickPoseWhenRendered`.
- Legs on the copies: left out; build on foundations.
- The B rigs' figures stand: re-reading `PreTickCircuitGroup` showed full-blast generators count as base production
  (vanilla table); `research/power-storage.md` now says so.

### Implementation checklist

In order; each step leaves the mod building. Paths are from the repo root; `.cpp` is
`Hypermachines/Source/Hypermachines/Private/Hypermachines.cpp`, `SelfTest.inl` beside it. `compile.sh` (the editor build)
compiles neither `Install` nor `SelfTest.inl`: hook and rig errors show only in the next full build.

1. **Access.** `Hypermachines/Config/AccessTransformers.ini`: `Friend` lines for `AFGBuildableResourceSink`,
   `AFGBuildablePowerStorage`, `UFGBatteryInfo`, `UFGPowerCircuit`, `UFGPowerCircuitGroup` (to `FHypermachinesHooks`,
   and to `FHypermachinesSelfTest` where the rigs read `mPowerInfos`). Editor compile (long the first time).
2. **Building name.** `FMachine::Building` (null: the folder) in `.cpp`, used where the parent `Build_` and the vanilla
   `Desc_` are named (`.cpp:1103`, `UHypermachinesDescriptor::Setup`); `building=` in `scripts/machines.py` (default
   the folder), used by `scripts/make-assets.py:36`. Existing rows unchanged: editor compile.
3. **Kinds.** `EMachine::Sink` and `EMachine::Storage`; `FKind::IsStorage()`, `Draws()`; `RateOf`/`Most` for storage;
   `Draws()` in `Configure` (`:355`) and `SetDefaultPower` (`:575`); the two rows in `Machines()` and `machines.py`
   (sink: folder, mesh, place, icon, limits as above; storage: `building="PowerStorageMk1"`); build menu priorities.
   `SelfTest.inl`: the sink's four `Spots`, storage skipped in `CheckPower`'s loop, the 0 MW asserts.
4. **Sink.** In `.cpp`: the budget struct and its map and lock; `ConfigureSink` (world `dt`, refill to a second's items,
   idle countdown ending `mProducingTimer`); `Forget` drops gone sinks; the collect hook in `Install` (base call, gate,
   peek, points, grab, spend). Text: `SinkInfo`, `SinkFluxInfo`, `BoxHintSink`.
5. **Hyperbelt fix** (hyperbelt repo, its own commit): the gate in `FFactoryInput::Collect()` (`Hyperbelt.cpp:487`); its
   self-test's standby sink and container checks.
6. **Storage runtime.** In `.cpp`: capacities on the class defaults in `SetUp` (Flux 25,000); `ConfigureStorage`
   (actor fields; battery info null-checked, store clamped; copies' displays on an `ExtraData` change); the
   `TickBatteries` around-hook (`mHasBatteries` early return, one walk, highest active non-full cap, double store);
   `Forget` prunes the double-store map. Flux rate box (`BoxRateMWh`, `BoxLabelStorage`, `BoxHintStorage`), `StorageInfo`,
   `StorageFluxInfo`.
7. **Research text.** `ResearchGenerators`, `ResearchGeneratorsFlux`, `ResearchFluxInfo` (with its `{3}`) in `.cpp`;
   `scripts/localize.py` and every `translations/*.po` (12 languages, the new and changed keys).
8. **Models.** Move the draft `sink()` and `storage()` from `research/models-sink-storage.md` into
   `scripts/make-models.py`; `machines.py` per-tier `copies`, `limits` and clearance; `scripts/render-looks.py` draws the
   game's battery at every centre. Render and look before any asset work.
9. **Cluster assets.** `scripts/make-assets.py`: per copy a colour proxy (`SM_PowerStorage_01`, its collision) and a lid
   (`SK_PowerStorage_01`, `BPA_PowerStorage`, the real lid's settings); `mClearanceData` per tier; from Mk.3 the inherited
   `PowerConnection` moved to (0, -1121.5, 1150), each read back after saving (the fallback second connection if the
   override doesn't stick).
10. **Self-test.** `SelfTest.inl`: the `Sinks` list and S1 to S6 (atomic counters); the `Batteries` list, the shared fuel
    top-up helper, fixed loads, B1 to B5 with B3's order check; free checks.
11. **Docs and drafts.** `README.md`: both machines, which mast is live, build clusters on foundations, no copy and paste;
    this roadmap's status (both done). Drafts for Josh, not posted: the `.uplugin` `Description` and `docs/publishing/listing.md`.
12. **Full build and self-test, then the hand checks** listed under the rigs, when the toolchain is free (CLAUDE.md:
    check `pgrep -af AutomationTool`, tell the other sessions).

## Suggested order

1. Core generalisation + smelter fixes (busiest-port rate, fluid units and slots, machine table). Done.
2. Constructor, Assembler, Foundry, Manufacturer: proves the table and multi-input, mostly model work.
3. Water then Oil Extractor: fluid extractor path, and fluids to feed the next group.
4. Refinery, Packager, Blender: fluid manufacturers on Hyperpipes.
5. Geothermal, then Coal/Fuel, then Nuclear: power before the hungry machines. Done.
6. Converter, Particle Accelerator, Quantum Encoder: variable power, done together.
7. Resource Well Pressurizer. Done.
8. Hyper AWESOME Sink, then Hyper Power Storage (written, waiting on the full build and self-test; the section above). The sink first: it is smaller, and its first
   rig decides how much it is worth.

Release can follow step 2 or 4; each later step adds a row to the table and one more research's unlock list.

## Decisions (Josh: "do all of them", 2026-12-17: the recommended defaults below)

Taken as: 1 busiest port at belt/Hyperpipes rate; 2 Hyperpipes' default rates, not its settings; 3 rate^0.6 for every
machine, generators linear k = 10/25/50/100/175/250, Flux from its typed fuel rate; 4 one research per tier for every
machine; 5 everything in the table including the Resource Well Pressurizer, Alien Power Augmenter parked, no new fuels.
No clock on any Hypermachine. Somersloops on Mk.1 to Mk.4 only (Josh, 2026-12-22; none before 0.2.0): a doubled Mk.4 makes 120,000,
a Mk.6 belt's most, and a doubled Mk.6 would make 240,000, which no tier's belt carries.

1. **What a tier's rate means.** Proposed: the busiest port runs at the tier's belt (solid) or Hyperpipes (fluid) rate,
   instead of the first product. Changes the existing Hypersmelter on Caterium/Quickwire-type recipes.
2. **Fluid tiers.** Pair Hypermachine Mk.n with Hyperpipes Mk.n (1,200 … 60,000 m³/min) so fluid machines and extractors
   are feedable, accepting that fluids top out at half the Mk.6 belt? And should Hypermachines read Hyperpipes' session
   settings or use its defaults?
3. **Power.** Keep rate^0.6 for every machine (Particle Accelerator lines reach tens of GW), and generators linear k×
   with k = 10/25/50/100/175/250? Or give generators an efficiency bonus per tier?
4. **Unlocks and menu.** One research per tier unlocking every machine (current), or a research per machine group
   (production / fluids / power) so players aren't handed 13 machines at once? Any cap on build-menu entries?
5. **Scope.** In or out: Resource Well Pressurizer (16 h, odd two-building model), Alien Power Augmenter, new dense
   fuels.

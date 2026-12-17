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

Total about 170 h. A plain manufacturer after the core work is mostly model time (about 4 h of the 6).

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

## Suggested order

1. Core generalisation + smelter fixes (busiest-port rate, fluid units and slots, machine table). Done.
2. Constructor, Assembler, Foundry, Manufacturer: proves the table and multi-input, mostly model work.
3. Water then Oil Extractor: fluid extractor path, and fluids to feed the next group.
4. Refinery, Packager, Blender: fluid manufacturers on Hyperpipes.
5. Geothermal, then Coal/Fuel, then Nuclear: power before the hungry machines. Done.
6. Converter, Particle Accelerator, Quantum Encoder: variable power, done together.
7. Resource Well Pressurizer. Done.

Release can follow step 2 or 4; each later step adds a row to the table and one more research's unlock list.

## Decisions (Josh: "do all of them", 2026-12-17: the recommended defaults below)

Taken as: 1 busiest port at belt/Hyperpipes rate; 2 Hyperpipes' default rates, not its settings; 3 rate^0.6 for every
machine, generators linear k = 10/25/50/100/175/250, Flux from its typed fuel rate; 4 one research per tier for every
machine; 5 everything in the table including the Resource Well Pressurizer, Alien Power Augmenter parked, no new fuels.
No clock or Somersloops on any Hypermachine.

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

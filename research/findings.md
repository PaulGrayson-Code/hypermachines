# Can vanilla machines be sped up to Hyperbelt speeds?

Test mod: `MachineSpeedTest/` (server only, build with `./build-test.sh`, run on `~/scratch/hypermachines-test/run.sh`,
port 7847). It spawns machines high above the map with no power grid (power check hooked), refills their input and
empties their output by hand, or links them with real Hyperbelts (Hyperbelt 0.11.0, default tier speeds). Dedicated
server at 30 fps, which runs 2 factory steps a frame. Log: `machine-speed-test-2026-12-15.log`.

## 1. Production machines finish at most one cycle per factory step

`AFGBuildableManufacturer::mManufacturingSpeed` (EditDefaultsOnly) scales the recipe time exactly, but production
stops at one cycle per factory step: 2 a frame, about **3,600 cycles/min** at 30 fps.

| Smelter, iron ingot | Target | Got |
| --- | --- | --- |
| speed 1 / 10 / 30 / 60 / 100 | 30 / 300 / 900 / 1,800 / 3,000 | 100% each |
| speed 300 | 9,000 | 3,590 (40%) |
| speed 1000 | 30,000 | 3,590 (12%) |

## 2. Miners have no such cap

`mExtractCycleTime` and `mItemsPerCycle` (both EditDefaultsOnly) work directly; the extractor finishes many cycles a
step. 0.002 s cycles gave 30,000/min (17 a frame), 50 items every 0.05 s gave 60,000/min. Node purity scales the
cycle (a pure node doubles it). Keep items per cycle well under the output stack: 100 a cycle into a 100-stack slot
gave only 50-66% of target.

## 3. Splitting the step fixes machines

Running the game's own `Factory_TickProducing` once per cycle due, each with a slice of the step's time, and stopping
as soon as `CanProduce()` fails (inputs gone or output full), gives the exact rate:

| Smelter, sliced | Target | Got |
| --- | --- | --- |
| speed 300 / 1000 / 4000 | 9,000 / 30,000 / 120,000 | 100% each |
| speed 6000 | 180,000 | 99.8% (100 a frame: the whole input stack) |

Without the `CanProduce()` check the slices kept producing after the input ran out: a chain carried 130k through a
120k belt (8% too much), likely duplicated items. **A Hyper machine must check between slices.** Here it was an SML
hook; a real Hyper machine would override `Factory_TickProducing` in its own C++ subclass.

## 4. Hyperbelts carry it

Miner → Hyperbelt → sliced smelter → Hyperbelt → sliced constructor (iron rods), only the rods taken by hand. Hyperbelt's
fast pass already sub-steps the machines' input pull and the belts' output pull.

| Chain (miner > smelter > constructor, items/min) | Belt | Got |
| --- | --- | --- |
| 30k > 30k > 30k | Mk.4 | 100% |
| 60k > 60k > 60k | Mk.5 | 100% |
| 100k > 100k > 100k | Mk.6 | 100% |
| 130k > 130k > 130k | Mk.6 (120k) | 120,000 (the belt's speed) |
| 200k > 130k > 130k: belt fed faster than it runs | Mk.6 | 120,000 |
| 100k > 60k > 60k: belt backed up by a slow smelter | Mk.6 | 100% |

## 5. Was broken with slicing: machines whose buffers fill or empty within one step (solved in section 6)

| Chain | Got | What it shares |
| --- | --- | --- |
| 300k miner > 130k > 130k, Mk.6 | 2% | miner makes 167 a frame into a 100 slot |
| 200k miner > 100k > 100k, Mk.5 | 3% | same, belt drains less |
| 100k > 130k smelter > 60k constructor | 35% | smelter output fills against a backed-up belt |
| sliced smelter at 400k, standalone | 14% | needs 222 a frame from a 100 stack |

When stalled, the machine shows a full input, an empty output and "not producing", or the miner shows an empty output
and "not producing". It looks like the game's cached `CanProduce` (invalidated by inventory events) misses a change
made outside the normal factory tick (by the slices or by Hyperbelt's fast pass), so the machine stays stopped until
something else wakes it. Not confirmed.

## 6. Batch production: the machine counterpart of Hyperbelt (solves 1 and 5)

What the game does (Linux server `libFactoryServer-FactoryGame-Linux-Shipping.so`, symbols from the `.debug` file
beside it, disassembled with `objdump`):

- `AFGBuildableManufacturer::Factory_TickProducing`: progress += dt / cycle time; if progress >= 1, add one batch of
  products (times the somersloop boost) to the output, consume one batch of ingredients, progress -= 1. **No loop**, so
  leftover progress just piles up: that is the one-cycle-per-step cap.
- `CanProduce_Implementation` is two cached flags, "ingredients for one batch" and "room for one batch", refreshed only
  by inventory add/remove events, each refresh only in the direction it expects. Easy to leave stale.
- `AFGBuildableFactory::Factory_Tick` keeps a stopped machine stopped for `mMinimumStoppedTime` (5 s on a smelter) and
  a started one going for `mMinimumProducingTime` (2 s), so effects don't flicker. A machine far faster than its belts
  stops and starts every frame and spends most of its time in that wait.
- Buffer slots hold one stack, but `UFGInventoryComponent::AddArbitrarySlotSize(index, size)` raises a slot's size.

Batch production, as the test mod does it (`BatchTick`, `CyclesPossible`):

1. progress += dt / cycle time.
2. N = whole cycles due, capped by the ingredients present and the room for products.
3. Remove N batches of ingredients and add N batches of products in one call each; progress -= N, kept at most 1.
4. `CanProduce` worked out fresh (at least one batch possible), not from the cached flags.
5. Min producing and stopped times set to 0; input and output slots raised to 5,000.

Its cost per step is the same at any speed.

| Batch rig | Target | Got |
| --- | --- | --- |
| Smelter, input refilled by hand | 120k / 400k / 1,200k | 100% each (685 ingots a frame at 1.2M) |
| 200k miner > 400k smelter > 400k constructor, Mk.6 | 120k (belt) | 100% |
| 100k > 400k smelter > 60k constructor, Mk.6 | 60k | 100% |
| 300k miner > 130k > 130k, Mk.6 | 120k | 100% |
| 200k miner > 100k > 100k, Mk.5 | 90k | 100% |
| 30k, 60k, 100k chains | | 100% |

Log: `machine-speed-test-batch-2026-12-15.log`.

### Somersloops and fluids

Real somersloops (`Desc_WAT1_C`, a power shard of type Production Boost) put in the machine's potential inventory, and
a refinery on Plastic (crude oil in; plastic and heavy oil residue out), every ingredient refilled and every product
counted by hand. The run needs the `FG.GameRules.UnlockAllResearchSchematics` game rule: without Alien Overclocking
researched, the somersloop slots have size 0 and refuse the items.

| Rig | Target | Got |
| --- | --- | --- |
| Vanilla smelter, 1 sloop (2×) | 60 ingots | 100% |
| Batch smelter x4000, 1 sloop (2×) | 240,000 ingots | 100% |
| Batch smelter x4000, boost forced to 1.5 with `SetCurrentProductionBoost` (fractions carried; earlier run) | 180,000 ingots | 100% |
| Vanilla refinery, 1 sloop (1.5×) | 30 plastic, 15 m³ residue | 100% |
| Batch refinery x3000 | 60,000 plastic, 30,000 m³ residue | 100% |
| Batch refinery x3000, 1 sloop (1.5×) | 90,000 plastic, 45,000 m³ residue | 100% |

What it took:

- The game applies a changed somersloop boost (pending → current) only in `Factory_StartProducing`, when a machine
  goes from stopped to producing. A batch machine rarely stops, so `BatchTick` applies a changed pending boost itself.
- Boosted products are fractional (1.5 × 1 ingot): whole items go out each batch, the fraction carries to the next.
- Fluid slots already have the game's own arbitrary sizes in thousandths of a m³ (50 m³ = 50,000); batch production
  grows them 50× instead of setting them to 5,000, which would shrink them.
- Fluids here were added to and taken from the slots by hand, the same slots the pipe ports read and fill. Real pipes
  at these rates need Hyperpipes and are not tested yet.
- The second somersloop slot of the refinery refused an item in this setup (one sloop got in, giving 1.5×); not
  looked into.

Not yet handled: the progress shown in the machine's UI (`mCurrentManufacturingProgress`), real pipes (Hyperpipes),
multiplayer clients, and save/load of the larger slots.

### Slots, fluids and recipes with no ingredients (Hypermachines self-test, 2026-12-17)

- **Slot = recipe index.** A vanilla refinery stocked by hand puts ingredient I in input slot I and product I in output
  slot I, on Plastic (solid first, then Heavy Oil Residue) and on Alumina Solution (fluid first, then Silica), and each
  pipe's `GetInventoryAccessIndex()` is its fluid's index. So adding N batches with `AddStackToIndex(I, ...)` matches
  what the game does, for mixed recipes too.
- **Fluid units.** Recipe amounts and slots count a fluid in thousandths of a m³; `UFGItemDescriptor::GetForm` (liquid
  or gas) tells them apart. A rate rule must divide fluid amounts by 1,000.
- **Slot sizes.** `GetSlotSize(i, nullptr)` gives an item slot's stack (at most 500) and a fluid slot's 50,000, so the
  two can be told apart by size even when empty. Hypermachines grow item slots to 10,000 and fluid slots to 2,500,000.
- **No ingredients.** A batch with an empty ingredient list is limited by output room alone.

### Multi-input machines (Hypermachines self-test, 2026-12-17)

- Constructor, Assembler, Foundry and Manufacturer need nothing beyond the Hypersmelter's path: all four are plain
  `AFGBuildableManufacturer`, so the batch tick, `CanProduce` and collect hooks already reach them, and `CyclesPossible`
  already takes every ingredient. Every rig on 1 to 4 ingredients (Iron Plate, Screw, Reinforced Iron Plate, Steel Ingot,
  Computer, Heavy Modular Frame, Adaptive Control Unit) made its rate within 0.6% at Mk.1, Mk.6 and a 240,000 Flux.
- **Four belts into one machine.** A Hypermanufacturer Mk.6 on Heavy Modular Frames fed by four Flux belts (120,000 screws,
  20,000 pipes, 5,000 frames and 5,000 beams a minute) made 1,001 a minute for 1,000; its input slots stayed full. The collect
  hook's port × slot loop (16 tries a step, one `Factory_GrabOutput` per item) showed no cost worth measuring.
- The busiest port can be an output: a Hyperconstructor Mk.1 on Screws (1 rod → 4) runs 600 cycles and makes 2,400 screws.
- `SetRecipe` from C++ took milestone recipes (Steel Ingot, Adaptive Control Unit, earlier Alumina Solution) on a new save
  where only the MAM researches were given, so it looks only at whether the building makes the recipe; a Blueprint child of
  the vanilla building counts.

## What this means for Hypermachines

- Doable with vanilla buildings as the base: Blueprint children with `mManufacturingSpeed` (or the extractor values)
  raised, and one C++ manufacturer class that does batch production (section 6) instead of slicing.
- One machine can make 1.2M items a minute; Hyperbelt's belts (120k, Flux 240k) are now the limit, not the machines.
- Miners need only their own values plus a bigger output slot.

## 7. Power

Until 2026-12-16 every Hypermachine drew the vanilla building's power at every tier (45 MW miner, 4 MW smelter), as the
Blueprint children inherited `mPowerConsumption` and the clock is pinned at 1. Now `PowerFor` scales the vanilla draw by
rate^0.6 (Mk3 miner 45 MW at 240/min, smelter 4 MW at 30/min; whole MW, at least 1), set on each class default object
(build menu, Flux at 2,400) and per machine every frame (a Flux follows its typed rate):

| Rate (/min) | 2,400 | 10,000 | 30,000 | 60,000 | 90,000 | 120,000 | Flux 240,000 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Miner MW | 179 | 422 | 815 | 1,236 | 1,576 | 1,873 | 2,839 |
| Smelter MW | 55 | 131 | 252 | 383 | 488 | 580 | 879 |

The self-test checks these and that the power info's target follows straight away (`RecalculateProducingPowerConsumption`
does push it). Its server runs with `FG.GameRules.NoPower`, so running on a real grid is checked by hand.

## 8. Fluid extractors and pipe ports (2026-12-17)

The game's extractor tick (`Factory_TickProducing`, read from the server binary) adds `dt / cycle` to its progress and
runs every whole cycle due, each adding `min(mItemsPerCycle, room)` where room is the slot size (`GetSlotSize` for a fluid,
the stack size for a solid) less what is there. So a pump needs only its own numbers in thousandths and a grown slot:
a Hyper Water Extractor Mk.6 drained by hand made 60,081 m³ a minute (0.1 s cycles of 100 m³).

Into a pipe it then stopped at **600 m³ a minute, whatever the tier and the pipe**. Two caps, both 10 m³ a second:

1. `UFGPipeConnectionComponent::Factory_Internal_PushPipeOutput` moves `(dt + debt) × mInventoryStackToFluidRate` (a
   `UFGFactorySettings` value, 10,000 thousandths a second), limited by the room in the box and by the stack. Fix: a
   hook on the exported `Factory_PushPipeOutput` passes a Hypermachine's port `dt × 100`.
2. A factory port (`UFGPipeConnectionFactory`) is a fluid box of its own in the network, at `FFluidBox::DEFAULT_FLOW_LIMIT`
   (10 m³/s). With only fix 1 the Mk.1 run reached 600 and the port's box sat full (700/500 m³ at overfill). Fix: each
   frame, `Configure` sets a Hypermachine's port boxes to 1,000 m³/s and at least 100 m³. 500 m³ was too big at Mk.1
   (1,099 of 1,200; Hyperpipes found the same for its junction), 100 m³ passed both: Mk.1 into Hyperpipes Mk.1 1,199,
   Mk.6 into Hyperpipes Mk.6 60,000.

Fluid input to a machine met the same two caps (2026-12-17, the fluid manufacturers). `AFGBuildableManufacturer::
Factory_PullPipeInput_Implementation` (read from the server binary) asks each connected pipe input for up to its slot's room
(`GetSlotSize` less what is there, so a grown slot is honoured) through the exported `UFGPipeConnectionComponent::
Factory_PullPipeInput`, whose internal pull moves at most `(dt + debt) × mFluidToInventoryStackRate` (10,000 thousandths a
second, 600 m³ a minute) and no more than the port box holds. The same fix as the push: a hook passes a Hypermachine's
port `dt × 100`, and the widened port box does the rest. Measured: a Water Extractor Mk.1 into Hyperpipes Mk.1 into a
Hyperpackager Mk.1 made 1,198 packaged water a minute (1,200 m³ of water in, twice vanilla's port cap), and a Water
Extractor Mk.6 into Hyperpipes Mk.6 into a Hyperrefinery Mk.6 made 40,000 m³ of Alumina Solution a minute from 60,000 m³ of
water, pushed out again into Hyperpipes Mk.6 at that rate. A Hyperblender Mk.6 with one of its two pipe inputs piped and
the other stocked by hand kept 15,000 m³ of Nitric Acid a minute.

The game points each pipe port at its fluid's slot per recipe (`GetInventoryAccessIndex`), on a two-input Blender too, so a
rig can find the port for "water" by the ingredient's index.

## 9. Generators (2026-12-17)

Read from the server binary (disassembly and DWARF member offsets) and measured with the self-test's generator rigs.

**The fuel tick has no per-step cap.** `AFGBuildableGeneratorFuel::Factory_TickPowerProduction(dt)` takes the energy to make
as `GetRegulatedDynamicProduction() × dt` (MJ) and burns it from `mCurrentFuelAmount`, calling `LoadFuel` (virtual) each
time the piece runs out, as many times as the step needs. `LoadFuel` takes `mFuelLoadAmount` (1 item; 1,000 L of a fluid)
from the fuel slot and sets `mCurrentFuelAmount = energy value × load amount`. Water goes the same way: `used MJ ×
mSupplementalToPowerRatio` litres from `mCurrentSupplementalAmount`, reloaded `mSupplementalLoadAmount` at a time. So a
generator's burn rate follows `mPowerProduction` alone, and a Hyper generator is `mPowerProduction` = k × vanilla plus slots
big enough for a frame's burn (a Mk.6 Nuclear burns 33 m³ of water a frame at 30 Hz; the water slot holds 2,500 m³).
Measured to the MJ (the piece burning counted by what it has left): every by-hand rig burns k × vanilla fuel and water.

**The game sets the grid's figure only on start.** `Factory_StartPowerProduction_Implementation` calls
`SetDynamicProductionCapacity(mPowerProduction × mCurrentPotential)`; nothing updates it while running. `Configure` pushes a
changed figure to the power info itself (a Flux's new rate, or the first frame after spawn).

**Full blast.** All four generators have `mIsFullBlast`: with a load drawing 99.9% of the capacity, each still made (and
burnt for) 100.0% of it, so the rigs check the full figure.

**The belt is the cap: one item a step.** `Factory_Tick` calls `Factory_CollectFuel(dt)`, which takes one item off each belt
input a step (`Factory_PeekOutput`, then `Factory_GrabOutput`), only while the fuel slot holds less than the item's stack
(100 coal), and pulls pipes up to the slot's room (`Factory_PullPipeInput`). A belt-fed Coal Mk.6 (3,750 a minute) got
1,800 at 30 Hz and burnt half its water. Two fixes, both needed: an after-hook on `Factory_CollectFuel` goes on grabbing
up to the grown slot, and, because a belt offers only the item at its very end, an after-hook on
`AFGConveyorChainActor::Factory_Tick` makes the Hyper generator at a belt's end take from it after each of Hyperbelt's fast
pass steps (Hyperbelt calls the end building's `Factory_CollectInput` for that, which a generator leaves empty; the base
function is too short for funchook, and hooking it aborts the server at start). Only outside the game's own factory tick:
`TickFactoryActors` runs chains through `ParallelFor`, which also does part of the work on the calling game thread, so
`IsInGameThread()` alone let some vanilla-speed chains call `CollectFuel` mid-tick, racing the generator's own tick on a
worker. A before-hook on `AFGBuildableSubsystem::TickFactory` sets a flag around the game's call (SML runs after-hooks, such
as Hyperbelt's fast pass, outside that scope), and the chain hook acts only when it is clear. Then: Hyperminer Flux > Hyperbelt Flux at 3,750 > Coal Mk.6 burnt 3,750 a minute
(11,250 m³ of water, its slot at 3, the miner not backing up).

**Fuel slot size.** A solid fuel slot holds 20 s of the generator's first fuel at its rate, at least the biggest stack of its
fuels (vanilla holds one stack): a Coal Mk.6 1,250, a Nuclear Mk.1 50 rods. It was 10,000 at first, which let one belt pull
83 hours of rods into a Mk.1 plant. Fluid fuel and water slots stay at 2,500 m³.

**Nuclear stalls on its own waste.** `AFGBuildableGeneratorNuclear::Factory_Tick` calls `TryProduceWaste`, which adds **one**
spent rod a tick while `mWasteLeftFromCurrentFuel` is above `round(waste × fraction left)`, and `LoadFuel` loads only if
`CanLoadFuel()` and `mWasteLeftFromCurrentFuel == 0`. A Mk.6 burns a rod in 1.2 s (36 ticks) but owes 50 waste for it, so
it would stop and trip its grid. A hook before `LoadFuel` (Hyper plants only) puts all the waste still owed into the waste
slot when the burnt rod is spent and there is room. Measured: Mk.6 2,500 waste a minute at a full 625,000 MW.

**`NoPower` leaves circuits running.** `FG.GameRules.NoPower` (GNoPower) is read only in `AFGBuildableFactory::
Factory_HasPower` (and the hover pack); `AFGCircuitSubsystem::Tick` still balances every circuit, so consumers' target
draw counts, generators make power and fuses trip. A generator only produces on a circuit: `CanStartPowerProduction`
checks its power info's circuit id. **But it makes up any shortfall** (measured 2026-12-18): with the rule on, a grid whose
load is more than its generators make reports production equal to consumption and takes nothing from its batteries (a full
battery, no generator, a 10,000 MW load: 10,000 MW produced, 0 out of the battery). So no battery ever discharges under
`NoPower`; the self-test skips its discharge checks there, and a run with the rule off checks them. The rule is
`AFGGameState::mCheatNoPower` (`GetCheatNoPower`), not a console variable.

**Geothermal.** `UpdatePowerProduction` sets `mPowerProduction = curve(frac((time + offset) / cycle)) × factor + constant`
and `SetBaseProduction` with it each tick (base production, not regulated). `OnExtractableResourceSet` picks the purity's
curve from `UFGResourceSettings` and sets the window's min and max from the factor and constant. The export has constant 0
and the factor at its C++ default 200, a 60 s cycle; the curves average 0.5, 1 and 2, so 100/200/400 MW. A Hyper one sets
factor and constant to k × vanilla each frame (and the min and max with them): a Mk.6 on a normal geyser averaged 49,993 MW
over a minute, Mk.1 and a Flux at 15,000 on impure ones 1,000 and 7,501.

## 10. Variable power: Converter, Particle Accelerator, Quantum Encoder (2026-12-17)

Read from the server binary (disassembly and DWARF member offsets) and the exported Blueprints and recipes; measured with the
self-test's rigs.

**Our batch hooks already fire.** `AFGBuildableManufacturerVariablePower::Factory_TickProducing` calls
`AFGBuildableManufacturer::Factory_TickProducing` directly (SML patches that body, so the batch hook runs), then
`UpdateVariablePowerConsumption`. `CanProduce` and `Factory_CollectInput` aren't overridden. So the three are plain
`EMachine::FluidManufacturer` rows; only power needed work.

**How the game draws power.** `UpdateVariablePowerConsumption` (from `Factory_Tick` while producing, and from
`Factory_StartProducing`) sets the private `mVariablePowerConsumption` = max(0, curve(`GetProductionProgress()`) × recipe
factor + recipe constant) and `SetTargetConsumption(GetProducingPowerConsumption())`. `GetProducingPowerConsumptionBase`
(virtual) returns `mVariablePowerConsumption` × the power multiplier, where the factory's returns `mPowerConsumption` × it.
`UpdatePowerConsumptionLimits` (on `BeginPlay` and on a recipe, clock or Somersloop change) sets the private
`mMinPowerConsumption`/`mMaxPowerConsumption` (the window's range) from the curve's range and calls
`SetMaximumTargetConsumption`. The build menu reads the public `mEstimatedMininumPowerConsumption`/`...Maximum...`.

**The curves all average 0.5.** Converter: cubic through (0, .5), (.25, 1), (.5, .5), (.75, 0), (1, .5), recipes 100 + 300
(250 MW on average, 100-400). Particle Accelerator: linear 0 to 1; Diamonds and Plutonium 250 + 500 (500 on average),
Dark Matter, Ficsonium, Nuclear Pasta and the Dark Matter alternates 500 + 1,000 (1,000). Quantum Encoder: ten flat steps
(.5, .1, .4, .8, .6, .5, .9, .2, 1, 0), every recipe 0 + 2,000 (1,000). The game's own measured 250.0, 499.7 and 1,000.1 MW on
average over a minute (Ficsite Ingot from aluminium, Diamonds, Synthetic Power Shard), ranging 100-400, 250-749 and 0-2,000.

**Ours draw the average, steadily.** At batch rates a cycle is far shorter than a frame, so the curve would only flicker.
A hook on `AFGBuildableManufacturerVariablePower::GetProducingPowerConsumptionBase` returns the factory's figure for
Hypermachines, and `Configure` sets `mPowerConsumption` = `PowerFor(rate, recipe average)` (the curve's mean sampled once
per curve), the window's min and max to the same, and recalculates when the grid's most differs (the game resets it on a
recipe change). The build menu shows the least and most a tier draws over its recipes. Peak equals average: the rigs saw
one figure all minute, and the grid's target and most both equal it.

**No-ingredient recipes.** Excited Photonic Matter (Converter, nothing → 10 m³, 3 s) runs on the batch path unchanged: the
busiest port is its pipe out (Mk.1 1,200 m³ = 120 cycles).

## 11. Resource wells (2026-12-17)

Read from the server binary (disassembly) and the exported Blueprints (`Build_FrackingSmasher`, `Build_FrackingExtractor`);
measured with the self-test's rigs.

**Vanilla.** The pressurizer (`AFGBuildableFrackingActivator`, a `ResourceExtractorBase`) sits on the well's core
(`AFGResourceNodeFrackingCore`): 150 MW, `mPowerConsumptionExponent` 1.32, a 16.5 s activation timer, then
`core->Factory_SetSatellitesActive(true)`; its `StartProducing` skips the timer if no satellite is still untouched. Each
extractor (`AFGBuildableFrackingExtractor`, a `ResourceExtractor`) sits on a satellite: `mItemsPerCycle` 1,000 (1 m³), the
default 1 s cycle, so 60 m³/min on a normal satellite (measured 60.0), 30 impure, 120 pure; no power of its own. Its
`Factory_HasPower` is "my satellite is active"; `CalculatePendingPotential` copies the activator's potential, from
`StartProducing` and every `ProductionCycleCompleted`; `CanProduce` needs satellite, core and activator. It does not override
`Factory_TickProducing`, so the base extractor tick runs every cycle due, as for pumps (section 8). Port: one `PCT_PRODUCER`
pipe port at (100, 0, 375). Wells hold water, crude oil or nitrogen gas (`mAllowedResources`); gas is the same code.

**What we change.** Nothing of the game's code paths: the Hyper pressurizer's `Configure` gives each extractor on its well
the pump numbers (`ConfigureMiner`), grows its slot and widens its port box, and the push hook scales the port push for an
extractor whose well's activator is a Hypermachine. Every accessor needed (`GetExtractableResource`, `GetCore`,
`GetActivator`, `GetExtractor`, `Native_GetSatellites`) is public, so no new AccessTransformer friend. The activator's clock
is pinned to 1 and the extractors follow it.

**Going back.** An extractor that no Hyper pressurizer ran this frame gets its class defaults back (cycle, items, minimum
times), its slot (the building's scaled fluid stack, 50 m³: `mArbitrarySlotSizes` is `SaveGame`, so a grown slot would
otherwise stay for good) and its port's flow limit, and recalculates its cycle. Dismantling an activator frees the core a frame later (`IsOccupied` stays true until
then; building on it at once fails the game's `IsOccupied() == false` assertion and crashes the server).

**Measured** (one minute after a 30 s warm-up, two runs): Mk.1 2,400-2,401/min from each pure water satellite, 1,200
through Hyperpipes Mk.1; Mk.6 119,988-120,037 from each pure nitrogen satellite; a Flux at 45,000 made 44,996-45,051 on
impure and pure alike, 45,001-45,006 through Hyperpipes Mk.6; an extractor whose Hyper Mk.1 was swapped for the game's
pressurizer 60.0. Draws 905 / 9,464 / 7,964 MW. The extractor's window shows its own rate when a pipe caps what leaves it.

**One pipe's most.** A pump (and a well's extractor) has one port, and nothing takes more than a Mk.6 pipe's 60,000 m³ a
minute from it, so a tier pump is held to 60,000 even on a pure node (a Mk.6 would pump 120,000 there and stall at half with
a full slot). `ConfigureMiner` reads what purity does to the cycle from the game's cached cycle, as the Flux always did, and
caps the result; the descriptions say "(at most 60,000)".

## 12. A Flux's starting rate and the clipboard (2026-12-17)

A new Flux starts at the last rate its builder gave a Flux **of its own machine** (`AHypermachinesSubsystem::LastRates`, saved
and replicated, keyed by player and the machine's asset name; the entry with no player is the fallback), else at its Mk.1 rate.
One from a blueprint keeps its own: a Flux holds its rate, negated, in `mMinimumProducingTime`, marked as saved
(`FHypermachinesHooks::OwnRate`). One shared "last typed" figure mixed units: items,
m³, coal or rods a minute and MW. On a fresh save every Nuclear Flux started at 50 rods (625 GW), and setting a Nuclear Flux
to 2 rods made every later Hyperminer Flux start at 2 a minute. The build menu's figure follows the same rate. A copied Flux
rate carries its machine and pastes only onto a Flux of the same machine (generators share one clipboard settings class).

Self-test: a Nuclear Flux built after Hyperminer Flux were set to 240,000 starts at 2 rods; a Hypersmelter Flux's rate pasted
onto a Hyperminer Flux changes nothing, onto a Hypersmelter Flux sets it; the build menu shows the Hyperminer Flux at the coal
miner's 3,750 and the Coal, Fuel and Nuclear Flux at their own last rates.

**Loaded saves are tested too.** After the save and load, the self-test finds every rig again by its actors' names and runs
one more report window: rates, machine windows, power, generators' MW, fuel, water and waste, so batches, generator
capacity, a half-burnt rod's waste, wells and grown slots are all checked after a load. A Coal Flux changed from 1,000 to
2,000 a minute while it produces checks the path that gives the grid a running generator's new figure.

## 13. Somersloops on Mk.1 to Mk.4, and the shard slots (2026-12-22)

`TakesSloops`: Mk.1 to Mk.4 of a manufacturer whose vanilla class has `mCanChangeProductionBoost` (all but the Packager, so
not the collectors, which are built on it). `BatchTick` multiplies each product by the machine's boost and carries the part of
an item left over (1.25 × 1) in `FBatch::Carry`, which is not saved: a load loses less than one item. `CyclesPossible` divides
the output slot's room by the boost, so a boosted batch never overfills it. The game itself squares the boost for the
power, but passes it on to the grid only when a machine starts, which a batch machine rarely does: a slooped Mk.4 smelter
showed 1,532 MW and drew 383 until a reload. `Configure` recalculates when the grid's figure is off.

**The shard panel.** `Widget_Overclock_C` never reads `mCanChangePotential`: with it off, the slots stay on show, refuse
shards, and "Target production rate" shows vanilla's figure. `CoverShardSlots` (clients, from the subsystem's tick) hides
`mOverClockPanel`, shows the game's own `mOverClockPanelLocked` plate and adds a line of text to it. Somersloops have a panel
of their own (`BPW_AlienOverclocking`), which follows `mCanChangeProductionBoost`.

**Measured** (self-test, 712 checks passed before a save and load, 1,344 in all after, 0 failed; the same rates after the load):

| Machine | Somersloops | Want | Got |
| --- | --- | --- | --- |
| Hypersmelter Mk.4, Iron Ingot | 1 (2×) | 120,000 | 120,000 |
| Hyperconstructor Mk.1, Iron Plate | 1 (2×) | 3,200 | 3,199 |
| Hyperassembler Mk.3, Reinforced Iron Plate | 1 of 2 (1.5×) | 3,750 | 3,750 |
| Hypermanufacturer Mk.2, Computer | 1 of 4 (1.25×) | 781 | 782 |
| Hyperrefinery Mk.4, Plastic | 2 (2×) | 20,000 | 20,001 |
| Hyper Particle Accelerator Mk.1, Diamonds | 4 (2×) | 240 | 240 |
| Hypersmelter Mk.5 and Hyperpackager Mk.1, boost forced | none taken | 90,000 and 1,200 | 90,000 and 1,200 |

Both panels checked in a real client by Josh (2026-12-22). The self-test copies a slooped
Hypersmelter Mk.4 and pastes it as the server gets it, by a player carrying three sloops: a Mk.4 takes one and the 2× boost, a
Mk.5 neither. The copy and paste keys themselves were not pressed in a client.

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

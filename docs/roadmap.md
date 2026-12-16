# Hypermachines roadmap

Goal: for every base-game production machine, take its **top vanilla tier** and make Mk.1 to Mk.6 plus a Flux, built
the way the Hyperminer and Hypersmelter were: export and survey the vanilla mesh, fit tier parts with
`../tools/blender-parts` (its README is the method), get the rate from batch production (`research/findings.md`
section 6), and prove it with self-test rigs (`SelfTest.inl`). Then Hyper generators to power it all.

Vanilla figures below are from the 1.0/1.1 game as remembered; check each against the exported Blueprint JSON
(`export.sh --json`) before using it. Folder names are the likely `Buildable/Factory/<Folder>` names; confirm with the
export tool.

## At a glance

| Order | Machine (vanilla source) | Kind / code path | Ports in → out | Effort (h) |
| --- | --- | --- | --- | --- |
| 0 | Core generalisation (below) | shared | | 10 |
| 1 | Constructor (`ConstructorMk1`) | manufacturer batch, as is | 1 solid → 1 solid | 6 |
| 2 | Assembler (`AssemblerMk1`) | manufacturer batch | 2 solid → 1 solid | 6 |
| 3 | Foundry (`FoundryMk1`) | manufacturer batch | 2 solid → 1 solid | 6 |
| 4 | Manufacturer (`ManufacturerMk1`) | manufacturer batch | 3-4 solid → 1 solid | 8 |
| 5 | Water Extractor (`WaterPump`) | **fluid extractor (new)** | node-free → 1 fluid | 10 |
| 6 | Oil Extractor (`OilPump`) | fluid extractor | node → 1 fluid | 5 |
| 7 | Refinery (`OilRefinery`) | manufacturer batch + fluids | 1 solid + 1 fluid → 1 solid + 1 fluid | 12 |
| 8 | Packager (`Packager`) | manufacturer batch + fluids | 1+1 → 1+1 | 6 |
| 9 | Blender (`Blender`) | manufacturer batch + fluids | 2 solid + 2 fluid → 1 solid + 1 fluid | 8 |
| 10 | Converter (`Converter`) | **variable power** manufacturer | 2 solid → 1 solid + 1 fluid (one recipe has no inputs) | 12 |
| 11 | Particle Accelerator (`HadronCollider`) | variable power manufacturer | 3 solid + 1 fluid → 1 solid | 12 |
| 12 | Quantum Encoder (`QuantumEncoder`) | variable power manufacturer | 3 solid + 1 fluid → 1 solid + 1 fluid | 12 |
| 13 | Resource Well Pressurizer (`FrackingSmasher` + `FrackingExtractor`) | **new**: activator + satellites | well → N fluid/gas | 16 |
| G1 | Geothermal Generator | **generator (new)**, no fuel | none | 10 |
| G2 | Coal / Fuel Generator | generator, fuel batch | solid or fluid (+ water) | 12 |
| G3 | Nuclear Power Plant | generator, fuel batch + waste | rods + water → waste | 10 |
| G4 | Alien Power Augmenter | power booster | Alien Power Matrix | park it |

Total about 170 h. A plain manufacturer after the core work is mostly model time (about 4 h of the 6).

## 0. Finish the smelter first, then generalise (before any new machine)

Open from `findings.md` ("Not yet handled") and from reading the code:

- **Rate is "first product per minute"** (`ConfigureSmelter`). On Caterium Ingot (3 ore → 1 ingot) a Mk.6 smelter wants
  360,000 ore/min through one belt port, three Mk.6 belts' worth. With Manufacturer recipes it gets absurd (Computer at
  120,000/min needs 1.9M plastic/min). Proposed rule: **a tier's rate caps its busiest port**: cycles/min = min over
  ports of (port limit / amount per cycle), where a solid port's limit is the tier's belt rate and a fluid port's is the
  tier's Hyperpipes rate. One rule for every machine, and a tier is always feedable by one belt/pipe of the same tier.
- **Fluid units.** Recipe amounts and fluid slots are in thousandths of a m³. `Products[0].Amount` of a fluid is 1000×
  too big, so a fluid-first recipe runs 1000× slow. Convert with `UFGItemDescriptor::GetForm`.
- **Fluid slot size.** `GrowSlots` leaves fluid slots alone (50 m³ = 50,000 > `BigSlot`). At 60,000 m³/min a 30 Hz
  server moves 33 m³ a frame, so a 50 m³ slot is 1.5 frames. The test mod grew them 50×; do the same.
- **No-ingredient recipes.** `CyclesPossible` returns 0 when `B.In` is empty; the Converter's Excited Photonic Matter
  recipe has no inputs.
- **Output slot = product index** (`AddStackToIndex(I, ...)`). True for the smelter; check on a refinery (solid and fluid
  products) before trusting it.
- **Machine table.** `SetUp` hard-codes two machines and `bMiner`. Make one table row per machine: asset name, vanilla
  descriptor, kind (manufacturer / extractor / fluid extractor / generator), vanilla MW and reference rate for
  `PowerFor`, name strings. `KindName`, descriptions and the research text ("Unlocks the X and Y") read from it.
  `make-assets.py` and `make-models.py` loop over the same list.
- Still open from findings: the window's progress bar at batch rates, save/load of the grown slots, multiplayer client
  windows, real pipes (Hyperpipes) into a machine.

Build menu: 13 machines × 7 = 91 entries plus generators. Each vanilla building's entries already sort after it; check
the menu stays usable, or see decision 4.

## Manufacturer batch machines (Constructor, Assembler, Foundry, Manufacturer)

Same path as the Hypersmelter: Blueprint child of the vanilla `Build_`, `mManufacturingSpeed` from the rate, batch tick,
`CanProduce` worked out fresh, collect-input hook that keeps pulling into the grown slots. The hooks sit on
`AFGBuildableManufacturer` and these are all that native class, so no new C++ beyond the table.

- **Multi-input batching** is already general (`CyclesPossible` loops every ingredient). The collect hook loops every
  input port × every ingredient slot, one `Factory_GrabOutput` per item: fine at 4 ports, but profile a Mk.6
  Manufacturer (4 inputs × up to 120k/min).
- Risk: an input that arrives unevenly (one belt starved) just lowers N; nothing new. Alternate recipes change the
  per-cycle amounts; the busiest-port rule handles it.
- Rigs: per tier, ingredients by hand, plus one belt chain per machine (Hyperbelt), as the smelter's.

## Fluid machines (Refinery, Packager, Blender)

Manufacturer batch plus fluid ports. Needs Hyperpipes (`../hyperpipes`), whose tiers are 1,200 / 2,400 / 6,000 /
15,000 / 30,000 / 60,000 m³/min (Flux up to 60,000; each a session setting). Fluids top out at **half** the Mk.6 belt.

- Fluid input arrives by the machine pulling from its pipe connection each tick, not by belt grabs. Check that it pulls
  enough per tick into the grown slot; if not, a pull hook like the collect one.
- Fluid output is pushed into the pipe per tick; check it keeps up with 60,000 m³/min on Hyperpipes Mk.6.
- Byproducts (Heavy Oil Residue, water from Packager unpacking) block the machine at once if not drained: same as
  vanilla, just faster. The self-test should drain both outputs.
- Refinery first: the findings' batch refinery (Plastic, x3000) already hit 100% with fluids added by hand.

## Extractors (Water Extractor, Oil Extractor, Resource Well Pressurizer)

The Hyperminer's tick hook **returns early for non-solid resources**, so fluids fall back to vanilla (one cycle a step).

- **Fluid extractor path (new):** same progress-and-room logic, but adding thousandths of a m³ to the output slot, and
  the slot grown. Rates should follow Hyperpipes tiers, not belt tiers.
- **Water Extractor** is `AFGBuildableWaterPump`, its own native class: the `AFGBuildableResourceExtractor` hook may not
  reach it if the pump overrides the tick. Check; hook the pump's own if needed. No purity.
- **Oil Extractor** is a plain `AFGBuildableResourceExtractor` on a fluid node: once the fluid path exists it is only the
  table row, purity as the Hyperminer (Flux undoes purity).
- **Resource Well Pressurizer** (`AFGBuildableFrackingActivator`) powers satellite `AFGBuildableFrackingExtractor`s that
  are built separately, one per satellite node, and its clock scales them all. Options: a Hyper pressurizer that scales
  every extractor on its well (only one new building, extractors stay vanilla but need their tick hooked), or Hyper
  extractors too (two buildings × 7 tiers). The first is less work; the extractor's `CanProduce` and
  `Factory_ProductionCycleCompleted` are overridden, so test carefully. Nitrogen gas wells are the same code.
  Model: the pressurizer only.

## Variable power machines (Converter, Particle Accelerator, Quantum Encoder)

All three are `AFGBuildableManufacturerVariablePower`, which overrides `Factory_TickProducing`,
`Factory_StartProducing` and `GetProducingPowerConsumptionBase`.

- Check first whether our manufacturer hooks fire for this class (SML patches the base implementation, so they fire
  only if the subclass calls `Super`). If not, the same hooks on the subclass.
- Power is a curve over the cycle, scaled per recipe (Particle Accelerator 250-1,500 MW depending on recipe, Converter
  100-400 MW, Quantum Encoder 0-2,000 MW). At batch rates a cycle is under a frame, so the curve just flickers. Use the
  curve's average × the `PowerFor` scale, by overriding `GetProducingPowerConsumptionBase` for ours.
- Big numbers: Nuclear Pasta takes 200 Copper Powder a cycle; busiest-port rule gives 600 pasta/min at Mk.6 (×1,200
  vanilla), about 70 GW at rate^0.6. Decide whether these three get the same exponent (decision 3).
- **Converter**: Excited Photonic Matter has no ingredients (see core). Dark Matter Residue is a fluid product.
- **Quantum Encoder**: consumes Excited Photonic Matter and gives out Dark Matter Residue; both pipes at Hyperpipes rate,
  and the residue must be drained or it stops. Do it last: it needs a Hyper Converter upstream to test a real chain.

## Power generation

Hypermachines already draw serious power (`findings.md` section 7): a Mk.6 miner + smelter is 2.5 GW, a Flux pair 3.7 GW,
and a Hyper Manufacturer line will be tens of GW. Vanilla generators can't keep up without thousands of buildings.

### What vanilla allows

- `AFGBuildableGenerator::mPowerProduction` (MW) and the potential (clock) are plain fields; the burn rate follows the MW
  (energy per second / fuel's energy value).
- `AFGBuildableGeneratorFuel`: `mFuelLoadAmount` (1,000 for fluids = 1 m³), supplemental water (`mSupplementalToPowerRatio`),
  `LoadFuel` / `Factory_TickPowerProduction`. Very likely the same shape as the manufacturer: one fuel item (or one m³)
  loaded when the current one runs out, so **at most one load per step** (about 3,600/min at 30 Hz). Test it the way
  `findings.md` section 1 tested the smelter before designing around it.
- `AFGBuildableGeneratorNuclear`: waste goes to `mOutputInventory`; `CanLoadFuel` refuses when waste is full.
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

Every fuel rate there is well under 3,600 loads/min except Coal Mk.6 (3,750): a fuel batch tick (load N items per step,
like `BatchTick`) is needed for coal and to be safe everywhere, since a Flux at ×250 with a fluid fuel loads 1 m³ at a time.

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
- Self-test runs with `FG.GameRules.NoPower`; generator rigs need a real circuit and a measured production figure.

## Suggested order

1. Core generalisation + smelter fixes (busiest-port rate, fluid units and slots, machine table).
2. Constructor, Assembler, Foundry, Manufacturer: proves the table and multi-input, mostly model work.
3. Water then Oil Extractor: fluid extractor path, and fluids to feed the next group.
4. Refinery, Packager, Blender: fluid manufacturers on Hyperpipes.
5. Geothermal, then Coal/Fuel, then Nuclear: power before the hungry machines.
6. Converter, Particle Accelerator, Quantum Encoder: variable power, done together.
7. Resource Well Pressurizer.

Release can follow step 2 or 4; each later step adds a row to the table and one more research's unlock list.

## Decisions for Josh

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

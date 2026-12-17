<!-- ficsit.app listing for Hypermachines. Short description (max 128 characters):
Every production machine, extractor and generator in six tiers plus the Flux, up to 240,000 items a minute.
GitHub repo description:
Unofficial Satisfactory mod: six tiers and the Flux of every production machine, extractor and generator, up to 240,000 items a minute.
-->
<img alt="Hypermachines" src="https://raw.githubusercontent.com/josh-tf/hypermachines/main/docs/media/banner.png" width="860">

**One machine where you'd build a thousand.**

Every production machine, extractor and generator in the game, from the Constructor to the Nuclear Power Plant, in six new tiers plus the Flux, whose rate you type into each machine. Up to 240,000 items a minute through one machine, each tier fed by a single belt or pipe of the same tier.

## What you get

- **Every machine in six tiers:** Smelter, Constructor, Assembler, Foundry, Manufacturer, Refinery, Packager, Blender, Converter, Particle Accelerator and Quantum Encoder, from 2,400 to 120,000 a minute through their busiest belt.
- **Extractors to feed them:** the Hyperminer, Hyper Water Extractor, Hyper Oil Extractor and Hyper Resource Well Pressurizer: a Mk.6 Hyperminer mines 120,000 a minute on a normal node, and the pumps reach 60,000 m³.
- **Generators to power them:** Coal, Fuel, Nuclear and Geothermal, from 10 to 250 times a vanilla generator's power. A Mk.6 Hyper Nuclear Power Plant makes 625,000 MW.
- **The Flux:** use a placed one and type a rate, up to 240,000 a minute. Copy and paste carry it, and the save keeps it.
- **Power that scales well:** bigger machines cost less per item. A Hyperminer Flux at 240,000 a minute draws 2,839 MW, against 45,000 MW for the 1,000 Miner Mk.3s it replaces.

Unlocks through the **Hypermachines** research tree in the MAM, one research per tier.

## How it's different

The game finishes at most one production cycle per machine per factory step, so turning up a machine's speed stops working long before these rates. Hypermachines works around that:

- **Batches:** a Hypermachine runs every cycle due in a step in one go, with slots far larger than a stack.
- **Sized to one belt:** each tier's busiest input or output moves exactly its belt's rate (or Hyperpipes' rate on a pipe), so one belt or pipe of the tier always feeds it, whatever the recipe.
- **Measured, not guessed:** every machine's rates were checked on a dedicated server, before and after a save and load.

## Quick start

1. Research **Hypermachines Mk.1** in the MAM. It unlocks Mk.1 of every machine.
2. Build them from the build menu: each sits just after the vanilla building it's based on.

Pair it with **Hyperbelt** and **Hyperpipes** for belts and pipes of the same tiers. Neither is required.

## Tiers

| Tier | Busiest belt | Busiest pipe | Generators | Research (MAM) | Build cost |
| --- | --- | --- | --- | --- | --- |
| Mk.1 | 2,400/min | 1,200 m³/min | 10× vanilla | 50 Heavy Modular Frame, 100 Computer, 200 Alclad Aluminum Sheet, 200 Aluminum Casing | 10 Heavy Modular Frame, 20 Computer, 50 Alclad Aluminum Sheet, 50 Aluminum Casing |
| Mk.2 | 10,000/min | 2,400 m³/min | 25× | 50 Fused Modular Frame, 50 Supercomputer, 50 Turbo Motor, 500 Steel Pipe | 10 Fused Modular Frame, 5 Supercomputer, 5 Turbo Motor, 100 Steel Pipe |
| Mk.3 | 30,000/min | 6,000 m³/min | 50× | 200 Ficsite Trigon, 100 Time Crystal, 50 Superposition Oscillator | 20 Fused Modular Frame, 50 Ficsite Trigon, 25 Time Crystal, 5 Superposition Oscillator |
| Mk.4 | 60,000/min | 15,000 m³/min | 100× | 50 Fused Modular Frame, 100 Cooling System, 50 Radio Control Unit, 250 SAM Fluctuator | 20 Fused Modular Frame, 10 Cooling System, 10 Radio Control Unit, 50 SAM Fluctuator |
| Mk.5 | 90,000/min | 30,000 m³/min | 175× | 200 Dark Matter Crystal, 50 Pressure Conversion Cube, 50 Neural-Quantum Processor | 25 Fused Modular Frame, 50 Dark Matter Crystal, 10 Pressure Conversion Cube, 5 Neural-Quantum Processor |
| Mk.6 | 120,000/min | 60,000 m³/min | 250× | 100 Singularity Cell, 100 Neural-Quantum Processor, 100 Superposition Oscillator, 250 Fused Modular Frame | 50 Fused Modular Frame, 100 Dark Matter Crystal, 10 Singularity Cell, 10 Neural-Quantum Processor, 10 Superposition Oscillator |
| Flux | up to 240,000, as you type | up to 60,000 m³ | up to 250× | 200 Singularity Cell, 200 Neural-Quantum Processor, 500 Dark Matter Crystal, 200 Superposition Oscillator | 50 Fused Modular Frame, 200 Dark Matter Crystal, 20 Singularity Cell, 20 Neural-Quantum Processor, 20 Superposition Oscillator |

Every machine of a tier costs the same. Byproducts must still be taken away, as in vanilla.

## Compatibility

Built for Satisfactory 1.2.6 (CL520140) with SML 3.12.1. Windows client, plus Windows and Linux dedicated servers; use the same mod version on host and clients. Beta: keep a backup of your saves.

## Learn more

[Source](https://github.com/josh-tf/hypermachines) · [Report a problem](https://github.com/josh-tf/hypermachines/issues)

Got an idea for a mod? Email me at `satisfactory (at) josh.tf` and I'll look into it.

## Help translate

Hypermachines follows your game's language. It comes in English, German, French, Italian, Spanish, Brazilian Portuguese, Polish, Russian, Ukrainian, Japanese, Korean, and Simplified and Traditional Chinese.

The translations are AI-made, so some lines may sound wrong. Fixes and new languages are welcome:

- **On GitHub:** edit your language's file in [translations](https://github.com/josh-tf/hypermachines/tree/main/translations) and open a pull request. For a new language, copy `en.po` and fill in each `msgstr`.
- **By email:** send the English line and your better version to `satisfactory (at) josh.tf`.

## See also

- **[Hyperbelt](https://ficsit.app/mod/Hyperbelt)**: six tiers of belt and lift plus the Flux, up to 240,000 items a minute.
- **[Hyperpipes](https://ficsit.app/mod/Hyperpipes)**: six tiers of pipe up to 60,000 m³ a minute, plus the Flux, with junctions, a pump, valves and fluid buffers.
- **[Teleport Logistics](https://ficsit.app/mod/TeleportLogistics)**: send items and fluids between distant factories, and travel between your outposts.
- **[Hypertweaks](https://ficsit.app/mod/Hypertweaks)**: 27 quality of life settings, all off until you change one.
- **[Hyperdepot](https://ficsit.app/mod/Hyperdepot)**: put items from the Dimensional Depot onto belts, and upload or restock with a key.
- **[Hyperspawner](https://ficsit.app/mod/Hyperspawner)**: item and fluid spawners and sinks, for testing.

## Credits

Machine models are the game's own, with per-tier lights and parts added. Satisfactory and FICSIT belong to Coffee Stain; this is an unofficial mod.

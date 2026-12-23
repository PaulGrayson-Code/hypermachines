Idle machines stop drawing full power, and each player's Flux rates are their own.

## Fixed

- **Idle machines drew full power:** a Hyperconverter, Hyper Particle Accelerator or Hyper Quantum Encoder with nothing to do asked the grid for as much power as when running, as soon as it was wired, after a recipe change and on every load. So did any idle Flux after you typed a rate. They now draw the idle 0.1 MW until they start.
- **One player's Flux rate changed another's:** a new Flux started at the last rate anyone on the server gave that machine. Each player now has their own.
- **A Flux from a blueprint lost its rate:** blueprints now keep the rate of each Flux in them. One saved before this version has no rates in it: load it in the designer, set the rates and save it again.
- **Typing 2.5 as a rate set 25:** the rate box now reads a decimal point or comma and rounds to the nearest whole number. Thousands separators still work, so 1,200, 1.200 and 1 200 are all 1,200. Anything that isn't a number is refused.
- **The power range in the window** of a Hyperconverter, Hyper Particle Accelerator or Hyper Quantum Encoder now counts its Somersloops.

## Install

Use [Satisfactory Mod Manager](https://smm.ficsit.app/) and search for Hypermachines. For a manual install, download the zip for your platform (`Hypermachines-0.2.1-Windows.zip`, `-WindowsServer.zip` or `-LinuxServer.zip`) and extract it into `FactoryGame/Mods/Hypermachines`. `Hypermachines-0.2.1.zip` holds all three and is the one mod managers use.

Built for Satisfactory 1.2.6 with SML 3.12.1. Use the same mod version on the server and every client.

# Hyper Power Storage: how vanilla Power Storage works (2026-12-18)

Read from the Linux server binary (`libFactoryServer-FactoryGame-Linux-Shipping.so`, symbols and member offsets from the
`.debug` beside it, disassembled with `objdump`), SML's `FGBuildablePowerStorage.h`, `FGPowerCircuit.h` and
`FGPowerInfoComponent.h`, and the exports in `vanilla/Exports/FactoryGame/Content/FactoryGame/Buildable/Factory/PowerStorage`
(`Build_PowerStorageMk1.json` with bytecode, `UI/BPW_PowerStorage*.json` read with `kismet.py`). The Windows client DLL was
checked only for the one hook it needs (below). Nothing here was measured in game yet.

## 1. The building

| | Vanilla `Build_PowerStorageMk1` |
| --- | --- |
| Class | `AFGBuildablePowerStorage` (an `AFGBuildableFactory`); folder `Buildable/Factory/PowerStorage`, but the assets are `Build_`, `Desc_` and `Recipe_PowerStorageMk1` |
| Capacity | `mPowerStoreCapacity` 100 MWh (Blueprint value; private `EditDefaultsOnly`) |
| Charge rate | `mPowerInputCapacity` 100 MW (Blueprint value). The header says "there is no cap on output power", and the binary agrees (section 2) |
| Indicator | `mIndicatorLevelMax` 5 blocks; level = store / (capacity / 5), rounded |
| Cost | 5 `Desc_SteelPlateReinforced` (Encased Industrial Beam), 10 Modular Frame, 100 Wire (`Recipe_PowerStorageMk1`). Build menu: Power, sub-category Power Poles, priority 10. Which milestone unlocks it: not exported, unverified |
| Power connection | `PowerConnection` at (0, -321.5, 1150), the top of the -Y face, `mMaxNumConnectionLinks` 2 |
| Clearance | box (-300, -300, 0) to (300, 300, 1200): 6 × 6 m, 12 m tall |
| Mesh | `MainMesh` (`FGColoredInstanceMeshProxy`, `mMeshMesh`) = `Mesh/SM_PowerStorage_01`, bounds X ±300, Y -367 to 300, Z 0 to 1186 (the -Y bulge carries the connection). Slots: Baked, Decal_Color_001, Decal_Normal_001, Factory_Inst_001, Display, LodMaterial. The charge display reads custom primitive data 13 (status) and 14 (charge 0-1) from `MainMesh` (`mStatusPrimitiveID` 2, `mChargePrimitiveID` 3, plus 11) |
| Animated part | `SK_PowerStorage_01` (bones `root`, `top`, `rotator`): a ring 5.5 m across at Z 939-1045, AnimBP `BPA_PowerStorage`, `Animation/Charge_01`, `Discharge_01` |
| Legs | `FGFactoryLegs`, sockets `foot_01` to `foot_04` |
| Icon | `UI/IconDesc_PowerStorage_512.png` |
| Window | `UI/BPW_PowerStorage` (`mInteractWidgetSoftClass`) |

The machine table and `make-assets.py` assume `Build_<Folder>` and `Desc_<Folder>`, so a Power Storage row needs a
separate vanilla name (`PowerStorage` folder, `PowerStorageMk1` assets).

## 2. How a circuit charges and discharges

Each tick `AFGCircuitSubsystem::Tick` (an actor tick, on the game thread) runs `PreTickCircuitGroup` then
`TickPowerCircuitGroup(dt)` on every circuit group in turn; `dt` is the frame's (30 Hz on our server).

**Where the numbers live.** `BeginPlay` (authority) calls `UFGPowerInfoComponent::InitializeBatteryInfo(mPowerStoreCapacity,
mPowerInputCapacity)`, which makes a `UFGBatteryInfo` holding copies of both, then seeds it with
`mPowerStore = min(saved mPowerStore, mPowerStoreCapacity)` and its active flag (from a virtual at vtable 0xb68, likely
`IsProducing`; unverified). From then on the circuit works only on the
battery info (`mPowerStoreCapacity`, `mPowerInputCapacity`, `mPowerStore`, `mPowerInput`, `mIsActive`; private, friends
`UFGPowerInfoComponent` and `UFGPowerCircuitGroup`). Changing the actor's fields after `BeginPlay` changes nothing on the grid.
`Factory_StartProducing` / `Factory_StopProducing` set the battery active or not; `CanProduce` is "on a circuit".

**PreTick** sums every active battery's store and capacity into the group (`mTotalPowerStore`, `mTotalPowerStoreCapacity`,
`mHasBatteries`). It also adds a power info's dynamic capacity to the group's **base** production when it is full blast
(bit 2 of `+0x138`), else to its dynamic capacity (0x1b81036). Vanilla Coal, Fuel and Nuclear generators set `mIsFullBlast`
(exports; `AFGBuildableGeneratorFuel::BeginPlay` calls `SetFullBlast` at 0x17146a8), so their whole capacity is base
production and the surplus over consumption is the `net` that charges batteries. A dynamic producer that isn't full blast
is asked only for the shortfall below, so it never charges a battery.

**TickPowerCircuitGroup:** production = base × (1 + boost); if short, dynamic producers are asked for the shortfall;
`net = production - consumption`; then `TickBatteries(dt, net, any fuse blown)` returns the batteries' net
input (MW, positive charging). The fuse trips when **consumption > (production - battery input) × 1.001**.

**TickBatteries(dt, net, fuse)** (`0x1b82240`):

- Every battery's `mPowerInput` is zeroed. A blown fuse: nothing else, returns 0.
- **Discharge** (net < 0 and the group holds energy): need = -net × dt / 3600 MWh. If the group's store covers it,
  fraction = need / total store, else 1. Every active battery gives `store × fraction` (so in proportion to what it holds)
  and its `mPowerInput` = -(that / dt-hours). **No output cap at all**: a single full vanilla battery covers any deficit,
  even a Mk.6 Nuclear's 625,000 MW, until it is empty (100 MWh lasts 0.58 s at 625 GW). If the store runs out the fuse trips
  in the same tick.
- **Charge** (net > 0): counts the active batteries not full, and takes **the input capacity of the first one found** as the
  cap for all of them. Each gets `min(net / count, that cap)` MW: an **equal split** however big each one is, and a battery's
  own `mPowerInputCapacity` is ignored unless it happens to be first (order: circuits, then each circuit's power infos,
  as `AFGCircuitSubsystem::RebuildCircuit` walked the graph, not build order). `store = min(store + MW × dt/3600, capacity)`.
- Writes each circuit's `mHasBatteries`, `mBatterySumPowerStore`, `...Capacity`, `...PowerInput`, time to full or empty
  (the circuit UI), and a "critical battery depletion" message when the store falls fast.

PreTick also turns off a priority switch when consumption > (most production + total store / dt-hours) × 1.001, so a grid
with any charge never sheds load that way.

**Save.** Only the actor's `mPowerStore` (float, `SaveGame`, replicated) is saved. `Factory_TickProducing` (authority) copies
the battery info's store and input onto the actor each step (when they move by at least 0.0001), and sets the status
(Power In / Power Out / Idle Full / Idle Empty / Idle) and indicator level. Capacity is never saved: on load `BeginPlay`
clamps the saved store to the class's capacity.

**The window** (`BPW_PowerStorage.UpdateStats` → `BPW_PowerStorageInfo.UpdateStats`) shows the actor's `GetPowerStore`,
`GetPowerStoreCapacity` (MWh, grouped digits, up to 3 decimals), `GetPowerInput`/`GetPowerOutput` (MW, 1 decimal) and
`GetTimeUntilFull`/`GetTimeUntilEmpty` (seconds, `SecondsToTimeString`). All plain floats, no fixed widths in the bytecode, so
50,000 MWh and 25,000 MW print as they are (not checked on screen).

## 3. What a tier should change

Output needs no scaling: vanilla has none. What a big grid lacks is **energy**: to ride out a stall of T seconds at P MW a
grid needs P × T / 3,600 MWh (a Mk.6 Nuclear starving for 10 s: 1,736 MWh; vanilla needs 18 batteries for that). So a tier
scales **capacity**, and the **charge rate** with it so a tier still fills in an hour.

Proposed: the generators' k (10, 25, 50, 100, 175, 250) on both, as `GeneratorScale` already is:

| | Mk.1 | Mk.2 | Mk.3 | Mk.4 | Mk.5 | Mk.6 | Flux (fixed, proposed) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| k | 10 | 25 | 50 | 100 | 175 | 250 | 500 |
| Capacity (MWh) | 1,000 | 2,500 | 5,000 | 10,000 | 17,500 | 25,000 | 50,000 |
| Charge cap (MW) | 1,000 | 2,500 | 5,000 | 10,000 | 17,500 | 25,000 | 50,000 |
| Holds a same-tier Nuclear for | 144 s | 144 s | 144 s | 144 s | 144 s | 144 s | |
| Holds a Mk.6 Nuclear (625 GW) for | 5.8 s | 14 s | 29 s | 58 s | 101 s | 144 s | 288 s |

One Mk.n battery per Mk.n plant gives the same cover as one vanilla battery per vanilla plant (100 MWh against 2.5 GW is 144 s).
Set both on each class default object where the generators' `mPowerProduction` is set; `BeginPlay` then builds the battery
info from them, and a saved store is clamped to the tier's own capacity. Hyper storage draws nothing (skip `PowerFor`,
`Factory_HasPower` is always true). The fields are private: an access transformer `Friend` on `AFGBuildablePowerStorage`.

**The Flux: no typed value.** A rate is typed so a machine matches its belt or its fuel; a battery has nothing to match, and a
smaller one is never better (the charge split ignores each battery's own cap, so a lower cap can't be used to set
priorities). Proposed: the Flux is a fixed top tier (k = 500, as the belt Flux goes to twice Mk.6) with no rate window.
If a typed value is wanted anyway, type MWh with the charge cap at MWh / 1 h, and:

- keep the class default at the most, so the load clamp in `BeginPlay` never cuts a saved charge, and lower it per building;
- write both the actor's fields and the battery info's (`Friend` on `UFGBatteryInfo` too), clamping the store, as nothing
  re-reads them after `BeginPlay`;
- `mPowerStoreCapacity` isn't replicated: clients must work it out from the typed value too (the window's percentage uses it).

## 4. Pitfalls

**Mixed batteries charge at the first one's cap.** A vanilla battery found first caps every Hyper one on the grid at 100 MW
(a Mk.6 then takes 250 hours to fill); a Mk.1 found first caps a Mk.6 at 1,000 MW; a Hyper one found first lets vanilla ones
charge at its rate. The order is the graph walk of the circuit's last rebuild, not build order. Fix: an around-hook on
`UFGPowerCircuitGroup::TickBatteries` that, only in a group with a Hyper battery, lifts every battery's input cap to the
group's highest for the call and puts them back after. Vanilla batteries on such a grid then fill faster; vanilla-only grids
are untouched. `TickBatteries` is private (access transformer `Friend` on `UFGPowerCircuitGroup` to take its address), not
inlined on either platform: the Linux `TickPowerCircuitGroup` calls it through the PLT, the Windows DLL exports it (RVA
`0x9333e0`) and `TickPowerCircuitGroup` (`0x933dd0`) calls it directly at `0x180933eb1`.

**Float precision: small flows into a big store are lost.** Store and every step's energy are 32-bit floats. A step adds
`MW × dt / 3,600` (at 30 Hz, 9.26e-6 × MW) to the store; when that is under half a float step of the store, the store doesn't
move, yet the grid still counts the power as delivered. So a full battery supplies small deficits **for free, forever**,
and a big one ignores small surpluses. The threshold is about 0.0042 MW per MWh held at 30 Hz (double at 60 fps, four times at
120 fps on a listen server). It is the same per MWh in vanilla (a 100 MWh battery: 0.41 MW), so per MWh Hyper storage is no
worse; but it puts that many MWh in one building, which turns it from invisible to visible:

| Capacity | 100 | 1,000 | 2,500 | 5,000 | 10,000 | 17,500 | 25,000 | 50,000 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Dead band when near full, MW (30 / 60 / 120 Hz) | 0.4 / 0.8 / 1.6 | 3.3 / 6.6 / 13 | 13 / 26 / 53 | 26 / 53 / 105 | 53 / 105 / 211 | 105 / 211 / 422 | 105 / 211 / 422 | 211 / 422 / 844 |

A float32 replay of `TickBatteries` (one battery, an hour at 30 Hz): a full 25,000 MWh battery feeding 100 MW stays at
25,000.000 having given 100 MWh; half full and charging at 50 MW it stays at 12,500.000; charging at 500 MW it gains 527 MWh,
not 500 (each step rounds to whole float steps). Fix: in the same around-hook, after the call, keep a double store for each
Hyper battery (keyed by its battery info, seeded from the float one when missing or moved by someone else), add
`mPowerInput × dt / 3,600` (the exact MW the call gave it), clamp to [0, capacity] and write it back as the battery's store.
Energy then balances to double precision; vanilla batteries keep vanilla behaviour. The capacity itself is fine as a float
(25,000 MWh is exact to 0.002 MWh, the save to the same), as are the circuit's summed figures for display.

**Load clamp.** A saved store above the class capacity is cut at `BeginPlay`: lowering a tier's capacity in a later version
empties the excess from every save.

## 5. Self-test rigs (proposed)

Batteries tick under `FG.GameRules.NoPower` like generators do (only `Factory_HasPower` is faked), so each rig is a grid of
its own: a Hyper generator, a battery and a vanilla Constructor load.

1. Charge: Coal Mk.1 (750 MW) into an empty Mk.1 with a 4 MW load: the store grows 746 MW × t. Coal Mk.2 (1,875 MW) into it:
   held at the 1,000 MW cap.
2. Discharge: stop the fuel; the battery covers the load, the store falls by load × t, the fuse holds until it is empty.
3. Mixed: a vanilla battery and a Mk.6 on one grid, built in both orders: both charge at the same split, not 100 MW.
4. Dead band: a full Mk.6 feeding a 4 MW load for a minute loses 0.067 MWh; half full with 50 MW spare gains 0.83 MWh.
5. Save and load a Mk.6 holding more than 100 MWh: the charge survives (the clamp used the tier's capacity).

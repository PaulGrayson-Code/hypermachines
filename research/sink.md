# The AWESOME Sink, for a Hyper Sink (2026-12-18)

Read from the exported Blueprints (`export.sh --json vanilla Buildable/Factory/ResourceSink`, now in
`vanilla/Exports/.../Buildable/Factory/ResourceSink`), the SML headers (`FGBuildableResourceSink.h`,
`FGResourceSinkSubsystem.h`, `FGResourceSinkSettings.h`) and the Linux server binary
(`libFactoryServer-FactoryGame-Linux-Shipping.so`, symbols from the `.debug` beside it, disassembled with `objdump`).
Nothing here was measured on a server yet; where a figure is inferred rather than read, it says so.

## 1. The building

| What | Figure | From |
| --- | --- | --- |
| Class | `Build_ResourceSink_C`, a Blueprint child of the native `AFGBuildableResourceSink` (an `AFGBuildableFactory`). The Blueprint adds only effects, sound, animation and the look-at text; it does not override `Factory_CollectInput` | `Build_ResourceSink.json` |
| Power | 30 MW (`mPowerConsumption`) | Blueprint CDO |
| `mMinimumProducingTime` | 20 s (effects only) | Blueprint CDO |
| `mProcessingTime` | 3 s, the C++ default (the Blueprint leaves it) | constructor: `0x40400000` stored at `+0x7e8` |
| Belt inputs | one, `Input0` at (0, 500, 100), yaw 90. No pipe port, no output | Blueprint SCS |
| Power port | (-361, -321, 898) | Blueprint SCS |
| Inventories | `CouponInventory` (printed coupons) and `InventoryPotential` (empty). **No input buffer**: an item goes from the belt straight to points | Blueprint, header |
| Mesh | `Mesh/SM_ResourceSink` (static, `MainMeshInst`) and `Mesh/SK_ResourceSink` (skeletal, anim `BPA_ResourceSink`: grinder and engine), both at the actor's origin with no transform. Exported as `.glb`: about 14.4 × 13.1 m, 23.4 m tall | Blueprint SCS, `Mesh/*.glb` |
| Clearance | (-600, -700, 0) to (1000, 700, 950), plus (-300, -400, 0) to (300, 400, 870) at (575, -250, 950) | Blueprint CDO |
| Icon | `UI/ResourceSink_512` | `Desc_ResourceSink` |
| Build menu | sub-category `SC_AWESOME` (with the AWESOME Shop), `mMenuPriority` 2 | `Desc_ResourceSink` |
| Build cost | 15 Reinforced Iron Plate, 30 Cable, 45 Concrete | `Recipes/Buildings/Recipe_ResourceSink` |
| Window | `UI/BPW_ResourceSink` (global points, coupon progress, the points-a-minute graph, coupon printing). It reads the subsystem, nothing of the building | `mInteractWidgetSoftClass`, kismet |

## 2. How it takes items

`AFGBuildableResourceSink::BeginPlay` caches every `UFGFactoryConnectionComponent` whose direction is input in
`mFactoryInputConnections`, and the subsystem in `mResourceSinkSubsystem`. So a Blueprint child with more input
components would take from all of them with no code.

`Factory_CollectInput_Implementation` (0x210 bytes, so long enough to hook):

```
Super::Factory_CollectInput_Implementation()
for each input in mFactoryInputConnections:
    if not input->mHasConnectedComponent: continue
    items = []
    if not input->Factory_PeekOutput(items): continue
    for item in items:
        if not mResourceSinkSubsystem: return
        if not mResourceSinkSubsystem->AddPoints_ThreadSafe(item.ItemClass): return   // the whole call, every input
        input->Factory_GrabOutput(item, offset)                                       // result not checked
        mProducingTimer = mProcessingTime
```

- **One item per input per call.** A belt's chain offers only its lead item, and only once it reached the end
  (`../hyperbelt/research/belt-only-ticks.md`, point 5), so `items` holds at most one.
- **Points are claimed before the grab**, whose result is ignored. For a chain the grab of a peeked lead item succeeds.
- **A refused item stops the whole call**, not just its input (`return`, not `continue`), and stays on the belt, which
  backs up. Vanilla has one input, so it makes no difference there; a sink with several inputs would stall all of them.
- `CanProduce` is `mProducingTimer > 0`. `Tick` counts the timer down by `dt` (clamped at 0). So the sink "produces"
  (draws its 30 MW, runs its effects) until 3 s after the last item.
- It does not override `Factory_TickProducing`; there is nothing to produce.

**What calls it.** `AFGBuildableFactory::Factory_Tick` calls `Factory_CollectInput` once a factory step, but only when
production is not paused (`mIsProductionPaused`, `+0x739`, the standby switch) and, when unpowered (`mHasPower`, bit 3
of `+0x775`), only if `mPowerConsumption` (`+0x73c`) is 0 and a byte at `+0x7b8` (not identified) is clear. So a vanilla
sink on a vanilla belt takes at most one item per factory step: 2 a frame at 30 Hz, 3,600 a minute, three times a
Mk.6 belt (1,200).

**On a fast Hyperbelt the sink is already not the limit (by reading, unmeasured).** Hyperbelt's fast pass ticks a fast
chain in K small rounds a frame, each followed by `Factory_CollectInput` on the `AFGBuildableFactory` at the chain's end
(`FFactoryInput::Collect`, `Hyperbelt.cpp`). A round moves the chain at most 100 cm and items sit 120 cm apart, so one
item a round is all that can arrive, and the sink takes it. A 240,000/min Flux is 160 rounds a frame on a 30 Hz server,
133 items. So a **vanilla** AWESOME Sink at the end of any Hyperbelt should already sink the belt's full rate. Worth one
self-test rig to confirm: a vanilla sink at the end of a Hyperbelt Flux at 240,000, counting `GetNumTotalPoints` over a
minute against points × items.

**Hyperbelt bypasses power and standby (by reading, unmeasured).** The fast pass calls `Factory_CollectInput` directly,
so the `Factory_Tick` gate above never runs: an unpowered or paused sink on a fast belt still sinks and scores. For a
manufacturer that only fills its input slots; for the sink it is free points. The fix belongs in Hyperbelt's `Collect()`
(skip when `IsProductionPaused()`, or when `!HasPower()` and the building draws power). A Hyper Sink's own collect
should check both either way.

## 3. How points are awarded

`AFGResourceSinkSubsystem::AddPoints_ThreadSafe(item)`, called on the factory tick's worker threads:

1. Authority only (`GetLocalRole() == ROLE_Authority`), else false.
2. `points = GetResourceSinkPointsForItem(item)` (a lookup in `mCachedResourceSinkPoints`, 0 if absent).
   Sinkable if `points > 0 && UFGItemDescriptor::CanBeDiscarded(item)`.
3. Refused: if the item is not yet in `mItemsFailedToSink`, push it on `mQueuedFailedItems` (the "can't sink this"
   message, once per item); return false.
4. Accepted: the first FICSIT Coupon ever sunk dispatches `TriggerCyberCoupon` to the game thread
   (`mIsCouponEverSunk`); an item in `mNotYetSunkenItemsWithCustomReward` dispatches `TriggerCustomReward`. Both come
   from config (`mCyberCouponSchematic`, `mCustomRewards`), which was not exported: which items have custom rewards is
   unverified.
5. Push `{track, points}` (`FResourceSinkValuePair32`, int32) on `mQueuedPoints` and the item class on `mQueuedItems`,
   both lock-free MPSC queues: two 16-byte allocations per item. Return true.

The subsystem's `Tick` (game thread, once a frame) runs `HandleQueuedPoints`, `HandleQueuedItemClasses` (one
`mOnItemsSunk` broadcast with the set of classes) and `HandleQueuedFailedItems`. `HandleQueuedPoints` drains the
whole queue:

```
while dequeue(track, value):
    mTotalPoints[track] += value                          // int64
    mAccumulatedPointsPastInterval[track] += value        // int32
    if mAccumulatedPointsPastInterval[track] < 0: mAccumulatedPointsPastInterval[track] = INT32_MAX
if anything was dequeued: CalculateLevel()
```

`CalculateLevel` loops `while mTotalPoints[track] >= GetRequiredPointsForLevel(track, level)`: level += 1 and one
coupon (`mNumResourceSinkCoupons`, int32), for both tracks. **No rate limit anywhere**: the queue is unbounded and
drained every frame, and every coupon reached is given in the same frame.

**Point table.** `SetupPointData` reads `FResourceSinkPointsData` rows: a row's points are
`OverriddenResourceSinkPoints` unless it is 0 or -1, else `Points`; a row worth 0 is left out, so its item is refused.
The first table to list an item wins. `DT_ResourceSinkPoints` (default track): 391 rows, 173 sinkable, 1 (Iron Ore) to
2,895,334 (Ballistic Warp Drive); no row's override differs from its `Points`.

**Coupons.** `SetupRewardLevelData` expands each `DT_ResourceSinkRewardLevels` row `NumRepeats` (3) times, adding up
`RequiredPoints` into cumulative thresholds: 3,000 coupons for 249,628,123,500 points. Past the table each coupon costs
the last step, 249,501,250 points (`mOverflowDeltaPoints`, the last two thresholds' difference).

**The separate track.** `DT_ExplorationSinkPoints` has one row: Alien DNA Capsule, 1,000 points, track
`RST_Exploration`, with its own reward table (1,000, 2,000, ... 1,000,000 a coupon, 3 each). Its default-table row is
worth 0, so it is left out there and the exploration row applies. Both tracks give coupons into the same
`mNumResourceSinkCoupons`.

## 4. What it refuses

- **Fluids:** it has no pipe port, and a fluid can't ride a belt. Packaged fluids are items and sink (Packaged Water
  130, Packaged Rocket Fuel 1,028, Packaged Ionized Fuel 5,246). The table also gives fluids points (Water 5, Nitrogen
  Gas 10, Excited Photonic Matter 100, Turbofuel 225, Rocket Fuel 289), unreachable in vanilla; their unit (per m³ or
  per thousandth) is not known.
- **Worth 0, refused:** Uranium Waste, Plutonium Waste, Plutonium Pellet, Encased Plutonium Cell, Non-Fissile Uranium,
  Ficsonium, Ficsonium Fuel Rod, Somersloop, Mercer Sphere, the three Power Slugs, Power Shard, Hard Drive, Alien
  Protein and creature remains, Super Fuel Rod, Charged Battery, Rocket Rebar, swatches, and items not in the table.
- **Radioactive items that do sink:** Uranium (35), Uranium Pellet (87), Encased Uranium Cell (147), Uranium Fuel Rod
  (43,468), Plutonium Fuel Rod (153,184). The sink holds nothing, so it never radiates.
- Anything with `mCanBeDiscarded` false.

## 5. Sizes and overflow at Hyper rates

| Value | Type | At Hyper rates |
| --- | --- | --- |
| Points of one item (queue entry) | int32 | at most 2,895,334: fine |
| `mTotalPoints` per track | int64, replicated | 240,000 Ballistic Warp Drives a minute (6.9 × 10¹¹ a minute) takes 25 years to overflow: fine |
| `mAccumulatedPointsPastInterval` (all sinks, per minute; timer every 60 s) | int32, **saturates at 2,147,483,647** | one sink passes it with an item worth more than 2,147,483,647 / rate: 17,895 points at 120,000/min (a Fused Modular Frame, 62,840; Turbo Motor, 240,496), 8,947 at 240,000. Only the points-a-minute graph (`mGlobalPointHistoryValues`, int32, shown through `IntArrayToFloatArray`) flattens at its cap. Totals and coupons are unaffected |
| `mNumResourceSinkCoupons`, `mCurrentPointLevels` | int32 | 240,000 Ballistic Warp Drives a minute is 2,785 coupons a minute past the table: 2³¹ takes over a year |
| Coupons a frame | `CalculateLevel` while loop | about 1.5 iterations a frame at that rate: fine |

The window's coupon counter goes through `Conv_IntToInt64`; the points-to-next-coupon and progress getters are int64 and
float. Nothing in the window is per building.

## 6. What this means for a Hyper Sink

The batch problems of the other machines (one cycle per factory step, stale `CanProduce`, slots of one stack,
`findings.md` sections 1, 5 and 6) don't apply: the sink has no cycle and no buffer, and its points path has no cap.
What limits it is items reaching it, one per input per collect call, and on a fast Hyperbelt that call already comes
once per round. So, by reading:

- **A vanilla sink already sinks a whole Hyperbelt**, at any tier, at 30 MW. Measure it before building on it.
- **A Hyper Sink needs no consuming code of its own to reach 120,000 or 240,000 a minute.** At 120,000 a minute that
  is 2,000 items a second, about 67 a frame at 30 Hz: 67 collect calls (Hyperbelt's, already paid for), 134 small
  allocations and one queue drain a frame.
- **Tiers only mean something with a cap.** Without one, a Mk.1 on a Flux belt sinks 240,000 at Mk.1 power. With the
  house rule (its busiest input moves the tier's belt rate), a Hyper Sink takes up to its tier's rate per input:
  a budget refilled from `Factory_Tick`'s `dt` (rate / 60 × dt, capped at a fraction of a second), spent one item at a
  time in a hook on `AFGBuildableResourceSink::Factory_CollectInput_Implementation` that runs for Hyper Sinks only and
  replaces the game's loop with one that `continue`s past a refused item (so one bad input doesn't stop the others)
  and returns early when unpowered or on standby (section 2).
- **Build it the way the others are:** a Blueprint child of `Build_ResourceSink` (the native class and its window come
  with it), a row in `Machines()` and `machines.py`, an `EMachine::Sink` with its `Configure` and `Describe` cases.
  Power by `PowerFor` from 30 MW at 1,200 a minute (a Mk.6 belt, the most a vanilla sink ever gets; the reference rate is
  a choice): 45 / 107 / 207 / 314 / 400 / 475 MW for Mk.1 to Mk.6, 721 MW for a Flux at 240,000. It draws only while
  producing, until 3 s after the last item.
- **More inputs are free** (the cached list takes every input component), but the mesh has one input point, and the
  rule is per input. Keep one; add more only if Josh wants one sink per manifold.
- **The Flux's rate box** needs the `OnUse` hook subscribed on the sink's class default too (today it is on
  `AFGBuildableManufacturer`'s), and its "machine window" button must still open `BPW_ResourceSink`, the only way to
  print coupons.
- **Fluids** could be sunk through a pipe port (the table has fluid points), but vanilla never does it and the unit is
  unknown. Left out.

Risks: the points-a-minute graph saturating (cosmetic, global, already reachable with several vanilla sinks); the
Hyperbelt power and standby bypass (section 2), which a Hyper Sink must not repeat; and the "sink keeps up already"
claim, which is unmeasured.

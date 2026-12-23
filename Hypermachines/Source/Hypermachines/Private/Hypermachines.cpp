// Hypermachines: vanilla machines (the Machines() table) in six tiers to match Hyperbelt's, and a Flux of each that runs at a typed
// rate up to 240,000 a minute. Each tier is a MAM research in the Hypermachines tree, unlocking that tier of every machine.
//
// The game finishes at most one production cycle per machine per factory step (about 3,600 a minute on a 30 Hz server). Miners
// already finish several, so a Hyperminer just gets more items per cycle and a shorter cycle. A manufacturer (Hypersmelter and the rest)
// instead runs in batches: every cycle due in a step is done in one go, with slots far over the stack size (research/findings.md).
#include "Hypermachines.h"
#include "Brushes/SlateColorBrush.h"
#include "Buildables/FGBuildableFrackingActivator.h"
#include "Buildables/FGBuildableFrackingExtractor.h"
#include "Buildables/FGBuildableGeneratorGeoThermal.h"
#include "Buildables/FGBuildableGeneratorNuclear.h"
#include "Buildables/FGBuildableManufacturer.h"
#include "Buildables/FGBuildableManufacturerVariablePower.h"
#include "Buildables/FGBuildablePowerStorage.h"
#include "Buildables/FGBuildableResourceExtractor.h"
#include "Buildables/FGBuildableResourceSink.h"
#include "FGBuildableSubsystem.h"
#include "FGConveyorChainActor.h"
#include "FGFactoryConnectionComponent.h"
#include "FGFactorySettings.h"
#include "FGPipeConnectionComponent.h"
#include "FGPipeConnectionFactory.h"
#include "Curves/CurveFloat.h"
#include "FGPowerCircuit.h"
#include "FGPowerInfoComponent.h"
#include "FGResourceSinkSubsystem.h"
#include "Resources/FGExtractableResourceInterface.h"
#include "Resources/FGResourceNodeFrackingCore.h"
#include "Resources/FGResourceNodeFrackingSatellite.h"
#include "Resources/FGItemDescriptorNuclearFuel.h"
#include "Resources/FGItemDescriptor.h"
#include "Resources/FGPowerShardDescriptor.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FGCharacterPlayer.h"
#include "FGColoredInstanceMeshProxy.h"
#include "Hologram/FGResourceExtractorHologram.h"
#include "FGFactoryClipboard.h"
#include "FGHUD.h"
#include "FGInputLibrary.h"
#include "FGInventoryComponent.h"
#include "FGPlayerController.h"
#include "FGResearchTree.h"
#include "FGSchematicManager.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/ScopeRWLock.h"
#include "Modules/ModuleManager.h"
#include "Net/UnrealNetwork.h"
#include "Patching/NativeHookManager.h"
#include "Styling/CoreStyle.h"
#include "Subsystem/SubsystemActorManager.h"
#include "UI/FGGameUI.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectArray.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/TextBlock.h"
#include "UObject/UObjectHash.h"
#include <atomic>

DEFINE_LOG_CATEGORY(LogHypermachines);

namespace
{
// Tiers Mk.1 to Mk.6, as Hyperbelt's belts, then the Flux (Tier 6).
constexpr int32 Tiers = 6;
constexpr float TierRates[Tiers] = {2400.f, 10000.f, 30000.f, 60000.f, 90000.f, 120000.f};
// A tier's pipe rate (m³ a minute): Hyperpipes' default tiers, so one pipe of the tier feeds it. ponytail: Hyperpipes isn't read (no
// dependency), so a changed Hyperpipes session setting isn't followed; read its settings if players ask.
constexpr float PipeRates[Tiers] = {1200.f, 2400.f, 6000.f, 15000.f, 30000.f, 60000.f};
// A generator's tier is k times the vanilla building, power, fuel and water alike (no efficiency bonus), so Mk.6 Nuclear's 60,000 m³ of
// water fits a Mk.6 Hyperpipe.
constexpr float GeneratorScale[Tiers] = {10.f, 25.f, 50.f, 100.f, 175.f, 250.f};
constexpr float FluxMax = 240000.f, FluxMin = 1.f;
// Slot size for a Hypermachine's items: a few frames of a 240,000 a minute machine (133 items a frame at 30 Hz).
constexpr int32 BigSlot = 10000;
// Fluid slots count thousandths of a m³ (the game's are 50 m³, 50,000): 50 times that is 75 frames at 60,000 m³ a minute.
constexpr int32 BigFluidSlot = 50 * 50000;

// One row per machine. A plain manufacturer is a row here, a row in scripts/machines.py (its Blueprints and model) and its name in
// translations/*.po; nothing else.
enum class EMachine : uint8
{
    Extractor,      // solid: rated by belt
    FluidExtractor, // water or a fluid node: rated by pipe, in m³
    Manufacturer,
    FluidManufacturer, // the same, with pipe ports: only its text differs
    Generator,         // burns fuel (and water): rated by its fuel a minute
    Geothermal,        // no fuel: rated in MW
    Pressurizer,       // a resource well's core: runs the game's own extractors on its well as pumps of its tier, rated by pipe per extractor
    Collector,         // a manufacturer pinned to its one recipe, a fluid from nothing, built anywhere: rated by pipe, in m³
    Sink,              // the AWESOME Sink: rated by belt, the items it sinks a minute
    Storage,           // power storage: rated by the MWh it holds, and charges at up to as many MW
};
struct FMachine
{
    const TCHAR *Asset;  // Build_, Desc_ and Recipe_<Asset><Tier> (scripts/make-assets.py)
    const TCHAR *Folder; // the vanilla building's Buildable/Factory/<Folder>, with its Desc_<Folder> (or Desc_<Building>)
    EMachine Kind;
    float MW, Rate; // the vanilla building's draw, and its busiest input or output a minute (PowerFor); a generator's output and fuel a minute
    FText Name;
    float MaxMW = 0.f; // a variable-power machine: MW is the least its recipes draw on average, this the most (the build menu's range)
    TSubclassOf<UFGRecipe> Recipe = nullptr; // a collector's one recipe
    int32 FirstResearch = 0; // its tiers below this one unlock with this tier's research (nitrogen arrives with Tier 8, as Mk.2)
    const TCHAR *Building = nullptr; // the vanilla Build_ and Desc_ name when it isn't the folder's
};
TConstArrayView<FMachine> Machines()
{
    // Made on first use, once the game's text is up.
    static const FMachine Rows[] = {
        {TEXT("Hyperminer"), TEXT("MinerMk3"), EMachine::Extractor, 45.f, 240.f, NSLOCTEXT("Hypermachines", "Miner", "Hyperminer")},
        {TEXT("Hypersmelter"), TEXT("SmelterMk1"), EMachine::Manufacturer, 4.f, 30.f, NSLOCTEXT("Hypermachines", "Smelter", "Hypersmelter")},
        // Rates from a staple recipe's busiest port: Iron Plate's 30 ingots, Reinforced Iron Plate's 60 screws, Steel Ingot's 45 ore,
        // Computer's 40 plastic a minute.
        {TEXT("Hyperconstructor"), TEXT("ConstructorMk1"), EMachine::Manufacturer, 4.f, 30.f, NSLOCTEXT("Hypermachines", "Constructor", "Hyperconstructor")},
        {TEXT("Hyperassembler"), TEXT("AssemblerMk1"), EMachine::Manufacturer, 15.f, 60.f, NSLOCTEXT("Hypermachines", "Assembler", "Hyperassembler")},
        {TEXT("Hyperfoundry"), TEXT("FoundryMk1"), EMachine::Manufacturer, 16.f, 45.f, NSLOCTEXT("Hypermachines", "Foundry", "Hyperfoundry")},
        {TEXT("Hypermanufacturer"), TEXT("ManufacturerMk1"), EMachine::Manufacturer, 55.f, 40.f, NSLOCTEXT("Hypermachines", "Manufacturer", "Hypermanufacturer")},
        // 2 m³ a 1 s cycle: 120 m³ a minute (oil on a normal node).
        {TEXT("HyperWaterExtractor"), TEXT("WaterPump"), EMachine::FluidExtractor, 20.f, 120.f, NSLOCTEXT("Hypermachines", "WaterExtractor", "Hyper Water Extractor")},
        {TEXT("HyperOilExtractor"), TEXT("OilPump"), EMachine::FluidExtractor, 40.f, 120.f, NSLOCTEXT("Hypermachines", "OilExtractor", "Hyper Oil Extractor")},
        // Plastic's 30 m³ of oil, Packaged Water's 60 m³ of water (and 60 canisters), Nitric Acid's 120 m³ of nitrogen a minute.
        // ponytail: power follows the tier's belt rate even when a pipe is what holds the recipe back (Mk.1 pipes carry half a belt),
        // so a fluid-bound recipe pays as if it ran at the belt rate; follow the binding port if balance asks.
        {TEXT("Hyperrefinery"), TEXT("OilRefinery"), EMachine::FluidManufacturer, 30.f, 30.f, NSLOCTEXT("Hypermachines", "Refinery", "Hyperrefinery")},
        {TEXT("Hyperpackager"), TEXT("Packager"), EMachine::FluidManufacturer, 10.f, 60.f, NSLOCTEXT("Hypermachines", "Packager", "Hyperpackager")},
        {TEXT("Hyperblender"), TEXT("Blender"), EMachine::FluidManufacturer, 75.f, 120.f, NSLOCTEXT("Hypermachines", "Blender", "Hyperblender")},
        // Variable power: the game's draw follows a curve over each cycle, scaled per recipe. Ours draw a recipe's average steadily
        // (RecipeMW): Converter 250 MW on every recipe, Particle Accelerator 500 (Diamonds, Plutonium) or 1,000 (Dark Matter, Ficsonium,
        // Nuclear Pasta), Quantum Encoder 1,000. Rates from a staple recipe's busiest port: Ficsite Ingot's 24 iron ingots (and most
        // conversions), Diamonds' 20 coal, Superposition Oscillator's 25 m³ of Excited Photonic Matter a cycle; 240, 600 and 125 a minute.
        {TEXT("Hyperconverter"), TEXT("Converter"), EMachine::FluidManufacturer, 250.f, 240.f, NSLOCTEXT("Hypermachines", "Converter", "Hyperconverter"), 250.f},
        {TEXT("HyperParticleAccelerator"), TEXT("HadronCollider"), EMachine::FluidManufacturer, 500.f, 600.f,
         NSLOCTEXT("Hypermachines", "ParticleAccelerator", "Hyper Particle Accelerator"), 1000.f},
        {TEXT("HyperQuantumEncoder"), TEXT("QuantumEncoder"), EMachine::FluidManufacturer, 1000.f, 125.f, NSLOCTEXT("Hypermachines", "QuantumEncoder", "Hyper Quantum Encoder"),
         1000.f},
        // Generators: MW and fuel a minute on their first fuel (300 MJ coal, 750 MJ a m³ of Fuel, a 750,000 MJ uranium rod every 5 minutes).
        {TEXT("HyperCoalGenerator"), TEXT("GeneratorCoal"), EMachine::Generator, 75.f, 15.f, NSLOCTEXT("Hypermachines", "CoalGenerator", "Hyper Coal Generator")},
        {TEXT("HyperFuelGenerator"), TEXT("GeneratorFuel"), EMachine::Generator, 250.f, 20.f, NSLOCTEXT("Hypermachines", "FuelGenerator", "Hyper Fuel Generator")},
        {TEXT("HyperNuclearPowerPlant"), TEXT("GeneratorNuclear"), EMachine::Generator, 2500.f, .2f, NSLOCTEXT("Hypermachines", "NuclearPowerPlant", "Hyper Nuclear Power Plant")},
        // MW on average on a normal geyser, both figures: its Flux is typed in MW.
        {TEXT("HyperGeothermalGenerator"), TEXT("GeneratorGeoThermal"), EMachine::Geothermal, 200.f, 200.f, NSLOCTEXT("Hypermachines", "GeothermalGenerator", "Hyper Geothermal Generator")},
        // 1 m³ a 1 s cycle from each extractor on a normal satellite: 60 m³ a minute. ponytail: as vanilla, its draw ignores how many extractors
        // its well has (150 MW for a whole well); scale by the count if balance asks.
        {TEXT("HyperResourceWellPressurizer"), TEXT("FrackingSmasher"), EMachine::Pressurizer, 150.f, 60.f,
         NSLOCTEXT("Hypermachines", "ResourceWellPressurizer", "Hyper Resource Well Pressurizer")},
        // Collectors: water or nitrogen out of the air, anywhere, on the Packager (small, with a pipe out). Water costs what the Water
        // Extractor does (20 MW at 120 m³ a minute); nitrogen 7.5 times that, and from Mk.2's research. ponytail: power and research
        // are a first pass, balance once played.
        {TEXT("HyperWaterCollector"), TEXT("Packager"), EMachine::Collector, 20.f, 120.f, NSLOCTEXT("Hypermachines", "WaterCollector", "Hyper Water Collector"), 0.f,
         UHypermachinesWaterRecipe::StaticClass()},
        {TEXT("HyperNitrogenCollector"), TEXT("Packager"), EMachine::Collector, 150.f, 120.f, NSLOCTEXT("Hypermachines", "NitrogenCollector", "Hyper Nitrogen Collector"),
         0.f, UHypermachinesNitrogenRecipe::StaticClass(), 1},
        // The vanilla sink takes whatever its belt brings: 30 MW against a Mk.6 belt's 1,200 a minute, the most vanilla belts feed it (it
        // has no recipe to take a staple rate from, so this reference is a choice).
        {TEXT("HyperAwesomeSink"), TEXT("ResourceSink"), EMachine::Sink, 30.f, 1200.f, NSLOCTEXT("Hypermachines", "AwesomeSink", "Hyper AWESOME Sink")},
        // 100 MWh, charging at up to 100 MW (output uncapped): a tier is k times both (GeneratorScale), so every tier fills in an hour. It
        // draws none. Its assets are PowerStorage/Build_PowerStorageMk1.
        {TEXT("HyperPowerStorage"), TEXT("PowerStorage"), EMachine::Storage, 0.f, 100.f, NSLOCTEXT("Hypermachines", "PowerStorage", "Hyper Power Storage"), 0.f,
         nullptr, 0, TEXT("PowerStorageMk1")},
    };
    return Rows;
}

struct FKind
{
    const FMachine *Machine = nullptr;
    int32 Tier = 0; // Tiers for the Flux
    bool IsMiner() const { return Machine->Kind == EMachine::Extractor; }
    bool IsPump() const { return Machine->Kind == EMachine::FluidExtractor || Machine->Kind == EMachine::Pressurizer || Machine->Kind == EMachine::Collector; } // rated by pipe, in m³
    bool IsGenerator() const { return Machine->Kind == EMachine::Generator || Machine->Kind == EMachine::Geothermal; }
    bool IsStorage() const { return Machine->Kind == EMachine::Storage; }
    bool Draws() const { return !IsGenerator() && !IsStorage(); } // PowerFor gives at least 1 MW: keep anything that draws none out of it
    // A tier's rate and its Flux's most: belts' (items), for a pump pipes' (m³), for a generator k times its vanilla fuel (or MW), for
    // power storage k times its vanilla MWh.
    float RateOf(int32 OfTier) const;
    float Most() const;
    float TierRate() const { return RateOf(Tier); } // not for the Flux
};
TMap<const UClass *, FKind> Kinds; // filled at startup, read only after

// Power: the vanilla building's draw scaled by rate^0.6 (Mk3 miner 45 MW at 240/min, smelter 4 MW at 30/min), whole MW.
// Bigger machines cost less per item; a 240,000/min Flux miner draws 2,839 MW against 45 GW for the 1,000 Mk3s it replaces.
// ponytail: exponent is a first pass, balance once played.
constexpr float PowerExponent = .6f;
// MW: a variable-power machine's recipe's average (RecipeMW), else the row's.
float PowerFor(const FKind &Kind, float Rate, float MW = 0.f)
{
    return FMath::Max(1.f, float(FMath::RoundToInt((MW > 0.f ? MW : Kind.Machine->MW) * FMath::Pow(FMath::Max(Rate, 0.f) / Kind.Machine->Rate, PowerExponent))));
}
const FKind *KindOf(const UObject *Machine) { return Machine ? Kinds.Find(Machine->GetClass()) : nullptr; }
bool IsFlux(const UObject *Machine)
{
    const FKind *Kind = KindOf(Machine);
    return Kind && Kind->Tier == Tiers;
}
FText KindName(const FKind &Kind)
{
    return Kind.Tier == Tiers ? FText::Format(NSLOCTEXT("Hypermachines", "FluxName", "{0} Flux"), Kind.Machine->Name)
                              : FText::Format(NSLOCTEXT("Hypermachines", "TierName", "{0} Mk.{1}"), Kind.Machine->Name, FText::AsNumber(Kind.Tier + 1));
}

float FKind::RateOf(int32 OfTier) const { return IsGenerator() || IsStorage() ? GeneratorScale[OfTier] * Machine->Rate : (IsPump() ? PipeRates : TierRates)[OfTier]; }
float FKind::Most() const { return IsPump() || IsGenerator() || IsStorage() ? RateOf(Tiers - 1) : FluxMax; }
// A generator's MW at a rate: linear, as its fuel and water.
float GeneratorMW(const FKind &Kind, float Rate) { return Kind.Machine->MW * Rate / Kind.Machine->Rate; }

bool IsFluid(TSubclassOf<UFGItemDescriptor> Item)
{
    const EResourceForm Form = UFGItemDescriptor::GetForm(Item);
    return Form == EResourceForm::RF_LIQUID || Form == EResourceForm::RF_GAS;
}
// An amount in its own units: items, or m³ for a fluid (recipes and slots count a fluid in thousandths of a m³).
double Units(const FItemAmount &A) { return IsFluid(A.ItemClass) ? A.Amount / 1000.0 : A.Amount; }
// A tier's pipe rate; a Flux's pipes take its typed rate, up to Hyperpipes' most.
float PipeRateOf(const FKind &Kind, float Rate) { return Kind.Tier == Tiers ? FMath::Min(Rate, PipeRates[Tiers - 1]) : PipeRates[Kind.Tier]; }
// A tier's rate is its busiest input or output's: cycles a minute are the least, over ingredients and products, of a belt's (or for a
// fluid a pipe's) rate over the amount a cycle. So one belt or pipe of the tier always feeds it, whatever the recipe.
float CyclesPerMinute(const TArray<FItemAmount> &In, const TArray<FItemAmount> &Out, float BeltRate, float PipeRate)
{
    double Cycles = MAX_dbl;
    for (const TArray<FItemAmount> *Side : {&In, &Out})
        for (const FItemAmount &A : *Side)
            if (A.Amount > 0)
                Cycles = FMath::Min(Cycles, (IsFluid(A.ItemClass) ? PipeRate : BeltRate) / Units(A));
    return Cycles == MAX_dbl ? 0.f : float(Cycles);
}

AHypermachinesSubsystem *Store(const UObject *Context)
{
    UWorld *World = Context ? Context->GetWorld() : nullptr;
    USubsystemActorManager *Manager = World ? World->GetSubsystem<USubsystemActorManager>() : nullptr;
    return Manager ? Manager->GetSubsystemActor<AHypermachinesSubsystem>() : nullptr;
}
// What a new Flux of a machine starts at: the last rate its builder gave a Flux of that machine (rates are in its own units: items, m³,
// rods, MW), else its Mk.1's.
float StartRate(const AHypermachinesSubsystem *Subsystem, const FKind &Kind, const FPlayerInfoHandle &Player = FPlayerInfoHandle())
{
    const float Last = Subsystem ? Subsystem->LastRate(Kind.Machine->Asset, Player) : 0.f;
    return FMath::Min(Last > 0.f ? Last : Kind.RateOf(0), Kind.Most());
}
float ClampRate(const FKind &Kind, float PerMinute) { return FMath::Clamp(FMath::RoundToFloat(PerMinute), FluxMin, Kind.Most()); }
// The handle the game marks what a player builds with (AFGBuildable::BuiltBy).
FPlayerInfoHandle HandleOf(const APlayerController *Player)
{
    const auto *Character = Player ? Cast<AFGCharacterPlayer>(Player->GetPawn()) : nullptr;
    return Character ? Character->GetPlayerInfoHandle() : FPlayerInfoHandle();
}

// Somersloops go in Mk.1 to Mk.4 of the machines that take them in the game (not the Packager, so not the collectors built on it). Doubled,
// a Mk.4 makes 120,000 a minute, a Mk.6 belt's most; a Mk.6 would make 240,000, which no tier's belt carries.
constexpr int32 SloopTiers = 4;
bool TakesSloops(const FKind &Kind, const AFGBuildableFactory *Machine)
{
    return Kind.Tier < SloopTiers && Machine->IsA<AFGBuildableManufacturer>() && Machine->GetClass()->GetDefaultObject<AFGBuildableFactory>()->CanChangeProductionBoost();
}

// A smelter's batch: its recipe's amounts. Never changed once made: a new recipe gets a new batch, and a factory worker still
// holding the old one keeps it alive. The batch's progress is the machine's own (saved, and shown in its window).
// Carry: the part of an item each product is owed, as a boost need not come out whole (1.25 times 1). Only its machine's tick touches it.
struct FBatch
{
    TSubclassOf<UFGRecipe> Recipe;
    TArray<FItemAmount> In, Out;
    mutable TArray<double> Carry;
    bool bCollector = false; // its empty is optional (CollectorCycles)
};
using FBatchRef = TSharedPtr<const FBatch, ESPMode::ThreadSafe>;
// Per smelter. Production ticks read this on the game's factory workers; the subsystem adds and drops entries on the game
// thread, so the map is behind a lock.
FRWLock BatchLock;
TMap<const AFGBuildableFactory *, FBatchRef> Batches;
FBatchRef BatchOf(const AFGBuildableFactory *Machine)
{
    // Every vanilla manufacturer comes through here three times a factory step: no lock for them.
    if (!KindOf(Machine))
        return nullptr;
    FBatchRef Found;
    {
        FReadScopeLock Lock(BatchLock);
        if (const FBatchRef *Entry = Batches.Find(Machine))
            Found = *Entry;
    }
    return Found && static_cast<const AFGBuildableManufacturer *>(Machine)->GetCurrentRecipe() == Found->Recipe ? Found : nullptr;
}

// A Hyper Sink's budget: the items it may still take, in millionths, which its rate refills every frame (ConfigureSink) and its collect
// spends, on the game's factory workers or in Hyperbelt's fast pass. The map is behind a lock, as Batches; the budget itself is atomic, so
// a collect takes only a read lock.
struct FSinkBudget
{
    static constexpr int64 One = 1000000;
    std::atomic<int64> Left{0};
    std::atomic<bool> bSank{false}; // took an item since the last frame
    float Idle = 0.f;               // seconds since it last took one; game thread
#if HYPERMACHINES_SELFTEST
    std::atomic<int64> Items{0}, Points{0}; // what it sank, for the self-test
#endif
};
using FSinkBudgetRef = TSharedPtr<FSinkBudget, ESPMode::ThreadSafe>;
FRWLock SinkLock;
TMap<const AFGBuildableFactory *, FSinkBudgetRef> SinkBudgets;
FSinkBudgetRef BudgetOf(const AFGBuildableFactory *Sink)
{
    FReadScopeLock Lock(SinkLock);
    const FSinkBudgetRef *Found = SinkBudgets.Find(Sink);
    return Found ? *Found : nullptr;
}
#if HYPERMACHINES_SELFTEST
void CountSunk(FSinkBudget &Budget, AFGResourceSinkSubsystem *Points, TSubclassOf<UFGItemDescriptor> Item)
{
    ++Budget.Items;
    Budget.Points += Points->GetResourceSinkPointsForItem(Item);
}
#else
void CountSunk(FSinkBudget &, AFGResourceSinkSubsystem *, TSubclassOf<UFGItemDescriptor>) {}
#endif

#if HYPERMACHINES_SELFTEST
std::atomic<int64> MinerSlices{0}; // miner ticks taken over
void CountMinerSlice() { ++MinerSlices; }
#else
void CountMinerSlice() {}
#endif

int32 AtIndex(UFGInventoryComponent *Inventory, int32 Index)
{
    FInventoryStack Stack;
    return Inventory->GetStackFromIndex(Index, Stack) ? Stack.NumItems : 0;
}

// Takes Type off a belt into a slot, an item at a time, while the slot has room: a machine's own collect stops at a stack.
void Grab(UFGFactoryConnectionComponent *Port, UFGInventoryComponent *Into, int32 Slot, TSubclassOf<UFGItemDescriptor> Type)
{
    FInventoryItem Item;
    float Offset = 0.f;
    for (int32 Room = Into->GetSlotSize(Slot, Type) - AtIndex(Into, Slot); Room > 0 && Port->Factory_GrabOutput(Item, Offset, Type); --Room)
        Into->AddStackToIndex(Slot, FInventoryStack(1, Type), true);
}

// A collector's cycles, up to Want: each fills a package (Out[1]) from an empty (In[0]) while there are empties and room for packages,
// else sends its fluid (Out[0]) to the pipe while that slot has room. Packed: how many of them were packages.
int64 CollectorCycles(AFGBuildableManufacturer *M, const FBatch &B, int64 Want, int64 &Packed)
{
    UFGInventoryComponent *In = M->GetInputInventory(), *Out = M->GetOutputInventory();
    Packed = 0;
    if (!In || !Out || Out->GetSizeLinear() < 2 || B.In.Num() != 1 || B.Out.Num() != 2)
        return 0;
    const int64 Packs = FMath::Min<int64>(In->GetNumItems(B.In[0].ItemClass), Out->GetSlotSize(1, B.Out[1].ItemClass) - AtIndex(Out, 1));
    const int64 Fluid = (Out->GetSlotSize(0, B.Out[0].ItemClass) - AtIndex(Out, 0)) / FMath::Max(1, B.Out[0].Amount);
    const int64 N = FMath::Clamp<int64>(FMath::Max(Packs, Fluid), 0, Want);
    Packed = FMath::Clamp<int64>(Packs, 0, N);
    return N;
}

int64 CyclesPossible(AFGBuildableManufacturer *M, const FBatch &B, int64 Want)
{
    if (int64 Packed; B.bCollector)
        return CollectorCycles(M, B, Want, Packed);
    UFGInventoryComponent *In = M->GetInputInventory(), *Out = M->GetOutputInventory();
    // A recipe with no ingredients (the Converter's Excited Photonic Matter) is held back by its room only.
    if (!In || !Out || Out->GetSizeLinear() < B.Out.Num())
        return 0;
    for (const FItemAmount &A : B.In)
        Want = FMath::Min<int64>(Want, In->GetNumItems(A.ItemClass) / FMath::Max(1, A.Amount));
    for (int32 I = 0; I < B.Out.Num(); ++I)
        Want = FMath::Min<int64>(Want, FMath::FloorToInt64((Out->GetSlotSize(I, B.Out[I].ItemClass) - AtIndex(Out, I)) / (FMath::Max(1, B.Out[I].Amount) * double(M->GetCurrentProductionBoost()))));
    return FMath::Max<int64>(Want, 0);
}

void GrowSlots(UFGInventoryComponent *Inventory)
{
    // Told apart by size, as a slot may be empty: an item slot holds a stack (at most 500), a fluid slot thousandths of a m³ (50,000).
    // Never shrinks one, and runs every frame. ponytail: a fluid slot of 10 m³ or less would pass for items; read the slot's
    // allowed item if a machine ever has one.
    for (int32 J = 0; Inventory && J < Inventory->GetSizeLinear(); ++J)
    {
        const int32 Size = Inventory->GetSlotSize(J, nullptr), Want = Size <= BigSlot ? BigSlot : BigFluidSlot;
        if (Size < Want)
            Inventory->AddArbitrarySlotSize(J, Want);
    }
}

// Set a float only when it moved, so clients and the factory tick see few writes.
bool Update(float &Field, float Value)
{
    if (FMath::IsNearlyEqual(Field, Value, FMath::Abs(Value) * 1e-4f))
        return false;
    Field = Value;
    return true;
}

// The Flux rate on the clipboard, with the settings object the game made for that copy and the machine it came from (a rate means
// nothing to another machine: generators share their clipboard settings).
TWeakObjectPtr<UFGFactoryClipboardSettings> CopiedSettings;
float CopiedRate = 0.f;
const FMachine *CopiedMachine = nullptr;

bool bInFactoryTick = false; // game thread: inside the game's own factory tick (AFGBuildableSubsystem::TickFactoryActors)
bool bBypassUse = false; // the rate box's "Machine menu" button opens the vanilla window through the use hook
FUseState LastUse;

template <typename Interface = IFGUseableInterface, typename T> T *Real(T *Received)
{
    // Hooks on an interface's methods land on its stub, before `this` moves back from the interface part to the object (as
    // Hyperbelt).
    const int32 Index = GUObjectArray.ObjectToIndex(Received);
    const FUObjectItem *Item = Index >= 0 ? GUObjectArray.IndexToObject(Index) : nullptr;
    if (Item && Item->GetObject() == Received)
        return Received;
    static const PTRINT Offset = [] {
        const AFGBuildable *Sample = GetDefault<AFGBuildableManufacturer>();
        return PTRINT(static_cast<const Interface *>(Sample)) - PTRINT(Sample);
    }();
    return reinterpret_cast<T *>(PTRINT(Received) - Offset);
}
} // namespace

// Friend of the factory classes (Config/AccessTransformers.ini): rates go through their protected fields.
class FHypermachinesHooks
{
  public:
    /** The rate a Flux itself holds, 0 for none: what a blueprint keeps, as it has only what its buildings save, not our records. It sits
     * below 0 in the least time a machine goes on producing (marked as saved in SetUp): the game only checks whether that has passed, so
     * it does nothing there, and no other building has one below 0. Blueprint files are shared between players, so it is held to what the
     * rate box allows. */
    static float OwnRate(const AFGBuildableFactory *Flux, const FKind &Kind)
    {
        const float Rate = -Flux->mMinimumProducingTime;
        return FMath::IsFinite(Rate) && Rate > 0.f ? ClampRate(Kind, Rate) : 0.f;
    }

    /** A machine's new figure to the grid. The game's call asks for the producing draw whether or not the machine is producing: an idle one
     * takes only its new most, and goes on asking for its idle draw. */
    static void UpdateDraw(AFGBuildableFactory *Machine)
    {
        if (Machine->IsProducing())
            Machine->RecalculateProducingPowerConsumption();
        else
            Machine->GetPowerInfo()->SetMaximumTargetConsumption(Machine->GetProducingPowerConsumption());
    }

    /** Game thread, every frame, on server and clients (whose machine windows show the rate). */
    static void Configure(AFGBuildableFactory *Machine, const FKind &Kind, float Rate)
    {
        // The game keeps a stopped machine stopped for a while, and a started one going; a machine faster than its belts stops
        // and starts every frame and would spend that time idle. A Flux's holds its rate as well (OwnRate).
        Machine->mMinimumProducingTime = Kind.Tier == Tiers ? -Rate : 0.f;
        Machine->mMinimumStoppedTime = 0.f;
        // No clock (CoverShardSlots covers the shard slots), and Somersloops only where TakesSloops: a tier runs at its rate, the Flux at the
        // typed one. Shards or sloops already in a machine stay in its slots and come back when it is dismantled.
        Machine->mCanChangePotential = false;
        Machine->mCanChangeProductionBoost = TakesSloops(Kind, Machine);
        if (Machine->HasAuthority())
        {
            if (Machine->GetPendingPotential() != 1.f)
                Machine->SetPendingPotential(1.f);
            if (!Machine->mCanChangeProductionBoost && Machine->GetPendingProductionBoost() != Machine->GetMinProductionBoost())
                Machine->SetPendingProductionBoost(Machine->GetMinProductionBoost());
        }
        // Not saved or replicated: clients work it out from the same rate. A Flux follows its typed rate. Generators and storage draw none.
        if (Kind.Draws() && Update(Machine->mPowerConsumption, PowerFor(Kind, Rate, RecipeMW(Machine))) && Machine->GetPowerInfo())
            UpdateDraw(Machine);
        // The game passes a Somersloop's extra draw on to the grid only when a machine starts, and a batch machine rarely stops.
        if (Machine->mCanChangeProductionBoost && Machine->IsProducing() && Machine->GetPowerInfo() &&
            !FMath::IsNearlyEqual(Machine->GetPowerInfo()->GetTargetConsumption(), Machine->GetProducingPowerConsumption(), Machine->GetProducingPowerConsumption() * 1e-3f))
            Machine->RecalculateProducingPowerConsumption();
        // A variable-power machine draws that steadily (the hook on GetProducingPowerConsumptionBase): its cycles are far shorter than a
        // frame, so the game's curve would only flicker. Its window's range and the grid's most are the same figure; the game sets them
        // to the curve's again on a recipe change.
        if (auto *V = Cast<AFGBuildableManufacturerVariablePower>(Machine))
        {
            // With the Somersloops' extra, as the game's own limits; its window adds the save's power multiplier.
            V->mMinPowerConsumption = V->mMaxPowerConsumption =
                AFGBuildableFactory::CalcProductionBoostPowerConsumption(V->mPowerConsumption, V->GetCurrentProductionBoost(), V->mProductionBoostPowerConsumptionExponent);
            if (V->GetPowerInfo() && V->GetPowerInfo()->GetMaximumTargetConsumption() != V->GetProducingPowerConsumption())
                UpdateDraw(V);
        }
        WidenPorts(Machine);
        switch (Kind.Machine->Kind)
        {
        case EMachine::Extractor:
        case EMachine::FluidExtractor:
            ConfigureMiner(Cast<AFGBuildableResourceExtractor>(Machine), Kind, Rate);
            break;
        case EMachine::Manufacturer:
        case EMachine::FluidManufacturer:
            ConfigureManufacturer(Cast<AFGBuildableManufacturer>(Machine), Kind, Rate);
            break;
        case EMachine::Generator:
            ConfigureGenerator(Cast<AFGBuildableGeneratorFuel>(Machine), Kind, Rate);
            break;
        case EMachine::Geothermal:
            ConfigureGeothermal(Cast<AFGBuildableGeneratorGeoThermal>(Machine), Kind, Rate);
            break;
        case EMachine::Pressurizer:
            ConfigureWell(Cast<AFGBuildableFrackingActivator>(Machine), Kind, Rate);
            break;
        case EMachine::Collector:
            if (auto *M = Cast<AFGBuildableManufacturer>(Machine))
            {
                // Its one recipe, whatever was pasted or Blueprinted onto it (paste brings ours too: the clipboard hook).
                if (M->HasAuthority() && M->GetCurrentRecipe() != Kind.Machine->Recipe)
                {
                    M->SetRecipe(Kind.Machine->Recipe);
                    static bool bTold = false; // Configure runs every frame: once is enough, the game's LogFactory warnings say why
                    if (M->GetCurrentRecipe() != Kind.Machine->Recipe && !bTold)
                    {
                        bTold = true;
                        UE_LOG(LogHypermachines, Error, TEXT("%s refused its recipe %s"), *M->GetName(), *Kind.Machine->Recipe->GetName());
                    }
                }
                ConfigureManufacturer(M, Kind, Rate);
            }
            break;
        case EMachine::Sink:
            ConfigureSink(Cast<AFGBuildableResourceSink>(Machine), Rate);
            break;
        case EMachine::Storage:
            ConfigureStorage(Cast<AFGBuildablePowerStorage>(Machine), Rate);
            break;
        }
    }

    /** A Hyper Sink takes up to its rate. Its budget holds up to a second's items (at least one): after a slow frame Hyperbelt delivers
     * its carried-over time as well (up to half a second) all in that frame, and a smaller budget would drop it. Server. */
    static void ConfigureSink(AFGBuildableResourceSink *S, float Rate)
    {
        if (!S || !S->HasAuthority())
            return;
        FSinkBudgetRef Budget = BudgetOf(S);
        if (!Budget)
        {
            Budget = MakeShared<FSinkBudget, ESPMode::ThreadSafe>();
            FWriteScopeLock Lock(SinkLock);
            SinkBudgets.Add(S, Budget);
        }
        const double Dt = S->GetWorld()->GetDeltaSeconds(), PerSecond = Rate / 60.0;
        const int64 Most = int64(FMath::Max(1.0, PerSecond) * FSinkBudget::One), Add = int64(PerSecond * Dt * FSinkBudget::One);
        int64 Had = Budget->Left.load();
        while (!Budget->Left.compare_exchange_weak(Had, FMath::Min(Had + Add, Most)))
        {
        }
        // The game counts a sink's "producing" (its draw and effects, until 3 s after the last item) down only in the sink's own tick, which
        // stops out of significance: on a listen server a Hyper Sink away from the host would go on drawing up to 721 MW after its belt
        // stopped. So it also ends here, once no item came for as long.
        Budget->Idle = Budget->bSank.exchange(false) ? 0.f : Budget->Idle + float(Dt);
        if (Budget->Idle > S->mProcessingTime)
            S->mProducingTimer = 0.f;
    }

    /** A Hyper Sink's collect: the game's own loop (its body, read from the binary), each item spending one from the sink's budget. Called
     * by the game's factory tick on its workers and by Hyperbelt's fast pass on the game thread, never both at once. */
    static void CollectSink(AFGBuildableResourceSink *S)
    {
        S->AFGBuildableFactory::Factory_CollectInput_Implementation();
        // The game's factory tick collects only from a sink that is on and powered; Hyperbelt's fast pass calls this directly.
        if (S->IsProductionPaused() || (S->GetProducingPowerConsumption() > 0.f && !S->Factory_HasPower()))
            return;
        const FSinkBudgetRef Budget = BudgetOf(S);
        AFGResourceSinkSubsystem *Points = S->mResourceSinkSubsystem.Get();
        if (!Budget || !Points)
            return;
        TArray<FInventoryItem> Items;
        for (UFGFactoryConnectionComponent *Input : S->mFactoryInputConnections)
        {
            Items.Reset();
            if (!Input || !Input->IsConnected() || !Input->Factory_PeekOutput(Items))
                continue;
            for (const FInventoryItem &Peeked : Items)
            {
                // Points before the grab, as the game does: a refused item stays on its belt. A refused item ends the whole call, as in
                // the game, and so does a spent budget.
                const TSubclassOf<UFGItemDescriptor> Type = Peeked.GetItemClass();
                if (Budget->Left.load() < FSinkBudget::One || !Points->AddPoints_ThreadSafe(Type))
                    return;
                FInventoryItem Item = Peeked;
                float Offset = 0.f;
                Input->Factory_GrabOutput(Item, Offset);
                Budget->Left -= FSinkBudget::One;
                Budget->bSank = true;
                CountSunk(*Budget, Points, Type);
                S->mProducingTimer = S->mProcessingTime;
            }
        }
    }

    /** Power storage holds the MWh of its tier (or its Flux's typed figure) and charges at up to as many MW. The circuit works only on
     * the battery info BeginPlay made from the actor's figures (on the server), which nothing updates after, so both are set; neither is
     * saved or replicated, so clients work the actor's out too (the window's MWh and percentage read them). A store over a smaller figure
     * (a Flux typed down) is lost. Every frame, server and clients. */
    static void ConfigureStorage(AFGBuildablePowerStorage *B, float MWh)
    {
        if (!B)
            return;
        B->mPowerStoreCapacity = B->mPowerInputCapacity = MWh;
        if (B->HasAuthority())
        {
            // The game copies the battery info's store to the actor's (the saved one) only while it is on a circuit: clamp both.
            B->mPowerStore = FMath::Min(B->mPowerStore, MWh);
            UFGPowerInfoComponent *Info = B->GetPowerInfo();
            if (UFGBatteryInfo *Battery = Info ? Info->GetBatteryInfo() : nullptr)
            {
                Battery->mPowerStoreCapacity = Battery->mPowerInputCapacity = MWh;
                Battery->mPowerStore = FMath::Min(Battery->mPowerStore, MWh);
            }
        }
        ShowCopies(B);
    }

    // What each Hyper battery's other batteries last showed (game thread).
    static inline TMap<const AFGBuildableFactory *, FFactoryCustomizationData> Shown;
    /** A cluster's other batteries are colour proxies of the game's mesh on our Build_ (make-assets.py). The game writes the display's
     * status and charge into the building's customization data and hands it to its own mesh only, in more than one place
     * (UpdateExtraCustomizationData, and inline when the building gains significance); so whenever that data changes, paint included,
     * the others get it too. Not on a dedicated server, which draws nothing. */
    static void ShowCopies(AFGBuildablePowerStorage *B)
    {
        const FFactoryCustomizationData &Now = B->GetCustomizationData_Native();
        if (B->GetNetMode() == NM_DedicatedServer || !Now.IsInitialized())
            return;
        if (const FFactoryCustomizationData *Last = Shown.Find(B); Last && *Last == Now && Last->Data == Now.Data && Last->ExtraData == Now.ExtraData)
            return;
        TInlineComponentArray<UFGColoredInstanceMeshProxy *> Meshes(B);
        for (UFGColoredInstanceMeshProxy *Mesh : Meshes)
            if (Mesh != B->mMeshMesh)
                Mesh->SetCustomizationData(Now);
        Shown.Add(B, Now);
    }

    /** A tier's class default holds its figures, so BeginPlay makes the battery info with them and cuts a loaded store to them, not to
     * vanilla's 100 MWh. The Flux's holds its most, so no saved Flux loses charge; Configure then sets each one's typed figure. Before any
     * world loads. */
    static void SetStorageDefaults(UClass *Buildable, const FKind &Kind)
    {
        if (auto *B = Cast<AFGBuildablePowerStorage>(Buildable->GetDefaultObject()))
            B->mPowerStoreCapacity = B->mPowerInputCapacity = Kind.Tier == Tiers ? Kind.Most() : Kind.TierRate();
    }

    // A Hyper battery's store in double, keyed by its battery info, and the float last written from it. Game thread.
    struct FHeldStore
    {
        double MWh;
        float Written;
    };
    static inline TMap<TWeakObjectPtr<UFGBatteryInfo>, FHeldStore> HeldStores;
    // The circuit group's batteries during one battery step: their own charge cap, and whether they are ours.
    struct FGroupBattery
    {
        UFGBatteryInfo *Info;
        float Cap;
        float Store; // the game's float store before its step
        bool bOurs;
        bool bActive;
    };
    static inline TArray<FGroupBattery> GroupBatteries;

    /** Before the game's battery step on a circuit group (game thread, every frame): false, and nothing done, unless the group has a
     * Hyper battery. The game charges each active battery that isn't full an equal share, capped at the charge cap of the first such
     * battery it finds (in its circuits' order, not build order), so a vanilla battery found first would hold a Mk.6 to 100 MW, 250 hours
     * to fill. Every battery's cap goes up to the highest among those charging, for the call. A Hyper battery's double store is taken
     * from its float again when something else moved that (a load, a Flux typed down). */
    static bool BeforeBatteries(UFGPowerCircuitGroup *Group)
    {
        GroupBatteries.Reset();
        if (!Group->mHasBatteries) // set by the game's pre-tick just before, from its active batteries
            return false;
        bool bOurs = false;
        float Most = 0.f;
        for (UFGPowerCircuit *Circuit : Group->mCircuits)
        {
            if (!Circuit)
                continue;
            for (UFGPowerInfoComponent *Info : Circuit->mPowerInfos)
                if (UFGBatteryInfo *Battery = Info ? Info->GetBatteryInfo() : nullptr)
                {
                    const bool bHyper = KindOf(Info->GetOwner()) != nullptr;
                    GroupBatteries.Add({Battery, Battery->mPowerInputCapacity, Battery->mPowerStore, bHyper, Battery->mIsActive});
                    bOurs |= bHyper;
                    if (Battery->mIsActive && Battery->mPowerStore < Battery->mPowerStoreCapacity)
                        Most = FMath::Max(Most, Battery->mPowerInputCapacity);
                }
        }
        if (!bOurs)
        {
            GroupBatteries.Reset();
            return false;
        }
        for (const FGroupBattery &B : GroupBatteries)
        {
            B.Info->mPowerInputCapacity = FMath::Max(B.Cap, Most);
            const float Store = B.Info->mPowerStore;
            if (const FHeldStore *H = B.bOurs ? HeldStores.Find(TWeakObjectPtr<UFGBatteryInfo>(B.Info)) : nullptr; B.bOurs && (!H || H->Written != Store))
                HeldStores.Add(TWeakObjectPtr<UFGBatteryInfo>(B.Info), {Store, Store});
        }
        return true;
    }
    /** After it: the caps back, and each Hyper battery's store kept in double. The game adds a step's energy (MW × dt / 3600) to a float
     * store, and a step under half a float step of the store is lost either way: a full Mk.6 gives up to 105 MW for nothing at 30 Hz, and a
     * half-full one ignores a surplus under 53 MW. Charging, the MW the game gave each battery this step is exact; the double adds it up.
     * Discharging (Net < 0), the game takes the same fraction of every active battery's store, need / total held (research/power-storage.md
     * section 2); that is done here again in double, from the stores before the step, so it doesn't rest on the float's rounding or on
     * how the game reports a discharge in mPowerInput. */
    static void AfterBatteries(float Dt, float Net, bool bFuse)
    {
        double Fraction = 0.0;
        if (!bFuse && Net < 0.f)
        {
            double Total = 0.0;
            for (const FGroupBattery &B : GroupBatteries)
                if (B.bActive)
                {
                    const FHeldStore *H = B.bOurs ? HeldStores.Find(TWeakObjectPtr<UFGBatteryInfo>(B.Info)) : nullptr;
                    Total += H ? H->MWh : double(B.Store);
                }
            if (Total > 0.0)
                Fraction = FMath::Min(-double(Net) * Dt / 3600.0 / Total, 1.0);
        }
        for (const FGroupBattery &B : GroupBatteries)
        {
            B.Info->mPowerInputCapacity = B.Cap;
            FHeldStore *H = B.bOurs ? HeldStores.Find(TWeakObjectPtr<UFGBatteryInfo>(B.Info)) : nullptr;
            if (!H)
                continue;
            if (!bFuse && B.bActive) // else the game moved nothing
                H->MWh += Net < 0.f ? -H->MWh * Fraction : double(FMath::Max(B.Info->mPowerInput, 0.f)) * Dt / 3600.0;
            // Emptied by the game (the grid's deficit took all it held): empty here too, not what rounding left over.
            H->MWh = B.Info->mPowerStore <= 0.f ? 0.0 : FMath::Clamp(H->MWh, 0.0, double(B.Info->mPowerStoreCapacity));
            H->Written = B.Info->mPowerStore = float(H->MWh);
        }
        GroupBatteries.Reset();
    }

    /** A pipe port is a fluid box of its own in the pipe network, flowing at most FFluidBox::DEFAULT_FLOW_LIMIT (600 m³ a minute). Ours
     * flow a Mk.6 Hyperpipe's, in a 100 m³ box as the Hyperpump's: a box passes about 1,000 m³ a minute per m³ at 30 Hz, and one much
     * bigger never fills at Mk.1 rates and starves the pipe (Hyperpipes' research/feasibility.md). ponytail: every port at the most,
     * whatever the tier: the machine's own rate is what bounds it. */
    static void WidenPorts(AActor *Machine)
    {
        TInlineComponentArray<UFGPipeConnectionFactory *> Ports(Machine);
        for (UFGPipeConnectionFactory *Port : Ports)
            if (FFluidBox *Box = Port->GetFluidBox())
            {
                Box->FlowLimit = PipeRates[Tiers - 1] / 60.f;
                Box->MaxContent = FMath::Max(Box->MaxContent, 100.f);
            }
    }

    // Resource Well Extractors a Hyper pressurizer ran this frame (game thread).
    static inline TSet<TWeakObjectPtr<AFGBuildableFrackingExtractor>> Boosted;

    /** A Hyper Resource Well Pressurizer runs the game's own Resource Well Extractors on its well as Hyper pumps of its tier: each pumps
     * the tier's pipe rate from a normal satellite (half impure, double pure), a Flux's its typed rate on any. The game's extractor tick
     * runs every cycle due as a pump's does; only the extractors' numbers, slot and port change. They stay vanilla buildings, so one
     * goes back (Unboost) once no Hyper pressurizer runs its well. */
    static void ConfigureWell(AFGBuildableFrackingActivator *A, const FKind &Kind, float Rate)
    {
        auto *Core = A ? Cast<AFGResourceNodeFrackingCore>(A->GetExtractableResource().GetObject()) : nullptr;
        if (!Core)
            return;
        for (const TWeakObjectPtr<AFGResourceNodeFrackingSatellite> &Node : Core->Native_GetSatellites())
            if (AFGBuildableFrackingExtractor *X = Node.IsValid() ? Node->GetExtractor().Get() : nullptr)
            {
                X->mMinimumProducingTime = X->mMinimumStoppedTime = 0.f;
                WidenPorts(X);
                ConfigureMiner(X, Kind, Rate);
                Boosted.Add(X);
            }
    }
    /** An extractor whose well has no Hyper pressurizer any more: the game's numbers, slot (its grown size is saved) and port flow
     * again. ponytail: its port's box keeps the 100 m³ WidenPorts gave it until a reload (not saved); the flow limit is what caps. */
    static void Unboost(AFGBuildableResourceExtractor *X)
    {
        // The game's fluid slot is its building's scaled fluid stack (50 m³).
        if (UFGInventoryComponent *Out = X->GetOutputInventory(); Out && X->GetScaledFluidStackSize() > 0)
            Out->AddArbitrarySlotSize(0, X->GetScaledFluidStackSize());
        TInlineComponentArray<UFGPipeConnectionFactory *> Ports(X);
        for (UFGPipeConnectionFactory *Port : Ports)
            if (FFluidBox *Box = Port->GetFluidBox())
                Box->FlowLimit = FFluidBox::DEFAULT_FLOW_LIMIT;
        const auto *Vanilla = GetDefault<AFGBuildableResourceExtractor>(X->GetClass());
        X->mItemsPerCycle = Vanilla->mItemsPerCycle;
        X->mExtractCycleTime = Vanilla->mExtractCycleTime;
        X->mMinimumProducingTime = Vanilla->mMinimumProducingTime;
        X->mMinimumStoppedTime = Vanilla->mMinimumStoppedTime;
        X->CalculateProductionCycleTime();
    }
    /** The Hyper pressurizer on the well of a Resource Well Extractor, if any. Any thread (the push hook's). */
    static const FKind *WellOf(const UObject *Object)
    {
        const auto *X = Cast<AFGBuildableFrackingExtractor>(Object);
        auto *Node = X ? Cast<AFGResourceNodeFrackingSatellite>(X->GetExtractableResource().GetObject()) : nullptr;
        AFGResourceNodeFrackingCore *Core = Node ? Node->GetCore().Get() : nullptr;
        return Core ? KindOf(Core->GetActivator().Get()) : nullptr;
    }

    /** A variable-power machine's draw on its recipe, averaged over a cycle: the recipe's constant plus its factor times the mean of the
     * building's curve (all three curves average 0.5). 0 for any other machine, or with no recipe. Game thread. */
    static float RecipeMW(const AFGBuildableFactory *Machine)
    {
        const auto *V = Cast<AFGBuildableManufacturerVariablePower>(Machine);
        const UFGRecipe *Recipe = V && V->GetCurrentRecipe() ? GetDefault<UFGRecipe>(V->GetCurrentRecipe()) : nullptr;
        const UCurveFloat *Curve = Recipe ? V->mPowerConsumptionCurve.Get() : nullptr;
        if (!Curve)
            return 0.f;
        static TMap<const UCurveFloat *, float> Means;
        const float *Mean = Means.Find(Curve);
        if (!Mean)
        {
            double Sum = 0;
            constexpr int32 Samples = 1000;
            for (int32 I = 0; I < Samples; ++I)
                Sum += Curve->GetFloatValue((I + .5f) / Samples);
            Mean = &Means.Add(Curve, float(Sum / Samples));
        }
        return Recipe->GetPowerConsumptionConstant() + Recipe->GetPowerConsumptionFactor() * *Mean;
    }

    static void ConfigureGenerator(AFGBuildableGeneratorFuel *G, const FKind &Kind, float Rate)
    {
        if (!G)
            return;
        // The game burns MW × dt of fuel energy a step, loading as many pieces as that takes, and water in step with the MW: k times the
        // MW is k times both. It gives the grid its figure only when it starts, so a Flux's new rate goes to the grid here.
        const float MW = GeneratorMW(Kind, Rate);
        if (Update(G->mPowerProduction, MW) && G->HasAuthority() && G->IsProducing() && G->GetPowerInfo())
            G->GetPowerInfo()->SetDynamicProductionCapacity(MW * G->GetCurrentPotential());
        // Its fuel slot (fluid or not) and its water slot by what they hold: an empty slot's size says nothing of its form. A solid fuel
        // slot holds 20 s of its first fuel at its rate, at least the biggest stack of its fuels (vanilla holds one), so its belts
        // can't pull hours of rods into one plant; fluid slots 50 times the game's.
        UFGInventoryComponent *Fuel = G->GetFuelInventory();
        const auto Size = [Fuel](int32 Slot, int32 Want) {
            if (Fuel && Fuel->IsValidIndex(Slot) && Fuel->GetSlotSize(Slot, nullptr) != Want)
                Fuel->AddArbitrarySlotSize(Slot, Want);
        };
        Size(G->mFuelInventoryIndex, G->mUsesFluidsAsFuel ? BigFluidSlot : FMath::Max(FuelStack(G), FMath::CeilToInt(Rate / 3.f)));
        if (G->mRequiresSupplementalResource)
            Size(G->mSupplementalInventoryIndex, BigFluidSlot);
        if (auto *Nuclear = Cast<AFGBuildableGeneratorNuclear>(G))
            GrowSlots(Nuclear->GetWasteInventory());
    }

    /** The biggest stack of a fuel generator's fuels. Game thread. */
    static int32 FuelStack(const AFGBuildableGeneratorFuel *G)
    {
        static TMap<const UClass *, int32> Stacks;
        if (const int32 *Found = Stacks.Find(G->GetClass()))
            return *Found;
        int32 Most = 1;
        for (const TSoftClassPtr<UFGItemDescriptor> &Type : G->GetDefaultFuelClasses())
            if (UClass *Loaded = Type.LoadSynchronous())
                Most = FMath::Max(Most, UFGItemDescriptor::GetStackSize(Loaded));
        return Stacks.Add(G->GetClass(), Most);
    }

    static void ConfigureGeothermal(AFGBuildableGeneratorGeoThermal *G, const FKind &Kind, float Rate)
    {
        const auto *Vanilla = G ? GetDefault<AFGBuildableGeneratorGeoThermal>(G->GetClass()) : nullptr;
        if (!Vanilla)
            return;
        // The game makes constant + factor × its geyser's curve MW every step: both k times. Its window's range follows.
        const float K = Rate / Kind.Machine->Rate;
        Update(G->mVariablePowerProductionFactor, Vanilla->mVariablePowerProductionFactor * K);
        Update(G->mVariablePowerProductionConstant, Vanilla->mVariablePowerProductionConstant * K);
        float Low = 0.f, High = 0.f;
        if (G->mPowerOutputCurve)
        {
            G->mPowerOutputCurve->GetValueRange(Low, High);
            G->mMinPowerProduction = G->mVariablePowerProductionConstant + G->mVariablePowerProductionFactor * Low;
            G->mMaxPowerProduction = G->mVariablePowerProductionConstant + G->mVariablePowerProductionFactor * High;
        }
    }

    /** A Hyper generator's belts into its fuel slot, while it has room: the fuel it holds, or (empty) whichever of its fuels comes
     * first. ponytail: an empty slot tries its fuels in order, a few grabs; a belt of mixed fuels feeds one at a time, as vanilla. */
    static void CollectFuel(AFGBuildableGeneratorFuel *Self, UFGFactoryConnectionComponent *Only = nullptr)
    {
        UFGInventoryComponent *Fuel = KindOf(Self) ? Self->GetFuelInventory() : nullptr;
        const int32 Slot = Self->GetFuelInventoryIndex();
        if (!Fuel || !Fuel->IsValidIndex(Slot))
            return;
        FInventoryStack Held;
        const bool bHolds = Fuel->GetStackFromIndex(Slot, Held) && Held.HasItems();
        TInlineComponentArray<UFGFactoryConnectionComponent *> Ports(Self);
        for (UFGFactoryConnectionComponent *Port : Ports)
        {
            if (Port->GetDirection() != EFactoryConnectionDirection::FCD_INPUT || !Port->IsConnected() || (Only && Port != Only))
                continue;
            if (bHolds)
                Grab(Port, Fuel, Slot, Held.Item.GetItemClass());
            else
                for (const TSoftClassPtr<UFGItemDescriptor> &Type : Self->GetDefaultFuelClasses())
                    if (UClass *Loaded = Type.Get(); Loaded && AtIndex(Fuel, Slot) == 0)
                        Grab(Port, Fuel, Slot, Loaded);
        }
    }

    /** Before a Hyper Nuclear Power Plant loads a rod. The game makes a rod's waste a piece a step as it burns, and loads no rod while
     * any is still owed; a Hyper plant burns a rod in seconds, so what is owed of the burnt one goes out first (if there is room). */
    static void FlushWaste(AFGBuildableGeneratorNuclear *N)
    {
        if (N->mCurrentFuelAmount > 0.f || N->mWasteLeftFromCurrentFuel <= 0 || !N->mCurrentFuelClass || !N->GetWasteInventory())
            return;
        const TSubclassOf<UFGItemDescriptor> Waste = UFGItemDescriptorNuclearFuel::GetSpentFuelClass(TSubclassOf<UFGItemDescriptorNuclearFuel>(N->mCurrentFuelClass.Get()));
        const FInventoryStack Owed(N->mWasteLeftFromCurrentFuel, Waste);
        if (Waste && N->GetWasteInventory()->HasEnoughSpaceForStack(Owed))
        {
            N->GetWasteInventory()->AddStack(Owed, true);
            N->mWasteLeftFromCurrentFuel = 0;
        }
    }

    /** The build menu's figure and every new machine's starting draw. A new Flux starts at its machine's last rate (StartRate), so its figure
     * follows that (the subsystem's tick keeps it current, on server and clients). */
    static void SetDefaultPower(const UClass *Buildable, const FKind &Kind, float Rate)
    {
        // A generator's menu figure is what it makes. The geothermal one's stays the vanilla curve's: Configure scales from it.
        if (Kind.Machine->Kind == EMachine::Generator)
            Buildable->GetDefaultObject<AFGBuildableGenerator>()->mPowerProduction = GeneratorMW(Kind, Rate);
        else if (Kind.Draws())
            Buildable->GetDefaultObject<AFGBuildableFactory>()->mPowerConsumption = PowerFor(Kind, Rate);
        // A variable-power machine's menu shows a range: the least and the most its recipes draw.
        if (auto *V = Cast<AFGBuildableManufacturerVariablePower>(Buildable->GetDefaultObject()))
        {
            V->mEstimatedMininumPowerConsumption = PowerFor(Kind, Rate);
            V->mEstimatedMaximumPowerConsumption = PowerFor(Kind, Rate, Kind.Machine->MaxMW);
        }
    }

    static void ConfigureMiner(AFGBuildableResourceExtractor *Miner, const FKind &Kind, float Rate)
    {
        if (!Miner)
            return;
        // A miner adds at most a stack (100 ore) a cycle, but runs as many cycles as a step has time for: up to 100 items
        // a cycle, about 0.1 s or shorter. A pump the same in m³, its cycles counting thousandths: the game's own tick already runs
        // every cycle due and fills up to the (grown) fluid slot, so a pump needs nothing else.
        const int32 Items = FMath::Clamp(FMath::CeilToInt(Rate / 600.f), 1, 100);
        Miner->mItemsPerCycle = Items * (Kind.IsPump() ? 1000 : 1);
        // The game caches the cycle with purity and clock applied (Mul is what they do to the rate), and works it out again only when
        // those change. A tier makes its rate by purity, the Flux its typed rate on any node. A pump makes at most what one Mk.6 pipe
        // takes, all its one port can pass: a Mk.6 on a pure node 60,000 m³, not 120,000.
        const float Effective = Miner->GetProductionCycleTime();
        const float Mul = Effective > 0.f && FMath::IsFinite(Effective) ? Miner->mExtractCycleTime / Effective : 1.f;
        const float Want = FMath::Min(Kind.Tier == Tiers ? Rate : Rate * Mul, Kind.IsPump() ? PipeRates[Tiers - 1] : MAX_flt);
        if (Update(Miner->mExtractCycleTime, Items * 60.f / Want * Mul))
            Miner->CalculateProductionCycleTime();
        GrowSlots(Miner->GetOutputInventory());
    }

    static void ConfigureManufacturer(AFGBuildableManufacturer *M, const FKind &Kind, float Rate)
    {
        TSubclassOf<UFGRecipe> Recipe = M ? M->GetCurrentRecipe() : nullptr;
        if (!Recipe)
            return;
        TArray<FItemAmount> In = UFGRecipe::GetIngredients(M, Recipe), Out = UFGRecipe::GetProducts(Recipe);
        const float Duration = UFGRecipe::GetManufacturingDuration(Recipe);
        const float Cycles = CyclesPerMinute(In, Out, Rate, PipeRateOf(Kind, Rate));
        if (Duration <= 0.f || Cycles <= 0.f)
            return;
        Update(M->mManufacturingSpeed, Cycles * Duration / 60.f);
        GrowSlots(M->GetInputInventory());
        GrowSlots(M->GetOutputInventory());
        if (!M->HasAuthority() || BatchOf(M))
            return;
        auto Batch = MakeShared<FBatch, ESPMode::ThreadSafe>();
        Batch->In = MoveTemp(In);
        Batch->Out = MoveTemp(Out);
        Batch->Carry.SetNumZeroed(Batch->Out.Num());
        Batch->Recipe = Recipe;
        Batch->bCollector = Kind.Machine->Kind == EMachine::Collector && Batch->In.Num() == 1 && Batch->Out.Num() == 2;
        FWriteScopeLock Lock(BatchLock);
        Batches.Add(M, Batch);
    }

    static void BatchTick(AFGBuildableManufacturer *M, const FBatch &B, float Dt)
    {
        // The game applies a changed Somersloop boost only when a machine starts, and a batch machine rarely stops.
        if (M->GetPendingProductionBoost() != M->GetCurrentProductionBoost())
            M->SetCurrentProductionBoost(M->GetPendingProductionBoost());
        float Progress = M->mCurrentManufacturingProgress + Dt / FMath::Max(M->GetProductionCycleTime(), 1e-6f);
        if (int64 Packed; B.bCollector)
        {
            const int64 N = CollectorCycles(M, B, FMath::FloorToInt64(Progress), Packed);
            if (Packed > 0)
            {
                M->GetInputInventory()->Remove(B.In[0].ItemClass, int32(Packed));
                M->GetOutputInventory()->AddStackToIndex(1, FInventoryStack(int32(Packed), B.Out[1].ItemClass), true);
            }
            if (N > Packed)
                M->GetOutputInventory()->AddStackToIndex(0, FInventoryStack(int32((N - Packed) * B.Out[0].Amount), B.Out[0].ItemClass), true);
            M->mCurrentManufacturingProgress = FMath::Min(Progress - N, 1.f);
            return;
        }
        const int64 N = CyclesPossible(M, B, FMath::FloorToInt64(Progress));
        if (N > 0)
        {
            for (const FItemAmount &A : B.In)
                M->GetInputInventory()->Remove(A.ItemClass, int32(N * A.Amount));
            for (int32 I = 0; I < B.Out.Num(); ++I)
            {
                const double Made = N * B.Out[I].Amount * double(M->GetCurrentProductionBoost()) + B.Carry[I];
                const int32 Whole = FMath::FloorToInt32(Made);
                B.Carry[I] = Made - Whole;
                if (Whole > 0)
                    M->GetOutputInventory()->AddStackToIndex(I, FInventoryStack(Whole, B.Out[I].ItemClass), true);
            }
            Progress -= N;
        }
        // Starved or blocked: wait with at most one cycle ready, as the game does, rather than bank time for a burst.
        M->mCurrentManufacturingProgress = FMath::Min(Progress, 1.f);
    }

#if HYPERMACHINES_SELFTEST
    static void SetOwnRate(AFGBuildableFactory *Flux, float PerMinute)
    {
        if (Flux)
            Flux->mMinimumProducingTime = -PerMinute;
    }
    static void ForcePotential(AFGBuildableFactory *Machine, float Potential)
    {
        if (Machine)
            Machine->mPendingPotential = Machine->mCurrentPotential = Potential;
    }
    /** A vanilla machine as a generator rig's load: it draws MW while it runs. */
    static void SetLoad(AFGBuildableFactory *Machine, float MW)
    {
        if (!Machine)
            return;
        Machine->mPowerConsumption = MW;
        if (Machine->GetPowerInfo())
            Machine->RecalculateProducingPowerConsumption();
    }
    /** A fuel generator's piece burning, in its fuel slot's units (litres for a fluid), and its water left (L). */
    static double FuelLeft(const AFGBuildableGeneratorFuel *G)
    {
        const float Energy = G && G->mCurrentFuelClass ? UFGItemDescriptor::GetEnergyValue(G->mCurrentFuelClass) : 0.f;
        return Energy > 0 ? G->mCurrentFuelAmount / Energy : 0;
    }
    static double WaterLeft(const AFGBuildableGeneratorFuel *G) { return G ? G->mCurrentSupplementalAmount : 0; }
    static float WaterPerMJ(const AFGBuildableGeneratorFuel *G) { return G && G->mRequiresSupplementalResource ? G->mSupplementalToPowerRatio : 0.f; }
    static const AFGResourceNode *Geyser(const AFGBuildableGeneratorGeoThermal *G) { return G ? Cast<AFGResourceNode>(G->GetExtractableResource().GetObject()) : nullptr; }
    /** A geothermal generator's constant MW, or its class's (vanilla) one. */
    static float GeothermalConstant(const AFGBuildableGeneratorGeoThermal *G, bool bVanilla)
    {
        return (bVanilla ? GetDefault<AFGBuildableGeneratorGeoThermal>(G->GetClass()) : G)->mVariablePowerProductionConstant;
    }
    /** A geothermal generator's MW on average over its curve's cycle, and its factor. */
    static float GeothermalAverage(const AFGBuildableGeneratorGeoThermal *G, float &Factor)
    {
        Factor = G ? G->mVariablePowerProductionFactor : 0.f;
        if (!G || !G->mPowerOutputCurve)
            return 0.f;
        double Sum = 0;
        constexpr int32 Samples = 3600;
        for (int32 I = 0; I < Samples; ++I)
            Sum += G->mPowerOutputCurve->GetFloatValue((I + .5f) / Samples);
        return G->mVariablePowerProductionConstant + Factor * float(Sum / Samples);
    }
    /** A battery's store (MWh), on the actor (what is saved) and on its battery info (what the circuit uses). */
    static void SetStore(AFGBuildableFactory *Machine, float MWh)
    {
        auto *B = Cast<AFGBuildablePowerStorage>(Machine);
        UFGPowerInfoComponent *Info = B ? B->GetPowerInfo() : nullptr;
        if (UFGBatteryInfo *Battery = Info ? Info->GetBatteryInfo() : nullptr)
            Battery->mPowerStore = MWh;
        if (B)
            B->mPowerStore = MWh;
    }
    /** A battery's figures: on the actor its capacity (MWh) and charge cap (MW), and the same on its battery info; -1 where there is none. */
    static void Capacities(AFGBuildableFactory *Machine, float &Actor, float &ActorCap, float &Info, float &InfoCap)
    {
        auto *B = Cast<AFGBuildablePowerStorage>(Machine);
        UFGPowerInfoComponent *Power = B ? B->GetPowerInfo() : nullptr;
        const UFGBatteryInfo *Battery = Power ? Power->GetBatteryInfo() : nullptr;
        Actor = B ? B->mPowerStoreCapacity : -1.f, ActorCap = B ? B->mPowerInputCapacity : -1.f;
        Info = Battery ? Battery->mPowerStoreCapacity : -1.f, InfoCap = Battery ? Battery->mPowerInputCapacity : -1.f;
    }
    /** A class default's capacity (MWh) and charge cap (MW). */
    static void DefaultCapacities(UClass *Class, float &Capacity, float &Cap)
    {
        const auto *B = Class ? Cast<AFGBuildablePowerStorage>(Class->GetDefaultObject()) : nullptr;
        Capacity = B ? B->mPowerStoreCapacity : -1.f, Cap = B ? B->mPowerInputCapacity : -1.f;
    }
    /** A Hyper battery's store as the battery hook keeps it (double), or -1. */
    static double HeldStore(AFGBuildableFactory *Machine)
    {
        UFGPowerInfoComponent *Info = Machine ? Machine->GetPowerInfo() : nullptr;
        const FHeldStore *H = Info && Info->GetBatteryInfo() ? HeldStores.Find(TWeakObjectPtr<UFGBatteryInfo>(Info->GetBatteryInfo())) : nullptr;
        return H ? H->MWh : -1.0;
    }
    /** The batteries on a circuit, in the order the game's battery step finds them. */
    static TArray<AActor *> BatteryOrder(UFGPowerCircuit *Circuit)
    {
        TArray<AActor *> Order;
        if (!Circuit)
            return Order;
        for (UFGPowerInfoComponent *Info : Circuit->mPowerInfos)
            if (Info && Info->GetBatteryInfo())
                Order.Add(Info->GetOwner());
        return Order;
    }
    /** An AWESOME Sink's "producing" time left (it produces while above 0), or -1 for anything else. */
    static float ProducingTimer(const AFGBuildableFactory *Machine)
    {
        const auto *S = Cast<AFGBuildableResourceSink>(Machine);
        return S ? S->mProducingTimer : -1.f;
    }
#endif

    static void Forget(const TSet<const AFGBuildableFactory *> &Live, const TSet<TWeakObjectPtr<AFGBuildableFrackingExtractor>> &WasBoosted)
    {
        for (const TWeakObjectPtr<AFGBuildableFrackingExtractor> &X : WasBoosted)
            if (X.IsValid() && !Boosted.Contains(X))
                Unboost(X.Get());
        {
            FWriteScopeLock Lock(BatchLock);
            for (auto It = Batches.CreateIterator(); It; ++It)
                if (!Live.Contains(It.Key()))
                    It.RemoveCurrent();
        }
        for (auto It = Shown.CreateIterator(); It; ++It)
            if (!Live.Contains(It.Key()))
                It.RemoveCurrent();
        for (auto It = HeldStores.CreateIterator(); It; ++It)
            if (!It.Key().IsValid())
                It.RemoveCurrent();
        FWriteScopeLock Lock(SinkLock);
        for (auto It = SinkBudgets.CreateIterator(); It; ++It)
            if (!Live.Contains(It.Key()))
                It.RemoveCurrent();
    }

    static void Install()
    {
#if !WITH_EDITOR
        // The window's target rate. The game divides by mManufacturingSpeed twice here (vanilla speed is 1), so a Mk.4 smelter
        // showed 120,000,000 a minute. Hooked on clients too, whose windows these are.
        SUBSCRIBE_METHOD_VIRTUAL(AFGBuildableManufacturer::GetDefaultProductionCycleTime, GetMutableDefault<AFGBuildableManufacturer>(),
                                 [](auto &Scope, const AFGBuildableManufacturer *Self) {
                                     if (KindOf(Self))
                                         Scope.Override(Self->GetProductionCycleTimeForRecipe(Self->GetCurrentRecipe()));
                                 });
        SUBSCRIBE_METHOD_VIRTUAL(AFGBuildableManufacturer::CanProduce_Implementation, GetMutableDefault<AFGBuildableManufacturer>(),
                                 [](auto &Scope, const AFGBuildableManufacturer *Self) {
                                     if (const FBatchRef B = BatchOf(Self))
                                     {
                                         auto *M = const_cast<AFGBuildableManufacturer *>(Self);
                                         Scope.Override(CyclesPossible(M, *B, 1) > 0 && Self->AFGBuildableFactory::CanProduce_Implementation());
                                     }
                                 });
        SUBSCRIBE_METHOD_VIRTUAL(AFGBuildableManufacturer::Factory_TickProducing, GetMutableDefault<AFGBuildableManufacturer>(),
                                 [](auto &Scope, auto *Self, float Dt) {
                                     if (const FBatchRef B = BatchOf(Self))
                                     {
                                         Scope.Cancel();
                                         // The base step applies Configure's clock and boost resets; keep it.
                                         Self->AFGBuildableFactory::Factory_TickProducing(Dt);
                                         BatchTick(static_cast<AFGBuildableManufacturer *>(Self), *B, Dt);
                                     }
                                 });
        // A Hyper variable-power machine draws its recipe's average steadily (Configure sets it as mPowerConsumption), not the game's curve.
        SUBSCRIBE_METHOD_VIRTUAL(AFGBuildableManufacturerVariablePower::GetProducingPowerConsumptionBase, GetMutableDefault<AFGBuildableManufacturerVariablePower>(),
                                 [](auto &Scope, const AFGBuildableManufacturerVariablePower *Self) {
                                     if (KindOf(Self))
                                         Scope.Override(Self->AFGBuildableFactory::GetProducingPowerConsumptionBase());
                                 });
        // A collector's window offers its one recipe, not the Packager's it is built on.
        SUBSCRIBE_METHOD_AFTER(AFGBuildableManufacturer::GetAvailableRecipes, [](const AFGBuildableManufacturer *Self, TArray<TSubclassOf<UFGRecipe>> &Out) {
            if (const FKind *Kind = KindOf(Self); Kind && Kind->Machine->Recipe)
                Out = {Kind->Machine->Recipe};
        });
        // A machine takes from its belts only while an input holds less than a stack, so it can't take more than about a stack a
        // frame (180,000 a minute at 30 Hz). After the game's own collect, a Hypersmelter goes on taking each ingredient from its
        // belts until its bigger slots are full.
        SUBSCRIBE_METHOD_VIRTUAL_AFTER(AFGBuildableManufacturer::Factory_CollectInput_Implementation, GetMutableDefault<AFGBuildableManufacturer>(),
                                       [](auto *Self) {
                                           const FBatchRef B = BatchOf(Self);
                                           UFGInventoryComponent *In = B ? Self->GetInputInventory() : nullptr;
                                           if (!In)
                                               return;
                                           TInlineComponentArray<UFGFactoryConnectionComponent *> Ports(Self);
                                           for (UFGFactoryConnectionComponent *Port : Ports)
                                           {
                                               if (Port->GetDirection() != EFactoryConnectionDirection::FCD_INPUT || !Port->IsConnected())
                                                   continue;
                                               // The game gives each ingredient the slot of its place in the recipe.
                                               for (int32 Slot = 0; Slot < B->In.Num() && Slot < In->GetSizeLinear(); ++Slot)
                                                   Grab(Port, In, Slot, B->In[Slot].ItemClass);
                                           }
                                       });
        // A generator takes one piece of fuel off each belt a step, and only up to a stack: 1,800 a minute at 30 Hz, under a Mk.6 Hyper
        // Coal Generator's 3,750. After the game's own collect, a Hyper generator goes on taking fuel until its bigger slot is full.
        // The Nuclear Power Plant's tick calls the same collect.
        SUBSCRIBE_METHOD_AFTER(AFGBuildableGeneratorFuel::Factory_CollectFuel, [](AFGBuildableGeneratorFuel *Self, float) { CollectFuel(Self); });
        // A belt offers only the item at its end, so that is still one a frame. Hyperbelt's fast pass steps a fast belt many times a
        // frame and after each step calls the input pull of what it feeds, Factory_CollectInput, which a generator leaves empty (it
        // collects in its tick; the empty function is too short to hook). So after each step of a belt into a Hyper generator, the
        // generator takes from that belt. Only outside the game's own factory tick: the fast pass runs on the game thread once that
        // is done, so no building or chain is mid-tick. The game's tick runs chains through ParallelFor, which also uses the game
        // thread, so being on it is not enough: the flag marks the game's tick, and those chains are left to the tick's own collect.
        // It marks TickFactoryActors (each sub-step's parallel work), not TickFactory: when Hyperbelt loads first, a hook on
        // TickFactory wraps Hyperbelt's own, fast pass included, and the generator got one piece a frame (half a Mk.6's fuel).
        SUBSCRIBE_METHOD(AFGBuildableSubsystem::TickFactoryActors, [](auto &Scope, AFGBuildableSubsystem *Self, float Dt) {
            TGuardValue<bool> In(bInFactoryTick, true);
            Scope(Self, Dt);
        });
        SUBSCRIBE_METHOD_AFTER(AFGConveyorChainActor::Factory_Tick, [](AFGConveyorChainActor *Chain, float) {
            if (!IsInGameThread() || bInFactoryTick || !Chain->HasAuthority())
                return;
            static const FObjectPropertyBase *EndProperty = FindFProperty<FObjectPropertyBase>(AFGConveyorChainActor::StaticClass(), TEXT("mConnection1"));
            const auto *End = EndProperty ? Cast<UFGFactoryConnectionComponent>(EndProperty->GetObjectPropertyValue_InContainer(Chain)) : nullptr;
            UFGFactoryConnectionComponent *Into = End ? End->GetConnection() : nullptr;
            if (auto *G = Into ? Cast<AFGBuildableGeneratorFuel>(Into->GetOwner()) : nullptr; G && KindOf(G))
                CollectFuel(G, Into);
        });
        SUBSCRIBE_METHOD_VIRTUAL(AFGBuildableGeneratorNuclear::LoadFuel, GetMutableDefault<AFGBuildableGeneratorNuclear>(), [](auto &, AFGBuildableGeneratorNuclear *Self) {
            if (KindOf(Self))
                FlushWaste(Self);
        });
        // A miner finishes at most one cycle a step, drops the time left over, and produces only while its output holds less
        // than a stack, so it can't run ahead of what is taken out each frame. Once started, a Hyperminer adds its ore itself:
        // every cycle due, up to the room in its (bigger) output slot. Nodes never run out, so nothing is taken from them.
        SUBSCRIBE_METHOD_VIRTUAL(AFGBuildableResourceExtractor::Factory_TickProducing, GetMutableDefault<AFGBuildableResourceExtractor>(),
                                 [](auto &Scope, auto *Self, float Dt) {
                                     const FKind *Kind = KindOf(Self);
                                     auto *Miner = static_cast<AFGBuildableResourceExtractor *>(Self);
                                     const bool bOurs = Kind && Kind->IsMiner() && Miner->HasAuthority() && Miner->IsStartupComplete();
                                     IFGExtractableResourceInterface *Node = bOurs ? Miner->GetExtractableResource().GetInterface() : nullptr;
                                     TSubclassOf<UFGItemDescriptor> Ore = Node ? TSubclassOf<UFGItemDescriptor>(Node->GetResourceClass()) : nullptr;
                                     UFGInventoryComponent *Out = Miner->GetOutputInventory();
                                     if (!Ore || !Out || UFGItemDescriptor::GetForm(Ore) != EResourceForm::RF_SOLID)
                                         return;
                                     Scope.Cancel();
                                     CountMinerSlice(); // no #if in a macro's arguments: MSVC rejects it
                                     // Progress in cycles, kept in the miner's own field: saved, and shown in its window.
                                     const float Cycle = FMath::Max(Self->GetProductionCycleTime(), 1e-4f);
                                     const int32 Items = FMath::Max(1, Miner->GetNumExtractedItemsPerCycle());
                                     float Progress = Miner->mCurrentExtractProgress + Dt / Cycle;
                                     const int32 Room = (Out->GetSlotSize(0, Ore) - AtIndex(Out, 0)) / Items;
                                     const int32 Cycles = FMath::Min(FMath::FloorToInt(Progress), Room);
                                     if (Cycles > 0)
                                     {
                                         Out->AddStackToIndex(0, FInventoryStack(Cycles * Items, Ore), true);
                                         Progress -= Cycles;
                                     }
                                     // Blocked: no time banked for a burst, as the game does.
                                     Miner->mCurrentExtractProgress = FMath::Min(Progress, 1.f);
                                 });
        // A building pushes at most the game's mInventoryStackToFluidRate (600 m³ a minute) into each port's fluid box, and pulls at most
        // mFluidToInventoryStackRate out of one. A Hypermachine's ports move up to Hyperpipes' most, 60,000: the game's own push and pull
        // with their time scaled up (the box's content or room and the slot's room still cap them; Configure widens the box).
        const UFGFactorySettings *Settings = UFGFactorySettings::Get();
        const auto Scale = [](int32 Game) { return Game > 0 ? FMath::Max(1.f, PipeRates[Tiers - 1] * 1000.f / 60.f / Game) : 1.f; }; // thousandths a second
        static float PushScale = 1.f, PullScale = 1.f;
        PushScale = Scale(Settings ? Settings->mInventoryStackToFluidRate : 0);
        PullScale = Scale(Settings ? Settings->mFluidToInventoryStackRate : 0);
        UE_LOG(LogHypermachines, Display, TEXT("A building's pipe port pushes %.0f and pulls %.0f m³ a minute; a Hypermachine's %.0f and %.0f times that"),
               Settings ? Settings->mInventoryStackToFluidRate * .06f : 0.f, Settings ? Settings->mFluidToInventoryStackRate * .06f : 0.f, PushScale, PullScale);
        SUBSCRIBE_METHOD(UFGPipeConnectionComponent::Factory_PushPipeOutput, [](auto &Scope, UFGPipeConnectionComponent *Self, float Dt, const FInventoryStack &Stack) {
            if (KindOf(Self->GetOwner()) || WellOf(Self->GetOwner())) // a Hyper machine, or an extractor on a Hyper well
                Scope(Self, Dt * PushScale, Stack);
        });
        SUBSCRIBE_METHOD(UFGPipeConnectionComponent::Factory_PullPipeInput,
                         [](auto &Scope, UFGPipeConnectionComponent *Self, float Dt, FInventoryStack &Out, TSubclassOf<UFGItemDescriptor> Type, int32 Most) {
                             if (KindOf(Self->GetOwner()))
                                 Scope(Self, Dt * PullScale, Out, Type, Most);
                         });
        // A Flux built over another miner keeps that miner's rate. Only miners can be built over one another. (The game's
        // Upgrade_Implementation is empty, too short to hook; the hologram's construct has both machines.)
        SUBSCRIBE_METHOD_VIRTUAL_AFTER(AFGBuildableHologram::Construct, GetMutableDefault<AFGResourceExtractorHologram>(),
                                       [](AActor *const &Built, AFGBuildableHologram *Hologram, TArray<AActor *> &, FNetConstructionID) {
                                           if (IsFlux(Built))
                                               KeepRate(Cast<AFGBuildableResourceExtractor>(Hologram->GetUpgradedActor()), Cast<AFGBuildableFactory>(Built));
                                       });
        // Copy and Paste carry a Flux's rate. The copy is the local player's; the paste goes to the server as a typed rate does.
        const auto Copied = [](const UObject *Self, UFGFactoryClipboardSettings *Settings) {
            if (IsFlux(Self))
                if (AHypermachinesSubsystem *Subsystem = Store(Self))
                    CopiedSettings = Settings, CopiedRate = Subsystem->FluxRate(static_cast<const AFGBuildableFactory *>(Self)), CopiedMachine = KindOf(Self)->Machine;
        };
        const auto Pasted = &Paste;
        SUBSCRIBE_METHOD_VIRTUAL_AFTER(AFGBuildableManufacturer::CopySettings_Implementation, GetMutableDefault<AFGBuildableManufacturer>(),
                                       [Copied](UFGFactoryClipboardSettings *const &Settings, AFGBuildableManufacturer *Self) {
                                           Copied(Real<IFGFactoryClipboardInterface>(Self), Settings);
                                       });
        SUBSCRIBE_METHOD_VIRTUAL_AFTER(AFGBuildableResourceExtractorBase::CopySettings_Implementation, GetMutableDefault<AFGBuildableResourceExtractor>(),
                                       [Copied](UFGFactoryClipboardSettings *const &Settings, AFGBuildableResourceExtractorBase *Self) {
                                           Copied(Real<IFGFactoryClipboardInterface>(Self), Settings);
                                       });
        SUBSCRIBE_METHOD_VIRTUAL_AFTER(AFGBuildableManufacturer::PasteSettings_Implementation, GetMutableDefault<AFGBuildableManufacturer>(),
                                       [Pasted](const bool &, AFGBuildableManufacturer *Self, UFGFactoryClipboardSettings *Settings, AFGPlayerController *Player) {
                                           Pasted(Real<IFGFactoryClipboardInterface>(Self), Settings, Player);
                                       });
        SUBSCRIBE_METHOD_VIRTUAL_AFTER(AFGBuildableResourceExtractorBase::PasteSettings_Implementation, GetMutableDefault<AFGBuildableResourceExtractor>(),
                                       [Pasted](const bool &, AFGBuildableResourceExtractorBase *Self, UFGFactoryClipboardSettings *Settings, AFGPlayerController *Player) {
                                           Pasted(Real<IFGFactoryClipboardInterface>(Self), Settings, Player);
                                       });
        SUBSCRIBE_METHOD_VIRTUAL_AFTER(AFGBuildableGenerator::CopySettings_Implementation, GetMutableDefault<AFGBuildableGeneratorFuel>(),
                                       [Copied](UFGFactoryClipboardSettings *const &Settings, AFGBuildableGenerator *Self) {
                                           Copied(Real<IFGFactoryClipboardInterface>(Self), Settings);
                                       });
        SUBSCRIBE_METHOD_VIRTUAL_AFTER(AFGBuildableGenerator::PasteSettings_Implementation, GetMutableDefault<AFGBuildableGeneratorFuel>(),
                                       [Pasted](const bool &, AFGBuildableGenerator *Self, UFGFactoryClipboardSettings *Settings, AFGPlayerController *Player) {
                                           Pasted(Real<IFGFactoryClipboardInterface>(Self), Settings, Player);
                                       });
        // A clipboard copied from a vanilla machine carries its clock and shards: a Hypermachine takes only the recipe, and the Somersloops
        // where it has room for them.
        SUBSCRIBE_METHOD_VIRTUAL(UFGManufacturerClipboardRCO::Server_PasteSettings_Implementation, GetMutableDefault<UFGManufacturerClipboardRCO>(),
                                 [](auto &Scope, UFGManufacturerClipboardRCO *Self, AFGBuildableManufacturer *M, AFGCharacterPlayer *By, TSubclassOf<UFGRecipe> Recipe, float,
                                    float Boost, TSubclassOf<UFGPowerShardDescriptor>, TSubclassOf<UFGPowerShardDescriptor> Sloop) {
                                     if (const FKind *Kind = KindOf(M))
                                     {
                                         const bool bSloops = TakesSloops(*Kind, M);
                                         Scope(Self, M, By, Kind->Machine->Recipe ? Kind->Machine->Recipe : Recipe, 1.f, bSloops ? Boost : 1.f, nullptr, bSloops ? Sloop : TSubclassOf<UFGPowerShardDescriptor>());
                                     }
                                 });
        SUBSCRIBE_METHOD_VIRTUAL(UFGResourceExtractorClipboardRCO::Server_PasteSettings_Implementation, GetMutableDefault<UFGResourceExtractorClipboardRCO>(),
                                 [](auto &Scope, UFGResourceExtractorClipboardRCO *Self, AFGBuildableResourceExtractorBase *X, AFGCharacterPlayer *By, float, float,
                                    TSubclassOf<UFGPowerShardDescriptor>, TSubclassOf<UFGPowerShardDescriptor>) {
                                     if (KindOf(X))
                                         Scope(Self, X, By, 1.f, 1.f, nullptr, nullptr);
                                 });
        SUBSCRIBE_METHOD_VIRTUAL(UFGGeneratorClipboardRCO::Server_PasteSettings_Implementation, GetMutableDefault<UFGGeneratorClipboardRCO>(),
                                 [](auto &Scope, UFGGeneratorClipboardRCO *Self, AFGBuildableGenerator *G, AFGCharacterPlayer *By, float, float,
                                    TSubclassOf<UFGPowerShardDescriptor>, TSubclassOf<UFGPowerShardDescriptor>) {
                                     if (KindOf(G))
                                         Scope(Self, G, By, 1.f, 1.f, nullptr, nullptr);
                                 });
        // Hypermachine slots hold up to BigSlot items; a refund is handed out a stack to a slot, so give it in whole stacks.
        SUBSCRIBE_METHOD_VIRTUAL_AFTER(AFGBuildable::GetDismantleRefund_Implementation, GetMutableDefault<AFGBuildableManufacturer>(), &SplitRefund);
        // Using a Flux opens its rate box instead of the machine's window, unless the box's own button asked for the window.
        SUBSCRIBE_METHOD_VIRTUAL(AFGBuildable::OnUse_Implementation, GetMutableDefault<AFGBuildableManufacturer>(),
                                 [](auto &Scope, AFGBuildable *Received, AFGCharacterPlayer *By, const FUseState &State) {
                                     AFGBuildable *Self = Real(Received);
                                     if (bBypassUse || !IsFlux(Self))
                                         return;
                                     AFGPlayerController *Player = By && By->IsLocallyControlled() ? Cast<AFGPlayerController>(By->GetController()) : nullptr;
                                     AFGHUD *HUD = Player ? Cast<AFGHUD>(Player->GetHUD()) : nullptr;
                                     if (!HUD)
                                         return;
                                     Scope.Cancel();
                                     LastUse = State;
                                     HUD->OpenInteractUI(UHypermachinesRateWidget::StaticClass(), Self);
                                 });
        // A sink takes the item at its belt's end on each collect, and Hyperbelt's fast pass collects after each of its steps, so even a
        // vanilla sink sinks a whole Hyperbelt (research/sink.md). A Hyper Sink takes at most its rate.
        SUBSCRIBE_METHOD_VIRTUAL(AFGBuildableResourceSink::Factory_CollectInput_Implementation, GetMutableDefault<AFGBuildableResourceSink>(),
                                 [](auto &Scope, auto *Self) {
                                     if (KindOf(Self))
                                     {
                                         Scope.Cancel();
                                         CollectSink(static_cast<AFGBuildableResourceSink *>(Self));
                                     }
                                 });
        // A grid's batteries charge up to the highest charge cap among them, and a Hyper battery's store is kept in double
        // (BeforeBatteries, AfterBatteries). Private, not inlined: the Windows DLL exports it, the Linux server calls it through the PLT.
        SUBSCRIBE_METHOD(UFGPowerCircuitGroup::TickBatteries, [](auto &Scope, UFGPowerCircuitGroup *Self, float Dt, float Net, bool bFuse) {
            if (!BeforeBatteries(Self))
                return;
            Scope(Self, Dt, Net, bFuse);
            AfterBatteries(Dt, Net, bFuse);
        });
#endif
    }

    /** A pasted clipboard: the copied Flux rate, onto a Flux of the same machine only. The paste goes to the server as a typed rate does. */
    static void Paste(AFGBuildableFactory *Self, UFGFactoryClipboardSettings *Settings, AFGPlayerController *Player)
    {
        const FKind *Kind = KindOf(Self);
        if (!Kind || Kind->Tier != Tiers || Kind->Machine != CopiedMachine || !Settings || Settings != CopiedSettings.Get())
            return;
        if (Self->HasAuthority())
        {
            if (AHypermachinesSubsystem *Subsystem = Store(Self))
            {
                Subsystem->Remember(HandleOf(Player), Self, CopiedRate);
                Subsystem->SetFluxRate(Self, CopiedRate);
            }
        }
        else if (auto *Remote = Player ? Player->GetRemoteCallObjectOfClass<UHypermachinesRemoteCallObject>() : nullptr)
            Remote->Server_SetRate(Self, CopiedRate);
    }

    /** Server: a Flux built over Old starts at Old's rate. */
    static void KeepRate(AFGBuildableResourceExtractor *Old, AFGBuildableFactory *New)
    {
        if (AHypermachinesSubsystem *Subsystem = Old && IsFlux(New) ? Store(New) : nullptr)
            Subsystem->SetFluxRate(New, IsFlux(Old) ? Subsystem->FluxRate(Old) : Old->GetExtractionPerMinute()); // m³ for a pump
    }

    static void SplitRefund(const AFGBuildable *Received, TArray<FInventoryStack> &Refund, bool)
    {
        if (!KindOf(Real<IFGDismantleInterface>(Received)))
            return;
        TArray<FInventoryStack> Whole;
        for (const FInventoryStack &Stack : Refund)
        {
            const int32 Size = Stack.Item.GetItemClass() ? FMath::Max(1, UFGItemDescriptor::GetStackSize(Stack.Item.GetItemClass())) : MAX_int32;
            for (int32 Left = Stack.NumItems; Left > 0; Left -= Size)
                Whole.Add_GetRef(Stack).NumItems = FMath::Min(Left, Size);
        }
        Refund = MoveTemp(Whole);
    }

    /** The vanilla window, through the hook above. */
    static void OpenMachineWindow(AFGBuildable *Machine, AFGCharacterPlayer *By)
    {
        TGuardValue<bool> Bypass(bBypassUse, true);
        Machine->AFGBuildable::OnUse_Implementation(By, LastUse);
    }
};

namespace
{
const TCHAR *const VanillaFactory = TEXT("/Game/FactoryGame/Buildable/Factory/");
UClass *Load(const FString &Asset) { return LoadClass<UObject>(nullptr, *FString::Printf(TEXT("/Hypermachines/%s.%s_C"), *Asset, *Asset)); }
FString TierSuffix(int32 Tier) { return Tier == Tiers ? FString(TEXT("Flux")) : FString::Printf(TEXT("Mk%d"), Tier + 1); }
UClass *LoadResearch(int32 Tier) { return Load(TEXT("Research_Hypermachines") + TierSuffix(Tier)); }
UTexture2D *Icon(int32 Tier)
{
    const FString Name = TEXT("T_Hyperminer") + TierSuffix(Tier) + TEXT("_512");
    return LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("/Hypermachines/Icons/%s.%s"), *Name, *Name));
}

TArray<FItemAmount> Items(std::initializer_list<TPair<const TCHAR *, int32>> List)
{
    TArray<FItemAmount> Result;
    for (const auto &[Name, Amount] : List)
        if (UClass *Item = LoadClass<UFGItemDescriptor>(nullptr, *FString::Printf(TEXT("/Game/FactoryGame/Resource/Parts/%s/Desc_%s.Desc_%s_C"), Name, Name, Name)))
            Result.Add(FItemAmount(Item, Amount));
        else
            UE_LOG(LogHypermachines, Error, TEXT("No such item: %s; left out of a cost"), Name);
    return Result;
}

void SetText(UObject *Object, const TCHAR *Name, const FText &Value)
{
    if (const auto *Property = FindFProperty<FTextProperty>(Object->GetClass(), Name))
        Property->SetPropertyValue_InContainer(Object, Value);
}

// A fuel generator's first fuel (what its rate counts), in the game's own words.
FText FuelName(const FKind &Kind)
{
    UClass *Vanilla = LoadClass<UObject>(nullptr, *FString::Printf(TEXT("%s%s/Build_%s.Build_%s_C"), VanillaFactory, Kind.Machine->Folder, Kind.Machine->Folder, Kind.Machine->Folder));
    const auto *G = Vanilla ? Cast<AFGBuildableGeneratorFuel>(Vanilla->GetDefaultObject()) : nullptr;
    const TArray<TSoftClassPtr<UFGItemDescriptor>> Fuels = G ? G->GetDefaultFuelClasses() : TArray<TSoftClassPtr<UFGItemDescriptor>>();
    return Fuels.Num() ? UFGItemDescriptor::GetItemName(Fuels[0].LoadSynchronous()) : FText::GetEmpty();
}

// What a machine of a tier does, for the build menu.
FText Describe(const FKind &Kind)
{
    const float PerMinute = Kind.Tier == Tiers ? Kind.Most() : Kind.TierRate();
    const FText Rate = FText::AsNumber(FMath::RoundToInt(PerMinute));
    const bool bFlux = Kind.Tier == Tiers;
    switch (Kind.Machine->Kind)
    {
    case EMachine::Extractor:
        return bFlux ? FText::Format(NSLOCTEXT("Hypermachines", "MinerFluxInfo", "Mines the rate you type, up to {0} a minute, on any node. Use it to set the rate."), Rate)
                     : FText::Format(NSLOCTEXT("Hypermachines", "MinerInfo", "Mines {0} a minute on a normal node: half on an impure node, double on a pure one."), Rate);
    case EMachine::FluidExtractor:
        return bFlux ? FText::Format(NSLOCTEXT("Hypermachines", "PumpFluxInfo", "Pumps the rate you type, up to {0} m³ a minute, from water or any node. Use it to set the rate."), Rate)
                     : FText::Format(NSLOCTEXT("Hypermachines", "PumpInfo", "Pumps {0} m³ a minute from water or a normal node: half on an impure node, double on a pure one (at most {1})."),
                                     Rate, FText::AsNumber(int32(PipeRates[Tiers - 1])));
    case EMachine::Manufacturer:
        return bFlux ? FText::Format(NSLOCTEXT("Hypermachines", "ManufacturerFluxInfo",
                                               "Runs its recipe so that its busiest input or output moves the rate you type, up to {0} a minute. Use it to set the rate."),
                                     Rate)
                     : FText::Format(NSLOCTEXT("Hypermachines", "ManufacturerInfo", "Runs its recipe so that its busiest input or output moves {0} a minute."), Rate);
    case EMachine::FluidManufacturer:
    {
        const FText Pipe = FText::AsNumber(int32(bFlux ? PipeRates[Tiers - 1] : PipeRates[Kind.Tier]));
        return bFlux ? FText::Format(NSLOCTEXT("Hypermachines", "FluidManufacturerFluxInfo",
                                               "Runs its recipe so that its busiest input or output moves the rate you type, up to {0} a minute on a belt or {1} m³ on a pipe. Use it to set the rate."),
                                     Rate, Pipe)
                     : FText::Format(NSLOCTEXT("Hypermachines", "FluidManufacturerInfo", "Runs its recipe so that its busiest input or output moves {0} a minute on a belt, or {1} m³ on a pipe."),
                                     Rate, Pipe);
    }
    case EMachine::Generator:
    {
        const FText MW = FText::AsNumber(FMath::RoundToInt(GeneratorMW(Kind, PerMinute)));
        return bFlux ? FText::Format(NSLOCTEXT("Hypermachines", "GeneratorFluxInfo",
                                               "Burns as much {2} a minute as you type (m³ for a fluid), up to {0}, and makes power in step: up to {1} MW. Use it to set the rate."),
                                     Rate, MW, FuelName(Kind))
                     : FText::Format(NSLOCTEXT("Hypermachines", "GeneratorInfo", "Makes {0} MW, {1} times a vanilla generator: it burns {1} times the fuel and water."), MW,
                                     FText::AsNumber(GeneratorScale[Kind.Tier]));
    }
    case EMachine::Pressurizer:
        return bFlux ? FText::Format(NSLOCTEXT("Hypermachines", "PressurizerFluxInfo",
                                               "Each Resource Well Extractor on its well pumps the rate you type, up to {0} m³ a minute, on any node. Use it to set the rate."),
                                     Rate)
                     : FText::Format(NSLOCTEXT("Hypermachines", "PressurizerInfo",
                                               "Each Resource Well Extractor on its well pumps {0} m³ a minute from a normal node: half on an impure node, double on a pure one (at most {1})."),
                                     Rate, FText::AsNumber(int32(PipeRates[Tiers - 1])));
    case EMachine::Collector:
    {
        const TArray<FItemAmount> Out = UFGRecipe::GetProducts(Kind.Machine->Recipe), In = GetDefault<UFGRecipe>(Kind.Machine->Recipe)->GetIngredients();
        const FText Fluid = UFGItemDescriptor::GetItemName(Out[0].ItemClass);
        const FText Packs = Out.Num() > 1 && In.Num() ? FText::Format(NSLOCTEXT("Hypermachines", "CollectorPackInfo", "Feed it {0} to get {1} on its belt: it fills those first, and the rest goes out its pipe."),
                                                                      UFGItemDescriptor::GetItemName(In[0].ItemClass), UFGItemDescriptor::GetItemName(Out[1].ItemClass))
                                                      : FText::GetEmpty();
        return FText::Format(INVTEXT("{0} {1}"), bFlux ? FText::Format(NSLOCTEXT("Hypermachines", "CollectorFluxInfo", "Collects the rate you type, up to {0} m³ of {1} a minute, out of the air: build it anywhere. Use it to set the rate."),
                                     Rate, Fluid)
                     : FText::Format(NSLOCTEXT("Hypermachines", "CollectorInfo", "Collects {0} m³ of {1} a minute out of the air: build it anywhere, no water or node needed."), Rate, Fluid), Packs);
    }
    case EMachine::Sink:
        return bFlux ? FText::Format(NSLOCTEXT("Hypermachines", "SinkFluxInfo",
                                               "Sinks the rate you type, up to {0} a minute, for the same points as the AWESOME Sink. Use it to set the rate."),
                                     Rate)
                     : FText::Format(NSLOCTEXT("Hypermachines", "SinkInfo", "Sinks up to {0} items a minute from its belt, for the same points as the AWESOME Sink."), Rate);
    case EMachine::Storage:
        return bFlux ? FText::Format(NSLOCTEXT("Hypermachines", "StorageFluxInfo",
                                               "Stores the MWh you type, up to {0}, and charges at up to that many MW. Use it to set the size; typing less than it holds loses the rest."),
                                     Rate)
                     : FText::Format(NSLOCTEXT("Hypermachines", "StorageInfo",
                                               "Stores {0} MWh and charges at up to {0} MW, {1} times a vanilla Power Storage. It gives out power as fast as the grid needs it."),
                                     Rate, FText::AsNumber(GeneratorScale[Kind.Tier]));
    case EMachine::Geothermal:
        return bFlux ? FText::Format(NSLOCTEXT("Hypermachines", "GeothermalFluxInfo", "Makes the power you type, up to {0} MW on average on a normal geyser. Use it to set the rate."), Rate)
                     : FText::Format(NSLOCTEXT("Hypermachines", "GeothermalInfo", "Makes {1} times a vanilla Geothermal Generator's power: {0} MW on average on a normal geyser."), Rate,
                                     FText::AsNumber(GeneratorScale[Kind.Tier]));
    }
    return FText::GetEmpty();
}

// Names, descriptions, costs and the unlock onto the generated classes (scripts/make-assets.py).
void SetUp()
{
    // Each tier unlocks at the same game stage as the Hyperbelt of its rate, so its belts are there when it is: Mk.1 on Alclad,
    // Mk.2 alongside Tier 8, Mk.3 on Ficsite and Time Crystal, Mk.4 to Mk.6 and the Flux on Tier 9's SAM, dark matter and
    // singularity parts. ponytail: amounts are a first pass; balance once played. One table for every machine, a per-machine
    // scale when one needs it.
    const TArray<FItemAmount> Research[Tiers + 1] = {
        Items({{TEXT("ModularFrameHeavy"), 50}, {TEXT("Computer"), 100}, {TEXT("AluminumPlate"), 200}, {TEXT("AluminumCasing"), 200}}),
        Items({{TEXT("ModularFrameFused"), 50}, {TEXT("ComputerSuper"), 50}, {TEXT("MotorLightweight"), 50}, {TEXT("SteelPipe"), 500}}),
        Items({{TEXT("FicsiteMesh"), 200}, {TEXT("TimeCrystal"), 100}, {TEXT("QuantumOscillator"), 50}}),
        Items({{TEXT("ModularFrameFused"), 50}, {TEXT("CoolingSystem"), 100}, {TEXT("ModularFrameLightweight"), 50}, {TEXT("SAMFluctuator"), 250}}),
        Items({{TEXT("DarkMatter"), 200}, {TEXT("PressureConversionCube"), 50}, {TEXT("TemporalProcessor"), 50}}),
        Items({{TEXT("SingularityCell"), 100}, {TEXT("TemporalProcessor"), 100}, {TEXT("QuantumOscillator"), 100}, {TEXT("ModularFrameFused"), 250}}),
        Items({{TEXT("SingularityCell"), 200}, {TEXT("TemporalProcessor"), 200}, {TEXT("DarkMatter"), 500}, {TEXT("QuantumOscillator"), 200}}),
    };
    const TArray<FItemAmount> Build[Tiers + 1] = {
        Items({{TEXT("ModularFrameHeavy"), 10}, {TEXT("Computer"), 20}, {TEXT("AluminumPlate"), 50}, {TEXT("AluminumCasing"), 50}}),
        Items({{TEXT("ModularFrameFused"), 10}, {TEXT("ComputerSuper"), 5}, {TEXT("MotorLightweight"), 5}, {TEXT("SteelPipe"), 100}}),
        Items({{TEXT("ModularFrameFused"), 20}, {TEXT("FicsiteMesh"), 50}, {TEXT("TimeCrystal"), 25}, {TEXT("QuantumOscillator"), 5}}),
        Items({{TEXT("ModularFrameFused"), 20}, {TEXT("CoolingSystem"), 10}, {TEXT("ModularFrameLightweight"), 10}, {TEXT("SAMFluctuator"), 50}}),
        Items({{TEXT("ModularFrameFused"), 25}, {TEXT("DarkMatter"), 50}, {TEXT("PressureConversionCube"), 10}, {TEXT("TemporalProcessor"), 5}}),
        Items({{TEXT("ModularFrameFused"), 50}, {TEXT("DarkMatter"), 100}, {TEXT("SingularityCell"), 10}, {TEXT("TemporalProcessor"), 10}, {TEXT("QuantumOscillator"), 10}}),
        Items({{TEXT("ModularFrameFused"), 50}, {TEXT("DarkMatter"), 200}, {TEXT("SingularityCell"), 20}, {TEXT("TemporalProcessor"), 20}, {TEXT("QuantumOscillator"), 20}}),
    };
    // One research per tier, unlocking that tier of every machine there yet: "the Hyperminer, Hypersmelter and ...". A machine that
    // starts later (FirstResearch) gets its earlier tiers with its first research.
    const auto List = [](TFunctionRef<bool(const FMachine &)> Keep) {
        TArray<FText> Kept;
        for (const FMachine &M : Machines())
            if (Keep(M))
                Kept.Add(M.Name);
        FText Text = Kept.Num() ? Kept[0] : FText::GetEmpty();
        for (int32 I = 1; I < Kept.Num(); ++I)
            Text = FText::Format(I + 1 == Kept.Num() ? NSLOCTEXT("Hypermachines", "ListLast", "{0} and {1}") : NSLOCTEXT("Hypermachines", "ListNext", "{0}, {1}"), Text, Kept[I]);
        return TPair<int32, FText>(Kept.Num(), Text);
    };
    UHypermachinesUnlock *Unlocks[Tiers + 1] = {};
    // A collector's recipe makes its fluid, or packages it as the Packager does, with the items and m³ a package of the Packager's own
    // recipe (water 1 m³ a canister, nitrogen 4 m³ a tank). Taken from that recipe, not loaded by path: an item loaded by path this
    // early read as an unsupported form and the game refused the recipe. Each of its buildings is added as a producer below.
    for (const FMachine &M : Machines())
        if (M.Recipe)
        {
            const bool bWater = M.Recipe == UHypermachinesWaterRecipe::StaticClass();
            const UClass *Vanilla = LoadClass<UFGRecipe>(nullptr, bWater ? TEXT("/Game/FactoryGame/Recipes/OilRefinery/Recipe_PackagedWater.Recipe_PackagedWater_C")
                                                                          : TEXT("/Game/FactoryGame/Recipes/Packager/Recipe_PackagedNitrogen.Recipe_PackagedNitrogen_C"));
            FItemAmount Fluid, Empty, Packaged;
            if (const UFGRecipe *V = Vanilla ? Vanilla->GetDefaultObject<UFGRecipe>() : nullptr; V && V->GetProducts().Num())
            {
                for (const FItemAmount &A : V->GetIngredients())
                    (IsFluid(A.ItemClass) ? Fluid : Empty) = A;
                Packaged = V->GetProducts()[0];
            }
            if (!Fluid.ItemClass) // ponytail: the fluid alone if the Packager's recipe ever moves
                Fluid = FItemAmount(LoadClass<UFGItemDescriptor>(nullptr, bWater ? TEXT("/Game/FactoryGame/Resource/RawResources/Water/Desc_Water.Desc_Water_C")
                                                                                 : TEXT("/Game/FactoryGame/Resource/RawResources/NitrogenGas/Desc_NitrogenGas.Desc_NitrogenGas_C")),
                                    1000);
            // Kept loaded: the recipe's own references did not keep them, and the game read garbage for them (and crashed) by the first collector.
            for (UClass *Class : {static_cast<UClass *>(Fluid.ItemClass), static_cast<UClass *>(Empty.ItemClass), static_cast<UClass *>(Packaged.ItemClass)})
                if (Class)
                    Class->AddToRoot();
            M.Recipe->GetDefaultObject<UHypermachinesCollectorRecipe>()->Setup(Fluid.ItemClass, Fluid.Amount / FMath::Max(1, Empty.Amount), Empty.ItemClass, Packaged.ItemClass, nullptr);
        }
    const auto Generators = [](int32 Tier, const FText &Text) {
        return Tier == Tiers ? FText::Format(NSLOCTEXT("Hypermachines", "ResearchGeneratorsFlux",
                                                       "{0} Its generators make up to {1} times a vanilla generator's power, and its power storage holds up to {1} times a vanilla Power Storage's charge."),
                                             Text, FText::AsNumber(GeneratorScale[Tiers - 1]))
                             : FText::Format(NSLOCTEXT("Hypermachines", "ResearchGenerators",
                                                       "{0} Its generators make {1} times a vanilla generator's power, and its power storage holds {1} times a vanilla Power Storage's charge."),
                                             Text, FText::AsNumber(GeneratorScale[Tier]));
    };
    // Power storage's most, in MWh: a Flux's research names it beside the belt and pipe rates.
    const FMachine *Storage = Machines().FindByPredicate([](const FMachine &M) { return M.Kind == EMachine::Storage; });
    const FText StorageMost = FText::AsNumber(Storage ? int32(FKind{Storage, Tiers}.Most()) : 0);
    for (int32 Tier = 0; Tier <= Tiers; ++Tier)
    {
        UClass *Node = LoadResearch(Tier);
        if (!Node)
        {
            UE_LOG(LogHypermachines, Error, TEXT("Could not load Research_Hypermachines%s; that tier cannot be unlocked"), *TierSuffix(Tier));
            continue;
        }
        Node->AddToRoot();
        Unlocks[Tier] = Cast<UHypermachinesUnlock>(UFGSchematic::GetUnlocks(Node)[0]);
        const FText Names = List([Tier](const FMachine &M) { return M.FirstResearch <= Tier; }).Value;
        const TPair<int32, FText> Earlier = List([Tier](const FMachine &M) { return Tier > 0 && M.FirstResearch == Tier; });
        const auto AndEarlier = [&](const FText &Text) {
            return Earlier.Key ? FText::Format(NSLOCTEXT("Hypermachines", "ResearchEarlier", "{0} It also unlocks the earlier tiers of the {1}."), Text, Earlier.Value) : Text;
        };
        Node->GetDefaultObject<UHypermachinesResearch>()->Setup(
            Tier == Tiers ? NSLOCTEXT("Hypermachines", "ResearchFluxName", "Hypermachines Flux")
                          : FText::Format(NSLOCTEXT("Hypermachines", "ResearchName", "Hypermachines Mk.{0}"), FText::AsNumber(Tier + 1)),
            AndEarlier(Generators(Tier, Tier == Tiers ? FText::Format(NSLOCTEXT("Hypermachines", "ResearchFluxInfo",
                                                             "Unlocks the Flux of the {0}: the rate you type, up to {1} a minute on a belt or {2} m³ on a pipe, or up to {3} MWh of power storage."),
                                          Names, FText::AsNumber(int32(FluxMax)), FText::AsNumber(int32(PipeRates[Tiers - 1])), StorageMost)
                          : FText::Format(NSLOCTEXT("Hypermachines", "ResearchInfo",
                                                    "Unlocks Mk.{0} of the {1}: {2} a minute through each machine's busiest belt, or {3} m³ through its busiest pipe."),
                                          FText::AsNumber(Tier + 1), Names, FText::AsNumber(int32(TierRates[Tier])), FText::AsNumber(int32(PipeRates[Tier]))))),
            Research[Tier], Icon(Tier));
    }
    if (FProperty *Field = AFGBuildableFactory::StaticClass()->FindPropertyByName(TEXT("mMinimumProducingTime")))
        Field->SetPropertyFlags(CPF_SaveGame); // FHypermachinesHooks::OwnRate
    for (const FMachine &Machine : Machines())
        for (int32 Tier = 0; Tier <= Tiers; ++Tier)
        {
            const FString Asset = FString(Machine.Asset) + TierSuffix(Tier);
            UClass *Buildable = Load(TEXT("Build_") + Asset), *Descriptor = Load(TEXT("Desc_") + Asset), *Recipe = Load(TEXT("Recipe_") + Asset);
            const TCHAR *Building = Machine.Building ? Machine.Building : Machine.Folder;
            UClass *Vanilla = LoadClass<UObject>(nullptr, *FString::Printf(TEXT("%s%s/Desc_%s.Desc_%s_C"), VanillaFactory, Machine.Folder, Building, Building));
            if (!Buildable || !Descriptor || !Recipe)
            {
                UE_LOG(LogHypermachines, Error, TEXT("Could not load %s; it will not be buildable"), *Asset);
                continue;
            }
            // Keep them loaded: an unreferenced Blueprint class is collected between worlds and comes back vanilla.
            for (UClass *Class : {Buildable, Descriptor, Recipe})
                Class->AddToRoot();
            const FKind Kind{&Machine, Tier};
            Kinds.Add(Buildable, Kind);
            if (Machine.Recipe)
                Machine.Recipe->GetDefaultObject<UHypermachinesCollectorRecipe>()->Setup(nullptr, 0, nullptr, nullptr, Buildable);
            FHypermachinesHooks::SetDefaultPower(Buildable, Kind, Tier == Tiers ? StartRate(nullptr, Kind) : Kind.TierRate());
            if (Kind.IsStorage())
                FHypermachinesHooks::SetStorageDefaults(Buildable, Kind);
            const FText Name = KindName(Kind), Description = Describe(Kind);
            SetText(Buildable->GetDefaultObject(), TEXT("mDisplayName"), Name);
            SetText(Buildable->GetDefaultObject(), TEXT("mDescription"), Description);
            // Machines on the same vanilla building (the Packager's) keep to their own rows in the menu.
            Descriptor->GetDefaultObject<UHypermachinesDescriptor>()->Setup(Buildable, Vanilla, Name, Description, .01f * (Tier + 1) + .0001f * (&Machine - Machines().GetData()));
            Recipe->GetDefaultObject<UHypermachinesRecipe>()->Setup(Descriptor, Build[Tier]);
            if (UHypermachinesUnlock *Unlock = Unlocks[FMath::Max(Tier, Machine.FirstResearch)])
                Unlock->Add(Recipe);
        }
    UE_LOG(LogHypermachines, Display, TEXT("%d Hypermachines set up"), Kinds.Num());
}
} // namespace

void UHypermachinesDescriptor::Setup(UClass *Buildable, UClass *VanillaDescriptor, const FText &Name, const FText &Description, float Order)
{
    mBuildableClass = Buildable;
    mUseDisplayNameAndDescription = true;
    mDisplayName = Name;
    mDescription = Description;
    if (!VanillaDescriptor)
        return;
    // Placed just after the vanilla building, with its icons where make-assets.py gave us none.
    for (const TCHAR *Name_ : {TEXT("mCategory"), TEXT("mSubCategories"), TEXT("mMenuPriority"), TEXT("mSmallIcon"), TEXT("mPersistentBigIcon")})
        if (const FProperty *Property = UFGItemDescriptor::StaticClass()->FindPropertyByName(Name_))
        {
            const FObjectPropertyBase *Icon = CastField<FObjectPropertyBase>(Property);
            if (!Icon || !Icon->GetObjectPropertyValue_InContainer(this))
                Property->CopyCompleteValue_InContainer(this, VanillaDescriptor->GetDefaultObject());
        }
    mMenuPriority += Order;
}

UHypermachinesRecipe::UHypermachinesRecipe()
{
    mManufactoringDuration = 1;
    mProducedIn.Add(TSoftClassPtr<UObject>(FSoftObjectPath(TEXT("/Game/FactoryGame/Equipment/BuildGun/BP_BuildGun.BP_BuildGun_C"))));
}

UHypermachinesSchematic::UHypermachinesSchematic()
{
    mType = ESchematicType::EST_Custom;
    mDisplayName = NSLOCTEXT("Hypermachines", "Schematic", "Hypermachines");
}

UHypermachinesResearch::UHypermachinesResearch()
{
    mType = ESchematicType::EST_MAM;
    mTimeToComplete = 3.f;
    mUnlocks.Add(CreateDefaultSubobject<UHypermachinesUnlock>(TEXT("Recipes")));
}

void UHypermachinesResearch::Setup(const FText &Name, const FText &Description, const TArray<FItemAmount> &Cost, UTexture2D *IconTexture)
{
    mDisplayName = Name;
    mDescription = Description;
    mCost = Cost;
    mSmallSchematicIcon = IconTexture;
    mSchematicIcon.SetResourceObject(IconTexture);
    mSchematicIcon.ImageSize = FVector2D(256.f, 256.f);
}

UHypermachinesGameInstanceModule::UHypermachinesGameInstanceModule()
{
    bRootModule = true;
    RemoteCallObjects.Add(UHypermachinesRemoteCallObject::StaticClass());
}

void UHypermachinesGameInstanceModule::DispatchLifecycleEvent(ELifecyclePhase Phase)
{
    Super::DispatchLifecycleEvent(Phase);
    if (Phase != ELifecyclePhase::INITIALIZATION)
        return;
    SetUp();
    FHypermachinesHooks::Install();
}

UHypermachinesWorldModule::UHypermachinesWorldModule()
{
    bRootModule = true;
    ModSubsystems.Add(AHypermachinesSubsystem::StaticClass());
    mSchematics.Add(UHypermachinesSchematic::StaticClass());
}

void UHypermachinesWorldModule::DispatchLifecycleEvent(ELifecyclePhase Phase)
{
    if (Phase == ELifecyclePhase::CONSTRUCTION)
    {
        // Before SML registers this module's content: the MAM tree and its researches.
        if (UClass *Tree = Load(TEXT("ResearchTree_Hypermachines")))
        {
            mResearchTrees.AddUnique(Tree);
            UObject *Defaults = Tree->GetDefaultObject();
            if (UTexture2D *TreeIcon = Icon(Tiers))
                if (auto *Brush = FindFProperty<FStructProperty>(UFGResearchTree::StaticClass(), TEXT("mResearchTreeIcon")))
                {
                    FSlateBrush *Value = Brush->ContainerPtrToValuePtr<FSlateBrush>(Defaults);
                    Value->SetResourceObject(TreeIcon);
                    Value->ImageSize = FVector2D(256.f, 256.f);
                }
            const FText Name = NSLOCTEXT("Hypermachines", "ResearchTree", "Hypermachines");
            const FText Info = NSLOCTEXT("Hypermachines", "ResearchTreeInfo", "Production machines far faster than vanilla, in six tiers and a Flux.");
            SetText(Defaults, TEXT("mDisplayName"), Name);
            SetText(Defaults, TEXT("mPreUnlockDisplayName"), Name);
            SetText(Defaults, TEXT("mPreUnlockDescription"), Info);
            SetText(Defaults, TEXT("mPostUnlockDescription"), Info);
        }
        else
            UE_LOG(LogHypermachines, Error, TEXT("Could not load the Hypermachines research tree; nothing can be unlocked"));
        for (int32 Tier = 0; Tier <= Tiers; ++Tier)
            if (UClass *Node = LoadResearch(Tier))
                mSchematics.AddUnique(Node);
    }
    Super::DispatchLifecycleEvent(Phase);
}

namespace
{
// A typed number to the nearest whole one, 0 if it isn't one. Thousands separators differ by language: spaces and apostrophes are ignored, and
// so is a dot or comma with exactly three digits up to the next one or the end. One other dot or comma is the decimal point.
double ParseRate(const FString &Typed)
{
    FString Text, Number;
    for (const TCHAR Char : Typed)
        if (!FChar::IsWhitespace(Char) && !(Char >= 0x2000 && Char <= 0x200B) && !FString(TEXT("\u00A0\u202F\u205F\u3000'\u2019")).Contains(FString::Chr(Char)))
            Text.AppendChar(Char);
    const auto IsDigit = [&](int32 I) { return Text.IsValidIndex(I) && Text[I] >= '0' && Text[I] <= '9'; };
    const auto IsSeparator = [&](int32 I) { return Text.IsValidIndex(I) && (Text[I] == '.' || Text[I] == ','); };
    bool bPoint = false, bDigits = false;
    for (int32 I = 0; I < Text.Len(); ++I)
    {
        if (IsDigit(I))
            Number.AppendChar(Text[I]), bDigits = true;
        else if (!IsSeparator(I))
            return 0;
        else if (!IsDigit(I + 1) || !IsDigit(I + 2) || !IsDigit(I + 3) || IsDigit(I + 4)) // past three digits: the end, a separator, or something invalid
        {
            if (bPoint)
                return 0;
            Number.AppendChar('.'), bPoint = true;
        }
    }
    return bDigits ? FMath::RoundToDouble(FCString::Atod(*Number)) : 0;
}
} // namespace

#if HYPERMACHINES_SELFTEST
#include "SelfTest.inl"
#endif

AHypermachinesSubsystem::AHypermachinesSubsystem()
{
    ReplicationPolicy = ESubsystemReplicationPolicy::SpawnOnServer_Replicate;
    PrimaryActorTick.bCanEverTick = true;
}

void AHypermachinesSubsystem::GetLifetimeReplicatedProps(TArray<FLifetimeProperty> &OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AHypermachinesSubsystem, Rates);
    DOREPLIFETIME(AHypermachinesSubsystem, LastRates);
}

void AHypermachinesSubsystem::BeginPlay()
{
    Super::BeginPlay();
    if (HasAuthority())
        Unlock();
#if HYPERMACHINES_SELFTEST
    static FTimerHandle TestTimer;
    if (HasAuthority())
        GetWorldTimerManager().SetTimer(TestTimer, FTimerDelegate::CreateWeakLambda(this, [this] { FHypermachinesSelfTest::Run(this); }), 20.f, false);
#endif
}

void AHypermachinesSubsystem::PostLoadGame_Implementation(int32 SaveVersion, int32 GameVersion)
{
    UE_LOG(LogHypermachines, Display, TEXT("%d Flux rates loaded, %d last given"), Rates.Num(), LastRates.Num());
}

void AHypermachinesSubsystem::Unlock()
{
    AFGSchematicManager *Manager = AFGSchematicManager::Get(GetWorld());
    if (!Manager)
    {
        // The schematic manager can spawn after mod subsystems; try again shortly.
        GetWorldTimerManager().SetTimer(Retry, this, &AHypermachinesSubsystem::Unlock, 1.f, false);
        return;
    }
    // A save made with a test build (which granted the marker to every save) keeps every tier; new saves research them.
    if (!Manager->IsSchematicPurchased(UHypermachinesSchematic::StaticClass()))
        return;
    for (int32 Tier = 0; Tier <= Tiers; ++Tier)
        if (UClass *Node = LoadResearch(Tier); Node && !Manager->IsSchematicPurchased(Node))
            Manager->GiveAccessToSchematic(Node, nullptr,
                                           ESchematicUnlockFlags::Force | ESchematicUnlockFlags::SuppressNarrativeMessages | ESchematicUnlockFlags::BlockTelemetry);
}

float AHypermachinesSubsystem::FluxRate(const AFGBuildableFactory *Machine) const
{
    const FHypermachinesRate *Found = Rates.FindByPredicate([Machine](const FHypermachinesRate &Rate) { return Rate.Machine == Machine; });
    const FKind *Kind = Found ? nullptr : KindOf(Machine);
    if (!Kind)
        return Found ? Found->PerMinute : 0.f;
    const float Own = FHypermachinesHooks::OwnRate(Machine, *Kind);
    return Own > 0.f ? Own : StartRate(this, *Kind, Machine->BuiltBy);
}

float AHypermachinesSubsystem::LastRate(FName Machine, const FPlayerInfoHandle &Player) const
{
    float Shared = 0.f;
    for (const FHypermachinesLastRate &Last : LastRates)
        if (Last.Machine == Machine)
        {
            if (Last.Player.IsSameAccount(Player))
                return Last.PerMinute;
            if (!Last.Player.IsValid())
                Shared = Last.PerMinute;
        }
    return Shared;
}

void AHypermachinesSubsystem::Remember(const FPlayerInfoHandle &Player, const AFGBuildableFactory *Machine, float PerMinute)
{
    if (!HasAuthority() || !IsValid(Machine) || !IsFlux(Machine) || !FMath::IsFinite(PerMinute))
        return;
    const FName Row = KindOf(Machine)->Machine->Asset;
    FHypermachinesLastRate *Last = LastRates.FindByPredicate([&](const FHypermachinesLastRate &Entry) {
        return Entry.Machine == Row && (Player.IsValid() ? Entry.Player.IsSameAccount(Player) : !Entry.Player.IsValid());
    });
    if (!Last)
        Last = &LastRates.Add_GetRef({Row, 0.f, Player});
    Last->PerMinute = ClampRate(*KindOf(Machine), PerMinute);
}

void AHypermachinesSubsystem::SetFluxRate(AFGBuildableFactory *Machine, float PerMinute)
{
    if (!HasAuthority() || !IsValid(Machine) || !IsFlux(Machine) || !FMath::IsFinite(PerMinute))
        return;
    PerMinute = ClampRate(*KindOf(Machine), PerMinute);
    if (FHypermachinesRate *Found = Rates.FindByPredicate([Machine](const FHypermachinesRate &Rate) { return Rate.Machine == Machine; }))
        Found->PerMinute = PerMinute;
    else
        Rates.Add({Machine, PerMinute});
    UE_LOG(LogHypermachines, Display, TEXT("%s set to %.0f a minute"), *Machine->GetName(), PerMinute);
}

namespace
{
/** The machine windows' overclock panel (the game's Widget_Overclock) still shows its shard slots, and vanilla's rate, on a machine that
 * takes no shards. On ours it shows the game's own locked plate, as before overclocking is researched, with a line saying why. Clients,
 * every frame: a panel is found by its class, and only an open window has one. */
void CoverShardSlots(const UWorld *World)
{
    static const FName LabelName(TEXT("HypermachinesNoShards"));
    UClass *Class = FindObject<UClass>(nullptr, TEXT("/Game/FactoryGame/Interface/UI/InGame/-Shared/Widget_Overclock.Widget_Overclock_C"));
    if (!Class) // no such window opened yet
        return;
    TArray<UObject *> Panels;
    GetObjectsOfClass(Class, Panels, true, RF_ClassDefaultObject | RF_ArchetypeObject, EInternalObjectFlags::Garbage);
    for (UObject *Object : Panels)
    {
        auto *Panel = Cast<UUserWidget>(Object);
        if (!Panel || Panel->GetWorld() != World || !Panel->WidgetTree)
            continue;
        const auto Get = [&](const TCHAR *Name) -> UObject * {
            const auto *Property = FindFProperty<FObjectPropertyBase>(Class, Name);
            return Property ? Property->GetObjectPropertyValue_InContainer(Panel) : nullptr;
        };
        const auto *Machine = Cast<AFGBuildableFactory>(Get(TEXT("mBuildableFactory")));
        auto *Slots = Cast<UWidget>(Get(TEXT("mOverClockPanel"))), *Locked = Cast<UWidget>(Get(TEXT("mOverClockPanelLocked")));
        auto *Over = Locked ? Cast<UOverlay>(Locked->GetParent()) : nullptr;
        if (!Machine || !Slots || !Over)
            continue;
        UWidget *Label = nullptr;
        for (UWidget *Child : Over->GetAllChildren())
            if (Child && Child->GetFName() == LabelName)
                Label = Child;
        if (!KindOf(Machine) || Machine->GetCanChangePotential())
        {
            // A panel used again for another machine: the game's own choice back.
            if (Label)
            {
                Label->RemoveFromParent();
                if (UFunction *Check = Panel->FindFunction(TEXT("CheckIsOverclockUnlocked")))
                    Panel->ProcessEvent(Check, nullptr);
            }
            continue;
        }
        Slots->SetVisibility(ESlateVisibility::Collapsed);
        Locked->SetVisibility(ESlateVisibility::HitTestInvisible);
        if (Label)
            continue;
        auto *Text = NewObject<UTextBlock>(Panel->WidgetTree, LabelName);
        Text->SetText(NSLOCTEXT("Hypermachines", "NoShards", "Power shards aren't available on higher tiers"));
        if (const auto *Game = Cast<UTextBlock>(Get(TEXT("mTargetProductionRateText")))) // the window's own font
            Text->SetFont(Game->GetFont());
        Text->SetColorAndOpacity(FLinearColor(.87f, .87f, .87f));
        Text->SetJustification(ETextJustify::Center);
        Text->SetAutoWrapText(true);
        Text->SetVisibility(ESlateVisibility::HitTestInvisible);
        if (UOverlaySlot *Slot = Over->AddChildToOverlay(Text))
        {
            // Under the plate's keyhole.
            Slot->SetHorizontalAlignment(HAlign_Fill);
            Slot->SetVerticalAlignment(VAlign_Bottom);
            Slot->SetPadding(FMargin(28, 0, 28, 48));
        }
    }
}
} // namespace

void AHypermachinesSubsystem::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (GetNetMode() != NM_DedicatedServer)
        CoverShardSlots(GetWorld());
    if (HasAuthority())
        Rates.RemoveAll([](const FHypermachinesRate &Rate) { return !IsValid(Rate.Machine); });
    // Whose last rates the build menu shows: this player's (nobody's on a dedicated server).
    const FPlayerInfoHandle Local = HandleOf(GEngine->GetFirstLocalPlayerController(GetWorld()));
    // ponytail: every Hypermachine every frame, found by class; fine for hundreds, a registry if saves grow to thousands.
    TSet<const AFGBuildableFactory *> Live;
    const TSet<TWeakObjectPtr<AFGBuildableFrackingExtractor>> WasBoosted = MoveTemp(FHypermachinesHooks::Boosted);
    FHypermachinesHooks::Boosted.Reset();
    for (const auto &[Class, Kind] : Kinds)
    {
        if (Kind.Tier == Tiers)
            FHypermachinesHooks::SetDefaultPower(Class, Kind, StartRate(this, Kind, Local));
        for (TActorIterator<AFGBuildableFactory> It(GetWorld(), const_cast<UClass *>(Class)); It; ++It)
            if (It->GetClass() == Class && !It->IsActorBeingDestroyed())
            {
                Live.Add(*It);
                // A new Flux (built, Blueprinted or pasted) keeps the rate it starts at.
                if (Kind.Tier == Tiers && HasAuthority() && !Rates.ContainsByPredicate([M = *It](const FHypermachinesRate &Rate) { return Rate.Machine == M; }))
                    Rates.Add({*It, FluxRate(*It)});
                FHypermachinesHooks::Configure(*It, Kind, Kind.Tier == Tiers ? FluxRate(*It) : Kind.TierRate());
            }
    }
    FHypermachinesHooks::Forget(Live, WasBoosted);
}

void UHypermachinesRemoteCallObject::GetLifetimeReplicatedProps(TArray<FLifetimeProperty> &OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(UHypermachinesRemoteCallObject, mForceNetField_UHypermachinesRemoteCallObject);
}

void UHypermachinesRemoteCallObject::Server_SetRate_Implementation(AFGBuildableFactory *Machine, float PerMinute)
{
    if (AHypermachinesSubsystem *Subsystem = Store(this))
    {
        Subsystem->Remember(HandleOf(GetOwnerPlayerController()), Machine, PerMinute);
        Subsystem->SetFluxRate(Machine, PerMinute);
    }
}

// --- The rate box: Hyperbelt's Flux window, same colours, font, buttons and close path -------------------------------
namespace
{
FLinearColor Hex(const TCHAR *Value) { return FLinearColor(FColor::FromHex(Value)); }
const FLinearColor TextPrimary = Hex(TEXT("E8E8E8")), TextMuted = Hex(TEXT("ADADAD")), FicsitOrange = Hex(TEXT("E8963C"));
const FLinearColor Panel = Hex(TEXT("202021")), PanelRaised = Hex(TEXT("333333"));
FSlateFontInfo Font(float Size, bool bBold = false)
{
    Size *= .9f;
    static TStrongObjectPtr<UFont> Family(LoadObject<UFont>(nullptr, TEXT("/Game/FactoryGame/Interface/Font/DescriptionText.DescriptionText")));
    return Family.IsValid() ? FSlateFontInfo(Family.Get(), Size, bBold ? TEXT("Bold") : TEXT("Regular"))
                            : FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Regular"), Size);
}
TSharedRef<STextBlock> Text(const FText &Value, float Size = 15, FLinearColor Color = TextPrimary, bool bBold = false)
{
    return SNew(STextBlock).Text(Value).Font(Font(Size, bBold)).ColorAndOpacity(Color).AutoWrapText(true);
}
const FButtonStyle &ButtonStyle()
{
    static FButtonStyle Style = [] {
        FButtonStyle V;
        V.SetNormal(FSlateColorBrush(PanelRaised));
        V.SetHovered(FSlateColorBrush(Hex(TEXT("505050"))));
        V.SetPressed(FSlateColorBrush(FicsitOrange));
        V.SetDisabled(FSlateColorBrush(Hex(TEXT("242424"))));
        V.SetNormalPadding(FMargin(10, 5));
        V.SetPressedPadding(FMargin(10, 5));
        return V;
    }();
    return Style;
}
const FEditableTextBoxStyle &InputStyle()
{
    static FEditableTextBoxStyle Style = [] {
        auto V = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>(TEXT("NormalEditableTextBox"));
        V.SetFont(Font(22)).SetForegroundColor(TextPrimary).SetFocusedForegroundColor(TextPrimary).SetBackgroundColor(FLinearColor::White).SetPadding(FMargin(12, 8));
        V.SetBackgroundImageNormal(FSlateColorBrush(Hex(TEXT("141414"))));
        V.SetBackgroundImageHovered(FSlateColorBrush(Hex(TEXT("202020"))));
        V.SetBackgroundImageFocused(FSlateColorBrush(Hex(TEXT("3A2F22"))));
        V.SetBackgroundImageReadOnly(FSlateColorBrush(Hex(TEXT("242424"))));
        return V;
    }();
    return Style;
}
TSharedRef<SWidget> Surface(const TSharedRef<SWidget> &Body, FLinearColor Color = Panel, FMargin Padding = FMargin(12))
{
    return SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush(TEXT("GenericWhiteBox"))).BorderBackgroundColor(Color).Padding(Padding)[Body];
}
TSharedRef<SWidget> Action(const FText &Label, TFunction<FReply()> Callback, bool bPrimary = false)
{
    return SNew(SButton)
        .ButtonStyle(&ButtonStyle())
        .ContentPadding(FMargin(10, 5))
        .ButtonColorAndOpacity(bPrimary ? FicsitOrange : FLinearColor::White)
        .HAlign(HAlign_Center)
        .OnClicked_Lambda([Callback] { return Callback(); })
            [SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
                 [SNew(STextBlock).Text(Label).Font(Font(14)).ColorAndOpacity(TextPrimary)]];
}
} // namespace

UHypermachinesRateWidget::UHypermachinesRateWidget(const FObjectInitializer &ObjectInitializer) : Super(ObjectInitializer)
{
    mSupportsCaching = false;
    mSupportsStacking = false;
    SetIsFocusable(true);
    mUseKeyboard = true;
    mUseMouse = true;
    mCaptureInput = true;
    mDisablePlayerActions = true;
    mDisableBuildGunActions = true;
    mDisablePlayerEquipmentManagement = true;
    mFlushMouseKeysOnOpen = true;
    mDesiredHorizontalAlignment = HAlign_Fill;
    mDesiredVerticalAlignment = VAlign_Fill;
    mDesiredAlignmentSize = FSlateChildSize(ESlateSizeRule::Fill);
}

TSharedRef<SWidget> UHypermachinesRateWidget::RebuildWidget()
{
    const TWeakObjectPtr<AFGBuildableFactory> Machine = Cast<AFGBuildableFactory>(mInteractObject);
    const FKind *Kind = KindOf(Machine.Get());
    const FText Name = Kind ? KindName(*Kind) : FText::GetEmpty();
    const auto PerMinute = [Machine] {
        AHypermachinesSubsystem *Subsystem = Machine.IsValid() ? Store(Machine.Get()) : nullptr;
        return FMath::RoundToInt(Subsystem ? Subsystem->FluxRate(Machine.Get()) : 0.f);
    };
    const auto TitleBar = Surface(
        SNew(SHorizontalBox) + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(16, 0)[Text(Name, 18)] +
            SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(54).HeightOverride(42)[Action(FText::FromString(TEXT("×")), [this] { return Close(); })]],
        Hex(TEXT("3E3E3E")), FMargin(0));
    const auto Identity = Surface(
        SNew(SHorizontalBox) +
            SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Text(NSLOCTEXT("Hypermachines", "BoxNow", "Current rate"), 16)] +
            SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock).Font(Font(14, true)).ColorAndOpacity(FicsitOrange).Text_Lambda([PerMinute, Units = Kind ? Kind->Machine->Kind : EMachine::Manufacturer] {
                return FText::Format(Units == EMachine::Geothermal ? NSLOCTEXT("Hypermachines", "BoxRateMW", "{0} MW")
                                     : Units == EMachine::Storage  ? NSLOCTEXT("Hypermachines", "BoxRateMWh", "{0} MWh")
                                                                : NSLOCTEXT("Hypermachines", "BoxRate", "{0} / MIN"),
                                     FText::AsNumber(PerMinute()));
            })],
        PanelRaised, FMargin(16, 10));
    // The tier rates, then the Flux's most.
    auto Presets = SNew(SHorizontalBox);
    for (int32 Tier = 0; Tier <= Tiers; ++Tier)
    {
        const int32 Preset = FMath::RoundToInt(!Kind ? 0.f : Tier == Tiers ? Kind->Most() : Kind->RateOf(Tier));
        Presets->AddSlot().FillWidth(1).Padding(0, 0, Tier == Tiers ? 0 : 4, 0)[Action(FText::AsNumber(Preset), [this, Preset] {
            if (Field)
                Field->SetText(FText::FromString(FString::FromInt(Preset)));
            return FReply::Handled();
        })];
    }
    const FText Most = FText::AsNumber(int32(Kind ? Kind->Most() : FluxMax));
    const bool bPump = Kind && Kind->IsPump(), bPipes = Kind && Kind->Machine->Kind == EMachine::FluidManufacturer;
    const EMachine Of = Kind ? Kind->Machine->Kind : EMachine::Manufacturer;
    const FText Hint =
        Of == EMachine::Generator ? FText::Format(NSLOCTEXT("Hypermachines", "BoxHintGenerator", "{1} burnt a minute (m³ for a fluid); the power follows. Up to {0}."), Most, FuelName(*Kind))
        : Of == EMachine::Geothermal ? FText::Format(NSLOCTEXT("Hypermachines", "BoxHintGeothermal", "MW on average on a normal geyser. Up to {0}."), Most)
        : Of == EMachine::Pressurizer ? FText::Format(NSLOCTEXT("Hypermachines", "BoxHintPressurizer", "m³ a minute from each extractor on its well, on any node. Up to {0}."), Most)
        : Of == EMachine::Collector ? FText::Format(NSLOCTEXT("Hypermachines", "BoxHintCollector", "m³ collected a minute, out of the air. Up to {0}."), Most)
        : Of == EMachine::Sink ? FText::Format(NSLOCTEXT("Hypermachines", "BoxHintSink", "Items sunk a minute from its belt. Up to {0}."), Most)
        : Of == EMachine::Storage ? FText::Format(NSLOCTEXT("Hypermachines", "BoxHintStorage", "MWh it stores; it charges at up to as many MW. Up to {0}. Typing less than it holds loses the rest."), Most)
        : bPump                   ? FText::Format(NSLOCTEXT("Hypermachines", "BoxHintPump", "m³ pumped a minute, from water or any node. Up to {0}."), Most)
        : Kind && Kind->IsMiner() ? FText::Format(NSLOCTEXT("Hypermachines", "BoxHintMiner", "Items mined a minute, on any node. Up to {0}."), Most)
        : bPipes ? FText::Format(NSLOCTEXT("Hypermachines", "BoxHintFluidManufacturer", "Items or m³ a minute through the machine's busiest input or output. Up to {0}, or {1} m³ on a pipe."),
                                 Most, FText::AsNumber(int32(PipeRates[Tiers - 1])))
                 : FText::Format(NSLOCTEXT("Hypermachines", "BoxHintManufacturer", "Items a minute through the machine's busiest input or output. Up to {0}."), Most);
    const FText Label = bPump                       ? NSLOCTEXT("Hypermachines", "BoxLabelPump", "RATE (M³ PER MINUTE)")
                        : Of == EMachine::Geothermal ? NSLOCTEXT("Hypermachines", "BoxLabelGeothermal", "POWER (MW)")
                        : Of == EMachine::Storage    ? NSLOCTEXT("Hypermachines", "BoxLabelStorage", "CAPACITY (MWH)")
                        : bPipes || Of == EMachine::Generator ? NSLOCTEXT("Hypermachines", "BoxLabelFluidManufacturer", "RATE (ITEMS OR M³ PER MINUTE)")
                                 : NSLOCTEXT("Hypermachines", "BoxLabel", "RATE (ITEMS PER MINUTE)");
    const auto Body =
        SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)[Text(Label, 12, TextMuted, true)] +
        SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)[SAssignNew(Field, SEditableTextBox)
                                                                   .Style(&InputStyle())
                                                                   .Text(FText::FromString(FString::FromInt(PerMinute())))
                                                                   .SelectAllTextWhenFocused(true)
                                                                   // The Use key, still held from opening the window, repeats into the field, and a letter makes the number unreadable.
                                                                   .OnKeyCharHandler_Lambda([](const FGeometry &, const FCharacterEvent &Key) { return FChar::IsAlpha(Key.GetCharacter()) ? FReply::Handled() : FReply::Unhandled(); })
                                                                   .OnTextCommitted_Lambda([this](const FText &, ETextCommit::Type Type) {
                                                                       if (Type == ETextCommit::OnEnter)
                                                                           Apply();
                                                                   })] +
        SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)[Presets] + SVerticalBox::Slot().AutoHeight()[Text(Hint, 12, TextMuted)];
    const auto Footer = Surface(
        SNew(SHorizontalBox) +
            SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 10, 0)[SNew(SBox).MinDesiredWidth(140)[Action(NSLOCTEXT("Hypermachines", "BoxSet", "Set rate"), [this] { return Apply(); }, true)]] +
            SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 10, 0)[Action(NSLOCTEXT("Hypermachines", "BoxMachine", "Machine menu"), [this] { return MachineMenu(); })] +
            SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Text(NSLOCTEXT("Hypermachines", "BoxKeys", "Enter to set · E or Esc to close"), 12, TextMuted)] +
            SHorizontalBox::Slot().AutoWidth()[Action(NSLOCTEXT("Hypermachines", "BoxCancel", "Cancel"), [this] { return Close(); })],
        PanelRaised, FMargin(14, 10));
    const auto Window = SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight()[TitleBar] +
                        SVerticalBox::Slot().AutoHeight()[Surface(SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight()[Identity] +
                                                                      SVerticalBox::Slot().AutoHeight().Padding(0, 8)[Surface(Body, PanelRaised, FMargin(20))] +
                                                                      SVerticalBox::Slot().AutoHeight()[Footer],
                                                                  Panel, FMargin(8))];
    SAssignNew(ContentRoot, SBox)[SNew(SOverlay) + SOverlay::Slot()[Surface(SNullWidget::NullWidget, FLinearColor(0, 0, 0, .38f), FMargin(0))] +
                                  SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(48)[SNew(SBox).WidthOverride(600)[Window]]];
    return ContentRoot.ToSharedRef();
}

void UHypermachinesRateWidget::NativeConstruct()
{
    Super::NativeConstruct();
    if (Field)
        FSlateApplication::Get().SetKeyboardFocus(Field);
}

void UHypermachinesRateWidget::ReleaseSlateResources(bool ReleaseChildren)
{
    Super::ReleaseSlateResources(ReleaseChildren);
    ContentRoot.Reset();
    Field.Reset();
}

FReply UHypermachinesRateWidget::Apply()
{
    // Nothing usable, or over the most: say so and keep the box open, the field showing what would be set.
    const double Typed = ParseRate(Field ? Field->GetText().ToString() : FString());
    const FKind *Kind = KindOf(mInteractObject);
    const float Most = Kind ? Kind->Most() : FluxMax;
    if (Field && (Typed < FluxMin || Typed > Most))
    {
        if (Typed > Most)
            Field->SetText(FText::FromString(FString::FromInt(int32(Most))));
        Field->SetError(FText::Format(NSLOCTEXT("Hypermachines", "BoxRange", "Type a rate from {0} to {1}."), FText::AsNumber(int32(FluxMin)), FText::AsNumber(int32(Most))));
        FSlateApplication::Get().SetKeyboardFocus(Field);
        return FReply::Handled();
    }
    auto *Player = Cast<AFGPlayerController>(GetOwningPlayer());
    auto *Machine = Cast<AFGBuildableFactory>(mInteractObject);
    if (auto *Remote = Player && Machine ? Player->GetRemoteCallObjectOfClass<UHypermachinesRemoteCallObject>() : nullptr)
        Remote->Server_SetRate(Machine, float(Typed));
    return Close();
}

FReply UHypermachinesRateWidget::MachineMenu()
{
    AFGBuildable *Machine = Cast<AFGBuildable>(mInteractObject);
    AFGCharacterPlayer *By = Cast<AFGCharacterPlayer>(GetOwningPlayerPawn());
    Close();
    if (Machine && By)
        FHypermachinesHooks::OpenMachineWindow(Machine, By);
    return FReply::Handled();
}

FReply UHypermachinesRateWidget::Close()
{
    if (bClosing)
        return FReply::Handled();
    bClosing = true;
    if (auto *Player = GetOwningPlayer())
        if (auto *HUD = Cast<AFGHUD>(Player->GetHUD()))
            if (auto *GameUI = HUD->GetGameUI())
                GameUI->PopWidget(this);
    SetVisibility(ESlateVisibility::Collapsed);
    if (ContentRoot)
        ContentRoot->SetContent(SNullWidget::NullWidget);
    RemoveFromParent();
    return FReply::Handled();
}

FReply UHypermachinesRateWidget::NativeOnPreviewKeyDown(const FGeometry &Geometry, const FKeyEvent &Key)
{
    const FKey Pressed = Key.GetKey();
    if (Pressed == EKeys::Escape)
        return Close();
    if (!Key.IsRepeat())
    {
        const FText Use = UFGInputLibrary::GetInputActionNameAsText(GetOwningPlayer(), FName(TEXT("PlayerActions_Use")));
        if (Use.IsEmpty() ? Pressed == EKeys::E : UFGInputLibrary::GetAbbreviatedKeyName(Pressed).EqualTo(Use))
            return Close();
    }
    return Super::NativeOnPreviewKeyDown(Geometry, Key);
}

FReply UHypermachinesRateWidget::NativeOnKeyDown(const FGeometry &Geometry, const FKeyEvent &Key)
{
    return Key.GetKey() == EKeys::Escape ? Close() : Super::NativeOnKeyDown(Geometry, Key);
}

IMPLEMENT_MODULE(FDefaultGameModuleImpl, Hypermachines)

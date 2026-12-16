// Hypermachines: Hyperminers and Hypersmelters in six tiers to match Hyperbelt's, and a Flux of each that runs at a typed rate
// up to 240,000 a minute. Each tier is a MAM research in the Hypermachines tree.
//
// The game finishes at most one production cycle per machine per factory step (about 3,600 a minute on a 30 Hz server). Miners
// already finish several, so a Hyperminer just gets more items per cycle and a shorter cycle. A Hypersmelter instead runs in
// batches: every cycle due in a step is done in one go, with slots far over the stack size (research/findings.md).
#include "Hypermachines.h"
#include "Brushes/SlateColorBrush.h"
#include "Buildables/FGBuildableManufacturer.h"
#include "Buildables/FGBuildableResourceExtractor.h"
#include "FGFactoryConnectionComponent.h"
#include "Resources/FGExtractableResourceInterface.h"
#include "Resources/FGItemDescriptor.h"
#include "Resources/FGPowerShardDescriptor.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FGCharacterPlayer.h"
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
#if HYPERMACHINES_SELFTEST
#include <atomic>
#endif

DEFINE_LOG_CATEGORY(LogHypermachines);

namespace
{
// Tiers Mk.1 to Mk.6, as Hyperbelt's belts, then the Flux (Tier 6).
constexpr int32 Tiers = 6;
constexpr float TierRates[Tiers] = {2400.f, 10000.f, 30000.f, 60000.f, 90000.f, 120000.f};
constexpr float FluxMax = 240000.f, FluxMin = 1.f, FluxDefault = 2400.f;
// Slot size for a Hypermachine's items: a few frames of a 240,000 a minute machine (133 items a frame at 30 Hz).
constexpr int32 BigSlot = 10000;

struct FKind
{
    bool bMiner = false;
    int32 Tier = 0; // Tiers for the Flux
};
TMap<const UClass *, FKind> Kinds; // filled at startup, read only after

// Power: the vanilla building's draw scaled by rate^0.6 (Mk3 miner 45 MW at 240/min, smelter 4 MW at 30/min), whole MW.
// Bigger machines cost less per item; a 240,000/min Flux miner draws 2,839 MW against 45 GW for the 1,000 Mk3s it replaces.
// ponytail: exponent is a first pass, balance once played.
constexpr float PowerExponent = .6f;
float PowerFor(const FKind &Kind, float Rate)
{
    const float Base = Kind.bMiner ? 45.f : 4.f, BaseRate = Kind.bMiner ? 240.f : 30.f;
    return FMath::Max(1.f, float(FMath::RoundToInt(Base * FMath::Pow(FMath::Max(Rate, 0.f) / BaseRate, PowerExponent))));
}
const FKind *KindOf(const UObject *Machine) { return Machine ? Kinds.Find(Machine->GetClass()) : nullptr; }
bool IsFlux(const UObject *Machine)
{
    const FKind *Kind = KindOf(Machine);
    return Kind && Kind->Tier == Tiers;
}
FText KindName(const FKind &Kind)
{
    const FText Machine = Kind.bMiner ? NSLOCTEXT("Hypermachines", "Miner", "Hyperminer") : NSLOCTEXT("Hypermachines", "Smelter", "Hypersmelter");
    return Kind.Tier == Tiers ? FText::Format(NSLOCTEXT("Hypermachines", "FluxName", "{0} Flux"), Machine)
                              : FText::Format(NSLOCTEXT("Hypermachines", "TierName", "{0} Mk.{1}"), Machine, FText::AsNumber(Kind.Tier + 1));
}

AHypermachinesSubsystem *Store(const UObject *Context)
{
    UWorld *World = Context ? Context->GetWorld() : nullptr;
    USubsystemActorManager *Manager = World ? World->GetSubsystem<USubsystemActorManager>() : nullptr;
    return Manager ? Manager->GetSubsystemActor<AHypermachinesSubsystem>() : nullptr;
}

// A smelter's batch: its recipe's amounts. Never changed once made: a new recipe gets a new batch, and a factory worker still
// holding the old one keeps it alive. The batch's progress is the machine's own (saved, and shown in its window).
struct FBatch
{
    TSubclassOf<UFGRecipe> Recipe;
    TArray<FItemAmount> In, Out;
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

int64 CyclesPossible(AFGBuildableManufacturer *M, const FBatch &B, int64 Want)
{
    UFGInventoryComponent *In = M->GetInputInventory(), *Out = M->GetOutputInventory();
    if (!In || !Out || !B.In.Num() || Out->GetSizeLinear() < B.Out.Num())
        return 0;
    for (const FItemAmount &A : B.In)
        Want = FMath::Min<int64>(Want, In->GetNumItems(A.ItemClass) / FMath::Max(1, A.Amount));
    for (int32 I = 0; I < B.Out.Num(); ++I)
        Want = FMath::Min<int64>(Want, (Out->GetSlotSize(I, B.Out[I].ItemClass) - AtIndex(Out, I)) / FMath::Max(1, B.Out[I].Amount));
    return FMath::Max<int64>(Want, 0);
}

void GrowSlots(UFGInventoryComponent *Inventory)
{
    // Fluid slots are already sized in thousandths of a m³; never shrink one.
    for (int32 J = 0; Inventory && J < Inventory->GetSizeLinear(); ++J)
        if (Inventory->GetSlotSize(J, nullptr) < BigSlot)
            Inventory->AddArbitrarySlotSize(J, BigSlot);
}

// Set a float only when it moved, so clients and the factory tick see few writes.
bool Update(float &Field, float Value)
{
    if (FMath::IsNearlyEqual(Field, Value, FMath::Abs(Value) * 1e-4f))
        return false;
    Field = Value;
    return true;
}

// The Flux rate on the clipboard, with the settings object the game made for that copy.
TWeakObjectPtr<UFGFactoryClipboardSettings> CopiedSettings;
float CopiedRate = 0.f;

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
    /** Game thread, every frame, on server and clients (whose machine windows show the rate). */
    static void Configure(AFGBuildableFactory *Machine, const FKind &Kind, float Rate)
    {
        // The game keeps a stopped machine stopped for a while, and a started one going; a machine faster than its belts stops
        // and starts every frame and would spend that time idle.
        Machine->mMinimumProducingTime = Machine->mMinimumStoppedTime = 0.f;
        // No clock and no Somersloops (the panel hides both): a tier runs at its rate, the Flux at the typed one. Shards
        // already in a machine stay in its slots and come back when it is dismantled.
        Machine->mCanChangePotential = Machine->mCanChangeProductionBoost = false;
        if (Machine->HasAuthority())
        {
            if (Machine->GetPendingPotential() != 1.f)
                Machine->SetPendingPotential(1.f);
            if (Machine->GetPendingProductionBoost() != Machine->GetMinProductionBoost())
                Machine->SetPendingProductionBoost(Machine->GetMinProductionBoost());
        }
        // Not saved or replicated: clients work it out from the same rate. A Flux follows its typed rate.
        if (Update(Machine->mPowerConsumption, PowerFor(Kind, Rate)) && Machine->GetPowerInfo())
            Machine->RecalculateProducingPowerConsumption();
        if (Kind.bMiner)
            ConfigureMiner(Cast<AFGBuildableResourceExtractor>(Machine), Kind, Rate);
        else
            ConfigureSmelter(Cast<AFGBuildableManufacturer>(Machine), Rate);
    }

    /** The build menu's figure and every new machine's starting draw. A new Flux starts at the last rate typed, so its figure
     * follows that (the subsystem's tick keeps it current, on server and clients). */
    static void SetDefaultPower(const UClass *Buildable, const FKind &Kind, float Rate)
    {
        if (AFGBuildableFactory *Default = Buildable->GetDefaultObject<AFGBuildableFactory>())
            Default->mPowerConsumption = PowerFor(Kind, Rate);
    }

    static void ConfigureMiner(AFGBuildableResourceExtractor *Miner, const FKind &Kind, float Rate)
    {
        if (!Miner)
            return;
        // A miner adds at most a stack (100 ore) a cycle, but runs as many cycles as a step has time for: up to 100 items
        // a cycle, about 0.1 s or shorter.
        const int32 Items = FMath::Clamp(FMath::CeilToInt(Rate / 600.f), 1, 100);
        const float Cycle = Items * 60.f / Rate;
        Miner->mItemsPerCycle = Items;
        // The game caches the cycle with purity and clock applied, and works it out again only when those change.
        if (Kind.Tier != Tiers)
        {
            if (Update(Miner->mExtractCycleTime, Cycle))
                Miner->CalculateProductionCycleTime();
        }
        else if (!FMath::IsNearlyEqual(Miner->GetProductionCycleTime(), Cycle, Cycle * 1e-3f))
        {
            // The Flux makes the typed rate on any node: undo what purity does to the cycle.
            Miner->mExtractCycleTime = Cycle;
            Miner->CalculateProductionCycleTime();
            const float Effective = Miner->GetProductionCycleTime();
            if (Effective > 0.f && FMath::IsFinite(Effective))
            {
                Miner->mExtractCycleTime = Cycle * Cycle / Effective;
                Miner->CalculateProductionCycleTime();
            }
        }
        GrowSlots(Miner->GetOutputInventory());
    }

    static void ConfigureSmelter(AFGBuildableManufacturer *Smelter, float Rate)
    {
        TSubclassOf<UFGRecipe> Recipe = Smelter ? Smelter->GetCurrentRecipe() : nullptr;
        if (!Recipe)
            return;
        const TArray<FItemAmount> Products = UFGRecipe::GetProducts(Recipe);
        const float Duration = UFGRecipe::GetManufacturingDuration(Recipe);
        if (!Products.Num() || Duration <= 0.f)
            return;
        // The rate is of the recipe's first product.
        const float Speed = Rate / (60.f / Duration * FMath::Max(1, Products[0].Amount));
        Update(Smelter->mManufacturingSpeed, Speed);
        GrowSlots(Smelter->GetInputInventory());
        GrowSlots(Smelter->GetOutputInventory());
        if (!Smelter->HasAuthority())
            return;
        if (BatchOf(Smelter))
            return;
        auto Batch = MakeShared<FBatch, ESPMode::ThreadSafe>();
        Batch->In = UFGRecipe::GetIngredients(Smelter, Recipe);
        Batch->Out = Products;
        Batch->Recipe = Recipe;
        FWriteScopeLock Lock(BatchLock);
        Batches.Add(Smelter, Batch);
    }

    static void BatchTick(AFGBuildableManufacturer *M, const FBatch &B, float Dt)
    {
        // The game applies Configure's boost reset only when a machine starts, and a batch machine rarely stops. Products
        // ignore the boost; this keeps the window's numbers right.
        if (M->GetPendingProductionBoost() != M->GetCurrentProductionBoost())
            M->SetCurrentProductionBoost(M->GetPendingProductionBoost());
        float Progress = M->mCurrentManufacturingProgress + Dt / FMath::Max(M->GetProductionCycleTime(), 1e-6f);
        const int64 N = CyclesPossible(M, B, FMath::FloorToInt64(Progress));
        if (N > 0)
        {
            for (const FItemAmount &A : B.In)
                M->GetInputInventory()->Remove(A.ItemClass, int32(N * A.Amount));
            for (int32 I = 0; I < B.Out.Num(); ++I)
                M->GetOutputInventory()->AddStackToIndex(I, FInventoryStack(int32(N * B.Out[I].Amount), B.Out[I].ItemClass), true);
            Progress -= N;
        }
        // Starved or blocked: wait with at most one cycle ready, as the game does, rather than bank time for a burst.
        M->mCurrentManufacturingProgress = FMath::Min(Progress, 1.f);
    }

#if HYPERMACHINES_SELFTEST
    static void ForcePotential(AFGBuildableFactory *Machine, float Potential)
    {
        if (Machine)
            Machine->mPendingPotential = Machine->mCurrentPotential = Potential;
    }
#endif

    static void Forget(const TSet<const AFGBuildableFactory *> &Live)
    {
        FWriteScopeLock Lock(BatchLock);
        for (auto It = Batches.CreateIterator(); It; ++It)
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
                                               {
                                                   const FItemAmount &A = B->In[Slot];
                                                   FInventoryItem Item;
                                                   float Offset = 0.f;
                                                   for (int32 Room = In->GetSlotSize(Slot, A.ItemClass) - AtIndex(In, Slot); Room > 0 && Port->Factory_GrabOutput(Item, Offset, A.ItemClass); --Room)
                                                       In->AddStackToIndex(Slot, FInventoryStack(1, A.ItemClass), true);
                                               }
                                           }
                                       });
        // A miner finishes at most one cycle a step, drops the time left over, and produces only while its output holds less
        // than a stack, so it can't run ahead of what is taken out each frame. Once started, a Hyperminer adds its ore itself:
        // every cycle due, up to the room in its (bigger) output slot. Nodes never run out, so nothing is taken from them.
        SUBSCRIBE_METHOD_VIRTUAL(AFGBuildableResourceExtractor::Factory_TickProducing, GetMutableDefault<AFGBuildableResourceExtractor>(),
                                 [](auto &Scope, auto *Self, float Dt) {
                                     const FKind *Kind = KindOf(Self);
                                     auto *Miner = static_cast<AFGBuildableResourceExtractor *>(Self);
                                     const bool bOurs = Kind && Kind->bMiner && Miner->HasAuthority() && Miner->IsStartupComplete();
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
                    CopiedSettings = Settings, CopiedRate = Subsystem->FluxRate(static_cast<const AFGBuildableFactory *>(Self));
        };
        const auto Pasted = [](AFGBuildableFactory *Self, UFGFactoryClipboardSettings *Settings, AFGPlayerController *Player) {
            if (!IsFlux(Self) || !Settings || Settings != CopiedSettings.Get())
                return;
            if (Self->HasAuthority())
            {
                if (AHypermachinesSubsystem *Subsystem = Store(Self))
                    Subsystem->SetFluxRate(Self, CopiedRate);
            }
            else if (auto *Remote = Player ? Player->GetRemoteCallObjectOfClass<UHypermachinesRemoteCallObject>() : nullptr)
                Remote->Server_SetRate(Self, CopiedRate);
        };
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
        // A clipboard copied from a vanilla machine carries its clock and shards: a Hypermachine takes only the recipe.
        SUBSCRIBE_METHOD_VIRTUAL(UFGManufacturerClipboardRCO::Server_PasteSettings_Implementation, GetMutableDefault<UFGManufacturerClipboardRCO>(),
                                 [](auto &Scope, UFGManufacturerClipboardRCO *Self, AFGBuildableManufacturer *M, AFGCharacterPlayer *By, TSubclassOf<UFGRecipe> Recipe, float,
                                    float, TSubclassOf<UFGPowerShardDescriptor>, TSubclassOf<UFGPowerShardDescriptor>) {
                                     if (KindOf(M))
                                         Scope(Self, M, By, Recipe, 1.f, 1.f, nullptr, nullptr);
                                 });
        SUBSCRIBE_METHOD_VIRTUAL(UFGResourceExtractorClipboardRCO::Server_PasteSettings_Implementation, GetMutableDefault<UFGResourceExtractorClipboardRCO>(),
                                 [](auto &Scope, UFGResourceExtractorClipboardRCO *Self, AFGBuildableResourceExtractorBase *X, AFGCharacterPlayer *By, float, float,
                                    TSubclassOf<UFGPowerShardDescriptor>, TSubclassOf<UFGPowerShardDescriptor>) {
                                     if (KindOf(X))
                                         Scope(Self, X, By, 1.f, 1.f, nullptr, nullptr);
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
#endif
    }

    /** Server: a Flux built over Old starts at Old's rate. */
    static void KeepRate(AFGBuildableResourceExtractor *Old, AFGBuildableFactory *New)
    {
        if (AHypermachinesSubsystem *Subsystem = Old && IsFlux(New) ? Store(New) : nullptr)
            Subsystem->SetFluxRate(New, IsFlux(Old) ? Subsystem->FluxRate(Old)
                                                   : 60.f * Old->GetNumExtractedItemsPerCycle() / FMath::Max(Old->GetProductionCycleTime(), 1e-4f));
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

// Names, descriptions, costs and the unlock onto the generated classes (scripts/make-assets.py).
void SetUp()
{
    struct FMachine
    {
        const TCHAR *Asset, *VanillaDescriptor;
        bool bMiner;
    };
    const FMachine Machines[] = {{TEXT("Hyperminer"), TEXT("MinerMk3/Desc_MinerMk3.Desc_MinerMk3_C"), true},
                                 {TEXT("Hypersmelter"), TEXT("SmelterMk1/Desc_SmelterMk1.Desc_SmelterMk1_C"), false}};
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
    // One research per tier, unlocking that tier of every machine.
    UHypermachinesUnlock *Unlocks[Tiers + 1] = {};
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
        const FText Both = FText::Format(NSLOCTEXT("Hypermachines", "ResearchMachines", "the {0} and {1}"), KindName({true, Tier}), KindName({false, Tier}));
        Node->GetDefaultObject<UHypermachinesResearch>()->Setup(
            Tier == Tiers ? NSLOCTEXT("Hypermachines", "ResearchFluxName", "Hypermachines Flux")
                          : FText::Format(NSLOCTEXT("Hypermachines", "ResearchName", "Hypermachines Mk.{0}"), FText::AsNumber(Tier + 1)),
            Tier == Tiers ? FText::Format(NSLOCTEXT("Hypermachines", "ResearchFluxInfo", "Unlocks {0}: the rate you type, up to {1} a minute."), Both,
                                          FText::AsNumber(int32(FluxMax)))
                          : FText::Format(NSLOCTEXT("Hypermachines", "ResearchInfo", "Unlocks {0}: {1} a minute."), Both, FText::AsNumber(int32(TierRates[Tier]))),
            Research[Tier], Icon(Tier));
    }
    for (const FMachine &Machine : Machines)
        for (int32 Tier = 0; Tier <= Tiers; ++Tier)
        {
            const FString Asset = FString(Machine.Asset) + TierSuffix(Tier);
            UClass *Buildable = Load(TEXT("Build_") + Asset), *Descriptor = Load(TEXT("Desc_") + Asset), *Recipe = Load(TEXT("Recipe_") + Asset);
            UClass *Vanilla = LoadClass<UObject>(nullptr, *(FString(VanillaFactory) + Machine.VanillaDescriptor));
            if (!Buildable || !Descriptor || !Recipe)
            {
                UE_LOG(LogHypermachines, Error, TEXT("Could not load %s; it will not be buildable"), *Asset);
                continue;
            }
            // Keep them loaded: an unreferenced Blueprint class is collected between worlds and comes back vanilla.
            for (UClass *Class : {Buildable, Descriptor, Recipe})
                Class->AddToRoot();
            const FKind Kind{Machine.bMiner, Tier};
            Kinds.Add(Buildable, Kind);
            FHypermachinesHooks::SetDefaultPower(Buildable, Kind, Tier == Tiers ? FluxDefault : TierRates[Tier]);
            const FText Name = KindName(Kind);
            const FText Rate = FText::AsNumber(int32(Tier == Tiers ? FluxMax : TierRates[Tier]));
            const FText Description =
                Machine.bMiner ? (Tier == Tiers ? FText::Format(NSLOCTEXT("Hypermachines", "MinerFluxInfo",
                                                                          "Mines the rate you type, up to {0} a minute, on any node. Use it to set the rate."), Rate)
                                                : FText::Format(NSLOCTEXT("Hypermachines", "MinerInfo",
                                                                          "Mines {0} a minute on a normal node: half on an impure node, double on a pure one."), Rate))
                               : (Tier == Tiers ? FText::Format(NSLOCTEXT("Hypermachines", "SmelterFluxInfo",
                                                                          "Smelts at the rate you type, up to {0} of its product a minute. Use it to set the rate."), Rate)
                                                : FText::Format(NSLOCTEXT("Hypermachines", "SmelterInfo", "Smelts {0} of its product a minute."), Rate));
            SetText(Buildable->GetDefaultObject(), TEXT("mDisplayName"), Name);
            SetText(Buildable->GetDefaultObject(), TEXT("mDescription"), Description);
            Descriptor->GetDefaultObject<UHypermachinesDescriptor>()->Setup(Buildable, Vanilla, Name, Description, .01f * (Tier + 1));
            Recipe->GetDefaultObject<UHypermachinesRecipe>()->Setup(Descriptor, Build[Tier]);
            if (Unlocks[Tier])
                Unlocks[Tier]->Add(Recipe);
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
            const FText Info = NSLOCTEXT("Hypermachines", "ResearchTreeInfo", "Miners and smelters far faster than vanilla, in six tiers and a Flux.");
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
    DOREPLIFETIME(AHypermachinesSubsystem, LastTyped);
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
    UE_LOG(LogHypermachines, Display, TEXT("%d Flux rates loaded, last set %.0f a minute"), Rates.Num(), LastTyped);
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
    return Found ? Found->PerMinute : LastTyped > 0.f ? LastTyped : FluxDefault;
}

void AHypermachinesSubsystem::SetFluxRate(AFGBuildableFactory *Machine, float PerMinute)
{
    if (!HasAuthority() || !IsValid(Machine) || !IsFlux(Machine) || !FMath::IsFinite(PerMinute))
        return;
    PerMinute = FMath::Clamp(FMath::RoundToFloat(PerMinute), FluxMin, FluxMax);
    if (FHypermachinesRate *Found = Rates.FindByPredicate([Machine](const FHypermachinesRate &Rate) { return Rate.Machine == Machine; }))
        Found->PerMinute = PerMinute;
    else
        Rates.Add({Machine, PerMinute});
    LastTyped = PerMinute;
    UE_LOG(LogHypermachines, Display, TEXT("%s set to %.0f a minute"), *Machine->GetName(), PerMinute);
}

void AHypermachinesSubsystem::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (HasAuthority())
        Rates.RemoveAll([](const FHypermachinesRate &Rate) { return !IsValid(Rate.Machine); });
    // ponytail: every Hypermachine every frame, found by class; fine for hundreds, a registry if saves grow to thousands.
    TSet<const AFGBuildableFactory *> Live;
    for (const auto &[Class, Kind] : Kinds)
    {
        if (Kind.Tier == Tiers)
            FHypermachinesHooks::SetDefaultPower(Class, Kind, LastTyped > 0.f ? LastTyped : FluxDefault);
        for (TActorIterator<AFGBuildableFactory> It(GetWorld(), const_cast<UClass *>(Class)); It; ++It)
            if (It->GetClass() == Class && !It->IsActorBeingDestroyed())
            {
                Live.Add(*It);
                // A new Flux (built, Blueprinted or pasted) starts at the last rate set, and keeps it.
                if (Kind.Tier == Tiers && HasAuthority() && !Rates.ContainsByPredicate([M = *It](const FHypermachinesRate &Rate) { return Rate.Machine == M; }))
                    Rates.Add({*It, FluxRate(*It)});
                FHypermachinesHooks::Configure(*It, Kind, Kind.Tier == Tiers ? FluxRate(*It) : TierRates[Kind.Tier]);
            }
    }
    FHypermachinesHooks::Forget(Live);
}

void UHypermachinesRemoteCallObject::GetLifetimeReplicatedProps(TArray<FLifetimeProperty> &OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(UHypermachinesRemoteCallObject, mForceNetField_UHypermachinesRemoteCallObject);
}

void UHypermachinesRemoteCallObject::Server_SetRate_Implementation(AFGBuildableFactory *Machine, float PerMinute)
{
    if (AHypermachinesSubsystem *Subsystem = Store(this))
        Subsystem->SetFluxRate(Machine, PerMinute);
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
        return FMath::RoundToInt(Subsystem ? Subsystem->FluxRate(Machine.Get()) : FluxDefault);
    };
    const auto TitleBar = Surface(
        SNew(SHorizontalBox) + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(16, 0)[Text(Name, 18)] +
            SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(54).HeightOverride(42)[Action(FText::FromString(TEXT("×")), [this] { return Close(); })]],
        Hex(TEXT("3E3E3E")), FMargin(0));
    const auto Identity = Surface(
        SNew(SHorizontalBox) +
            SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Text(NSLOCTEXT("Hypermachines", "BoxNow", "Current rate"), 16)] +
            SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock).Font(Font(14, true)).ColorAndOpacity(FicsitOrange).Text_Lambda([PerMinute] {
                return FText::Format(NSLOCTEXT("Hypermachines", "BoxRate", "{0} / MIN"), FText::AsNumber(PerMinute()));
            })],
        PanelRaised, FMargin(16, 10));
    // The tier rates, then the Flux's most.
    auto Presets = SNew(SHorizontalBox);
    for (int32 Tier = 0; Tier <= Tiers; ++Tier)
    {
        const int32 Preset = int32(Tier == Tiers ? FluxMax : TierRates[Tier]);
        Presets->AddSlot().FillWidth(1).Padding(0, 0, Tier == Tiers ? 0 : 4, 0)[Action(FText::AsNumber(Preset), [this, Preset] {
            if (Field)
                Field->SetText(FText::FromString(FString::FromInt(Preset)));
            return FReply::Handled();
        })];
    }
    const FText Most = FText::AsNumber(int32(FluxMax));
    const FText Hint = Kind && Kind->bMiner ? FText::Format(NSLOCTEXT("Hypermachines", "BoxHintMiner", "Items mined a minute, on any node. Up to {0}."), Most)
                                            : FText::Format(NSLOCTEXT("Hypermachines", "BoxHintSmelter", "Items of the recipe's product a minute. Up to {0}."), Most);
    const auto Body =
        SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)[Text(NSLOCTEXT("Hypermachines", "BoxLabel", "RATE (ITEMS PER MINUTE)"), 12, TextMuted, true)] +
        SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)[SAssignNew(Field, SEditableTextBox)
                                                                   .Style(&InputStyle())
                                                                   .Text(FText::FromString(FString::FromInt(PerMinute())))
                                                                   .SelectAllTextWhenFocused(true)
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
    FString Digits;
    for (const TCHAR Char : Field ? Field->GetText().ToString() : FString())
        if (FChar::IsDigit(Char))
            Digits.AppendChar(Char);
    // Nothing usable, or over the most: say so and keep the box open, the field showing what would be set.
    const double Typed = Digits.IsEmpty() ? 0 : FCString::Atod(*Digits);
    if (Field && (Typed < FluxMin || Typed > FluxMax))
    {
        if (Typed > FluxMax)
            Field->SetText(FText::FromString(FString::FromInt(int32(FluxMax))));
        Field->SetError(FText::Format(NSLOCTEXT("Hypermachines", "BoxRange", "Type a rate from {0} to {1}."), FText::AsNumber(int32(FluxMin)), FText::AsNumber(int32(FluxMax))));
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

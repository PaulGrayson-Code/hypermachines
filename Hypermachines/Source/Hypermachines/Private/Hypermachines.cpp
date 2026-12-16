// Hypermachines (test build): Hyperminers and Hypersmelters in six tiers to match Hyperbelt's, and a Flux of each that runs at
// a typed rate up to 240,000 a minute.
//
// The game finishes at most one production cycle per machine per factory step (about 3,600 a minute on a 30 Hz server). Miners
// already finish several, so a Hyperminer just gets more items per cycle and a shorter cycle. A Hypersmelter instead runs in
// batches: every cycle due in a step is done in one go, with slots far over the stack size (research/findings.md).
#include "Hypermachines.h"
#include <atomic>
#include "Brushes/SlateColorBrush.h"
#include "Buildables/FGBuildableManufacturer.h"
#include "Buildables/FGBuildableResourceExtractor.h"
#include "FGFactoryConnectionComponent.h"
#include "Resources/FGExtractableResourceInterface.h"
#include "Resources/FGItemDescriptor.h"
#include "Engine/Font.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FGCharacterPlayer.h"
#include "FGHUD.h"
#include "FGInputLibrary.h"
#include "FGInventoryComponent.h"
#include "FGPlayerController.h"
#include "FGSchematicManager.h"
#include "Framework/Application/SlateApplication.h"
#include "Containers/Ticker.h"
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

DEFINE_LOG_CATEGORY(LogHypermachines);

namespace
{
// Tiers Mk.1 to Mk.6, as Hyperbelt's belts, then the Flux (Kind 6).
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

// A smelter's batch: its recipe's amounts, with fractions of boosted products carried to the next batch.
struct FBatch
{
    TSubclassOf<UFGRecipe> Recipe;
    TArray<FItemAmount> In, Out;
    TArray<double> Carry;
    float Progress = 0.f;
};
// Per smelter. Production ticks read this on the game's factory workers; the subsystem adds and drops entries on the game
// thread, so the map is behind a lock. ponytail: an entry is rebuilt in place when its recipe changes, which could race that
// machine's own tick in the same instant; a per-entry lock if it ever shows.
FRWLock BatchLock;
TMap<const AFGBuildableFactory *, TUniquePtr<FBatch>> Batches;
FBatch *BatchOf(const AFGBuildableFactory *Machine)
{
    FReadScopeLock Lock(BatchLock);
    const TUniquePtr<FBatch> *Found = Batches.Find(Machine);
    return Found && (*Found)->Recipe && static_cast<const AFGBuildableManufacturer *>(Machine)->GetCurrentRecipe() == (*Found)->Recipe ? Found->Get() : nullptr;
}

// Per Hyperminer: production time not yet spent on a cycle. Entries are made on the game thread (Configure), values written
// by that miner's own tick.
TMap<const AFGBuildableFactory *, float> Spares;
std::atomic<int64> MinerSlices{0}; // self-test: miner ticks taken over
float *SpareOf(const AFGBuildableFactory *Machine)
{
    FReadScopeLock Lock(BatchLock);
    return Spares.Find(Machine);
}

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
    const double Boost = FMath::Max(1.f, M->GetCurrentProductionBoost());
    for (int32 I = 0; I < B.Out.Num(); ++I)
        Want = FMath::Min<int64>(Want, int64((Out->GetSlotSize(I, B.Out[I].ItemClass) - AtIndex(Out, I) - B.Carry[I]) / (FMath::Max(1, B.Out[I].Amount) * Boost)));
    return FMath::Max<int64>(Want, 0);
}

void BatchTick(AFGBuildableManufacturer *M, FBatch &B, float Dt)
{
    // The game applies a changed somersloop boost only when a machine starts producing, and a batch machine rarely stops.
    if (M->GetPendingProductionBoost() != M->GetCurrentProductionBoost())
        M->SetCurrentProductionBoost(M->GetPendingProductionBoost());
    B.Progress += Dt / FMath::Max(M->GetProductionCycleTime(), 1e-6f);
    const int64 N = CyclesPossible(M, B, FMath::FloorToInt64(B.Progress));
    if (N > 0)
    {
        for (const FItemAmount &A : B.In)
            M->GetInputInventory()->Remove(A.ItemClass, int32(N * A.Amount));
        const double Boost = FMath::Max(1.f, M->GetCurrentProductionBoost());
        for (int32 I = 0; I < B.Out.Num(); ++I)
        {
            const double Made = N * B.Out[I].Amount * Boost + B.Carry[I];
            const int32 Whole = int32(FMath::FloorToDouble(Made));
            B.Carry[I] = Made - Whole;
            if (Whole > 0)
                M->GetOutputInventory()->AddStackToIndex(I, FInventoryStack(Whole, B.Out[I].ItemClass), true);
        }
        B.Progress -= N;
    }
    // Starved or blocked: wait with at most one cycle ready, as the game does, rather than bank time for a burst.
    B.Progress = FMath::Min(B.Progress, 1.f);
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

bool bBypassUse = false; // the rate box's "Machine menu" button opens the vanilla window through the use hook
FUseState LastUse;

template <typename T> T *Real(T *Received)
{
    // Use hooks land on the interface's stub, before `this` moves back from the interface part to the object (as Hyperbelt).
    const int32 Index = GUObjectArray.ObjectToIndex(Received);
    const FUObjectItem *Item = Index >= 0 ? GUObjectArray.IndexToObject(Index) : nullptr;
    if (Item && Item->GetObject() == Received)
        return Received;
    static const PTRINT Offset = [] {
        const AFGBuildable *Sample = GetDefault<AFGBuildableManufacturer>();
        return PTRINT(static_cast<const IFGUseableInterface *>(Sample)) - PTRINT(Sample);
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
        if (Kind.bMiner)
            ConfigureMiner(Cast<AFGBuildableResourceExtractor>(Machine), Kind, Rate);
        else
            ConfigureSmelter(Cast<AFGBuildableManufacturer>(Machine), Kind, Rate);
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
        if (Miner->HasAuthority() && !SpareOf(Miner))
        {
            FWriteScopeLock Lock(BatchLock);
            Spares.Add(Miner, 0.f);
        }
    }

    static void ConfigureSmelter(AFGBuildableManufacturer *Smelter, const FKind &Kind, float Rate)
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
        FWriteScopeLock Lock(BatchLock);
        TUniquePtr<FBatch> &Batch = Batches.FindOrAdd(Smelter);
        if (Batch && Batch->Recipe == Recipe)
            return;
        Batch = MakeUnique<FBatch>();
        Batch->In = UFGRecipe::GetIngredients(Smelter, Recipe);
        Batch->Out = Products;
        Batch->Carry.Init(0.0, Products.Num());
        Batch->Recipe = Recipe;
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
        for (auto It = Spares.CreateIterator(); It; ++It)
            if (!Live.Contains(It.Key()))
                It.RemoveCurrent();
    }

    static void Install()
    {
#if !WITH_EDITOR
        SUBSCRIBE_METHOD_VIRTUAL(AFGBuildableManufacturer::CanProduce_Implementation, GetMutableDefault<AFGBuildableManufacturer>(),
                                 [](auto &Scope, const AFGBuildableManufacturer *Self) {
                                     if (FBatch *B = BatchOf(Self))
                                     {
                                         auto *M = const_cast<AFGBuildableManufacturer *>(Self);
                                         Scope.Override(CyclesPossible(M, *B, 1) > 0 && Self->AFGBuildableFactory::CanProduce_Implementation());
                                     }
                                 });
        SUBSCRIBE_METHOD_VIRTUAL(AFGBuildableManufacturer::Factory_TickProducing, GetMutableDefault<AFGBuildableManufacturer>(),
                                 [](auto &Scope, auto *Self, float Dt) {
                                     if (FBatch *B = BatchOf(Self))
                                     {
                                         Scope.Cancel();
                                         // The base step applies pending clock and somersloop changes; keep it.
                                         Self->AFGBuildableFactory::Factory_TickProducing(Dt);
                                         BatchTick(static_cast<AFGBuildableManufacturer *>(Self), *B, Dt);
                                     }
                                 });
        // A machine takes from its belts only while an input holds less than a stack, so it can't take more than about a stack a
        // frame (180,000 a minute at 30 Hz). After the game's own collect, a Hypersmelter goes on taking each ingredient from its
        // belts until its bigger slots are full.
        SUBSCRIBE_METHOD_VIRTUAL_AFTER(AFGBuildableManufacturer::Factory_CollectInput_Implementation, GetMutableDefault<AFGBuildableManufacturer>(),
                                       [](auto *Self) {
                                           FBatch *B = BatchOf(Self);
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
                                     float *Spare = Kind && Kind->bMiner && Miner->IsStartupComplete() ? SpareOf(Self) : nullptr;
                                     IFGExtractableResourceInterface *Node = Spare ? Miner->GetExtractableResource().GetInterface() : nullptr;
                                     TSubclassOf<UFGItemDescriptor> Ore = Node ? TSubclassOf<UFGItemDescriptor>(Node->GetResourceClass()) : nullptr;
                                     UFGInventoryComponent *Out = Miner->GetOutputInventory();
                                     if (!Ore || !Out || UFGItemDescriptor::GetForm(Ore) != EResourceForm::RF_SOLID)
                                         return;
                                     Scope.Cancel();
                                     ++MinerSlices;
                                     const float Cycle = FMath::Max(Self->GetProductionCycleTime(), 1e-4f);
                                     const int32 Items = FMath::Max(1, Miner->GetNumExtractedItemsPerCycle());
                                     *Spare += Dt;
                                     const int32 Room = (Out->GetSlotSize(0, Ore) - AtIndex(Out, 0)) / Items;
                                     const int32 Cycles = FMath::Min(FMath::FloorToInt(*Spare / Cycle), Room);
                                     if (Cycles > 0)
                                     {
                                         Out->AddStackToIndex(0, FInventoryStack(Cycles * Items, Ore), true);
                                         *Spare -= Cycles * Cycle;
                                     }
                                     // Blocked: no time banked for a burst, as the game does.
                                     *Spare = FMath::Min(*Spare, Cycle);
                                 });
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
    auto *Unlock = Cast<UHypermachinesUnlock>(UFGSchematic::GetUnlocks(UHypermachinesSchematic::StaticClass())[0]);
    for (const FMachine &Machine : Machines)
        for (int32 Tier = 0; Tier <= Tiers; ++Tier)
        {
            const FString Asset = FString(Machine.Asset) + (Tier == Tiers ? FString(TEXT("Flux")) : FString::Printf(TEXT("Mk%d"), Tier + 1));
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
            const FText Name = KindName(Kind);
            const FText Rate = FText::AsNumber(int32(Tier == Tiers ? FluxMax : TierRates[Tier]));
            const FText Description =
                Machine.bMiner ? (Tier == Tiers ? FText::Format(NSLOCTEXT("Hypermachines", "MinerFluxInfo",
                                                                          "Mines the rate you type, up to {0} a minute, on any node at any clock speed. Use it to set the rate."), Rate)
                                                : FText::Format(NSLOCTEXT("Hypermachines", "MinerInfo",
                                                                          "Mines {0} a minute on a normal node at 100%: half on an impure node, double on a pure one."), Rate))
                               : (Tier == Tiers ? FText::Format(NSLOCTEXT("Hypermachines", "SmelterFluxInfo",
                                                                          "Smelts at the rate you type, up to {0} of its product a minute, at any clock speed. Use it to set the rate."), Rate)
                                                : FText::Format(NSLOCTEXT("Hypermachines", "SmelterInfo", "Smelts {0} of its product a minute at 100%."), Rate));
            SetText(Buildable->GetDefaultObject(), TEXT("mDisplayName"), Name);
            SetText(Buildable->GetDefaultObject(), TEXT("mDescription"), Description);
            Descriptor->GetDefaultObject<UHypermachinesDescriptor>()->Setup(Buildable, Vanilla, Name, Description, .01f * (Tier + 1));
            // ponytail: one cost per machine for the test build; tiers and a MAM tree when it is balanced.
            Recipe->GetDefaultObject<UHypermachinesRecipe>()->Setup(
                Descriptor, Machine.bMiner ? Items({{TEXT("ModularFrame"), 5}, {TEXT("Motor"), 5}, {TEXT("Cable"), 20}})
                                           : Items({{TEXT("IronPlateReinforced"), 5}, {TEXT("Rotor"), 5}, {TEXT("Cable"), 20}}));
            if (Unlock)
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
    mUnlocks.Add(CreateDefaultSubobject<UHypermachinesUnlock>(TEXT("HypermachinesRecipes")));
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

void AHypermachinesSubsystem::Unlock()
{
    AFGSchematicManager *Manager = AFGSchematicManager::Get(GetWorld());
    if (!Manager)
    {
        // The schematic manager can spawn after mod subsystems; try again shortly.
        GetWorldTimerManager().SetTimer(Retry, this, &AHypermachinesSubsystem::Unlock, 1.f, false);
        return;
    }
    if (!Manager->IsSchematicPurchased(UHypermachinesSchematic::StaticClass()))
        Manager->GiveAccessToSchematic(UHypermachinesSchematic::StaticClass(), nullptr,
                                       ESchematicUnlockFlags::Force | ESchematicUnlockFlags::SuppressNarrativeMessages | ESchematicUnlockFlags::BlockTelemetry);
}

float AHypermachinesSubsystem::FluxRate(const AFGBuildableFactory *Machine) const
{
    const FHypermachinesRate *Found = Rates.FindByPredicate([Machine](const FHypermachinesRate &Rate) { return Rate.Machine == Machine; });
    return Found ? Found->PerMinute : FluxDefault;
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
        for (TActorIterator<AFGBuildableFactory> It(GetWorld(), const_cast<UClass *>(Class)); It; ++It)
            if (It->GetClass() == Class && !It->IsActorBeingDestroyed())
            {
                Live.Add(*It);
                FHypermachinesHooks::Configure(*It, Kind, Kind.Tier == Tiers ? FluxRate(*It) : TierRates[Kind.Tier]);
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
    auto Presets = SNew(SHorizontalBox);
    for (const int32 Preset : {2400, 10000, 30000, 60000, 120000, 240000})
        Presets->AddSlot().FillWidth(1).Padding(0, 0, Preset == 240000 ? 0 : 6, 0)[Action(FText::AsNumber(Preset), [this, Preset] {
            if (Field)
                Field->SetText(FText::FromString(FString::FromInt(Preset)));
            return FReply::Handled();
        })];
    const FText Hint = Kind && Kind->bMiner
                           ? NSLOCTEXT("Hypermachines", "BoxHintMiner", "Items mined a minute, on any node at any clock speed. Up to 240,000.")
                           : NSLOCTEXT("Hypermachines", "BoxHintSmelter", "Items of the recipe's product a minute, at any clock speed. Up to 240,000.");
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
    auto *Player = Cast<AFGPlayerController>(GetOwningPlayer());
    auto *Machine = Cast<AFGBuildableFactory>(mInteractObject);
    if (auto *Remote = Player && Machine && !Digits.IsEmpty() ? Player->GetRemoteCallObjectOfClass<UHypermachinesRemoteCallObject>() : nullptr)
        Remote->Server_SetRate(Machine, FCString::Atof(*Digits));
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

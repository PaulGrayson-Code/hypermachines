// Throwaway test: how fast can a vanilla machine produce when its speed is raised?
// On a dedicated server, spawns smelters (iron ingot) at several mManufacturingSpeed values, and miners with a short
// mExtractCycleTime and more mItemsPerCycle. Every frame it refills their input and empties their output, counting
// what came out, so the only limit left is the machine's own production loop. Logs items/min against the target.
// Power: the machines have no grid, so Factory_HasPower is hooked to say yes for the machines this test spawned.
#include "AssetRegistry/AssetRegistryModule.h"
#include "Buildables/FGBuildableConveyorBelt.h"
#include "Buildables/FGBuildableManufacturer.h"
#include "Components/SplineComponent.h"
#include "FGFactoryConnectionComponent.h"
#include "Buildables/FGBuildableResourceExtractor.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FGBuildableSubsystem.h"
#include "FGInventoryComponent.h"
#include "FGRecipe.h"
#include "Modules/ModuleManager.h"
#include "Patching/NativeHookManager.h"
#include "Resources/FGItemDescriptor.h"
#include "Resources/FGPowerShardDescriptor.h"
#include "Resources/FGResourceNode.h"
#include "UObject/UObjectIterator.h"
#include <atomic>

DEFINE_LOG_CATEGORY_STATIC(LogMachineSpeedTest, Display, All);

namespace
{
struct FRig
{
    FString Name;
    TWeakObjectPtr<AFGBuildableFactory> Machine;
    UFGInventoryComponent *In = nullptr, *Out = nullptr;
    TSubclassOf<UFGItemDescriptor> InItem;
    double Target = 0;       // items/min if nothing caps it
    int64 Counted = 0;       // items taken out since the window started
    int64 MaxPerFrame = 0;   // most items taken out in one frame
    TArray<TWeakObjectPtr<AFGBuildableFactory>> Watch; // upstream machines: their buffers show where a chain backs up
    // Recipe rigs: every ingredient refilled, every product counted on its own (fluids in m³).
    TArray<TSubclassOf<UFGItemDescriptor>> Ingredients, Products;
    TArray<double> ProductTargets;
    TArray<int64> ProductCounted;
};

TSet<const AFGBuildableFactory *> GTestMachines;
bool GCheckSlices = true;
bool GNoHysteresis = true;
constexpr int32 BigSlot = 5000; // buffer slot size for batch machines, instead of the item's stack size
// Batch production: each step does every whole cycle that is due at once, capped by the ingredients there and the
// room for products, and works out "can produce" fresh rather than from the game's cached flags.
struct FBatch
{
    TArray<FItemAmount> In, Out;
    TArray<double> Carry; // fractional products a somersloop boost has made but not yet added, per product
    float Progress = 0.f; // cycles due, game thread or this machine's own factory tick only
};
TMap<const AFGBuildableFactory *, TUniquePtr<FBatch>> GBatch; // filled on the game thread before any factory tick reads it

int32 AtIndex(UFGInventoryComponent *I, int32 Index)
{
    FInventoryStack S;
    return I->GetStackFromIndex(Index, S) ? S.NumItems : 0;
}

// How many whole cycles the inputs and output room allow right now.
int64 CyclesPossible(AFGBuildableManufacturer *M, const FBatch &B, int64 Want)
{
    UFGInventoryComponent *In = M->GetInputInventory(), *Out = M->GetOutputInventory();
    if (!In || !Out || !B.In.Num())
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
    // The game applies a changed somersloop boost only when a machine starts producing; a batch machine rarely
    // stops, so apply it here (SetCurrentProductionBoost hands itself to the game thread when called off it).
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
            // A somersloop multiplies every product; whole items go out now, the fraction waits for the next batch.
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

void MakeBatch(AFGBuildableManufacturer *M, TSubclassOf<UFGRecipe> R)
{
    TUniquePtr<FBatch> B = MakeUnique<FBatch>();
    B->In = UFGRecipe::GetIngredients(M, R);
    B->Out = UFGRecipe::GetProducts(R);
    B->Carry.Init(0.0, B->Out.Num());
    // Fluid slots are already sized in thousandths of a m³ (the game's own arbitrary sizes): grow those too.
    for (UFGInventoryComponent *I : {M->GetInputInventory(), M->GetOutputInventory()})
        for (int32 J = 0; I && J < I->GetSizeLinear(); ++J)
            I->AddArbitrarySlotSize(J, FMath::Max(BigSlot, I->GetSlotSize(J, nullptr) * 50));
    GBatch.Add(M, MoveTemp(B));
    if (GNoHysteresis)
    {
        // The game keeps a stopped machine stopped for a while (and a started one going) so its effects don't
        // flicker; a machine much faster than its belts stops and starts every frame and spends that time idle.
        UE_LOG(LogMachineSpeedTest, Display, TEXT("%s: min producing %.2f s, min stopped %.2f s -> 0"), *M->GetName(),
               FindFProperty<FFloatProperty>(AFGBuildableFactory::StaticClass(), TEXT("mMinimumProducingTime"))->GetPropertyValue_InContainer(M),
               FindFProperty<FFloatProperty>(AFGBuildableFactory::StaticClass(), TEXT("mMinimumStoppedTime"))->GetPropertyValue_InContainer(M));
        FindFProperty<FFloatProperty>(AFGBuildableFactory::StaticClass(), TEXT("mMinimumProducingTime"))->SetPropertyValue_InContainer(M, 0.f);
        FindFProperty<FFloatProperty>(AFGBuildableFactory::StaticClass(), TEXT("mMinimumStoppedTime"))->SetPropertyValue_InContainer(M, 0.f);
    }
}
TSet<const AFGBuildableFactory *> GSliced; // production split into one slice per cycle due, as a Hyper machine would
TArray<FRig> GRigs;
TWeakObjectPtr<UWorld> GWorld;
double GClock = 0, GWindow = 0;
int64 GFrames = 0;
std::atomic<int64> GTickProducing{0}; // factory ticks run on worker threads
bool GBuilt = false, GWarm = false;

UClass *LoadFirst(std::initializer_list<const TCHAR *> Paths)
{
    for (const TCHAR *Path : Paths)
        if (UClass *C = LoadClass<UObject>(nullptr, Path))
            return C;
    return nullptr;
}

// Finds a Blueprint class by its asset name, wherever the game keeps it.
UClass *FindByName(const FString &AssetName)
{
    IAssetRegistry &Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
    TArray<FAssetData> Assets;
    Registry.GetAssetsByPath(FName("/Game/FactoryGame"), Assets, true);
    for (const FAssetData &A : Assets)
        if (A.AssetName.ToString() == AssetName)
            return LoadClass<UObject>(nullptr, *(A.GetObjectPathString() + TEXT("_C")));
    return nullptr;
}

// A class already loaded (schematics pull in every recipe), by its generated name.
UClass *FindLoaded(const FString &ClassName)
{
    for (TObjectIterator<UClass> It; It; ++It)
        if (It->GetName() == ClassName)
            return *It;
    return nullptr;
}

void SetFloat(UObject *O, UClass *Owner, const TCHAR *Name, float V)
{
    if (FFloatProperty *P = FindFProperty<FFloatProperty>(Owner, Name))
        P->SetPropertyValue_InContainer(O, V);
    else
        UE_LOG(LogMachineSpeedTest, Error, TEXT("No property %s"), Name);
}

void SetInt(UObject *O, UClass *Owner, const TCHAR *Name, int32 V)
{
    if (FIntProperty *P = FindFProperty<FIntProperty>(Owner, Name))
        P->SetPropertyValue_InContainer(O, V);
    else
        UE_LOG(LogMachineSpeedTest, Error, TEXT("No property %s"), Name);
}

AFGBuildable *Spawn(UWorld *World, UClass *Class, const FTransform &T, TFunctionRef<void(AFGBuildable *)> Before)
{
    AFGBuildableSubsystem *Buildables = AFGBuildableSubsystem::Get(World);
    AFGBuildable *B = Buildables ? Buildables->BeginSpawnBuildable(Class, T) : nullptr;
    if (B)
    {
        Before(B);
        B->FinishSpawning(T);
    }
    return B;
}


UFGFactoryConnectionComponent *Port(AActor *A, EFactoryConnectionDirection Dir)
{
    TArray<UFGFactoryConnectionComponent *> Ports;
    A->GetComponents<UFGFactoryConnectionComponent>(Ports);
    for (UFGFactoryConnectionComponent *P : Ports)
        if (P->GetDirection() == Dir && !P->IsConnected())
            return P;
    return nullptr;
}

// A straight belt from one machine's output to the next one's input.
AFGBuildableConveyorBelt *Belt(UWorld *World, UClass *Class, UFGFactoryConnectionComponent *From, UFGFactoryConnectionComponent *To)
{
    if (!Class || !From || !To)
        return nullptr;
    const FVector A = From->GetComponentLocation(), B = To->GetComponentLocation();
    const FTransform T(FRotator::ZeroRotator, A);
    const FVector Local = B - A;
    AFGBuildableConveyorBelt *Out = nullptr;
    Spawn(World, Class, T, [&](AFGBuildable *Built) {
        Out = Cast<AFGBuildableConveyorBelt>(Built);
        *Out->GetMutableSplinePointData() = {FSplinePointData(FVector::ZeroVector, Local), FSplinePointData(Local, Local)};
        // Belt ends are "any" until the hologram picks; it makes the first end the input.
        Out->GetConnection0()->SetDirection(EFactoryConnectionDirection::FCD_INPUT);
        Out->GetConnection1()->SetDirection(EFactoryConnectionDirection::FCD_OUTPUT);
        Out->GetConnection0()->SetConnection(From);
        Out->GetConnection1()->SetConnection(To);
    });
    return Out;
}

TSubclassOf<UFGRecipe> FindRecipe(const TCHAR *Path, const TCHAR *Name)
{
    UClass *C = LoadFirst({Path});
    if (!C)
        C = FindLoaded(FString(Name) + TEXT("_C"));
    if (C)
        UE_LOG(LogMachineSpeedTest, Display, TEXT("%s is %s"), Name, *C->GetPathName());
    return C ? C : FindByName(Name);
}

UClass *MadeIn(TSubclassOf<UFGRecipe> R, const TCHAR *Contains)
{
    for (TSubclassOf<UObject> P : UFGRecipe::GetProducedIn(R))
        if (P && P->IsChildOf(AFGBuildableManufacturer::StaticClass()) && P->GetName().Contains(Contains))
            return P;
    return nullptr;
}

AFGBuildableManufacturer *Machine(UWorld *World, UClass *Class, TSubclassOf<UFGRecipe> R, const FVector &At, float Speed)
{
    AFGBuildableManufacturer *M = Cast<AFGBuildableManufacturer>(Spawn(World, Class, FTransform(FRotator::ZeroRotator, At), [&](AFGBuildable *B) {
        SetFloat(B, AFGBuildableManufacturer::StaticClass(), TEXT("mManufacturingSpeed"), Speed);
    }));
    if (M)
    {
        GTestMachines.Add(M);
        M->SetRecipe(R);
        MakeBatch(M, R);
    }
    return M;
}

// Miner -> Hyperbelt -> sliced smelter -> Hyperbelt -> sliced constructor (iron rods), with only the rods taken out by hand.
void BuildChains(UWorld *World, UClass *Miner, TArray<AFGResourceNode *> &Nodes)
{
    TSubclassOf<UFGRecipe> Ingot = FindRecipe(TEXT("/Game/FactoryGame/Recipes/Smelter/Recipe_IngotIron.Recipe_IngotIron_C"), TEXT("Recipe_IngotIron"));
    TSubclassOf<UFGRecipe> Rod = FindRecipe(TEXT("/Game/FactoryGame/Recipes/Constructor/Recipe_IronRod.Recipe_IronRod_C"), TEXT("Recipe_IronRod"));
    UClass *Smelter = Ingot ? MadeIn(Ingot, TEXT("Smelter")) : nullptr;
    UClass *Constructor = Rod ? MadeIn(Rod, TEXT("Constructor")) : nullptr;
    UE_LOG(LogMachineSpeedTest, Display, TEXT("Chains: rod recipe %s in %s"), *GetNameSafe(Rod), *GetNameSafe(Constructor));
    if (!Smelter || !Constructor || !Miner)
        return;
    const float IngotTime = UFGRecipe::GetManufacturingDuration(Ingot), RodTime = UFGRecipe::GetManufacturingDuration(Rod);
    // Rates in items/min: what the miner, smelter and constructor can each do, on belts of one tier.
    struct FChain { int32 Tier; double Miner, Smelt, Rods; };
    // Each isolates one case: a control, a belt fed faster than it runs (machines after it faster still), a belt
    // backed up by a slow smelter, a belt backed up by a slow constructor, the same overfeed on Mk.5, and the belt's real top speed.
    const FChain Chains[] = {{6, 100000, 100000, 100000}, {6, 200000, 400000, 400000}, {6, 100000, 60000, 60000},
                             {6, 100000, 400000, 60000},  {6, 300000, 130000, 130000}, {6, 100000, 130000, 60000},
                             {5, 200000, 100000, 100000}, {4, 30000, 30000, 30000}};
    const double BeltCap[] = {0, 2400, 10000, 30000, 60000, 90000, 120000}; // Hyperbelt's default tier speeds
    for (const FChain &C : Chains)
    {
        // Normal nodes only, so the miner runs at the rate asked for.
        while (Nodes.Num() && Nodes.Last()->GetResourcePurity() != RP_Normal)
            Nodes.Pop();
        if (!Nodes.Num())
            break;
        AFGResourceNode *Node = Nodes.Pop();
        UClass *BeltClass = LoadClass<UObject>(nullptr, *FString::Printf(TEXT("/Hyperbelt/Build_HyperbeltMk%d.Build_HyperbeltMk%d_C"), C.Tier, C.Tier));
        const float Cycle = 60.0 / C.Miner;
        AFGBuildableResourceExtractor *X = Cast<AFGBuildableResourceExtractor>(Spawn(World, Miner, FTransform(FRotator::ZeroRotator, Node->GetActorLocation()), [&](AFGBuildable *B) {
            SetFloat(B, AFGBuildableResourceExtractor::StaticClass(), TEXT("mExtractCycleTime"), Cycle);
            SetInt(B, AFGBuildableResourceExtractor::StaticClass(), TEXT("mItemsPerCycle"), 1);
            Cast<AFGBuildableResourceExtractorBase>(B)->SetExtractableResource(Node);
        }));
        if (!X)
            continue;
        GTestMachines.Add(X);
        if (UFGInventoryComponent *O = X->GetOutputInventory())
            O->AddArbitrarySlotSize(0, BigSlot);
        const FVector Base = Node->GetActorLocation() + FVector(0, 0, 3000);
        AFGBuildableManufacturer *S = Machine(World, Smelter, Ingot, Base + FVector(3000, 0, 0), C.Smelt * IngotTime / 60.0);
        AFGBuildableManufacturer *K = Machine(World, Constructor, Rod, Base + FVector(6000, 0, 0), C.Rods * RodTime / 60.0);
        if (!S || !K)
            continue;
        AFGBuildableConveyorBelt *B1 = Belt(World, BeltClass, Port(X, EFactoryConnectionDirection::FCD_OUTPUT), Port(S, EFactoryConnectionDirection::FCD_INPUT));
        AFGBuildableConveyorBelt *B2 = Belt(World, BeltClass, Port(S, EFactoryConnectionDirection::FCD_OUTPUT), Port(K, EFactoryConnectionDirection::FCD_INPUT));
        FRig &Rig = GRigs.AddDefaulted_GetRef();
        Rig.Name = FString::Printf(TEXT("Mk.%d %.0fk>%.0fk>%.0fk"), C.Tier, C.Miner / 1000, C.Smelt / 1000, C.Rods / 1000);
        Rig.Machine = K, Rig.Out = K->GetOutputInventory();
        const double MinerReal = 60.0 / X->GetProductionCycleTime(); // node purity scales the cycle
        Rig.Target = FMath::Min(FMath::Min(MinerReal, C.Smelt), FMath::Min(C.Rods, BeltCap[C.Tier]));
        UE_LOG(LogMachineSpeedTest, Display, TEXT("%s: node %s %s, miner really %.0f/min"), *Rig.Name, *Node->GetClass()->GetName(),
               *UEnum::GetValueAsString(Node->GetResourcePurity()), MinerReal);
        Rig.Watch = {X, S};
        UE_LOG(LogMachineSpeedTest, Display, TEXT("%s: belt class %s, belts %s (%.0f m) and %s (%.0f m)"), *Rig.Name, *GetNameSafe(BeltClass),
               *GetNameSafe(B1), B1 ? B1->GetLength() / 100 : 0.f, *GetNameSafe(B2), B2 ? B2->GetLength() / 100 : 0.f);
    }
}

// Somersloop and fluid rigs: a machine on a recipe, every ingredient refilled and every product counted.
void RecipeRig(UWorld *World, const FVector &At, const TCHAR *Path, const TCHAR *Name, const TCHAR *Building, float Speed, float Boost, bool bBatch)
{
    TSubclassOf<UFGRecipe> R = FindRecipe(Path, Name);
    UClass *Class = R ? MadeIn(R, Building) : nullptr;
    if (!Class)
    {
        UE_LOG(LogMachineSpeedTest, Error, TEXT("%s or its %s not found"), Name, Building);
        return;
    }
    AFGBuildableManufacturer *M = Cast<AFGBuildableManufacturer>(Spawn(World, Class, FTransform(FRotator::ZeroRotator, At), [&](AFGBuildable *B) {
        SetFloat(B, AFGBuildableManufacturer::StaticClass(), TEXT("mManufacturingSpeed"), Speed);
    }));
    if (!M)
        return;
    GTestMachines.Add(M);
    M->SetRecipe(R);
    if (bBatch)
        MakeBatch(M, R);
    if (Boost > 1.f)
    {
        // Real somersloops in the machine's slots, as a player adds them: the game works the boost out itself.
        static UClass *Sloop = LoadFirst({TEXT("/Game/FactoryGame/Prototype/WAT/Desc_WAT1.Desc_WAT1_C")});
        if (!Sloop)
            Sloop = FindLoaded(TEXT("Desc_WAT1_C"));
        UFGInventoryComponent *Slots = M->GetPotentialInventory();
        const int32 Count = FMath::RoundToInt((Boost - 1.f) * (Name == FString(TEXT("Recipe_Plastic")) ? 2 : 1)); // sloop slots: smelter 1, refinery 2
        // Overclock slots refuse somersloops, so try every slot until enough are in.
        for (int32 K = Slots ? Slots->GetSizeLinear() - 1 : -1, Added = 0; Sloop && K >= 0 && Added < Count; --K)
            Added += Slots->AddStackToIndex(K, FInventoryStack(1, Sloop));
        M->SetPendingProductionBoost(Boost);
        FString Held;
        for (int32 K = 0; Slots && K < Slots->GetSizeLinear(); ++K)
            Held += FString::Printf(TEXT(" %d"), AtIndex(Slots, K));
        UE_LOG(LogMachineSpeedTest, Display, TEXT("%s: %s (shard %d), tried %d, slots hold%s; max boost %.2f, pending %.2f, current %.2f"), Name,
               *GetNameSafe(Sloop), Sloop && Sloop->IsChildOf(UFGPowerShardDescriptor::StaticClass()), Count, *Held,
               M->GetCurrentMaxProductionBoost(), M->GetPendingProductionBoost(), M->GetCurrentProductionBoost());
    }
    FRig &Rig = GRigs.AddDefaulted_GetRef();
    Rig.Name = FString::Printf(TEXT("%s x%.0f%s sloop %.1f"), Name + 7, Speed, bBatch ? TEXT(" batch") : TEXT(""), Boost);
    Rig.Machine = M, Rig.In = M->GetInputInventory(), Rig.Out = M->GetOutputInventory();
    const double PerMin = 60.0 / UFGRecipe::GetManufacturingDuration(R) * Speed;
    for (const FItemAmount &A : UFGRecipe::GetIngredients(World, R))
        Rig.Ingredients.Add(A.ItemClass);
    for (const FItemAmount &A : UFGRecipe::GetProducts(R))
        Rig.Products.Add(A.ItemClass), Rig.ProductTargets.Add(PerMin * A.Amount * FMath::Max(1.f, Boost)), Rig.ProductCounted.Add(0);
    Rig.Target = Rig.ProductTargets[0];
    UE_LOG(LogMachineSpeedTest, Display, TEXT("%s: boost now %.2f, slots in %d / out %d"), *Rig.Name, M->GetCurrentProductionBoost(),
           Rig.In->GetSlotSize(0, nullptr), Rig.Out->GetSlotSize(Rig.Out->GetSizeLinear() - 1, nullptr));
}

void BuildRecipeRigs(UWorld *World)
{
    const FVector At(0, 30000, 150000);
    const TCHAR *Ingot = TEXT("/Game/FactoryGame/Recipes/Smelter/Recipe_IngotIron.Recipe_IngotIron_C");
    const TCHAR *Plastic = TEXT("/Game/FactoryGame/Recipes/Refinery/Recipe_Plastic.Recipe_Plastic_C");
    int32 I = 0;
    RecipeRig(World, At + FVector(I++ * 3000.f, 0, 0), Ingot, TEXT("Recipe_IngotIron"), TEXT("Smelter"), 1, 2.f, false);
    RecipeRig(World, At + FVector(I++ * 3000.f, 0, 0), Ingot, TEXT("Recipe_IngotIron"), TEXT("Smelter"), 4000, 2.f, true);
    RecipeRig(World, At + FVector(I++ * 3000.f, 0, 0), Ingot, TEXT("Recipe_IngotIron"), TEXT("Smelter"), 4000, 1.5f, true);
    RecipeRig(World, At + FVector(I++ * 3000.f, 0, 0), Plastic, TEXT("Recipe_Plastic"), TEXT("Refinery"), 1, 1.f, false);
    RecipeRig(World, At + FVector(I++ * 3000.f, 0, 0), Plastic, TEXT("Recipe_Plastic"), TEXT("Refinery"), 1, 1.5f, false);
    RecipeRig(World, At + FVector(I++ * 3000.f, 0, 0), Plastic, TEXT("Recipe_Plastic"), TEXT("Refinery"), 3000, 1.f, true);
    RecipeRig(World, At + FVector(I++ * 3000.f, 0, 0), Plastic, TEXT("Recipe_Plastic"), TEXT("Refinery"), 3000, 1.5f, true);
}

void Build(UWorld *World)
{
    // Iron ingot: 1 ore -> 1 ingot every 2 s, so 30/min at speed 1.
    UClass *Recipe = LoadFirst({TEXT("/Game/FactoryGame/Recipes/Smelter/Recipe_IngotIron.Recipe_IngotIron_C")});
    if (!Recipe)
        Recipe = FindByName(TEXT("Recipe_IngotIron"));
    if (!Recipe)
    {
        UE_LOG(LogMachineSpeedTest, Error, TEXT("Recipe_IngotIron not found"));
        return;
    }
    TSubclassOf<UFGRecipe> R(Recipe);
    UClass *Smelter = nullptr;
    for (TSubclassOf<UObject> P : UFGRecipe::GetProducedIn(R))
        if (P && P->IsChildOf(AFGBuildableManufacturer::StaticClass()) && P->GetName().Contains(TEXT("Smelter")))
            Smelter = P;
    const TArray<FItemAmount> Ingredients = UFGRecipe::GetIngredients(World, R);
    const float Duration = UFGRecipe::GetManufacturingDuration(R);
    UE_LOG(LogMachineSpeedTest, Display, TEXT("Recipe %s in %s, %.1f s, ingredient %s"), *Recipe->GetName(),
           Smelter ? *Smelter->GetName() : TEXT("?"), Duration, Ingredients.Num() ? *GetNameSafe(Ingredients[0].ItemClass) : TEXT("?"));
    if (!Smelter || !Ingredients.Num())
        return;

    const FVector Origin(0, 0, 150000);
    int32 Index = 0;
    struct FSmelterSpec { float Speed; bool bSliced; };
    const FSmelterSpec SmelterSpecs[] = {{1, false}, {10, false}, {30, false}, {60, false}, {100, false}, {300, false}, {1000, false},
                                        {300, true}, {1000, true}, {4000, true}, {13333, true}};
    // Batch smelters, big slots: 120k, 400k and 1.2M ingots a minute.
    for (const float Speed : {4000.f, 13333.f, 40000.f})
    {
        AFGBuildableManufacturer *M = Cast<AFGBuildableManufacturer>(Spawn(World, Smelter, FTransform(FRotator::ZeroRotator, Origin + FVector(Index++ * 2000.f, 0, 0)), [&](AFGBuildable *B) {
            SetFloat(B, AFGBuildableManufacturer::StaticClass(), TEXT("mManufacturingSpeed"), Speed);
        }));
        if (!M)
            continue;
        GTestMachines.Add(M);
        M->SetRecipe(R);
        MakeBatch(M, R);
        FRig &Rig = GRigs.AddDefaulted_GetRef();
        Rig.Name = FString::Printf(TEXT("Smelter x%.0f batch"), Speed);
        Rig.Machine = M, Rig.In = M->GetInputInventory(), Rig.Out = M->GetOutputInventory();
        Rig.InItem = Ingredients[0].ItemClass;
        Rig.Target = 60.0 / Duration * Speed;
        UE_LOG(LogMachineSpeedTest, Display, TEXT("%s: input slot %d, output slot %d"), *Rig.Name, Rig.In->GetSlotSize(0, Rig.InItem),
               Rig.Out->GetSlotSize(0, nullptr));
    }
    for (const FSmelterSpec &Spec : SmelterSpecs)
    {
        const float Speed = Spec.Speed;
        const FTransform T(FRotator::ZeroRotator, Origin + FVector(Index++ * 2000.f, 0, 0));
        AFGBuildable *B = Spawn(World, Smelter, T, [&](AFGBuildable *B) {
            SetFloat(B, AFGBuildableManufacturer::StaticClass(), TEXT("mManufacturingSpeed"), Speed);
        });
        AFGBuildableManufacturer *M = Cast<AFGBuildableManufacturer>(B);
        if (!M)
        {
            UE_LOG(LogMachineSpeedTest, Error, TEXT("Smelter x%.0f failed to spawn"), Speed);
            continue;
        }
        GTestMachines.Add(M);
        if (Spec.bSliced)
            GSliced.Add(M);
        M->SetRecipe(R);
        FRig &Rig = GRigs.AddDefaulted_GetRef();
        Rig.Name = FString::Printf(TEXT("Smelter x%.0f%s"), Speed, Spec.bSliced ? TEXT(" sliced") : TEXT(""));
        Rig.Machine = M, Rig.In = M->GetInputInventory(), Rig.Out = M->GetOutputInventory();
        Rig.InItem = Ingredients[0].ItemClass;
        Rig.Target = 60.0 / Duration * Speed;
        UE_LOG(LogMachineSpeedTest, Display, TEXT("%s: speed now %.1f, cycle %.4f s"), *Rig.Name, M->GetManufacturingSpeed(), M->GetProductionCycleTime());
    }

    // Miners: on free iron nodes, if the map has them loaded on the server.
    UClass *Miner = LoadFirst({TEXT("/Game/FactoryGame/Buildable/Factory/MinerMK3/Build_MinerMk3.Build_MinerMk3_C"),
                               TEXT("/Game/FactoryGame/Buildable/Factory/MinerMk3/Build_MinerMk3.Build_MinerMk3_C")});
    if (!Miner)
        Miner = FindByName(TEXT("Build_MinerMk3"));
    TArray<AFGResourceNode *> Nodes;
    for (TActorIterator<AFGResourceNode> It(World); It; ++It)
        if (It->GetResourceClass().Get() == Ingredients[0].ItemClass.Get() && !It->IsOccupied() && !It->GetClass()->GetName().Contains(TEXT("Deposit"))) // deposits are mined by hand
            Nodes.Add(*It);
    UE_LOG(LogMachineSpeedTest, Display, TEXT("Miner class %s, %d free iron nodes"), *GetNameSafe(Miner), Nodes.Num());
    struct FMinerSpec { float Cycle; int32 Items; };
    const FMinerSpec Specs[] = {{0.002f, 1}, {0.05f, 50}, {0.5f, 100}};
    for (int32 I = 0; Miner && I < UE_ARRAY_COUNT(Specs) && I < Nodes.Num(); ++I)
    {
        AFGResourceNode *Node = Nodes[I];
        const FTransform T(FRotator::ZeroRotator, Node->GetActorLocation());
        AFGBuildable *B = Spawn(World, Miner, T, [&](AFGBuildable *B) {
            SetFloat(B, AFGBuildableResourceExtractor::StaticClass(), TEXT("mExtractCycleTime"), Specs[I].Cycle);
            SetInt(B, AFGBuildableResourceExtractor::StaticClass(), TEXT("mItemsPerCycle"), Specs[I].Items);
            Cast<AFGBuildableResourceExtractorBase>(B)->SetExtractableResource(Node);
        });
        AFGBuildableResourceExtractor *X = Cast<AFGBuildableResourceExtractor>(B);
        if (!X)
            continue;
        GTestMachines.Add(X);
        FRig &Rig = GRigs.AddDefaulted_GetRef();
        Rig.Name = FString::Printf(TEXT("Miner %.3fs x%d (%s node)"), Specs[I].Cycle, Specs[I].Items, *UEnum::GetValueAsString(Node->GetResourcePurity()));
        Rig.Machine = X, Rig.Out = X->GetOutputInventory();
        Rig.Target = 60.0 / X->GetProductionCycleTime() * Specs[I].Items;
        UE_LOG(LogMachineSpeedTest, Display, TEXT("%s: cycle now %.4f s, %d per cycle, output slots %d"), *Rig.Name,
               X->GetProductionCycleTime(), X->GetNumExtractedItemsPerCycle(), Rig.Out ? Rig.Out->GetSizeLinear() : -1);
    }
    // The chains take the nodes nearest the first one, which the server keeps loaded; far nodes may stream out.
    if (Nodes.Num() > 3)
    {
        const FVector First = Nodes[0]->GetActorLocation();
        Nodes.RemoveAt(0, 3);
        Nodes.Sort([&](const AFGResourceNode &A, const AFGResourceNode &B) {
            return FVector::Dist(A.GetActorLocation(), First) > FVector::Dist(B.GetActorLocation(), First); // nearest last, for Pop
        });
    }
    BuildChains(World, Miner, Nodes);
    BuildRecipeRigs(World);
}

void Report()
{
    const double Fps = GFrames / GWindow;
    UE_LOG(LogMachineSpeedTest, Display, TEXT("--- %.0f s, %.1f frames/s, %.1f TickProducing calls/s per smelter ---"), GWindow, Fps,
           GTickProducing.load() / GWindow / 7.0 /* unsliced smelters */);
    for (FRig &Rig : GRigs)
    {
        const double PerMin = Rig.Counted / GWindow * 60.0;
        UE_LOG(LogMachineSpeedTest, Display, TEXT("%-34s target %9.0f/min  got %9.0f/min (%5.1f%%)  max %lld in one frame  %s"), *Rig.Name,
               Rig.Target, PerMin, 100.0 * PerMin / Rig.Target, Rig.MaxPerFrame,
               Rig.Machine.IsValid() && Rig.Machine->IsProducing() ? TEXT("producing") : TEXT("NOT producing"));
        if (Rig.Products.Num() && Rig.Machine.IsValid())
            UE_LOG(LogMachineSpeedTest, Display, TEXT("    boost %.2f"), Rig.Machine->GetCurrentProductionBoost());
        for (int32 P = 0; P < Rig.Products.Num(); ++P)
        {
            const bool bFluid = UFGItemDescriptor::GetForm(Rig.Products[P]) == EResourceForm::RF_LIQUID ||
                                UFGItemDescriptor::GetForm(Rig.Products[P]) == EResourceForm::RF_GAS;
            const double Scale = bFluid ? 1000.0 : 1.0, Got = Rig.ProductCounted[P] / GWindow * 60.0 / Scale, Want = Rig.ProductTargets[P] / Scale;
            UE_LOG(LogMachineSpeedTest, Display, TEXT("    %-30s target %10.1f %s/min  got %10.1f (%5.1f%%)"), *Rig.Products[P]->GetName(), Want,
                   bFluid ? TEXT("m3") : TEXT("  "), Got, 100.0 * Got / Want);
            Rig.ProductCounted[P] = 0;
        }
        for (const TWeakObjectPtr<AFGBuildableFactory> &W : Rig.Watch)
            if (AFGBuildableFactory *F = W.Get())
            {
                auto Held = [](UFGInventoryComponent *I) { int32 N = 0; FInventoryStack S; for (int32 J = 0; I && J < I->GetSizeLinear(); ++J) if (I->GetStackFromIndex(J, S)) N += S.NumItems; return N; };
                AFGBuildableManufacturer *M = Cast<AFGBuildableManufacturer>(F);
                AFGBuildableResourceExtractorBase *XB = Cast<AFGBuildableResourceExtractorBase>(F);
                if (XB)
                    UE_LOG(LogMachineSpeedTest, Display, TEXT("    miner power %d node %s progress %.3f"), F->HasPower(),
                           *GetNameSafe(XB->GetExtractableResource().GetObject()), F->GetProductionProgress());
                UE_LOG(LogMachineSpeedTest, Display, TEXT("    %-28s in %4d  out %4d  %s"), *F->GetClass()->GetName(), M ? Held(M->GetInputInventory()) : 0,
                       Held(M ? M->GetOutputInventory() : Cast<AFGBuildableResourceExtractor>(F) ? Cast<AFGBuildableResourceExtractor>(F)->GetOutputInventory() : nullptr), F->IsProducing() ? TEXT("producing") : TEXT("NOT producing"));
            }
        Rig.Counted = 0, Rig.MaxPerFrame = 0;
    }
    GWindow = 0, GFrames = 0, GTickProducing = 0;
}

bool Tick(float Dt)
{
    if (!GEngine)
        return true;
    UWorld *World = GWorld.Get();
    if (!World)
    {
        for (const FWorldContext &Context : GEngine->GetWorldContexts())
        {
            UWorld *W = Context.World();
            if (W && W->IsGameWorld() && W->GetNetMode() == NM_DedicatedServer && W->HasBegunPlay() && AFGBuildableSubsystem::Get(W))
            {
                GWorld = World = W;
                UE_LOG(LogMachineSpeedTest, Display, TEXT("Found the game world"));
            }
        }
        if (!World)
            return true;
    }
    GClock += Dt;
    if (!GBuilt)
    {
        if (GClock > 20.0) // let the save finish loading
            Build(World), GBuilt = true;
        return true;
    }
    for (FRig &Rig : GRigs)
    {
        if (Rig.In && Rig.InItem)
            Rig.In->AddStack(FInventoryStack(1000000, Rig.InItem), true); // fills what room there is
        for (TSubclassOf<UFGItemDescriptor> Item : Rig.Ingredients)
            Rig.In->AddStack(FInventoryStack(100000000, Item), true);
        if (Rig.Out)
        {
            int64 Taken = 0;
            for (int32 I = 0; I < Rig.Out->GetSizeLinear(); ++I)
            {
                FInventoryStack S;
                if (Rig.Out->GetStackFromIndex(I, S) && S.HasItems())
                {
                    const int32 P = Rig.Products.IndexOfByKey(S.Item.GetItemClass());
                    if (P != INDEX_NONE)
                        Rig.ProductCounted[P] += S.NumItems;
                    Taken += S.NumItems, Rig.Out->RemoveAllFromIndex(I);
                }
            }
            Rig.Counted += Taken;
            Rig.MaxPerFrame = FMath::Max(Rig.MaxPerFrame, Taken);
        }
    }
    if (!GWarm)
    {
        if (GClock > 40.0)
        {
            GWarm = true, GWindow = 0, GFrames = 0, GTickProducing = 0;
            for (FRig &Rig : GRigs)
            {
                Rig.Counted = 0, Rig.MaxPerFrame = 0;
                for (int64 &C : Rig.ProductCounted)
                    C = 0;
            }
            UE_LOG(LogMachineSpeedTest, Display, TEXT("Warm-up over, measuring"));
        }
        return true;
    }
    GWindow += Dt;
    ++GFrames;
    if (GWindow >= 30.0)
        Report();
    return true;
}
} // namespace

// Friend of AFGBuildableFactory (Config/AccessTransformers.ini), for its protected power check.
class FMachineSpeedHooks
{
  public:
    static void Install()
    {
#if !WITH_EDITOR
        auto Powered = [](auto &Scope, const AFGBuildableFactory *Self) {
            if (GTestMachines.Contains(Self))
                Scope.Override(true);
        };
        SUBSCRIBE_METHOD_VIRTUAL(AFGBuildableFactory::Factory_HasPower, GetMutableDefault<AFGBuildableManufacturer>(), Powered);
        SUBSCRIBE_METHOD_VIRTUAL(AFGBuildableFactory::Factory_HasPower, GetMutableDefault<AFGBuildableResourceExtractor>(), Powered);
        SUBSCRIBE_METHOD_VIRTUAL(AFGBuildableManufacturer::CanProduce_Implementation, GetMutableDefault<AFGBuildableManufacturer>(),
                                 [](auto &Scope, const AFGBuildableManufacturer *Self) {
                                     if (const TUniquePtr<FBatch> *B = GBatch.Find(Self))
                                     {
                                         AFGBuildableManufacturer *M = const_cast<AFGBuildableManufacturer *>(Self);
                                         Scope.Override(M->GetCurrentRecipe() && CyclesPossible(M, **B, 1) > 0 &&
                                                        Self->AFGBuildableFactory::CanProduce_Implementation());
                                     }
                                 });
        SUBSCRIBE_METHOD_VIRTUAL(AFGBuildableFactory::Factory_TickProducing, GetMutableDefault<AFGBuildableManufacturer>(),
                                 [](auto &Scope, AFGBuildableFactory *Self, float Dt) {
                                     if (!GTestMachines.Contains(Self))
                                         return;
                                     if (const TUniquePtr<FBatch> *B = GBatch.Find(Self))
                                     {
                                         Scope.Cancel();
                                         // The base step applies pending overclock and somersloop changes; keep it.
                                         Self->AFGBuildableFactory::Factory_TickProducing(Dt);
                                         BatchTick(static_cast<AFGBuildableManufacturer *>(Self), **B, Dt);
                                         return;
                                     }
                                     if (!GSliced.Contains(Self))
                                     {
                                         ++GTickProducing;
                                         return;
                                     }
                                     // One slice per cycle due this step, so each slice can finish a cycle.
                                     const float Cycle = FMath::Max(Self->GetProductionCycleTime(), 1e-4f);
                                     const int32 Slices = FMath::Clamp(FMath::CeilToInt(Dt / Cycle), 1, 256);
                                     // The game only ticks production after checking it can produce (inputs there,
                                     // room for outputs), so stop slicing once that fails, as the game would.
                                     for (int32 I = 0; I < Slices && (I == 0 || (GCheckSlices && Self->CanProduce())); ++I)
                                         Scope(Self, Dt / Slices);
                                 });
#endif
    }
};

class FMachineSpeedTestModule : public FDefaultGameModuleImpl
{
  public:
    virtual void StartupModule() override
    {
        FMachineSpeedHooks::Install();
        FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&Tick));
    }
};
IMPLEMENT_MODULE(FMachineSpeedTestModule, MachineSpeedTest)

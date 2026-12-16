// In-game checks, compiled only into scripts/self-test.sh builds (HYPERMACHINES_SELFTEST=1). On a fresh dedicated server
// with Hyperbelt installed, about 20 s after the world starts: spawns Hypermachines on iron nodes, sets Flux rates, takes out
// and counts what they make, and logs "Self-test:" lines every 60 s. Never ship it.
#include "Buildables/FGBuildableConveyorBelt.h"
#include "FGBuildableSubsystem.h"
#include "FGFactoryConnectionComponent.h"
#include "Resources/FGResourceNode.h"
#include <dlfcn.h>

struct FHypermachinesSelfTest
{
    struct FRig
    {
        FString Name;
        TWeakObjectPtr<AFGBuildableFactory> Machine;
        UFGInventoryComponent *Refill = nullptr, *Drain = nullptr;
        TSubclassOf<UFGItemDescriptor> RefillItem;
        double Target = 0;
        int64 Counted = 0;
    };
    static inline TArray<FRig> Rigs;
    static inline double Started = 0, WindowStart = 0;
    static inline bool bWarm = false;
    static inline TWeakObjectPtr<AFGBuildableFactory> DemoMiner, DemoSmelter;

    static AFGBuildable *Spawn(UWorld *World, UClass *Class, const FVector &At, TFunctionRef<void(AFGBuildable *)> Before)
    {
        AFGBuildableSubsystem *Buildables = AFGBuildableSubsystem::Get(World);
        const FTransform T(FRotator::ZeroRotator, At);
        AFGBuildable *B = Class && Buildables ? Buildables->BeginSpawnBuildable(Class, T) : nullptr;
        if (B)
        {
            Before(B);
            B->FinishSpawning(T);
        }
        return B;
    }
    static UFGFactoryConnectionComponent *Port(AActor *A, EFactoryConnectionDirection Dir)
    {
        TArray<UFGFactoryConnectionComponent *> Ports;
        A->GetComponents<UFGFactoryConnectionComponent>(Ports);
        for (UFGFactoryConnectionComponent *P : Ports)
            if (P->GetDirection() == Dir && !P->IsConnected())
                return P;
        return nullptr;
    }
    static AFGBuildableConveyorBelt *Belt(UWorld *World, UClass *Class, UFGFactoryConnectionComponent *From, UFGFactoryConnectionComponent *To)
    {
        if (!Class || !From || !To)
            return nullptr;
        const FVector Local = To->GetComponentLocation() - From->GetComponentLocation();
        AFGBuildableConveyorBelt *Out = nullptr;
        Spawn(World, Class, From->GetComponentLocation(), [&](AFGBuildable *Built) {
            Out = Cast<AFGBuildableConveyorBelt>(Built);
            *Out->GetMutableSplinePointData() = {FSplinePointData(FVector::ZeroVector, Local), FSplinePointData(Local, Local)};
            Out->GetConnection0()->SetDirection(EFactoryConnectionDirection::FCD_INPUT);
            Out->GetConnection1()->SetDirection(EFactoryConnectionDirection::FCD_OUTPUT);
            Out->GetConnection0()->SetConnection(From);
            Out->GetConnection1()->SetConnection(To);
        });
        return Out;
    }
    /** Hyperbelt's own call for a typed Flux speed, found by its symbol: this module doesn't link Hyperbelt. */
    static bool SetFluxBeltSpeed(UWorld *World, AFGBuildableConveyorBase *Belt, float PerMinute)
    {
        using FSetRunSpeed = void (*)(AActor *, AFGBuildableConveyorBase *, float);
        static void *Library = dlopen("libFactoryServer-Hyperbelt-Linux-Shipping.so", RTLD_LAZY | RTLD_NOLOAD);
        static auto *SetRunSpeed = reinterpret_cast<FSetRunSpeed>(dlsym(Library ? Library : RTLD_DEFAULT, "_ZN19AHyperbeltSubsystem11SetRunSpeedEP24AFGBuildableConveyorBasef"));
        UClass *Class = FindObject<UClass>(nullptr, TEXT("/Script/Hyperbelt.HyperbeltSubsystem"));
        AActor *Subsystem = nullptr;
        for (TActorIterator<AActor> It(World, Class); Class && It; ++It)
            Subsystem = *It;
        if (!SetRunSpeed || !Subsystem || !Belt)
            return false;
        SetRunSpeed(Subsystem, Belt, PerMinute);
        return true;
    }

    static AFGBuildableFactory *Machine(UWorld *World, const TCHAR *Asset, const FVector &At, AFGResourceNode *Node, TSubclassOf<UFGRecipe> Recipe)
    {
        AFGBuildable *B = Spawn(World, Load(FString(TEXT("Build_")) + Asset), At, [&](AFGBuildable *Built) {
            if (Node)
                Cast<AFGBuildableResourceExtractorBase>(Built)->SetExtractableResource(Node);
        });
        if (auto *M = Cast<AFGBuildableManufacturer>(B); M && Recipe)
            M->SetRecipe(Recipe);
        UE_LOG(LogHypermachines, Display, TEXT("Self-test: built %s as %s%s"), Asset, *GetNameSafe(B),
               Node ? *FString::Printf(TEXT(" on a %s node"), *UEnum::GetValueAsString(Node->GetResourcePurity())) : TEXT(""));
        return Cast<AFGBuildableFactory>(B);
    }

    static FRig &AddRig(const FString &Name, AFGBuildableFactory *M, double Target)
    {
        FRig &Rig = Rigs.AddDefaulted_GetRef();
        Rig.Name = Name, Rig.Machine = M, Rig.Target = Target;
        if (auto *X = Cast<AFGBuildableResourceExtractor>(M))
            Rig.Drain = X->GetOutputInventory();
        if (auto *S = Cast<AFGBuildableManufacturer>(M))
            Rig.Drain = S->GetOutputInventory();
        return Rig;
    }

    static void Run(AHypermachinesSubsystem *Store)
    {
        UWorld *World = Store->GetWorld();
        TSubclassOf<UFGRecipe> Ingot = LoadClass<UFGRecipe>(nullptr, TEXT("/Game/FactoryGame/Recipes/Smelter/Recipe_IngotIron.Recipe_IngotIron_C"));
        UClass *Ore = LoadClass<UFGItemDescriptor>(nullptr, TEXT("/Game/FactoryGame/Resource/RawResources/OreIron/Desc_OreIron.Desc_OreIron_C"));
        TArray<AFGResourceNode *> Impure, Normal;
        for (TActorIterator<AFGResourceNode> It(World); It; ++It)
            if (It->GetResourceClass().Get() == Ore && !It->IsOccupied() && !It->GetClass()->GetName().Contains(TEXT("Deposit")))
                (It->GetResourcePurity() == RP_Inpure ? Impure : Normal).Add(*It);
        UE_LOG(LogHypermachines, Display, TEXT("Self-test: %d impure and %d other free iron nodes, ingot recipe %s"), Impure.Num(), Normal.Num(), *GetNameSafe(Ingot));
        if (Impure.Num() < 2 || !Normal.Num() || !Ingot)
            return;
        // Near one another, so the server keeps them all loaded.
        const FVector First = Impure[0]->GetActorLocation();
        auto Near = [&](TArray<AFGResourceNode *> &Nodes) { Nodes.Sort([&](auto &A, auto &B) { return FVector::Dist(A.GetActorLocation(), First) < FVector::Dist(B.GetActorLocation(), First); }); };
        Near(Impure), Near(Normal);

        // 1. The Flux miner at 240,000 on an impure node.
        AFGBuildableFactory *FluxMiner = Machine(World, TEXT("HyperminerFlux"), Impure[0]->GetActorLocation(), Impure[0], nullptr);
        Store->SetFluxRate(FluxMiner, 240000.f);
        AddRig(TEXT("Hyperminer Flux 240k, impure node"), FluxMiner, 240000);
        // 2. Mk.6 on a normal node: its tier rate.
        AddRig(TEXT("Hyperminer Mk.6, normal node"), Machine(World, TEXT("HyperminerMk6"), Normal[0]->GetActorLocation(), Normal[0], nullptr), 120000 * (Normal[0]->GetResourcePurity() == RP_Pure ? 2 : 1));
        // 3. The Flux smelter at 240,000 with its ore put in by hand.
        const FVector Up = First + FVector(0, 0, 4000);
        AFGBuildableFactory *FluxSmelter = Machine(World, TEXT("HypersmelterFlux"), Up, nullptr, Ingot);
        Store->SetFluxRate(FluxSmelter, 240000.f);
        FRig &Smelt = AddRig(TEXT("Hypersmelter Flux 240k, ore by hand"), FluxSmelter, 240000);
        Smelt.Refill = Cast<AFGBuildableManufacturer>(FluxSmelter)->GetInputInventory(), Smelt.RefillItem = Ore;
        // 4. The demo: Flux miner (impure) > Hyperbelt Flux at 240,000 > Flux smelter, the ingots counted.
        AFGBuildableFactory *DemoMiner = Machine(World, TEXT("HyperminerFlux"), Impure[1]->GetActorLocation(), Impure[1], nullptr);
        AFGBuildableFactory *DemoSmelter = Machine(World, TEXT("HypersmelterFlux"), Impure[1]->GetActorLocation() + FVector(3000, 0, 1500), nullptr, Ingot);
        FHypermachinesSelfTest::DemoMiner = DemoMiner, FHypermachinesSelfTest::DemoSmelter = DemoSmelter;
        Store->SetFluxRate(DemoMiner, 240000.f);
        Store->SetFluxRate(DemoSmelter, 240000.f);
        UClass *FluxBelt = LoadClass<UObject>(nullptr, TEXT("/Hyperbelt/Build_HyperbeltMk7.Build_HyperbeltMk7_C"));
        AFGBuildableConveyorBelt *B = DemoMiner && DemoSmelter ? Belt(World, FluxBelt, Port(DemoMiner, EFactoryConnectionDirection::FCD_OUTPUT), Port(DemoSmelter, EFactoryConnectionDirection::FCD_INPUT)) : nullptr;
        const bool bSpeed = SetFluxBeltSpeed(World, B, 240000.f);
        UE_LOG(LogHypermachines, Display, TEXT("Self-test: demo belt %s (%s), %.0f m, speed set %d"), *GetNameSafe(B), *GetNameSafe(FluxBelt), B ? B->GetLength() / 100 : 0.f, bSpeed);
        AddRig(TEXT("Demo: miner > Flux belt > smelter"), DemoSmelter, bSpeed ? 240000 : 2400);
        // 5. A clock left from an older version (power shards): the machine goes back to 100% and its own rate.
        int32 Step = 0;
        for (const float Clock : {1.f, 2.5f, .5f})
        {
            AFGBuildableFactory *Mk5 = Machine(World, TEXT("HypersmelterMk5"), Up + FVector(0, 2500 * ++Step, 0), nullptr, Ingot);
            FHypermachinesHooks::ForcePotential(Mk5, Clock);
            FRig &R = AddRig(FString::Printf(TEXT("Hypersmelter Mk.5 at %.0f%% clock"), Clock * 100), Mk5, 90000);
            R.Refill = Cast<AFGBuildableManufacturer>(Mk5)->GetInputInventory(), R.RefillItem = Ore;
        }
        AFGBuildableFactory *FluxClocked = Machine(World, TEXT("HypersmelterFlux"), Up + FVector(0, 2500 * ++Step, 0), nullptr, Ingot);
        Store->SetFluxRate(FluxClocked, 60000.f);
        FHypermachinesHooks::ForcePotential(FluxClocked, 2.5f);
        FRig &FC = AddRig(TEXT("Hypersmelter Flux 60k at 250% clock"), FluxClocked, 60000);
        FC.Refill = Cast<AFGBuildableManufacturer>(FluxClocked)->GetInputInventory(), FC.RefillItem = Ore;

        Started = WindowStart = World->GetTimeSeconds();
        FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([World = TWeakObjectPtr<UWorld>(World)](float) { return World.IsValid() && Tick(World.Get()); }));
    }

    static bool Tick(UWorld *World)
    {
        for (FRig &Rig : Rigs)
        {
            if (Rig.Refill && Rig.RefillItem)
                Rig.Refill->AddStack(FInventoryStack(100000, Rig.RefillItem), true);
            FInventoryStack S;
            for (int32 I = 0; Rig.Drain && I < Rig.Drain->GetSizeLinear(); ++I)
                if (Rig.Drain->GetStackFromIndex(I, S) && S.HasItems())
                    Rig.Counted += S.NumItems, Rig.Drain->RemoveAllFromIndex(I);
        }
        const double Now = World->GetTimeSeconds();
        if (!bWarm && Now - Started > 30)
        {
            bWarm = true, WindowStart = Now;
            for (FRig &Rig : Rigs)
                Rig.Counted = 0;
        }
        if (bWarm && Now - WindowStart >= 60)
        {
            for (FRig &Rig : Rigs)
            {
                const double PerMinute = Rig.Counted / (Now - WindowStart) * 60;
                AFGBuildableFactory *M = Rig.Machine.Get();
                UE_LOG(LogHypermachines, Display, TEXT("Self-test: %-40s target %7.0f  got %7.0f a minute (%5.1f%%)  %s, cycle %.6f s"), *Rig.Name, Rig.Target, PerMinute,
                       100 * PerMinute / Rig.Target, M && M->IsProducing() ? TEXT("producing") : TEXT("NOT producing"), M ? M->GetProductionCycleTime() : 0.f);
                if (auto *Made = Cast<AFGBuildableManufacturer>(M))  // what the machine window shows: 60 / GetProductionCycleTime()
                    UE_LOG(LogHypermachines, Display, TEXT("Self-test:   window %.0f/min, speed %.3f, clock %.2f, default cycle %.6f, cycle at 100%% %.6f"),
                           60 / FMath::Max(Made->GetProductionCycleTime(), 1e-9f), Made->GetManufacturingSpeed(), Made->GetCurrentPotential(),
                           Made->GetDefaultProductionCycleTime(), Made->CalcProductionCycleTimeForPotential(1.f));
                Rig.Counted = 0;
            }
            UE_LOG(LogHypermachines, Display, TEXT("Self-test: %lld miner ticks taken over"), MinerSlices.exchange(0));
            if (auto *X = Cast<AFGBuildableResourceExtractor>(DemoMiner.Get()))
                if (auto *M = Cast<AFGBuildableManufacturer>(DemoSmelter.Get()))
                    UE_LOG(LogHypermachines, Display, TEXT("Self-test: demo miner holds %d ore (slot %d), smelter holds %d ore (slot %d)"), AtIndex(X->GetOutputInventory(), 0),
                           X->GetOutputInventory()->GetSlotSize(0, nullptr), AtIndex(M->GetInputInventory(), 0), M->GetInputInventory()->GetSlotSize(0, nullptr));
            WindowStart = Now;
        }
        return true;
    }
};

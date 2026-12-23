// In-game checks, compiled only into scripts/self-test.sh builds (HYPERMACHINES_SELFTEST=1). On a fresh dedicated server
// with Hyperbelt and Hyperpipes installed, about 20 s after the world starts: spawns Hypermachines on iron and oil nodes, a lake and in
// the air, sets Flux rates, takes out
// and counts what they make, and logs "Self-test:" lines every 60 s. The first report's checks log "SELFTEST pass/FAIL" and
// end with "SELFTEST done". On a save made after that and loaded again, it checks the Flux rates came back and runs one more
// report window over every rig, found again by name, ending with "SELFTEST loaded" (~/scratch/hypermachines-test/selftest.sh does
// both). Never ship it.
#include "Algo/AllOf.h"
#include "Buildables/FGBuildableConveyorBelt.h"
#include "Buildables/FGBuildablePipeline.h"
#include "Containers/Ticker.h"
#include "FGBlueprintSubsystem.h"
#include "FGDismantleInterface.h"
#include "FGPipeConnectionComponent.h"
#include "FGPowerInfoComponent.h"
#include "FGGameState.h"
#include "FGBuildableSubsystem.h"
#include "FGFactoryConnectionComponent.h"
#include "FGRecipeManager.h"
#include "FGResourceSinkSubsystem.h"
#include "FGGameRulesSubsystem.h"
#include "FGPipeSubsystem.h"
#include "FGWaterVolume.h"
#include "FGPowerCircuit.h"
#include "FGPowerConnectionComponent.h"
#include "FGResourceNodeGeyser.h"
#include "FGResearchManager.h"
#include "FGResearchTreeNode.h"
#include "Resources/FGResourceNode.h"
#include "Resources/FGResourceNodeFrackingCore.h"
#include "Resources/FGResourceNodeFrackingSatellite.h"
#include <dlfcn.h>

struct FHypermachinesSelfTest
{
    struct FRig
    {
        FString Name;
        TWeakObjectPtr<AFGBuildableFactory> Machine;
        UFGInventoryComponent *Drain = nullptr;
        bool bStock = false; // its recipe's ingredients put in by hand every frame
        double Target = 0;   // of its recipe's first product (m³ for a fluid), or all a miner makes
        int32 Counts = 0;    // which product Target counts: a collector's packages are its second
        double Counted = 0;
        float Boost = 1.f; // from Somersloops
        bool bCheckRate = true;
        TWeakObjectPtr<AFGBuildablePipeline> Sink; // its first product counted from this pipe, emptied by hand, instead of from the output
        double Window = 0;                         // an extractor's own rate when a pipe caps what is counted below it
        double PowerSum = 0, PowerTime = 0, PowerLow = 0, PowerHigh = 0; // a variable-power machine's draw over the window (MJ, s, MW)
        FString Actor, SinkActor; // names, to find them again in a loaded save
    };
    static inline TArray<FRig> Rigs;
    /** A generator on a grid of its own with a vanilla Constructor as its load, drawing just under what the generator makes. Fuel,
     * water and rods put in by hand every frame (unless fed by belt or pipe), waste taken out; what it burnt counted to the MJ. */
    struct FGenRig
    {
        FString Name;
        TWeakObjectPtr<AFGBuildableGenerator> Gen;
        TWeakObjectPtr<AFGBuildableManufacturer> Load;
        TSubclassOf<UFGItemDescriptor> Fuel; // stocked by hand; none when fed by belt, or geothermal
        bool bWater = false;                 // its water stocked by hand
        double WantMW = 0, FuelWant = 0, WaterWant = 0, WasteWant = 0; // a minute, at full load
        double Energy = 0, Burnt = 0, Water = 0, Waste = 0;            // since the window opened
        double FuelLeft = 0, WaterLeft = 0;                            // the piece burning and the water in it, when the window opened
        void Open()
        {
            Energy = Burnt = Water = Waste = 0;
            auto *G = Cast<AFGBuildableGeneratorFuel>(this->Gen.Get());
            FuelLeft = FHypermachinesHooks::FuelLeft(G), WaterLeft = FHypermachinesHooks::WaterLeft(G);
        }
        /** Fuel and water burnt this window: what was put in, and what the piece burning lost. */
        void Close()
        {
            auto *G = Cast<AFGBuildableGeneratorFuel>(this->Gen.Get());
            const double Fluid = Fuel && IsFluid(Fuel) ? 1000 : 1;
            Burnt += (FuelLeft - FHypermachinesHooks::FuelLeft(G)) / Fluid;
            Water += (WaterLeft - FHypermachinesHooks::WaterLeft(G)) / 1000;
        }
        bool bLoaded = false;
        float SwitchTo = 0.f; // a Flux's next rate, set once it produces
        FString GenActor, LoadActor;
        bool bFuelByHand = false; // Fuel again after a load: a map change can purge and reload an item class
    };
    static inline TArray<FGenRig> Gens;
    static inline TWeakObjectPtr<AFGBuildableResourceExtractor> CoalMiner;
    // Vanilla refineries, stocked by hand and never emptied: where the game itself puts each product.
    static inline TArray<TWeakObjectPtr<AFGBuildableManufacturer>> Refineries;
    static inline double Started = 0, WindowStart = 0;
    static inline bool bWarm = false, bDone = false, bReloaded = false;
    static inline int32 LoadedRates = 0;
    static inline int32 Passes = 0, Failures = 0;
    static inline TWeakObjectPtr<AFGBuildableFactory> DemoMiner, DemoSmelter, Switched, Stocked, Blocked;
    static inline TSubclassOf<UFGRecipe> SwitchTo;
    // A Hyper pressurizer swapped for the game's own a few seconds in (section 23).
    static inline TWeakObjectPtr<AFGBuildableFactory> SwapWell;
    static inline TWeakObjectPtr<AFGResourceNodeFrackingCore> SwapCore; // its well, until the game's own is built there
    static inline TWeakObjectPtr<AFGBuildableResourceExtractor> SwapExtractor; // the extractor on it
    // Flux rates set, by machine name (names survive a save), to check after a load.
    static inline TMap<FString, float> SetRates;
    /** Machines with nothing to do: each must ask the grid for its idle draw only. The Flux gets another rate when the warm-up ends. */
    struct FIdle
    {
        FString Name, Actor;
        TWeakObjectPtr<AFGBuildableFactory> Machine;
    };
    static inline TArray<FIdle> Idles;
    /** An AWESOME Sink at the end of a belt from a Hyperminer Flux (section 24). A Hyper Sink's items and points are counted by its collect
     * hook (FSinkBudget); the vanilla one's are the game's point total less every Hyper Sink's. */
    struct FSinkRig
    {
        FString Name, Actor;
        TWeakObjectPtr<AFGBuildableFactory> Sink;
        double Target = 0;
        bool bCheckRate = true;
        int64 Items = 0, Points = 0; // the hook's counts when the window opened
        TWeakObjectPtr<AFGBuildableConveyorBelt> Feed;
    };
    static inline TArray<FSinkRig> Sinks;
    static inline int64 PointsAtOpen = 0; // the game's total, default track
    static inline int32 OrePoints = 0;    // what an iron ore is worth (1 in DT_ResourceSinkPoints)
    // The sink whose belt is taken away 40 s in, and when that was: its "producing" must end within 3.5 s.
    static inline TWeakObjectPtr<AFGBuildableFactory> IdleSink;
    static inline TWeakObjectPtr<AFGBuildableConveyorBelt> IdleBelt;
    static inline double IdleSince = 0;
    /** Power storage on a grid of its own (section 25), joined by hidden connections as a generator rig: a Hyper Coal Generator or none,
     * a vanilla Constructor drawing a fixed load (not TickGenerators' load, which follows its generator up to 99.9 %), and its batteries.
     * Each battery's store (its battery info's) must move its want a minute over a window, or hold a figure (no grid). */
    struct FCell
    {
        TWeakObjectPtr<AFGBuildableFactory> Battery;
        FString Actor;
        double Want = 0;   // MWh a minute
        double Holds = -1; // or the store it must keep
        bool bCheckRate = true;
        double Open = 0; // its store when the window opened
    };
    struct FBatteryRig
    {
        FString Name;
        FVector At = FVector::ZeroVector;
        TWeakObjectPtr<AFGBuildableGeneratorFuel> Gen;
        TWeakObjectPtr<AFGBuildableManufacturer> Load;
        FString GenActor, LoadActor;
        TSubclassOf<UFGItemDescriptor> Fuel; // its generator's, by hand with water
        float LoadMW = 0;
        TArray<FCell> Cells;
        bool bOrder = false; // log which battery the game's battery step finds first on its grid
        // Its generator's fuel and water taken away this long after the start (0: never), then the grid checked 5 and 20 s on.
        double StopAt = 0, Stopped = 0, StopStore = -1;
        bool bStopped = false, bStopChecked = false;
    };
    static inline TArray<FBatteryRig> Batteries;

    static void Check(bool bPass, const FString &What)
    {
        ++(bPass ? Passes : Failures);
        UE_LOG(LogHypermachines, Display, TEXT("SELFTEST %s %s"), bPass ? TEXT("pass") : TEXT("FAIL"), *What);
    }
    /** FG.GameRules.NoPower, as the test server runs: the game then makes up any grid's shortfall itself (measured: a battery with a
     * 10,000 MW load and no generator reports 10,000 MW produced, 0 from batteries), so no battery ever discharges. Discharge checks
     * are skipped, not failed; a run with NoPower off checks them (docs/roadmap.md, the storage self-test). */
    static bool NoPowerRule(const UObject *Context)
    {
        const UWorld *World = Context ? Context->GetWorld() : nullptr;
        const AFGGameState *State = World ? World->GetGameState<AFGGameState>() : nullptr;
        return State && State->GetCheatNoPower(); // the rule is kept on the game state, not a console variable
    }
    static void Skip(const FString &What)
    {
        UE_LOG(LogHypermachines, Display, TEXT("SELFTEST skip %s (NoPower: no battery discharges)"), *What);
    }
    static void SetRate(AHypermachinesSubsystem *Store, AFGBuildableFactory *M, float PerMinute)
    {
        Store->Remember(FPlayerInfoHandle(), M, PerMinute);
        Store->SetFluxRate(M, PerMinute);
        if (M)
            SetRates.Add(M->GetName(), PerMinute);
    }
    static const FMachine *Row(const TCHAR *Asset)
    {
        return Machines().FindByPredicate([Asset](const FMachine &M) { return FCString::Strcmp(M.Asset, Asset) == 0; });
    }
    static TSubclassOf<UFGRecipe> VanillaRecipe(const TCHAR *Path)
    {
        const FString Name = FPaths::GetBaseFilename(Path);
        return LoadClass<UFGRecipe>(nullptr, *FString::Printf(TEXT("/Game/FactoryGame/Recipes/%s.%s_C"), Path, *Name));
    }
    /** A machine's pipe port on a recipe item's slot (the game points each at its fluid's), if any. */
    static UFGPipeConnectionComponent *PipeOf(AFGBuildableManufacturer *M, int32 Index, EPipeConnectionType Type)
    {
        TInlineComponentArray<UFGPipeConnectionComponent *> Pipes(M);
        for (UFGPipeConnectionComponent *Pipe : Pipes)
            if (Pipe->GetPipeConnectionType() == Type && Pipe->GetInventoryAccessIndex() == Index)
                return Pipe;
        return nullptr;
    }
    /** Its recipe's ingredients, every frame; not a fluid that comes in by a connected pipe. */
    static void Stock(AFGBuildableManufacturer *M)
    {
        if (!M || !M->GetCurrentRecipe())
            return;
        const TArray<FItemAmount> In = UFGRecipe::GetIngredients(M, M->GetCurrentRecipe());
        for (int32 I = 0; I < In.Num(); ++I)
            if (UFGPipeConnectionComponent *Pipe = IsFluid(In[I].ItemClass) ? PipeOf(M, I, EPipeConnectionType::PCT_CONSUMER) : nullptr; !Pipe || !Pipe->IsConnected())
                M->GetInputInventory()->AddStack(FInventoryStack(IsFluid(In[I].ItemClass) ? 100000000 : 100000, In[I].ItemClass), true);
    }
    static float PurityScale(const AFGResourceNode *Node)
    {
        return Node->GetResourcePurity() == RP_Inpure ? .5f : Node->GetResourcePurity() == RP_Pure ? 2.f : 1.f;
    }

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

    /** Straight pipes out of a pipe port, 8 m a piece, or one pipe from it to another port (To). The last piece is a rig's sink. */
    static AFGBuildablePipeline *PipeRun(UWorld *World, UFGPipeConnectionComponent *Port, UClass *PipeClass, int32 Pieces, UFGPipeConnectionComponent *To = nullptr)
    {
        UFGPipeConnectionComponent *Last = Port;
        AFGPipeSubsystem *Pipes = AFGPipeSubsystem::Get(World);
        TArray<AFGBuildablePipeline *> Run;
        for (int32 I = 0; Port && PipeClass && Pipes && I < Pieces; ++I)
        {
            const FVector Local = To ? To->GetComponentLocation() - Port->GetComponentLocation() : Port->GetForwardVector() * 800;
            auto *Pipe = Cast<AFGBuildablePipeline>(Spawn(World, PipeClass, Last->GetComponentLocation(), [&](AFGBuildable *Built) {
                *Cast<AFGBuildablePipeline>(Built)->GetMutableSplinePointData() = {FSplinePointData(FVector::ZeroVector, Local), FSplinePointData(Local, Local)};
            }));
            if (!Pipe)
                return nullptr;
            Last->SetConnection(Pipe->GetPipeConnection0());
            Last = Pipe->GetPipeConnection1();
            Run.Add(Pipe);
        }
        if (To && Run.Num())
            Last->SetConnection(To);
        // Joined after they were spawned: one network again.
        for (AFGBuildablePipeline *Pipe : Run)
            Pipes->UnregisterFluidIntegrant(Pipe);
        for (AFGBuildablePipeline *Pipe : Run)
            Pipes->RegisterFluidIntegrant(Pipe);
        UE_LOG(LogHypermachines, Display, TEXT("Self-test: %d %s from %s to %s, network %d, flow limit %.0f m³ a minute"), Run.Num(), *GetNameSafe(PipeClass),
               *GetNameSafe(Port ? Port->GetOwner() : nullptr), *GetNameSafe(To ? To->GetOwner() : nullptr), Run.Num() ? Run[0]->GetPipeConnection0()->GetPipeNetworkID() : -1,
               Run.Num() ? Run.Last()->GetFluidBox()->FlowLimit * 60 : 0.f);
        return Run.Num() == Pieces ? Run.Last() : nullptr;
    }
    static UFGPipeConnectionComponent *FirstPipe(AActor *A)
    {
        TInlineComponentArray<UFGPipeConnectionComponent *> Ports(A);
        return Ports.Num() ? Ports[0] : nullptr;
    }

    static AFGBuildableFactory *Machine(UWorld *World, const TCHAR *Asset, const FVector &At, AActor *Node, TSubclassOf<UFGRecipe> Recipe, UClass *Class = nullptr)
    {
        AFGBuildable *B = Spawn(World, Class ? Class : Load(FString(TEXT("Build_")) + Asset), At, [&](AFGBuildable *Built) {
            if (auto *X = Node ? Cast<AFGBuildableResourceExtractorBase>(Built) : nullptr)
                X->SetExtractableResource(Node);
            else if (auto *G = Node ? Cast<AFGBuildableGeneratorGeoThermal>(Built) : nullptr)
                G->SetExtractableResource(Node);
        });
        if (auto *M = Cast<AFGBuildableManufacturer>(B); M && Recipe)
            M->SetRecipe(Recipe);
        const auto *OnNode = Cast<AFGResourceNode>(Node);
        UE_LOG(LogHypermachines, Display, TEXT("Self-test: built %s as %s%s"), Asset, *GetNameSafe(B),
               OnNode ? *FString::Printf(TEXT(" on a %s node"), *UEnum::GetValueAsString(OnNode->GetResourcePurity())) : Node ? *(TEXT(" on ") + Node->GetName()) : TEXT(""));
        return Cast<AFGBuildableFactory>(B);
    }

    static FRig &AddRig(const FString &Name, AFGBuildableFactory *M, double Target)
    {
        FRig &Rig = Rigs.AddDefaulted_GetRef();
        Rig.Name = Name, Rig.Machine = M, Rig.Target = Target, Rig.Drain = OutputOf(M);
        return Rig;
    }
    static UFGInventoryComponent *OutputOf(AFGBuildableFactory *M)
    {
        if (auto *X = Cast<AFGBuildableResourceExtractor>(M))
            return X->GetOutputInventory();
        auto *S = Cast<AFGBuildableManufacturer>(M);
        return S ? S->GetOutputInventory() : nullptr;
    }

    static inline TWeakObjectPtr<AFGBuildableManufacturer> SloopFrom, SloopOnMk4, SloopOnMk5;
    /** A slooped Hypersmelter Mk.4 copied and pasted as the server gets it, by a player carrying three sloops: a Mk.4 takes one of
     * them and the boost, a Mk.5 neither. The copy key and the window are the client's. */
    static void CheckSloopPaste(UWorld *World)
    {
        AFGBuildableManufacturer *From = SloopFrom.Get(), *Mk4 = SloopOnMk4.Get(), *Mk5 = SloopOnMk5.Get();
        UClass *Body = LoadClass<AFGCharacterPlayer>(nullptr, TEXT("/Game/FactoryGame/Character/Player/Char_Player.Char_Player_C"));
        const TSubclassOf<UFGItemDescriptor> Sloop = LoadClass<UFGItemDescriptor>(nullptr, TEXT("/Game/FactoryGame/Prototype/WAT/Desc_WAT1.Desc_WAT1_C"));
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        auto *Player = From && Body ? World->SpawnActor<AFGCharacterPlayer>(Body, From->GetActorLocation() + FVector(0, 0, 1500), FRotator::ZeroRotator, Params) : nullptr;
        UFGInventoryComponent *Bag = Player ? Player->GetInventory() : nullptr;
        auto *Copy = From ? Cast<UFGManufacturerClipboardSettings>(IFGFactoryClipboardInterface::Execute_CopySettings(From)) : nullptr;
        if (!Mk4 || !Mk5 || !Bag || !Copy)
            return Check(false, FString::Printf(TEXT("sloop paste: machines %d %d, player's inventory %d, copy %d"), Mk4 != nullptr, Mk5 != nullptr, Bag != nullptr, Copy != nullptr));
        Bag->AddStack(FInventoryStack(3, Sloop), true);
        const int32 Had = Bag->GetNumItems(Sloop);
        Check(Had == 3 && Copy->mTargetProductionBoost == 2.f && Copy->mProductionBoostShardDescriptor,
              FString::Printf(TEXT("sloop paste: carries %d, the copy holds a boost of %.2f from %s"), Had, Copy->mTargetProductionBoost, *GetNameSafe(Copy->mProductionBoostShardDescriptor)));
        const auto Paste = [&](AFGBuildableManufacturer *On, int32 Sloops, float Boost, int32 Left) {
            GetMutableDefault<UFGManufacturerClipboardRCO>()->Server_PasteSettings_Implementation(On, Player, Copy->mRecipe, Copy->mTargetPotential, Copy->mTargetProductionBoost,
                                                                                              Copy->mOverclockingShardDescriptor, Copy->mProductionBoostShardDescriptor);
            const int32 In = On->GetPotentialInventory()->GetNumItems(Sloop), Now = Bag->GetNumItems(Sloop);
            Check(In == Sloops && On->GetPendingProductionBoost() == Boost && Now == Left && On->GetCurrentRecipe() == Copy->mRecipe,
                  FString::Printf(TEXT("sloop paste on %s: %d in, boost %.2f, player keeps %d; want %d, %.2f, %d"), *On->GetName(), In, On->GetPendingProductionBoost(), Now, Sloops, Boost, Left));
        };
        Paste(Mk4, 1, 2.f, 2);
        Paste(Mk5, 0, 1.f, 2);
        Player->Destroy();
    }

    /** A loaded save: every rig again, found by its actors' names, for one more report window over the state a load rebuilds (batches,
     * generators' MW, a half-burnt rod's waste, wells, grown slots). Its report ends with "SELFTEST loaded". */
    static void Reload(UWorld *World)
    {
        TMap<FString, AActor *> ByName;
        for (TActorIterator<AFGBuildable> It(World); It; ++It)
            ByName.Add(It->GetName(), *It);
        const auto Find = [&](const FString &Name) {
            AActor *const *Found = ByName.Find(Name);
            return Found ? *Found : nullptr;
        };
        int32 Back = 0;
        for (FRig &Rig : Rigs)
        {
            const bool bDrained = Rig.Drain != nullptr; // the old world's: only whether there was one
            Rig.Machine = Cast<AFGBuildableFactory>(Find(Rig.Actor));
            Rig.Sink = Cast<AFGBuildablePipeline>(Find(Rig.SinkActor));
            Rig.Drain = bDrained ? OutputOf(Rig.Machine.Get()) : nullptr;
            Back += Rig.Machine.IsValid() && (Rig.SinkActor.IsEmpty() || Rig.Sink.IsValid());
        }
        for (FGenRig &Rig : Gens)
        {
            Rig.Gen = Cast<AFGBuildableGenerator>(Find(Rig.GenActor));
            Rig.Load = Cast<AFGBuildableManufacturer>(Find(Rig.LoadActor));
            Rig.bLoaded = false; // its load's draw is not saved
            const auto *Fuel = Cast<AFGBuildableGeneratorFuel>(Rig.Gen.Get());
            Rig.Fuel = Rig.bFuelByHand && Fuel && Fuel->GetDefaultFuelClasses().Num() ? Fuel->GetDefaultFuelClasses()[0].LoadSynchronous() : nullptr;
            Back += Rig.Gen.IsValid() && Rig.Load.IsValid();
        }
        for (FSinkRig &Rig : Sinks)
        {
            Rig.Sink = Cast<AFGBuildableFactory>(Find(Rig.Actor));
            Back += Rig.Sink.IsValid();
        }
        for (FBatteryRig &Rig : Batteries)
        {
            Rig.Gen = Cast<AFGBuildableGeneratorFuel>(Find(Rig.GenActor));
            Rig.Load = Cast<AFGBuildableManufacturer>(Find(Rig.LoadActor));
            FHypermachinesHooks::SetLoad(Rig.Load.Get(), Rig.LoadMW); // a draw set by hand is not saved
            const AFGBuildableGeneratorFuel *G = Rig.Gen.Get();
            Rig.Fuel = G && G->GetDefaultFuelClasses().Num() ? G->GetDefaultFuelClasses()[0].LoadSynchronous() : nullptr;
            bool bAll = (Rig.GenActor.IsEmpty() || G) && (Rig.LoadActor.IsEmpty() || Rig.Load.IsValid());
            for (FCell &C : Rig.Cells)
            {
                C.Battery = Cast<AFGBuildableFactory>(Find(C.Actor));
                bAll &= C.Battery.IsValid();
            }
            // Its generator ran dry before the save (40 s in; the save is after the first window): from the load on, the battery carries
            // the whole load.
            if (Rig.StopAt > 0 && Rig.Cells.Num())
                Rig.bStopped = Rig.bStopChecked = true, Rig.Cells[0].bCheckRate = true, Rig.Cells[0].Want = -Rig.LoadMW / 60.0;
            Back += bAll;
        }
        for (FIdle &Idle : Idles)
        {
            Idle.Machine = Cast<AFGBuildableFactory>(Find(Idle.Actor));
            Back += Idle.Machine.IsValid();
        }
        IdleSince = 0;
        const int32 All = Rigs.Num() + Gens.Num() + Sinks.Num() + Batteries.Num() + Idles.Num();
        Check(Back == All, FString::Printf(TEXT("loaded: %d of %d rigs found again"), Back, All));
        bReloaded = true, bWarm = bDone = false;
        Started = WindowStart = World->GetTimeSeconds();
        FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([World = TWeakObjectPtr<UWorld>(World)](float) { return World.IsValid() && Tick(World.Get()); }));
    }

    /** The MAM tree: registered, a research per tier that costs something and unlocks that tier of every machine. On a fresh
     * save each recipe is locked until its research; on a test-build save (legacy marker) Unlock bought them all. */
    static void Research(UWorld *World)
    {
        UClass *Tree = Load(TEXT("ResearchTree_Hypermachines"));
        TArray<TSubclassOf<UFGResearchTree>> Trees;
        AFGResearchManager::Get(World)->GetAllResearchTrees(Trees);
        TArray<UClass *> InTree;
        if (Tree)
            for (const UFGResearchTreeNode *Node : UFGResearchTree::GetNodes(Tree))
                InTree.Add(Node ? Node->GetNodeSchematic().Get() : nullptr);
        Check(Tree && Trees.Contains(Tree) && InTree.Num() == Tiers + 1, FString::Printf(TEXT("the MAM has our tree, with %d researches"), InTree.Num()));
        AFGSchematicManager *Schematics = AFGSchematicManager::Get(World);
        AFGRecipeManager *Recipes = AFGRecipeManager::Get(World);
        const bool bLegacy = Schematics->IsSchematicPurchased(UHypermachinesSchematic::StaticClass());
        // The advanced game setting that gives every research (private, so read by name).
        const AFGGameRulesSubsystem *Rules = AFGGameRulesSubsystem::Get(World);
        const FBoolProperty *AllResearch = FindFProperty<FBoolProperty>(AFGGameRulesSubsystem::StaticClass(), TEXT("mUnlockAllResearchSchematics"));
        const bool bAllGiven = Rules && AllResearch && AllResearch->GetPropertyValue_InContainer(Rules);
        for (int32 Tier = 0; Tier <= Tiers; ++Tier)
        {
            UClass *Node = LoadResearch(Tier);
            const TArray<UFGUnlock *> Unlocks = Node ? UFGSchematic::GetUnlocks(Node) : TArray<UFGUnlock *>();
            const auto *Unlock = Unlocks.Num() == 1 ? Cast<UFGUnlockRecipe>(Unlocks[0]) : nullptr;
            const TArray<TSubclassOf<UFGRecipe>> Gives = Unlock ? Unlock->GetRecipesToUnlock() : TArray<TSubclassOf<UFGRecipe>>();
            // This tier of every machine, and the earlier tiers of one that starts here (FirstResearch).
            TArray<UClass *> Ours;
            for (const FMachine &M : Machines())
                for (int32 Of = 0; Of <= Tiers; ++Of)
                    if (FMath::Max(Of, M.FirstResearch) == Tier)
                        Ours.Add(Load(TEXT("Recipe_") + FString(M.Asset) + TierSuffix(Of)));
            const auto All = [&](bool bAvailable) { return Ours.Num() && Algo::AllOf(Ours, [&](UClass *R) { return R && Recipes->IsRecipeAvailable(R) == bAvailable; }); };
            const int32 Costs = Node ? UFGSchematic::GetCost(Node).Num() : 0;
            Check(Node && InTree.Contains(Node) && Costs > 0 && Gives.Num() == Ours.Num() && Algo::AllOf(Ours, [&](UClass *R) { return R && Gives.Contains(R); }),
                  FString::Printf(TEXT("Research_Hypermachines%s: in the tree, %d kinds of item to pay, unlocks %d recipes of %d machines"), *TierSuffix(Tier), Costs,
                                  Gives.Num(), Ours.Num()));
            if (!Node || Ours.Contains(nullptr))
                continue;
            if (bLegacy || bAllGiven)
            {
                Check(Schematics->IsSchematicPurchased(Node) && All(true),
                      FString::Printf(TEXT("%s: Research_Hypermachines%s given, recipes available"), bLegacy ? TEXT("test-build save") : TEXT("all research setting"), *TierSuffix(Tier)));
                continue;
            }
            const bool bLocked = All(false);
            Schematics->GiveAccessToSchematic(Node, nullptr, ESchematicUnlockFlags::Force | ESchematicUnlockFlags::SuppressNarrativeMessages | ESchematicUnlockFlags::BlockTelemetry);
            Check(bLocked && All(true), FString::Printf(TEXT("Research_Hypermachines%s: recipes locked before (%d), available after"), *TierSuffix(Tier), bLocked));
        }
    }

    /** The busiest-port rule on vanilla recipes, worked out by hand: solid, fluid, fluid-first and no-ingredient. */
    static void CheckCycles(UWorld *World)
    {
        const FMachine *Smelter = Row(TEXT("Hypersmelter"));
        const struct
        {
            const TCHAR *Recipe;
            int32 Tier;
            float Rate, Want;
        } Cases[] = {
            {TEXT("Smelter/Recipe_IngotIron"), 0, 2400, 2400},                // 1 ore, 1 ingot
            {TEXT("Smelter/Recipe_IngotCaterium"), 0, 2400, 800},             // 3 ore a cycle on the Mk.1 belt
            {TEXT("Smelter/Recipe_IngotCaterium"), Tiers, 240000, 80000},     // a Flux at 240,000
            {TEXT("OilRefinery/Recipe_Plastic"), 0, 2400, 400},               // 3 m³ of oil a cycle on the Mk.1 pipe (1,200 m³)
            {TEXT("OilRefinery/Recipe_Plastic"), Tiers, 240000, 20000},       // a Flux's pipe stops at 60,000 m³
            {TEXT("OilRefinery/Recipe_AluminaSolution"), 5, 120000, 3333.33f}, // 18 m³ of water on the Mk.6 pipe; a fluid first product
            {TEXT("OilRefinery/Recipe_UnpackageWater"), 0, 2400, 600},        // 2 m³ of water out on the Mk.1 pipe
            {TEXT("Converter/Recipe_QuantumEnergy"), 0, 2400, 120},           // no ingredients: 10 m³ out on the Mk.1 pipe
        };
        for (const auto &C : Cases)
        {
            const TSubclassOf<UFGRecipe> Recipe = VanillaRecipe(C.Recipe);
            const float Got = Recipe ? CyclesPerMinute(UFGRecipe::GetIngredients(World, Recipe), UFGRecipe::GetProducts(Recipe), C.Rate, PipeRateOf({Smelter, C.Tier}, C.Rate)) : -1.f;
            Check(FMath::IsNearlyEqual(Got, C.Want, C.Want * 1e-4f), FString::Printf(TEXT("%s at %s, %.0f a minute: %.2f cycles a minute, want %.2f"), C.Recipe,
                                                                                    *KindName({Smelter, C.Tier}).ToString(), C.Rate, Got, C.Want));
        }
        // No ingredients: its products alone (1 ingot a cycle on the belt).
        const TSubclassOf<UFGRecipe> Iron = VanillaRecipe(TEXT("Smelter/Recipe_IngotIron"));
        const float Got = CyclesPerMinute({}, UFGRecipe::GetProducts(Iron), 2400, 1200);
        Check(Got == 2400, FString::Printf(TEXT("a recipe with no ingredients, 1 ingot a cycle at 2,400: %.0f cycles a minute"), Got));
    }
    /** What the rate box makes of what is typed. */
    static void CheckTyping()
    {
        const TPair<const TCHAR *, double> Cases[] = {
            {TEXT("2400"), 2400}, {TEXT("2.5"), 3}, {TEXT("2,4"), 2}, {TEXT("12.5"), 13}, {TEXT("1,200"), 1200}, {TEXT("1.200"), 1200}, {TEXT(" 1 200 "), 1200},
            {TEXT("1\u00A0200"), 1200}, {TEXT("1\u202F200"), 1200}, {TEXT("1'200"), 1200}, {TEXT("1\u2019200"), 1200}, {TEXT("1,234,567"), 1234567}, {TEXT("1.200,5"), 1201},
            {TEXT("1.2345"), 1}, {TEXT(".6"), 1}, {TEXT("5."), 5}, {TEXT("-5"), 0}, {TEXT("1.2.3"), 0}, {TEXT("1,200x"), 0}, {TEXT("1e5"), 0}, {TEXT("."), 0}, {TEXT(""), 0}};
        for (const auto &[Typed, Want] : Cases)
            Check(ParseRate(Typed) == Want, FString::Printf(TEXT("typed \"%s\": %.0f, want %.0f (0: not a number)"), Typed, ParseRate(Typed), Want));
    }

    /** The game only makes handles for players who joined: this lays one out by hand (service, index into its player table). */
    static FPlayerInfoHandle Player(int32 Number)
    {
        struct { uint8 Service; int32 Index; } Raw{1, Number};
        static_assert(sizeof(Raw) == sizeof(FPlayerInfoHandle));
        FPlayerInfoHandle Handle;
        FMemory::Memcpy(&Handle, &Raw, sizeof(Raw));
        return Handle;
    }
    static void Later(AHypermachinesSubsystem *Store, TFunction<void()> Then)
    {
        FTimerHandle Timer;
        Store->GetWorldTimerManager().SetTimer(Timer, FTimerDelegate::CreateWeakLambda(Store, MoveTemp(Then)), 1.f, false);
    }
    /** Each player's new Flux starts at the last rate they gave that machine, and a blueprint's at the rate of the one it was made from. */
    static void CheckPlayers(AHypermachinesSubsystem *Store, const FVector &At)
    {
        UWorld *World = Store->GetWorld();
        const auto Flux = [=](const TCHAR *Asset, int32 Spot, const FPlayerInfoHandle &By) {
            AFGBuildableFactory *M = Machine(World, Asset, At + FVector(0, 3000 * Spot, 0), nullptr, nullptr);
            if (M)
                M->BuiltBy = By; // the build gun marks it after it is built too
            return TWeakObjectPtr<AFGBuildableFactory>(M);
        };
        const auto Runs = [=](const TWeakObjectPtr<AFGBuildableFactory> &M, float Want, const TCHAR *What) {
            const float Is = M.IsValid() ? Store->FluxRate(M.Get()) : -1.f;
            Check(Is == Want, FString::Printf(TEXT("%s: %.0f a minute, want %.0f"), What, Is, Want));
            if (M.IsValid())
                SetRates.Add(M->GetName(), Want); // checked again on the loaded save
        };
        const FPlayerInfoHandle A = Player(101), B = Player(102), C = Player(103);
        const float Shared = Store->LastRate(TEXT("Hypersmelter"), FPlayerInfoHandle()), OtherShared = Store->LastRate(TEXT("Hyperfoundry"), FPlayerInfoHandle());
        const TWeakObjectPtr<AFGBuildableFactory> ByA = Flux(TEXT("HypersmelterFlux"), 0, A), ByB = Flux(TEXT("HypersmelterFlux"), 1, B), ByC = Flux(TEXT("HypersmelterFlux"), 2, C);
        const TWeakObjectPtr<AFGBuildableFactory> Other = Flux(TEXT("HyperfoundryFlux"), 3, A), Bad = Flux(TEXT("HypersmelterFlux"), 4, A), Worse = Flux(TEXT("HypersmelterFlux"), 5, A);
        const TWeakObjectPtr<AFGBuildableFactory> Typed = Flux(TEXT("HypersmelterFlux"), 6, A), Battery = Flux(TEXT("HyperPowerStorageFlux"), 7, A);
        Store->Remember(A, ByA.Get(), 6000.f);
        Store->Remember(B, ByB.Get(), 200000.f);
        // Rates no rate box gives, as an edited blueprint file could hold.
        FHypermachinesHooks::SetOwnRate(Bad.Get(), 9e9f);
        FHypermachinesHooks::SetOwnRate(Worse.Get(), INFINITY);
        Store->SetFluxRate(Typed.Get(), 77700.f);
        Store->SetFluxRate(Battery.Get(), 5432.f);
        Later(Store, [=] {
            Check(Shared > 0.f && Shared != 6000.f && Shared != 200000.f, FString::Printf(TEXT("the rate kept for no player: %.0f"), Shared));
            Runs(ByA, 6000, TEXT("player A's new Flux"));
            Runs(ByB, 200000, TEXT("player B's new Flux"));
            Runs(ByC, Shared, TEXT("new Flux of a player who gave none"));
            Runs(Other, OtherShared, TEXT("player A's new Flux of another machine"));
            Runs(Bad, 240000, TEXT("Flux holding 9e9"));
            Runs(Worse, 6000, TEXT("Flux holding infinity"));
            auto *Blueprints = AFGBlueprintSubsystem::Get(World);
            FBlueprintRecord Record;
            Record.BlueprintName = TEXT("HypermachinesSelfTest");
            FBlueprintHeader Header = Blueprints->WriteBlueprintToArchive(Record, FTransform(At), {ByA.Get(), ByB.Get(), Typed.Get(), Battery.Get()}, FIntVector(4, 4, 4));
            Blueprints->EnumerateBlueprints(); // or the game doesn't know the file it just wrote
            UFGBlueprintDescriptor *Descriptor = Blueprints->CreateBlueprintDescriptor(Record, Header);
            TArray<AFGBuildable *> Placed;
            Blueprints->LoadStoredBlueprint(Descriptor, FTransform(At + FVector(0, 40000, 0)), Placed);
            TArray<TWeakObjectPtr<AFGBuildableFactory>> Copies;
            for (AFGBuildable *Buildable : Placed)
            {
                Buildable->BuiltBy = B; // placed by B: their own last rate has no say
                Copies.Add(Cast<AFGBuildableFactory>(Buildable));
            }
            Later(Store, [=] {
                TArray<int32> Got;
                for (const auto &Copy : Copies)
                    if (Copy.IsValid())
                    {
                        Got.Add(FMath::RoundToInt(Store->FluxRate(Copy.Get())));
                        SetRates.Add(Copy->GetName(), Store->FluxRate(Copy.Get()));
                    }
                Got.Sort();
                Check(Got == TArray<int32>{5432, 6000, 77700, 200000},
                      TEXT("blueprint's Flux rates (want 5432, 6000, 77700, 200000): ") + FString::JoinBy(Got, TEXT(", "), [](int32 Rate) { return FString::FromInt(Rate); }));
            });
        });
    }

    /** CyclesPossible on an empty machine: a recipe with no ingredients runs, one with ingredients waits. */
    static void CheckNoIngredients(AFGBuildableFactory *Empty)
    {
        auto *M = Cast<AFGBuildableManufacturer>(Empty);
        const TArray<FItemAmount> In = M ? UFGRecipe::GetIngredients(M, M->GetCurrentRecipe()) : TArray<FItemAmount>();
        const TArray<FItemAmount> Out = M ? UFGRecipe::GetProducts(M->GetCurrentRecipe()) : TArray<FItemAmount>();
        const FBatch None{nullptr, {}, Out}, Needs{nullptr, In, Out};
        const int64 Free = M ? CyclesPossible(M, None, 7) : -1, Starved = M ? CyclesPossible(M, Needs, 7) : -1;
        Check(Free == 7 && Starved == 0, FString::Printf(TEXT("empty machine: %lld of 7 cycles with no ingredients, %lld with ore"), Free, Starved));
    }
    /** Where the game puts products and points its pipes, on vanilla refineries (a solid first product, then a fluid first): a batch
     * adds product I to output slot I, and takes ingredient I into input slot I. Then GrowSlots on them: items to BigSlot, fluids 50x. */
    static void CheckSlots()
    {
        for (const TWeakObjectPtr<AFGBuildableManufacturer> &Weak : Refineries)
        {
            AFGBuildableManufacturer *M = Weak.Get();
            if (!M || !M->GetCurrentRecipe())
            {
                Check(false, TEXT("vanilla refinery for the slot checks"));
                continue;
            }
            const FString Name = GetNameSafe(M->GetCurrentRecipe());
            const TArray<FItemAmount> In = UFGRecipe::GetIngredients(M, M->GetCurrentRecipe()), Out = UFGRecipe::GetProducts(M->GetCurrentRecipe());
            FString Seen;
            bool bAll = true;
            using FSide = TPair<UFGInventoryComponent *, const TArray<FItemAmount> *>;
            const FSide Sides[] = {{M->GetInputInventory(), &In}, {M->GetOutputInventory(), &Out}};
            for (const auto &[Inventory, List] : Sides)
                for (int32 I = 0; I < List->Num(); ++I)
                {
                    FInventoryStack S;
                    const bool bHas = Inventory->GetStackFromIndex(I, S) && S.HasItems();
                    bAll &= bHas && S.Item.GetItemClass() == (*List)[I].ItemClass;
                    Seen += FString::Printf(TEXT(" %s[%d]=%s x%d"), Inventory == M->GetInputInventory() ? TEXT("in") : TEXT("out"), I, bHas ? *GetNameSafe(S.Item.GetItemClass()) : TEXT("-"), S.NumItems);
                }
            Check(bAll, FString::Printf(TEXT("vanilla refinery on %s keeps ingredient and product I in slot I:%s"), *Name, *Seen));
            TInlineComponentArray<UFGPipeConnectionComponent *> Pipes(M);
            int32 Used = 0, Right = 0;
            for (UFGPipeConnectionComponent *Pipe : Pipes)
            {
                const int32 Index = Pipe->GetInventoryAccessIndex();
                const TArray<FItemAmount> *List = Pipe->GetPipeConnectionType() == EPipeConnectionType::PCT_PRODUCER ? &Out : &In;
                if (Index < 0)
                    continue;
                ++Used;
                Right += List->IsValidIndex(Index) && IsFluid((*List)[Index].ItemClass);
            }
            Check(Used == 2 && Right == Used, FString::Printf(TEXT("vanilla refinery on %s: %d of %d pipes on their fluid's slot"), *Name, Right, Used));
            for (int32 Pass = 0; Pass < 2; ++Pass) // a second pass changes nothing
                GrowSlots(M->GetInputInventory()), GrowSlots(M->GetOutputInventory());
            FString Sizes;
            bool bSized = true;
            for (const auto &[Inventory, List] : Sides)
                for (int32 I = 0; I < List->Num(); ++I)
                {
                    const int32 Size = Inventory->GetSlotSize(I, nullptr);
                    bSized &= Size == (IsFluid((*List)[I].ItemClass) ? BigFluidSlot : BigSlot);
                    Sizes += FString::Printf(TEXT(" %d"), Size);
                }
            Check(bSized, FString::Printf(TEXT("grown slots on %s:%s"), *Name, *Sizes));
        }
    }

    static void Run(AHypermachinesSubsystem *Store)
    {
        UWorld *World = Store->GetWorld();
        // A loaded save: the rates set before saving are back.
        int32 Loaded = 0;
        for (TActorIterator<AFGBuildableFactory> It(World); It; ++It)
            if (IsFlux(*It))
                if (const float *Was = SetRates.Find(It->GetName()))
                {
                    ++Loaded;
                    Check(Store->FluxRate(*It) == *Was, FString::Printf(TEXT("loaded: %s at %.0f a minute, set %.0f"), *It->GetName(), Store->FluxRate(*It), *Was));
                }
        if (Loaded)
        {
            UE_LOG(LogHypermachines, Display, TEXT("Self-test: loaded save, %d Flux rates checked; one more report window over the rigs"), Loaded);
            LoadedRates = Loaded;
            const float A = Store->LastRate(TEXT("Hypersmelter"), Player(101)), B = Store->LastRate(TEXT("Hypersmelter"), Player(102));
            Check(A == 6000.f && B == 200000.f, FString::Printf(TEXT("loaded: last rates of players A and B %.0f and %.0f, want 6000 and 200000"), A, B));
            Reload(World);
            return;
        }
        Rigs.Reset(), Gens.Reset(), Sinks.Reset(), Batteries.Reset(), Idles.Reset(); // from an earlier world
        CheckTyping();
        Research(World);
        TSubclassOf<UFGRecipe> Ingot = LoadClass<UFGRecipe>(nullptr, TEXT("/Game/FactoryGame/Recipes/Smelter/Recipe_IngotIron.Recipe_IngotIron_C"));
        UClass *Ore = LoadClass<UFGItemDescriptor>(nullptr, TEXT("/Game/FactoryGame/Resource/RawResources/OreIron/Desc_OreIron.Desc_OreIron_C"));
        TArray<AFGResourceNode *> Impure, Normal, Any;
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
        // The nodes left over after 1, 2 and 4 below, for the other miners.
        for (int32 I = 2; I < Impure.Num(); ++I)
            Any.Add(Impure[I]);
        for (int32 I = 1; I < Normal.Num(); ++I)
            Any.Add(Normal[I]);
        Near(Any);
        int32 Next = 0;
        auto Free = [&]() -> AFGResourceNode * { return Any.IsValidIndex(Next) ? Any[Next++] : nullptr; };

        // 1. The Flux miner at 240,000 on an impure node.
        AFGBuildableFactory *FluxMiner = Machine(World, TEXT("HyperminerFlux"), Impure[0]->GetActorLocation(), Impure[0], nullptr);
        SetRate(Store, FluxMiner, 240000.f);
        AddRig(TEXT("Hyperminer Flux 240k, impure node"), FluxMiner, 240000);
        // 2. Mk.6 on a normal node: its tier rate.
        AddRig(TEXT("Hyperminer Mk.6, normal node"), Machine(World, TEXT("HyperminerMk6"), Normal[0]->GetActorLocation(), Normal[0], nullptr), 120000 * (Normal[0]->GetResourcePurity() == RP_Pure ? 2 : 1));
        // 3. The Flux smelter at 240,000 with its ore put in by hand.
        const FVector Up = First + FVector(0, 0, 4000);
        AFGBuildableFactory *FluxSmelter = Machine(World, TEXT("HypersmelterFlux"), Up, nullptr, Ingot);
        SetRate(Store, FluxSmelter, 240000.f);
        AddRig(TEXT("Hypersmelter Flux 240k, ore by hand"), FluxSmelter, 240000).bStock = true;
        // 4. The demo: Flux miner (impure) > Hyperbelt Flux at 240,000 > Flux smelter, the ingots counted.
        AFGBuildableFactory *DemoMiner = Machine(World, TEXT("HyperminerFlux"), Impure[1]->GetActorLocation(), Impure[1], nullptr);
        AFGBuildableFactory *DemoSmelter = Machine(World, TEXT("HypersmelterFlux"), Impure[1]->GetActorLocation() + FVector(3000, 0, 1500), nullptr, Ingot);
        FHypermachinesSelfTest::DemoMiner = DemoMiner, FHypermachinesSelfTest::DemoSmelter = DemoSmelter;
        SetRate(Store, DemoMiner, 240000.f);
        SetRate(Store, DemoSmelter, 240000.f);
        UClass *FluxBelt = LoadClass<UObject>(nullptr, TEXT("/Hyperbelt/Build_HyperbeltMk7.Build_HyperbeltMk7_C"));
        AFGBuildableConveyorBelt *B = DemoMiner && DemoSmelter ? Belt(World, FluxBelt, Port(DemoMiner, EFactoryConnectionDirection::FCD_OUTPUT), Port(DemoSmelter, EFactoryConnectionDirection::FCD_INPUT)) : nullptr;
        const bool bSpeed = SetFluxBeltSpeed(World, B, 240000.f);
        UE_LOG(LogHypermachines, Display, TEXT("Self-test: demo belt %s (%s), %.0f m, speed set %d"), *GetNameSafe(B), *GetNameSafe(FluxBelt), B ? B->GetLength() / 100 : 0.f, bSpeed);
        AddRig(TEXT("Demo: miner > Flux belt > smelter"), DemoSmelter, bSpeed ? 240000 : 2400);
        // 5. A clock set anyway (a save edit): the machine goes back to 100% and its own rate.
        int32 Step = 0;
        for (const float Clock : {1.f, 2.5f, .5f})
        {
            AFGBuildableFactory *Mk5 = Machine(World, TEXT("HypersmelterMk5"), Up + FVector(0, 2500 * ++Step, 0), nullptr, Ingot);
            FHypermachinesHooks::ForcePotential(Mk5, Clock);
            AddRig(FString::Printf(TEXT("Hypersmelter Mk.5 at %.0f%% clock"), Clock * 100), Mk5, 90000).bStock = true;
        }
        AFGBuildableFactory *FluxClocked = Machine(World, TEXT("HypersmelterFlux"), Up + FVector(0, 2500 * ++Step, 0), nullptr, Ingot);
        SetRate(Store, FluxClocked, 60000.f);
        FHypermachinesHooks::ForcePotential(FluxClocked, 2.5f);
        AddRig(TEXT("Hypersmelter Flux 60k at 250% clock"), FluxClocked, 60000).bStock = true;

        // 6. Every tier at its rate: smelters with ore by hand, miners on whatever iron nodes are left.
        for (int32 Tier = 0; Tier < Tiers; ++Tier)
        {
            const FString Mk = FString::Printf(TEXT("Mk%d"), Tier + 1);
            if (Tier != 4) // Mk.5 is in 5
            {
                AddRig(TEXT("Hypersmelter ") + Mk, Machine(World, *(TEXT("Hypersmelter") + Mk), Up + FVector(3000, 2500 * Tier, 0), nullptr, Ingot), TierRates[Tier]).bStock = true;
            }
            if (AFGResourceNode *Node = Free())
                AddRig(FString::Printf(TEXT("Hyperminer %s, %s node"), *Mk, *UEnum::GetValueAsString(Node->GetResourcePurity())),
                       Machine(World, *(TEXT("Hyperminer") + Mk), Node->GetActorLocation(), Node, nullptr), TierRates[Tier] * PurityScale(Node));
        }
        // 7. A Flux at its least, 1 a minute.
        AFGBuildableFactory *Slow = Machine(World, TEXT("HypersmelterFlux"), Up + FVector(6000, 0, 0), nullptr, Ingot);
        SetRate(Store, Slow, 1.f);
        AddRig(TEXT("Hypersmelter Flux at 1"), Slow, 1).bStock = true;
        // 8. A recipe change on a stocked machine, when the warm-up ends (copper from then on).
        SwitchTo = VanillaRecipe(TEXT("Smelter/Recipe_IngotCopper"));
        FRig &SwitchRig = AddRig(TEXT("Hypersmelter Mk.3, iron then copper"), Machine(World, TEXT("HypersmelterMk3"), Up + FVector(6000, 2500, 0), nullptr, Ingot), 30000);
        SwitchRig.bStock = true, Switched = SwitchRig.Machine;
        // 9. What is held comes back on dismantle: a smelter stocked by hand and a blocked miner (nothing taken out).
        Stocked = Machine(World, TEXT("HypersmelterMk1"), Up + FVector(6000, 5000, 0), nullptr, Ingot);
        CheckNoIngredients(Stocked.Get()); // still empty
        if (AFGResourceNode *Node = Free())
            Blocked = Machine(World, TEXT("HyperminerMk6"), Node->GetActorLocation(), Node, nullptr);
        // 10. A Flux built over another miner keeps that miner's rate: a Flux, then a vanilla Miner Mk.3. (The hook on the
        // hologram needs a player: check it by hand.)
        AFGResourceNode *A = Free(), *B2 = Free(), *C = Free(), *D = Free();
        if (A && B2 && C && D)
        {
            AFGBuildableFactory *OldFlux = Machine(World, TEXT("HyperminerFlux"), A->GetActorLocation(), A, nullptr);
            SetRate(Store, OldFlux, 12345.f);
            AFGBuildableFactory *NewFlux = Machine(World, TEXT("HyperminerFlux"), B2->GetActorLocation(), B2, nullptr);
            FHypermachinesHooks::KeepRate(Cast<AFGBuildableResourceExtractor>(OldFlux), NewFlux); // what building over it calls
            Check(Store->FluxRate(NewFlux) == 12345.f, FString::Printf(TEXT("Flux over a Flux at 12345: %.0f"), Store->FluxRate(NewFlux)));
            SetRates.Add(NewFlux->GetName(), Store->FluxRate(NewFlux));
            UClass *MinerMk3 = LoadClass<UObject>(nullptr, *(FString(VanillaFactory) + TEXT("MinerMk3/Build_MinerMk3.Build_MinerMk3_C")));
            auto *Vanilla = Cast<AFGBuildableResourceExtractor>(Machine(World, TEXT("MinerMk3"), C->GetActorLocation(), C, nullptr, MinerMk3));
            AFGBuildableFactory *OverVanilla = Machine(World, TEXT("HyperminerFlux"), D->GetActorLocation(), D, nullptr);
            const float Was = Vanilla ? 60.f * Vanilla->GetNumExtractedItemsPerCycle() / Vanilla->GetProductionCycleTime() : 0.f;
            if (Vanilla && OverVanilla)
            {
                FHypermachinesHooks::KeepRate(Vanilla, OverVanilla);
                Check(FMath::IsNearlyEqual(Store->FluxRate(OverVanilla), FMath::RoundToFloat(Was), 1.f),
                      FString::Printf(TEXT("Flux over a %s Miner Mk.3 at %.0f: %.0f"), *UEnum::GetValueAsString(C->GetResourcePurity()), Was, Store->FluxRate(OverVanilla)));
                SetRates.Add(OverVanilla->GetName(), Store->FluxRate(OverVanilla));
            }
        }
        else
            Check(false, TEXT("not enough free iron nodes for the build-over checks"));
        // 11. Copy keeps a Flux's rate for Paste (Paste itself needs a player: check it by hand).
        UFGFactoryClipboardSettings *Copy = IFGFactoryClipboardInterface::Execute_CopySettings(FluxClocked);
        Check(Copy && CopiedSettings.Get() == Copy && CopiedRate == 60000.f, FString::Printf(TEXT("copy of a Flux at 60000 holds %.0f"), CopiedRate));
        // Pasted only onto a Flux of the same machine: the Hyperminer Flux keeps its 240,000, a new Hypersmelter Flux takes 60,000.
        FHypermachinesHooks::Paste(DemoMiner, Copy, nullptr);
        AFGBuildableFactory *PastedOn = Machine(World, TEXT("HypersmelterFlux"), Up + FVector(6000, 7500, 0), nullptr, Ingot);
        FHypermachinesHooks::Paste(PastedOn, Copy, nullptr);
        Check(Store->FluxRate(DemoMiner) == 240000.f && PastedOn && Store->FluxRate(PastedOn) == 60000.f,
              FString::Printf(TEXT("paste of a Hypersmelter Flux at 60000: Hyperminer Flux %.0f (keeps 240000), Hypersmelter Flux %.0f"), Store->FluxRate(DemoMiner),
                              PastedOn ? Store->FluxRate(PastedOn) : -1.f));
        if (PastedOn)
            SetRates.Add(PastedOn->GetName(), 60000.f);
        // 12. The busiest port sets the rate: a caterium ingot takes 3 ore, so the ore runs at the tier's rate and a third as many
        // ingots come out.
        const TSubclassOf<UFGRecipe> Caterium = VanillaRecipe(TEXT("Smelter/Recipe_IngotCaterium"));
        Step = 0;
        const TPair<int32, double> CateriumRates[] = {{0, 800}, {5, 40000}, {Tiers, 80000}};
        for (const auto &[Tier, Want] : CateriumRates)
        {
            AFGBuildableFactory *M = Machine(World, *(TEXT("Hypersmelter") + TierSuffix(Tier)), Up + FVector(9000, 2500 * Step++, 0), nullptr, Caterium);
            if (Tier == Tiers)
                SetRate(Store, M, 240000.f);
            AddRig(KindName({Row(TEXT("Hypersmelter")), Tier}).ToString() + TEXT(", caterium (3 ore an ingot)"), M, Want).bStock = true;
        }
        // 13. The rule on recipes with fluids, and vanilla refineries for where products go (checked at the report).
        CheckCycles(World);
        UClass *Refinery = LoadClass<UObject>(nullptr, *(FString(VanillaFactory) + TEXT("OilRefinery/Build_OilRefinery.Build_OilRefinery_C")));
        Refineries.Reset();
        for (const TCHAR *Recipe : {TEXT("OilRefinery/Recipe_Plastic"), TEXT("OilRefinery/Recipe_AluminaSolution")})
            Refineries.Add(Cast<AFGBuildableManufacturer>(Machine(World, TEXT("OilRefinery"), Up + FVector(12000, 4000 * Refineries.Num(), 0), nullptr, VanillaRecipe(Recipe), Refinery)));

        // 14. Every manufacturer's Mk.1, Mk.6 and Flux (240,000) on vanilla recipes with 1, 2, 3 and 4 ingredients, stocked by hand. The
        // busiest port runs at the tier's rate; want is the first product a minute.
        const struct
        {
            const TCHAR *Asset;
            int32 Tier;
            const TCHAR *Recipe;
            double Want;
        } Recipes[] = {
            {TEXT("Hyperconstructor"), 0, TEXT("Constructor/Recipe_IronPlate"), 1600},        // 3 ingots > 2 plates
            {TEXT("Hyperconstructor"), 0, TEXT("Constructor/Recipe_Screw"), 2400},            // 1 rod > 4 screws: the output is busiest
            {TEXT("Hyperconstructor"), 5, TEXT("Constructor/Recipe_IronPlate"), 80000},
            {TEXT("Hyperconstructor"), Tiers, TEXT("Constructor/Recipe_IronPlate"), 160000},
            {TEXT("Hyperassembler"), 0, TEXT("Assembler/Recipe_IronPlateReinforced"), 200}, // 6 plates + 12 screws > 1
            {TEXT("Hyperassembler"), 5, TEXT("Assembler/Recipe_IronPlateReinforced"), 10000},
            {TEXT("Hyperassembler"), Tiers, TEXT("Assembler/Recipe_IronPlateReinforced"), 20000},
            {TEXT("Hyperfoundry"), 0, TEXT("Smelter/Recipe_IngotSteel"), 2400}, // 3 ore + 3 coal > 3 steel
            {TEXT("Hyperfoundry"), 5, TEXT("Smelter/Recipe_IngotSteel"), 120000},
            {TEXT("Hyperfoundry"), Tiers, TEXT("Smelter/Recipe_IngotSteel"), 240000},
            {TEXT("Hypermanufacturer"), 0, TEXT("SpaceElevatorParts/Recipe_SpaceElevatorPart_5"), 480}, // 5 + 5 + 1 + 2 > 1 control unit
            {TEXT("Hypermanufacturer"), 0, TEXT("Manufacturer/Recipe_Computer"), 150},                   // 4 + 8 + 16 > 1
            {TEXT("Hypermanufacturer"), 5, TEXT("Manufacturer/Recipe_ModularFrameHeavy"), 1000},         // 5 + 20 + 5 + 120 screws > 1
            {TEXT("Hypermanufacturer"), Tiers, TEXT("Manufacturer/Recipe_ModularFrameHeavy"), 2000},
            {TEXT("Hypermanufacturer"), Tiers, TEXT("Manufacturer/Recipe_Computer"), 15000},
        };
        Step = 0;
        for (const auto &R : Recipes)
        {
            const FVector At = Up + FVector(16000 + 3000 * (Step / 5), 3000 * (Step % 5), 0);
            ++Step;
            AFGBuildableFactory *M = Machine(World, *(R.Asset + TierSuffix(R.Tier)), At, nullptr, VanillaRecipe(R.Recipe));
            if (R.Tier == Tiers)
                SetRate(Store, M, 240000.f);
            AddRig(FString::Printf(TEXT("%s, %s"), *KindName({Row(R.Asset), R.Tier}).ToString(), *FPaths::GetBaseFilename(R.Recipe)), M, R.Want).bStock = true;
        }
        // 15. Four belts into one machine: a Hypermanufacturer Mk.6 on Heavy Modular Frames (120 screws a cycle, so 1,000 a minute), fed by
        // four Flux belts at 240,000 from Flux machines stocked by hand, each faster than it takes.
        const FVector Hub = Up + FVector(30000, 0, 0);
        AFGBuildableFactory *Fed = Machine(World, TEXT("HypermanufacturerMk6"), Hub, nullptr, VanillaRecipe(TEXT("Manufacturer/Recipe_ModularFrameHeavy")));
        const TPair<const TCHAR *, const TCHAR *> Feeds[] = {{TEXT("HyperassemblerFlux"), TEXT("Assembler/Recipe_ModularFrame")},
                                                             {TEXT("HyperconstructorFlux"), TEXT("Constructor/Recipe_SteelPipe")},
                                                             {TEXT("HyperassemblerFlux"), TEXT("Assembler/Recipe_EncasedIndustrialBeam")},
                                                             {TEXT("HyperconstructorFlux"), TEXT("Constructor/Recipe_Screw")}};
        int32 Belts = 0, I = 0;
        for (const auto &[Asset, Recipe] : Feeds)
        {
            auto *Feeder = Cast<AFGBuildableManufacturer>(Machine(World, Asset, Hub + FVector(-4500 + 3000 * I++, -5000, 0), nullptr, VanillaRecipe(Recipe)));
            SetRate(Store, Feeder, 240000.f);
            // A rig only to be stocked by hand (and found again after a load), never emptied.
            FRig &Feeds_ = AddRig(FString::Printf(TEXT("feeder %s"), Asset), Feeder, 0);
            Feeds_.bStock = true, Feeds_.bCheckRate = false, Feeds_.Drain = nullptr;
            AFGBuildableConveyorBelt *Line = Feeder && Fed ? Belt(World, FluxBelt, Port(Feeder, EFactoryConnectionDirection::FCD_OUTPUT), Port(Fed, EFactoryConnectionDirection::FCD_INPUT)) : nullptr;
            Belts += SetFluxBeltSpeed(World, Line, 240000.f);
        }
        Check(Belts == 4, FString::Printf(TEXT("four Flux belts into the Hypermanufacturer Mk.6: %d"), Belts));
        AddRig(TEXT("Hypermanufacturer Mk.6, four belts in"), Fed, 1000);
        // Somersloops: Mk.1 to Mk.4 make their boost's share more from the same ingredients (parts of an item carried over); a boost set
        // anyway on a machine that takes none goes back to 1.
        const TSubclassOf<UFGItemDescriptor> Sloop = LoadClass<UFGItemDescriptor>(nullptr, TEXT("/Game/FactoryGame/Prototype/WAT/Desc_WAT1.Desc_WAT1_C"));
        const struct
        {
            const TCHAR *Asset;
            int32 Tier;
            const TCHAR *Recipe;
            int32 Sloops;
            float Boost;
        } Slooped[] = {
            {TEXT("Hypersmelter"), 3, TEXT("Smelter/Recipe_IngotIron"), 1, 2.f}, // 120,000: a Mk.6 belt's most
            {TEXT("Hyperconstructor"), 0, TEXT("Constructor/Recipe_IronPlate"), 1, 2.f},
            {TEXT("Hyperassembler"), 2, TEXT("Assembler/Recipe_IronPlateReinforced"), 1, 1.5f},
            {TEXT("Hypermanufacturer"), 1, TEXT("Manufacturer/Recipe_Computer"), 1, 1.25f},
            {TEXT("Hyperrefinery"), 3, TEXT("OilRefinery/Recipe_Plastic"), 2, 2.f},
            {TEXT("HyperParticleAccelerator"), 0, TEXT("HadronCollider/Recipe_Diamond"), 4, 2.f},
            {TEXT("Hypersmelter"), 4, TEXT("Smelter/Recipe_IngotIron"), 1, 1.f},
            {TEXT("Hyperpackager"), 0, TEXT("OilRefinery/Recipe_PackagedWater"), 1, 1.f},
        };
        int32 At = 0;
        for (const auto &C : Slooped)
        {
            const TSubclassOf<UFGRecipe> Recipe = VanillaRecipe(C.Recipe);
            auto *M = Cast<AFGBuildableManufacturer>(Machine(World, *FString::Printf(TEXT("%sMk%d"), C.Asset, C.Tier + 1), Up + FVector(-12000, 5000 * At++, 6000), nullptr, Recipe));
            const FKind *Kind = KindOf(M);
            const FString Name = FString::Printf(TEXT("%s Mk.%d, %d sloops"), C.Asset, C.Tier + 1, C.Sloops);
            if (!Kind || !Recipe || !Sloop)
            {
                Check(false, Name + TEXT(": built"));
                continue;
            }
            const bool bTakes = C.Boost > 1.f;
            Check(TakesSloops(*Kind, M) == bTakes, FString::Printf(TEXT("%s: takes Somersloops %d, want %d"), *Name, TakesSloops(*Kind, M), bTakes));
            if (bTakes)
            {
                const int32 In = M->GetPotentialInventory()->AddStack(FInventoryStack(C.Sloops, Sloop), true);
                UE_LOG(LogHypermachines, Display, TEXT("Self-test: %s: %d in, pending boost %.2f, most %.2f"), *Name, In, M->GetPendingProductionBoost(), M->GetCurrentMaxProductionBoost());
                M->SetPendingProductionBoost(M->GetCurrentMaxProductionBoost()); // as the window does
                Check(In == C.Sloops && M->GetPendingProductionBoost() == C.Boost, FString::Printf(TEXT("%s: %d in, boost %.2f, want %.2f"), *Name, In, M->GetPendingProductionBoost(), C.Boost));
            }
            else
                M->SetPendingProductionBoost(2.f);
            const TArray<FItemAmount> Out = UFGRecipe::GetProducts(Recipe);
            FRig &Rig = AddRig(Name, M, CyclesPerMinute(UFGRecipe::GetIngredients(M, Recipe), Out, Kind->TierRate(), PipeRateOf(*Kind, Kind->TierRate())) * Units(Out[0]) * C.Boost);
            Rig.bStock = true, Rig.Boost = C.Boost;
            if (C.Tier == 3 && FCString::Strcmp(C.Asset, TEXT("Hypersmelter")) == 0)
                SloopFrom = M;
        }
        SloopOnMk4 = Cast<AFGBuildableManufacturer>(Machine(World, TEXT("HypersmelterMk4"), Up + FVector(-16000, 0, 6000), nullptr, nullptr));
        SloopOnMk5 = Cast<AFGBuildableManufacturer>(Machine(World, TEXT("HypersmelterMk5"), Up + FVector(-16000, 5000, 6000), nullptr, nullptr));

        // 16. Water Extractors on the nearest lake (a water volume: no purity), emptied by hand: vanilla's 120 m³, Mk.1, Mk.6, and a Flux
        // typed past its most (a pipe's 60,000). Placed in the air: a pump only needs its water volume set.
        const UClass *Water = LoadClass<UFGItemDescriptor>(nullptr, TEXT("/Game/FactoryGame/Resource/RawResources/Water/Desc_Water.Desc_Water_C"));
        AFGWaterVolume *Lake = nullptr;
        for (TActorIterator<AFGWaterVolume> It(World); It; ++It)
            if (Water && It->GetResourceClass().Get() == Water && (!Lake || FVector::Dist(It->GetActorLocation(), First) < FVector::Dist(Lake->GetActorLocation(), First)))
                Lake = *It;
        UE_LOG(LogHypermachines, Display, TEXT("Self-test: water from %s"), *GetNameSafe(Lake));
        const FVector Pumps = Up + FVector(0, -12000, 0);
        UClass *VanillaWater = LoadClass<UObject>(nullptr, *(FString(VanillaFactory) + TEXT("WaterPump/Build_WaterPump.Build_WaterPump_C")));
        AddRig(TEXT("vanilla Water Extractor"), Machine(World, TEXT("WaterPump"), Pumps, Lake, nullptr, VanillaWater), 120);
        AddRig(TEXT("Hyper Water Extractor Mk.1"), Machine(World, TEXT("HyperWaterExtractorMk1"), Pumps + FVector(3000, 0, 0), Lake, nullptr), 1200);
        AddRig(TEXT("Hyper Water Extractor Mk.6"), Machine(World, TEXT("HyperWaterExtractorMk6"), Pumps + FVector(6000, 0, 0), Lake, nullptr), 60000);
        AFGBuildableFactory *FluxPump = Machine(World, TEXT("HyperWaterExtractorFlux"), Pumps + FVector(9000, 0, 0), Lake, nullptr);
        Store->SetFluxRate(FluxPump, 240000.f);
        Check(Store->FluxRate(FluxPump) == 60000.f, FString::Printf(TEXT("Hyper Water Extractor Flux typed 240000: %.0f m³ a minute"), Store->FluxRate(FluxPump)));
        SetRates.Add(FluxPump->GetName(), Store->FluxRate(FluxPump));
        AddRig(TEXT("Hyper Water Extractor Flux 60k"), FluxPump, 60000);
        // 17. Into real pipes (Hyperpipes): a pump's port moves 600 m³ a minute in vanilla. Mk.1 into Hyperpipes Mk.1 and Mk.6 into Mk.6,
        // only the last pipe emptied, by hand.
        const TPair<int32, double> Runs[] = {{1, 1200}, {6, 60000}};
        for (const auto &[Mk, Want] : Runs)
        {
            AFGBuildableFactory *P = Machine(World, *FString::Printf(TEXT("HyperWaterExtractorMk%d"), Mk), Pumps + FVector(3000 * Mk, 6000, 0), Lake, nullptr);
            UClass *PipeClass = LoadClass<UObject>(nullptr, *FString::Printf(TEXT("/Hyperpipes/Build_HyperpipeMk%d.Build_HyperpipeMk%d_C"), Mk, Mk));
            AFGBuildablePipeline *End = P ? PipeRun(World, FirstPipe(P), PipeClass, 3) : nullptr;
            Check(End != nullptr, FString::Printf(TEXT("Hyperpipes Mk.%d run from a Hyper Water Extractor Mk.%d (needs Hyperpipes installed)"), Mk, Mk));
            FRig &Rig = AddRig(FString::Printf(TEXT("Hyper Water Extractor Mk.%d > Hyperpipes Mk.%d"), Mk, Mk), P, Want);
            Rig.Drain = nullptr, Rig.Sink = End;
        }
        // 18. Oil Extractors on the nearest free oil nodes: purity as the Hyperminer, but not for the Flux. And vanilla's, for its 120 m³.
        const UClass *Oil = LoadClass<UFGItemDescriptor>(nullptr, TEXT("/Game/FactoryGame/Resource/RawResources/CrudeOil/Desc_LiquidOil.Desc_LiquidOil_C"));
        TArray<AFGResourceNode *> Wells;
        for (TActorIterator<AFGResourceNode> It(World); It; ++It)
            if (Oil && It->GetResourceClass().Get() == Oil && !It->IsOccupied() && !It->IsA<AFGResourceNodeFrackingSatellite>() && !It->GetClass()->GetName().Contains(TEXT("Deposit")))
                Wells.Add(*It);
        Near(Wells);
        UE_LOG(LogHypermachines, Display, TEXT("Self-test: %d free oil nodes"), Wells.Num());
        if (Wells.Num() >= 4)
        {
            UClass *VanillaOil = LoadClass<UObject>(nullptr, *(FString(VanillaFactory) + TEXT("OilPump/Build_OilPump.Build_OilPump_C")));
            AddRig(FString::Printf(TEXT("vanilla Oil Extractor, %s node"), *UEnum::GetValueAsString(Wells[0]->GetResourcePurity())),
                   Machine(World, TEXT("OilPump"), Wells[0]->GetActorLocation(), Wells[0], nullptr, VanillaOil), 120 * PurityScale(Wells[0]));
            for (int32 Tier : {0, 5})
            {
                AFGResourceNode *Well = Wells[Tier ? 2 : 1];
                const FKind Kind{Row(TEXT("HyperOilExtractor")), Tier};
                AddRig(FString::Printf(TEXT("%s, %s node"), *KindName(Kind).ToString(), *UEnum::GetValueAsString(Well->GetResourcePurity())),
                       Machine(World, *(TEXT("HyperOilExtractor") + TierSuffix(Tier)), Well->GetActorLocation(), Well, nullptr),
                       FMath::Min(Kind.TierRate() * PurityScale(Well), PipeRates[Tiers - 1])); // at most one Mk.6 pipe's
            }
            AFGBuildableFactory *FluxOil = Machine(World, TEXT("HyperOilExtractorFlux"), Wells[3]->GetActorLocation(), Wells[3], nullptr);
            SetRate(Store, FluxOil, 30000.f);
            AddRig(FString::Printf(TEXT("Hyper Oil Extractor Flux 30k, %s node"), *UEnum::GetValueAsString(Wells[3]->GetResourcePurity())), FluxOil, 30000);
        }
        else
            Check(false, TEXT("not enough free oil nodes for the Oil Extractor rigs"));

        // 19. Fluid manufacturers stocked by hand (fluids put straight in their slots), every output emptied: Mk.1, Mk.6 and Flux each, on
        // fluid-in and fluid-out recipes, fluid-first products and four ingredients. A fluid port runs at the tier's pipe rate (Mk.1 1,200
        // m³, Mk.6 60,000, a Flux its typed rate up to 60,000); want is the first product a minute (m³ for a fluid).
        const struct
        {
            const TCHAR *Asset;
            int32 Tier;
            const TCHAR *Recipe;
            float Rate; // a Flux's typed rate
            double Want;
        } Fluids[] = {
            {TEXT("Hyperrefinery"), 0, TEXT("OilRefinery/Recipe_Plastic"), 0, 800},             // 3 m³ oil > 2 plastic + 1 m³ residue: 400 cycles
            {TEXT("Hyperrefinery"), 0, TEXT("OilRefinery/Recipe_LiquidFuel"), 0, 800},          // 6 m³ oil > 4 m³ fuel + 3 resin: 200 cycles
            {TEXT("Hyperrefinery"), 5, TEXT("OilRefinery/Recipe_Plastic"), 0, 40000},           // 60,000 m³ of oil
            {TEXT("Hyperrefinery"), 5, TEXT("OilRefinery/Recipe_AluminaSolution"), 0, 40000},   // 18 m³ water > 12 m³ alumina + 5 silica
            {TEXT("Hyperrefinery"), Tiers, TEXT("OilRefinery/Recipe_PetroleumCoke"), 240000, 180000}, // 4 m³ residue > 12 coke: the pipe, 15,000 cycles
            {TEXT("Hyperrefinery"), Tiers, TEXT("OilRefinery/Recipe_Rubber"), 30000, 20000},    // typed 30,000 m³ of oil: 10,000 cycles
            {TEXT("Hyperpackager"), 0, TEXT("OilRefinery/Recipe_PackagedWater"), 0, 1200},      // 2 m³ water + 2 canisters > 2: 600 cycles
            {TEXT("Hyperpackager"), 0, TEXT("OilRefinery/Recipe_UnpackageWater"), 0, 1200},     // 2 > 2 m³ water + 2 canisters
            {TEXT("Hyperpackager"), 5, TEXT("OilRefinery/Recipe_PackagedWater"), 0, 60000},
            {TEXT("Hyperpackager"), Tiers, TEXT("OilRefinery/Recipe_UnpackageWater"), 240000, 60000}, // its pipe stops at 60,000 m³
            {TEXT("Hyperpackager"), Tiers, TEXT("OilRefinery/Recipe_PackagedWater"), 24000, 24000},
            {TEXT("Hyperblender"), 0, TEXT("Blender/Recipe_NitricAcid"), 0, 300},           // 12 m³ nitrogen + 3 m³ water + 1 plate > 3 m³: 100 cycles
            {TEXT("Hyperblender"), 0, TEXT("Blender/Recipe_NonFissileUranium"), 0, 2400},   // 15 + 10 + 6 m³ + 6 m³ > 20 + 6 m³ water: the 20 out, 120
            {TEXT("Hyperblender"), 5, TEXT("Blender/Recipe_NitricAcid"), 0, 15000},
            {TEXT("Hyperblender"), 5, TEXT("Blender/Recipe_NonFissileUranium"), 0, 120000},
            {TEXT("Hyperblender"), Tiers, TEXT("Blender/Recipe_RocketFuel"), 240000, 60000}, // 6 m³ turbofuel + 1 m³ acid > 10 m³ + 1 coal
            {TEXT("Hyperblender"), Tiers, TEXT("Blender/Recipe_NitricAcid"), 24000, 6000},
        };
        const FVector Tanks = Up + FVector(0, -30000, 0);
        Step = 0;
        for (const auto &F : Fluids)
        {
            const FVector At = Tanks + FVector(3000 * (Step % 6), -3000 * (Step / 6), 0);
            ++Step;
            AFGBuildableFactory *M = Machine(World, *(F.Asset + TierSuffix(F.Tier)), At, nullptr, VanillaRecipe(F.Recipe));
            if (F.Tier == Tiers)
                SetRate(Store, M, F.Rate);
            AddRig(FString::Printf(TEXT("%s, %s"), *KindName({Row(F.Asset), F.Tier}).ToString(), *FPaths::GetBaseFilename(F.Recipe)), M, F.Want).bStock = true;
        }
        // 20. Real pipes in and out (Hyperpipes), fed by Hyper Water Extractors on the lake; solids by hand, the first product counted at the
        // end of a pipe run if it is a fluid. Pumps' and machines' ports move 600 m³ a minute in vanilla, each way.
        const struct
        {
            const TCHAR *Asset;
            int32 Mk;
            const TCHAR *Recipe;
            double Want;
        } Piped[] = {
            {TEXT("Hyperpackager"), 1, TEXT("OilRefinery/Recipe_PackagedWater"), 1200},    // all 1,200 m³ of the Mk.1 pipe in
            {TEXT("Hyperrefinery"), 6, TEXT("OilRefinery/Recipe_AluminaSolution"), 40000}, // all 60,000 m³ in, 40,000 out by pipe
            {TEXT("Hyperblender"), 6, TEXT("Blender/Recipe_NitricAcid"), 15000},           // 15,000 m³ water in (of 2 pipe inputs), 15,000 out
        };
        Step = 0;
        for (const auto &P : Piped)
        {
            const FVector Pump = Pumps + FVector(-6000, 6000 * Step++, 0);
            UClass *PipeClass = LoadClass<UObject>(nullptr, *FString::Printf(TEXT("/Hyperpipes/Build_HyperpipeMk%d.Build_HyperpipeMk%d_C"), P.Mk, P.Mk));
            AFGBuildableFactory *Source = Machine(World, *FString::Printf(TEXT("HyperWaterExtractorMk%d"), P.Mk), Pump, Lake, nullptr);
            auto *M = Cast<AFGBuildableManufacturer>(Machine(World, *(P.Asset + TierSuffix(P.Mk - 1)), Pump + FVector(3000, 0, 0), nullptr, VanillaRecipe(P.Recipe)));
            const TArray<FItemAmount> In = M ? UFGRecipe::GetIngredients(M, M->GetCurrentRecipe()) : TArray<FItemAmount>();
            const TArray<FItemAmount> Out = M ? UFGRecipe::GetProducts(M->GetCurrentRecipe()) : TArray<FItemAmount>();
            const int32 WaterAt = In.IndexOfByPredicate([&](const FItemAmount &A) { return A.ItemClass.Get() == Water; });
            UFGPipeConnectionComponent *Inlet = M ? PipeOf(M, WaterAt, EPipeConnectionType::PCT_CONSUMER) : nullptr;
            const bool bIn = Inlet && PipeRun(World, FirstPipe(Source), PipeClass, 1, Inlet);
            FRig &Rig = AddRig(FString::Printf(TEXT("Water Extractor Mk.%d > Hyperpipes Mk.%d > %s, %s"), P.Mk, P.Mk, *KindName({Row(P.Asset), P.Mk - 1}).ToString(),
                                               *FPaths::GetBaseFilename(P.Recipe)),
                               M, P.Want);
            Rig.bStock = true;
            bool bOut = true;
            if (Out.Num() && IsFluid(Out[0].ItemClass))
            {
                Rig.Sink = PipeRun(World, PipeOf(M, 0, EPipeConnectionType::PCT_PRODUCER), PipeClass, 3);
                bOut = Rig.Sink.IsValid();
            }
            Check(bIn && bOut, FString::Printf(TEXT("%s: water piped in %d, product piped out %d (needs Hyperpipes installed)"), *Rig.Name, bIn, bOut));
        }

        // 22. Variable-power manufacturers (Converter, Particle Accelerator, Quantum Encoder) stocked by hand, as 19: Mk.1, Mk.6 and Flux each,
        // a recipe with no ingredients, fluids in and out, and both the Accelerator's power figures (500 and 1,000 MW recipes).
        const struct
        {
            const TCHAR *Asset;
            int32 Tier;
            const TCHAR *Recipe;
            float Rate; // a Flux's typed rate
            double Want;
        } Variable[] = {
            {TEXT("Hyperconverter"), 0, TEXT("Converter/Recipe_QuantumEnergy"), 0, 1200},                       // nothing > 10 m³: the Mk.1 pipe, 120 cycles
            {TEXT("Hyperconverter"), 0, TEXT("Converter/ResourceConversion/Recipe_Iron_Limestone"), 0, 1200},  // 1 SAM + 24 limestone > 12 ore: 100
            {TEXT("Hyperconverter"), 5, TEXT("Converter/Recipe_QuantumEnergy"), 0, 60000},
            {TEXT("Hyperconverter"), 5, TEXT("Converter/ResourceConversion/Recipe_Iron_Limestone"), 0, 60000},
            {TEXT("Hyperconverter"), Tiers, TEXT("Converter/Recipe_DarkEnergy"), 30000, 30000},                // 5 SAM > 10 m³: 3,000 cycles
            {TEXT("Hyperconverter"), Tiers, TEXT("AlternateRecipes/Alt_Tier9/Recipe_Alternate_IonizedFuel_Dark"), 240000, 60000}, // 10 m³ out: 6,000
            {TEXT("HyperParticleAccelerator"), 0, TEXT("HadronCollider/Recipe_Diamond"), 0, 120},              // 20 coal > 1
            {TEXT("HyperParticleAccelerator"), 0, TEXT("HadronCollider/Recipe_DarkMatter"), 0, 240},           // 1 diamond + 5 m³ > 1: the pipe
            {TEXT("HyperParticleAccelerator"), 5, TEXT("HadronCollider/Recipe_Diamond"), 0, 6000},
            {TEXT("HyperParticleAccelerator"), 5, TEXT("HadronCollider/Recipe_DarkMatter"), 0, 12000},
            {TEXT("HyperParticleAccelerator"), 5, TEXT("SpaceElevatorParts/Recipe_SpaceElevatorPart_9"), 0, 600}, // 200 copper powder + 1 cube > 1
            {TEXT("HyperParticleAccelerator"), Tiers, TEXT("Converter/Recipe_Ficsonium"), 240000, 3000},       // 20 m³ residue: 3,000
            {TEXT("HyperParticleAccelerator"), Tiers, TEXT("HadronCollider/Recipe_Diamond"), 24000, 1200},
            {TEXT("HyperQuantumEncoder"), 0, TEXT("QuantumEncoder/Recipe_SyntheticPowerShard"), 0, 100},      // 12 quartz + 12 m³ > 1 + 12 m³: the pipe
            {TEXT("HyperQuantumEncoder"), 5, TEXT("QuantumEncoder/Recipe_TemporalProcessor"), 0, 2400},        // 25 m³ a cycle
            {TEXT("HyperQuantumEncoder"), 5, TEXT("QuantumEncoder/Recipe_SuperpositionOscillator"), 0, 2400},
            {TEXT("HyperQuantumEncoder"), Tiers, TEXT("QuantumEncoder/Recipe_AlienPowerFuel"), 240000, 2500},  // 24 m³ a cycle
            {TEXT("HyperQuantumEncoder"), Tiers, TEXT("QuantumEncoder/Recipe_SuperpositionOscillator"), 12000, 480},
        };
        const FVector Labs = Up + FVector(0, 20000, 0);
        Step = 0;
        for (const auto &V : Variable)
        {
            AFGBuildableFactory *M = Machine(World, *(V.Asset + TierSuffix(V.Tier)), Labs + FVector(5000 * (Step % 6), 6000 * (Step / 6), 0), nullptr, VanillaRecipe(V.Recipe));
            ++Step;
            if (V.Tier == Tiers)
                SetRate(Store, M, V.Rate);
            AddRig(FString::Printf(TEXT("%s, %s"), *KindName({Row(V.Asset), V.Tier}).ToString(), *FPaths::GetBaseFilename(V.Recipe)), M, V.Want).bStock = true;
        }
        // The game's own, for their power over a curve (checked at the report against their recipe's average) and rate.
        const TPair<const TCHAR *, const TCHAR *> Vanillas[] = {{TEXT("Converter"), TEXT("Converter/Recipe_FicsiteIngot_AL")},
                                                                 {TEXT("HadronCollider"), TEXT("HadronCollider/Recipe_Diamond")},
                                                                 {TEXT("QuantumEncoder"), TEXT("QuantumEncoder/Recipe_SyntheticPowerShard")}};
        for (const auto &[Folder, Recipe] : Vanillas)
        {
            UClass *Class = LoadClass<UObject>(nullptr, *FString::Printf(TEXT("%s%s/Build_%s.Build_%s_C"), VanillaFactory, Folder, Folder, Folder));
            auto *M = Cast<AFGBuildableManufacturer>(Machine(World, Folder, Labs + FVector(5000 * (Step % 6), 6000 * (Step / 6), 0), nullptr, VanillaRecipe(Recipe), Class));
            ++Step;
            const TArray<FItemAmount> Out = M ? UFGRecipe::GetProducts(M->GetCurrentRecipe()) : TArray<FItemAmount>();
            AddRig(FString::Printf(TEXT("vanilla %s, %s"), Folder, *FPaths::GetBaseFilename(Recipe)), M,
                   Out.Num() ? 60.0 * Units(Out[0]) / M->GetDefaultProductionCycleTime() : 0).bStock = true;
        }
        // A real chain on Hyperpipes Mk.6: a Hyperconverter Mk.6 makes 60,000 m³ of Excited Photonic Matter from nothing, a Hyper Quantum
        // Encoder Mk.6 takes it all for Temporal Processors (2,400) and sends 60,000 m³ of Dark Matter Residue on to a Hyper Particle
        // Accelerator Mk.6 making Dark Matter Crystals (12,000). Solids by hand.
        {
            const FVector At = Labs + FVector(0, 6000 * (Step / 6 + 1), 0);
            UClass *Mk6Pipe = LoadClass<UObject>(nullptr, TEXT("/Hyperpipes/Build_HyperpipeMk6.Build_HyperpipeMk6_C"));
            auto *Source = Cast<AFGBuildableManufacturer>(Machine(World, TEXT("HyperconverterMk6"), At, nullptr, VanillaRecipe(TEXT("Converter/Recipe_QuantumEnergy"))));
            auto *Encoder = Cast<AFGBuildableManufacturer>(Machine(World, TEXT("HyperQuantumEncoderMk6"), At + FVector(0, 5000, 0), nullptr, VanillaRecipe(TEXT("QuantumEncoder/Recipe_TemporalProcessor"))));
            auto *Collider = Cast<AFGBuildableManufacturer>(Machine(World, TEXT("HyperParticleAcceleratorMk6"), At + FVector(0, 10000, 0), nullptr, VanillaRecipe(TEXT("HadronCollider/Recipe_DarkMatter"))));
            const bool bIn = Source && Encoder && PipeRun(World, PipeOf(Source, 0, EPipeConnectionType::PCT_PRODUCER), Mk6Pipe, 1, PipeOf(Encoder, 3, EPipeConnectionType::PCT_CONSUMER));
            const bool bOn = Encoder && Collider && PipeRun(World, PipeOf(Encoder, 1, EPipeConnectionType::PCT_PRODUCER), Mk6Pipe, 1, PipeOf(Collider, 1, EPipeConnectionType::PCT_CONSUMER));
            AddRig(TEXT("Hyperconverter Mk.6 > Hyperpipe Mk.6 > Hyper Quantum Encoder Mk.6, TemporalProcessor"), Encoder, 2400).bStock = true;
            AddRig(TEXT("... > Hyperpipe Mk.6 > Hyper Particle Accelerator Mk.6, DarkMatter"), Collider, 12000).bStock = true;
            Check(bIn && bOn, FString::Printf(TEXT("variable-power chain piped: photonic matter in %d, residue on %d"), bIn, bOn));
        }
        // 24. Collectors: water and nitrogen out of the air, in mid-air (no water, no node), nothing stocked: Mk.1, Mk.6 and a Flux of
        // each. The first Water Collector is given the Packager's Packaged Water, as a paste or Blueprint could: it must go back to its
        // own recipe and make water. Then a Water Collector Mk.6 out through Hyperpipes Mk.6, all 60,000 m³.
        {
            const FVector At = Labs + FVector(0, 6000 * (Step / 6 + 3), 0);
            const struct
            {
                const TCHAR *Asset;
                int32 Tier;
                float Rate; // a Flux's typed rate
                double Want;
            } Collectors[] = {
                {TEXT("HyperWaterCollector"), 0, 0, 1200},  {TEXT("HyperWaterCollector"), 5, 0, 60000},  {TEXT("HyperWaterCollector"), Tiers, 30000, 30000},
                {TEXT("HyperNitrogenCollector"), 0, 0, 1200}, {TEXT("HyperNitrogenCollector"), 5, 0, 60000}, {TEXT("HyperNitrogenCollector"), Tiers, 45000, 45000},
            };
            int32 Spot = 0;
            for (const auto &C : Collectors)
            {
                const TSubclassOf<UFGRecipe> Given = Spot ? Row(C.Asset)->Recipe : VanillaRecipe(TEXT("OilRefinery/Recipe_PackagedWater"));
                auto *M = Cast<AFGBuildableManufacturer>(Machine(World, *(C.Asset + TierSuffix(C.Tier)), At + FVector(4000 * Spot++, 0, 0), nullptr, Given));
                if (C.Tier == Tiers)
                    SetRate(Store, M, C.Rate);
                TArray<TSubclassOf<UFGRecipe>> Offered;
                if (M)
                    M->GetAvailableRecipes(Offered);
                // The first is checked by its rate below: Configure gives it its own recipe on its first tick, after this.
                if (Spot > 1)
                    Check(M && M->GetCurrentRecipe() == Row(C.Asset)->Recipe, FString::Printf(TEXT("%s runs its own recipe (has %s)"), *KindName({Row(C.Asset), C.Tier}).ToString(),
                                                                                          M && M->GetCurrentRecipe() ? *M->GetCurrentRecipe()->GetName() : TEXT("none")));
                Check(Offered.Num() == 1 && Offered[0] == Row(C.Asset)->Recipe,
                      FString::Printf(TEXT("%s offers only its own recipe (%d offered)"), *KindName({Row(C.Asset), C.Tier}).ToString(), Offered.Num()));
                AddRig(FString::Printf(TEXT("%s, out of the air%s"), *KindName({Row(C.Asset), C.Tier}).ToString(), Spot == 1 ? TEXT(" (given Packaged Water)") : TEXT("")), M, C.Want);
            }
            // Packaging: empties by hand, so every cycle fills one: 1,200 Packaged Water a minute (1 m³ a canister), 300 Packaged
            // Nitrogen Gas (4 m³ a tank). The checks above had no empties, so all of it went out as fluid.
            for (const auto &[Asset, Want] : {TPair<const TCHAR *, double>(TEXT("HyperWaterCollector"), 1200), TPair<const TCHAR *, double>(TEXT("HyperNitrogenCollector"), 300)})
            {
                auto *M = Cast<AFGBuildableManufacturer>(Machine(World, *(FString(Asset) + TierSuffix(0)), At + FVector(4000 * Spot++, 0, 0), nullptr, Row(Asset)->Recipe));
                FRig &Packing = AddRig(FString::Printf(TEXT("%s, empties by hand: packages"), *KindName({Row(Asset), 0}).ToString()), M, Want);
                Packing.bStock = true, Packing.Counts = 1;
            }
            UClass *Mk6Pipe = LoadClass<UObject>(nullptr, TEXT("/Hyperpipes/Build_HyperpipeMk6.Build_HyperpipeMk6_C"));
            auto *Piped = Cast<AFGBuildableManufacturer>(Machine(World, TEXT("HyperWaterCollectorMk6"), At + FVector(0, 6000, 0), nullptr, Row(TEXT("HyperWaterCollector"))->Recipe));
            FRig &Rig = AddRig(TEXT("Hyper Water Collector Mk.6 > Hyperpipes Mk.6"), Piped, 60000);
            Rig.Sink = Piped ? PipeRun(World, PipeOf(Piped, 0, EPipeConnectionType::PCT_PRODUCER), Mk6Pipe, 3) : nullptr;
            Check(Rig.Sink.IsValid(), TEXT("Hyper Water Collector Mk.6: water piped out (needs Hyperpipes installed)"));
        }

        // 21. Generators, each on a grid of its own (Gens): Mk.1, Mk.6 and a Flux of each, fuel and water by hand.
        const FVector GenAt = Up + FVector(-40000, 0, 2000);
        // A new Flux starts at the last rate set on a Flux of its own machine, else its Mk.1's: a Hyper Nuclear Power Plant Flux built now,
        // with Hyperminer Flux at 240,000 and no Nuclear Flux set yet, starts at Mk.1's 2 rods (not 240,000 cut to 50).
        AFGBuildableFactory *Fresh = Machine(World, TEXT("HyperNuclearPowerPlantFlux"), GenAt + FVector(0, -10000, 0), nullptr, nullptr);
        Check(Fresh && FMath::IsNearlyEqual(Store->FluxRate(Fresh), 2.f, 1e-3f), FString::Printf(TEXT("new Hyper Nuclear Power Plant Flux starts at %.1f rods a minute, want 2"), Fresh ? Store->FluxRate(Fresh) : -1.f));
        UClass *ConstructorClass = LoadClass<UObject>(nullptr, *(FString(VanillaFactory) + TEXT("ConstructorMk1/Build_ConstructorMk1.Build_ConstructorMk1_C")));
        const TSubclassOf<UFGRecipe> Plate = VanillaRecipe(TEXT("Constructor/Recipe_IronPlate"));
        const auto Gen = [&](const TCHAR *Asset, int32 Tier, float FluxRate, const FVector &At, AActor *Node = nullptr) -> FGenRig & {
            FGenRig &Rig = Gens.AddDefaulted_GetRef();
            const FMachine *Row_ = Row(Asset);
            auto *G = Cast<AFGBuildableGenerator>(Machine(World, *(Asset + TierSuffix(Tier)), At, Node, nullptr));
            if (Tier == Tiers)
                SetRate(Store, G, FluxRate);
            const FKind Kind{Row_, Tier};
            const float Rate = Tier == Tiers ? FMath::Min(FluxRate, Kind.Most()) : Kind.TierRate();
            Rig.Name = FString::Printf(TEXT("%s%s"), *KindName(Kind).ToString(), Tier == Tiers ? *FString::Printf(TEXT(" at %.1f"), Rate) : TEXT(""));
            Rig.Gen = G;
            Rig.WantMW = GeneratorMW(Kind, Rate);
            Rig.FuelWant = Rate;
            auto *Fuel = Cast<AFGBuildableGeneratorFuel>(G);
            if (Fuel && Fuel->GetDefaultFuelClasses().Num())
                Rig.Fuel = Fuel->GetDefaultFuelClasses()[0].LoadSynchronous();
            if (const float PerMJ = FHypermachinesHooks::WaterPerMJ(Fuel))
            {
                Rig.bWater = true;
                Rig.WaterWant = Rig.WantMW * PerMJ * 60 / 1000; // L a MJ
            }
            if (Cast<AFGBuildableGeneratorNuclear>(G) && Rig.Fuel)
                Rig.WasteWant = Rate * UFGItemDescriptorNuclearFuel::GetAmountWasteCreated(TSubclassOf<UFGItemDescriptorNuclearFuel>(Rig.Fuel.Get()));
            // Its load: on a grid with it alone, a hidden connection between the two.
            auto *Load = Cast<AFGBuildableManufacturer>(Machine(World, TEXT("ConstructorMk1"), At + FVector(0, 0, -1500), nullptr, Plate, ConstructorClass));
            Rig.Load = Load;
            UFGPowerConnectionComponent *From = G ? G->FindComponentByClass<UFGPowerConnectionComponent>() : nullptr;
            UFGPowerConnectionComponent *To = Load ? Load->FindComponentByClass<UFGPowerConnectionComponent>() : nullptr;
            if (From && To)
            {
                To->SetIsHidden(true);
                To->AddHiddenConnection(From);
            }
            FHypermachinesHooks::SetLoad(Load, 1.f);
            Check(G && Load && From && To, FString::Printf(TEXT("%s: built, with its load on a grid of its own"), *Rig.Name));
            return Rig;
        };
        const struct
        {
            const TCHAR *Asset;
            float Flux;
        } Generators[] = {{TEXT("HyperCoalGenerator"), 1000.f}, {TEXT("HyperFuelGenerator"), 2000.f}, {TEXT("HyperNuclearPowerPlant"), 7.f}};
        Step = 0;
        for (const auto &G : Generators)
        {
            for (const int32 Tier : {0, Tiers - 1, Tiers})
                Gen(G.Asset, Tier, G.Flux, GenAt + FVector(10000 * (Step % 3), 8000 * (Step / 3), 0)), ++Step;
        }
        // A Flux whose rate changes while it runs (Configure gives the grid the new figure): 1,000 coal a minute, 2,000 once it produces.
        {
            FGenRig &Rig = Gen(TEXT("HyperCoalGenerator"), Tiers, 1000.f, GenAt + FVector(10000 * (Step % 3), 8000 * (Step / 3), 0));
            ++Step;
            Rig.Name += TEXT(" then 2000.0");
            Rig.SwitchTo = 2000.f;
        }
        // Geothermal on the nearest free geysers: Mk.1, Mk.6, Flux.
        TArray<AFGResourceNodeGeyser *> Geysers;
        for (TActorIterator<AFGResourceNodeGeyser> It(World); It; ++It)
            if (!It->IsOccupied())
                Geysers.Add(*It);
        Geysers.Sort([&](auto &A, auto &B) { return FVector::Dist(A.GetActorLocation(), First) < FVector::Dist(B.GetActorLocation(), First); });
        Check(Geysers.Num() >= 3, FString::Printf(TEXT("%d free geysers"), Geysers.Num()));
        const int32 GeoTiers[] = {0, Tiers - 1, Tiers};
        for (int32 I = 0; I < 3 && I < Geysers.Num(); ++I)
            Gen(TEXT("HyperGeothermalGenerator"), GeoTiers[I], 15000.f, Geysers[I]->GetActorLocation(), Geysers[I]);
        // Real feeds: a Hyper Coal Generator Mk.6 fed coal by a Hyperminer Flux at 3,750 over a Hyperbelt Flux (water by hand), and a Hyper
        // Nuclear Power Plant Mk.5 fed 42,000 m³ of water a minute by a Hyper Water Extractor Mk.6 through a Hyperpipe Mk.6 (rods by hand).
        UClass *CoalOre = LoadClass<UFGItemDescriptor>(nullptr, TEXT("/Game/FactoryGame/Resource/RawResources/Coal/Desc_Coal.Desc_Coal_C"));
        AFGResourceNode *CoalNode = nullptr;
        for (TActorIterator<AFGResourceNode> It(World); It; ++It)
            if (It->GetResourceClass().Get() == CoalOre && !It->IsOccupied() && !It->GetClass()->GetName().Contains(TEXT("Deposit")) &&
                (!CoalNode || FVector::Dist(It->GetActorLocation(), First) < FVector::Dist(CoalNode->GetActorLocation(), First)))
                CoalNode = *It;
        if (CoalNode)
        {
            AFGBuildableFactory *CoalMiner = Machine(World, TEXT("HyperminerFlux"), CoalNode->GetActorLocation(), CoalNode, nullptr);
            SetRate(Store, CoalMiner, 3750.f);
            FHypermachinesSelfTest::CoalMiner = Cast<AFGBuildableResourceExtractor>(CoalMiner);
            FGenRig &Rig = Gen(TEXT("HyperCoalGenerator"), Tiers - 1, 0.f, CoalNode->GetActorLocation() + FVector(3000, 0, 1500));
            Rig.Name = TEXT("Hyperminer Flux > Hyperbelt Flux > ") + Rig.Name;
            Rig.Fuel = nullptr; // by belt
            AFGBuildableConveyorBelt *CoalBelt = Belt(World, FluxBelt, Port(CoalMiner, EFactoryConnectionDirection::FCD_OUTPUT), Port(Rig.Gen.Get(), EFactoryConnectionDirection::FCD_INPUT));
            Check(SetFluxBeltSpeed(World, CoalBelt, 3750.f), FString::Printf(TEXT("%s: belt at 3,750"), *Rig.Name));
        }
        else
            Check(false, TEXT("a free coal node"));
        {
            AFGBuildableFactory *Source = Machine(World, TEXT("HyperWaterExtractorMk6"), Pumps + FVector(-6000, 24000, 0), Lake, nullptr);
            FGenRig &Rig = Gen(TEXT("HyperNuclearPowerPlant"), Tiers - 2, 0.f, Pumps + FVector(-6000, 30000, 0));
            Rig.Name = TEXT("Water Extractor Mk.6 > Hyperpipe Mk.6 > ") + Rig.Name;
            Rig.bWater = false; // by pipe
            UClass *Mk6Pipe = LoadClass<UObject>(nullptr, TEXT("/Hyperpipes/Build_HyperpipeMk6.Build_HyperpipeMk6_C"));
            Check(PipeRun(World, FirstPipe(Source), Mk6Pipe, 1, FirstPipe(Rig.Gen.Get())) != nullptr, FString::Printf(TEXT("%s: water piped in"), *Rig.Name));
        }

        // 23. Resource wells: a Hyper Resource Well Pressurizer on a well's core runs the game's own Resource Well Extractors on its
        // satellites as Hyper pumps of its tier. Mk.1 and a Flux on the nearest wells and Mk.6 on the nearest nitrogen (gas) well, each
        // extractor emptied by hand or the last one into Hyperpipes of its tier, emptied at the far end. And a well whose Mk.1 is swapped
        // for the game's pressurizer once its satellites are active: its extractor is back to vanilla's 60 m³ (by purity).
        {
            UClass *Nitrogen = LoadClass<UFGItemDescriptor>(nullptr, TEXT("/Game/FactoryGame/Resource/RawResources/NitrogenGas/Desc_NitrogenGas.Desc_NitrogenGas_C"));
            UClass *ExtractorClass = LoadClass<UObject>(nullptr, *(FString(VanillaFactory) + TEXT("FrackingExtractor/Build_FrackingExtractor.Build_FrackingExtractor_C")));
            TArray<AFGResourceNodeFrackingCore *> Cores, GasCores;
            for (TActorIterator<AFGResourceNodeFrackingCore> It(World); It; ++It)
            {
                const auto &Nodes = It->Native_GetSatellites();
                if (It->IsOccupied() || Nodes.Num() < 2 || !Nodes[0].IsValid())
                    continue;
                if (Nodes[0]->GetResourceClass().Get() == Nitrogen)
                    GasCores.Add(*It);
                else if (Nodes.Num() >= 3)
                    Cores.Add(*It);
            }
            const auto Nearest = [&](TArray<AFGResourceNodeFrackingCore *> &List) {
                List.Sort([&](auto &A, auto &B) { return FVector::Dist(A.GetActorLocation(), First) < FVector::Dist(B.GetActorLocation(), First); });
            };
            Nearest(Cores), Nearest(GasCores);
            UE_LOG(LogHypermachines, Display, TEXT("Self-test: %d free resource wells, %d of them nitrogen"), Cores.Num() + GasCores.Num(), GasCores.Num());
            const FMachine *Pressurizer = Row(TEXT("HyperResourceWellPressurizer"));
            // Its pressurizer (a rig for its power only), then extractors on its first satellites: Drained emptied by hand, then one into
            // Hyperpipes Mk.PipeMk if given.
            const auto Well = [&](AFGResourceNodeFrackingCore *Core, int32 Tier, float FluxRate, int32 Drained, int32 PipeMk) -> AFGBuildableFactory * {
                const FKind Kind{Pressurizer, Tier};
                AFGBuildableFactory *P = Machine(World, *(TEXT("HyperResourceWellPressurizer") + TierSuffix(Tier)), Core->GetActorLocation(), Core, nullptr);
                if (Tier == Tiers)
                    SetRate(Store, P, FluxRate);
                AddRig(KindName(Kind).ToString() + TEXT(" (its draw)"), P, 0).bCheckRate = false;
                const float Rate = Tier == Tiers ? FMath::Min(FluxRate, Kind.Most()) : Kind.TierRate();
                int32 Placed = 0;
                for (const TWeakObjectPtr<AFGResourceNodeFrackingSatellite> &Sat : Core->Native_GetSatellites())
                {
                    if (!Sat.IsValid() || Placed >= Drained + (PipeMk ? 1 : 0))
                        break;
                    AFGBuildableFactory *X = Machine(World, TEXT("FrackingExtractor"), Sat->GetActorLocation(), Sat.Get(), nullptr, ExtractorClass);
                    const double Want = Tier == Tiers ? Rate : FMath::Min(Rate * PurityScale(Sat.Get()), PipeRates[Tiers - 1]); // a pipe's most on a pure one
                    const FString Name = FString::Printf(TEXT("%s > extractor %d, %s %s"), *KindName(Kind).ToString(), Placed, *GetNameSafe(Sat->GetResourceClass().Get()),
                                                         *UEnum::GetValueAsString(Sat->GetResourcePurity()));
                    if (Placed++ < Drained)
                    {
                        AddRig(Name, X, Want);
                        continue;
                    }
                    UClass *PipeClass = LoadClass<UObject>(nullptr, *FString::Printf(TEXT("/Hyperpipes/Build_HyperpipeMk%d.Build_HyperpipeMk%d_C"), PipeMk, PipeMk));
                    AFGBuildablePipeline *End = X ? PipeRun(World, FirstPipe(X), PipeClass, 3) : nullptr;
                    Check(End != nullptr, FString::Printf(TEXT("%s: Hyperpipes Mk.%d run (needs Hyperpipes installed)"), *Name, PipeMk));
                    FRig &Rig = AddRig(FString::Printf(TEXT("%s > Hyperpipes Mk.%d"), *Name, PipeMk), X, FMath::Min(Want, double(PipeRates[PipeMk - 1])));
                    Rig.Drain = nullptr, Rig.Sink = End, Rig.Window = Want;
                }
                return P;
            };
            Check(Cores.Num() >= 3 && GasCores.Num() >= 1, FString::Printf(TEXT("free resource wells: %d with 3 satellites or more, %d nitrogen"), Cores.Num(), GasCores.Num()));
            if (Cores.Num() >= 3 && GasCores.Num() >= 1)
            {
                Well(Cores[0], 0, 0.f, 2, 1);
                Well(GasCores[0], Tiers - 1, 0.f, 2, 0);
                AFGBuildableFactory *Flux = Well(Cores[1], Tiers, 45000.f, 2, 6);
                Store->SetFluxRate(Flux, 240000.f);
                Check(Store->FluxRate(Flux) == 60000.f, FString::Printf(TEXT("Hyper Resource Well Pressurizer Flux typed 240000: %.0f m³ a minute"), Store->FluxRate(Flux)));
                SetRate(Store, Flux, 45000.f);
                // The swap's extractor, at vanilla's rate (60 m³ a 1 s cycle on a normal node).
                SwapWell = Machine(World, TEXT("HyperResourceWellPressurizerMk1"), Cores[2]->GetActorLocation(), Cores[2], nullptr);
                AFGResourceNodeFrackingSatellite *Sat0 = Cores[2]->Native_GetSatellites()[0].Get();
                SwapExtractor = Cast<AFGBuildableResourceExtractor>(Machine(World, TEXT("FrackingExtractor"), Sat0->GetActorLocation(), Sat0, nullptr, ExtractorClass));
                AddRig(FString::Printf(TEXT("extractor after its Hyper pressurizer was swapped for vanilla, %s"), *UEnum::GetValueAsString(Sat0->GetResourcePurity())),
                       SwapExtractor.Get(), 60 * PurityScale(Sat0));
            }
        }

        // 25. AWESOME Sinks, each at the end of a belt from a Hyperminer Flux on a free iron node, set to the belt's rate. By reading, a
        // vanilla sink takes all of a Flux belt (research/sink.md): if it doesn't, no Hyper Sink above Mk.1 can reach its rate either. Then a
        // Hyper Sink's cap (its belt backs up), a Flux's typed rate, one on standby (takes nothing), and one whose belt is taken away 40 s in
        // (its "producing", and so its draw, ends within 3.5 s). Iron ore is worth 1 point, so points a minute are items a minute.
        {
            AFGResourceSinkSubsystem *Points = AFGResourceSinkSubsystem::Get(World);
            OrePoints = Points ? Points->GetResourceSinkPointsForItem(Ore) : 0;
            Check(OrePoints == 1, FString::Printf(TEXT("an iron ore is worth %d points in the AWESOME Sink, want 1"), OrePoints));
            UClass *Mk2Belt = LoadClass<UObject>(nullptr, TEXT("/Hyperbelt/Build_HyperbeltMk2.Build_HyperbeltMk2_C"));
            UClass *VanillaSink = LoadClass<UObject>(nullptr, *(FString(VanillaFactory) + TEXT("ResourceSink/Build_ResourceSink.Build_ResourceSink_C")));
            // A Flux belt is set to BeltRate; a tier's runs at its own. A Flux sink is set to SinkRate.
            const auto Sink = [&](const FString &Name, const TCHAR *Asset, UClass *Class, UClass *BeltClass, float BeltRate, float SinkRate, double Want) -> FSinkRig & {
                FSinkRig &Rig = Sinks.AddDefaulted_GetRef();
                Rig.Name = Name, Rig.Target = Want;
                AFGResourceNode *Node = Free();
                if (!Node)
                {
                    Check(false, FString::Printf(TEXT("%s: a free iron node for its feeder"), *Name));
                    return Rig;
                }
                AFGBuildableFactory *Feeder = Machine(World, TEXT("HyperminerFlux"), Node->GetActorLocation(), Node, nullptr);
                SetRate(Store, Feeder, BeltRate);
                AFGBuildableFactory *S = Machine(World, Asset, Node->GetActorLocation() + FVector(3000, 0, 1500), nullptr, nullptr, Class);
                if (SinkRate > 0)
                    SetRate(Store, S, SinkRate);
                AFGBuildableConveyorBelt *Line = Feeder && S ? Belt(World, BeltClass, Port(Feeder, EFactoryConnectionDirection::FCD_OUTPUT), Port(S, EFactoryConnectionDirection::FCD_INPUT)) : nullptr;
                const bool bSpeed = Line && (BeltClass != FluxBelt || SetFluxBeltSpeed(World, Line, BeltRate));
                Check(S && bSpeed, FString::Printf(TEXT("%s: built, its belt %s at %.0f a minute (needs Hyperbelt installed)"), *Name, *GetNameSafe(Line), BeltRate));
                Rig.Sink = S, Rig.Feed = Line;
                return Rig;
            };
            Sink(TEXT("vanilla AWESOME Sink, Flux belt at 240000"), TEXT("ResourceSink"), VanillaSink, FluxBelt, 240000.f, 0.f, 240000);
            Sink(TEXT("Hyper AWESOME Sink Mk.1, Hyperbelt Mk.2 at 10000"), TEXT("HyperAwesomeSinkMk1"), nullptr, Mk2Belt, 10000.f, 0.f, 2400);
            Sink(TEXT("Hyper AWESOME Sink Mk.6, Flux belt at 240000"), TEXT("HyperAwesomeSinkMk6"), nullptr, FluxBelt, 240000.f, 0.f, 120000);
            Sink(TEXT("Hyper AWESOME Sink Flux 200000, Flux belt at 240000"), TEXT("HyperAwesomeSinkFlux"), nullptr, FluxBelt, 240000.f, 200000.f, 200000);
            FSinkRig &Standby = Sink(TEXT("Hyper AWESOME Sink Mk.6 on standby, Flux belt at 240000"), TEXT("HyperAwesomeSinkMk6"), nullptr, FluxBelt, 240000.f, 0.f, 0);
            if (AFGBuildableFactory *S = Standby.Sink.Get())
                S->SetIsProductionPaused(true);
            FSinkRig &Idle = Sink(TEXT("Hyper AWESOME Sink Mk.6, its belt taken away 40 s in"), TEXT("HyperAwesomeSinkMk6"), nullptr, FluxBelt, 2400.f, 0.f, 0);
            Idle.bCheckRate = false;
            IdleSink = Idle.Sink, IdleBelt = Idle.Feed;
        }

        // 26. Power storage, each rig a grid of its own (Batteries). A Hyper generator is full blast, so its whole output is the grid's base
        // production and what the load leaves charges the batteries (research/power-storage.md section 2). Stores are read from the battery
        // info's float, what the circuit, the actor and the save use: the battery hook adds each step up in double and writes it back, so B4
        // moves less a step than a float of its store can and still shows. The hook's double is logged beside it as a cross-check.
        {
            const FVector BatAt = Up + FVector(-40000, -20000, 2000);
            UClass *VanillaBattery = LoadClass<UObject>(nullptr, *(FString(VanillaFactory) + TEXT("PowerStorage/Build_PowerStorageMk1.Build_PowerStorageMk1_C")));
            int32 Spot = 0;
            const auto Join = [](AActor *A, AActor *To) {
                UFGPowerConnectionComponent *Mine = A ? A->FindComponentByClass<UFGPowerConnectionComponent>() : nullptr;
                UFGPowerConnectionComponent *Theirs = To ? To->FindComponentByClass<UFGPowerConnectionComponent>() : nullptr;
                if (!Mine || !Theirs)
                    return false;
                Mine->SetIsHidden(true);
                Mine->AddHiddenConnection(Theirs);
                return true;
            };
            // A rig at a spot of its own: its generator (none for a battery alone) and its load (none for no grid).
            const auto Bank = [&](const TCHAR *Name, const TCHAR *Generator, float LoadMW) -> FBatteryRig & {
                FBatteryRig &Rig = Batteries.AddDefaulted_GetRef();
                Rig.Name = Name, Rig.LoadMW = LoadMW;
                Rig.At = BatAt + FVector(10000 * (Spot % 4), -10000 * (Spot / 4), 0);
                ++Spot;
                AFGBuildableGeneratorFuel *G = Generator ? Cast<AFGBuildableGeneratorFuel>(Machine(World, Generator, Rig.At, nullptr, nullptr)) : nullptr;
                Rig.Gen = G;
                Rig.Fuel = G && G->GetDefaultFuelClasses().Num() ? G->GetDefaultFuelClasses()[0].LoadSynchronous() : nullptr;
                bool bBuilt = !Generator || (G && Rig.Fuel);
                if (LoadMW > 0)
                {
                    auto *Load = Cast<AFGBuildableManufacturer>(Machine(World, TEXT("ConstructorMk1"), Rig.At + FVector(0, 0, -1500), nullptr, Plate, ConstructorClass));
                    Rig.Load = Load;
                    FHypermachinesHooks::SetLoad(Load, LoadMW);
                    bBuilt &= Load && (!G || Join(Load, G));
                }
                Check(bBuilt, FString::Printf(TEXT("%s: generator and load built and joined"), Name));
                return Rig;
            };
            // A battery on a rig, joined to To, else its generator, else its load (none: no grid); Store >= 0 sets its store.
            const auto Cell = [&](FBatteryRig &Rig, const TCHAR *Asset, UClass *Class, double Want, float Store, AActor *To = nullptr) -> FCell & {
                AFGBuildableFactory *B = Machine(World, Asset, Rig.At + FVector(0, 2500 * (Rig.Cells.Num() + 1), 0), nullptr, nullptr, Class);
                AActor *Into = To ? To : Rig.Gen.IsValid() ? static_cast<AActor *>(Rig.Gen.Get()) : Rig.Load.Get();
                Check(B && (!Into || Join(B, Into)), FString::Printf(TEXT("%s: %s built%s"), *Rig.Name, Asset, Into ? TEXT(" and joined") : TEXT("")));
                if (Store >= 0)
                    FHypermachinesHooks::SetStore(B, Store);
                FCell &C = Rig.Cells.AddDefaulted_GetRef();
                C.Battery = B, C.Want = Want;
                return C;
            };
            const TCHAR *Coal1 = TEXT("HyperCoalGeneratorMk1");
            // B1. 750 MW with 1 MW drawn: an empty Mk.1 takes the other 749 (its cap is 1,000).
            Cell(Bank(TEXT("B1. Coal Mk.1, empty Mk.1, load 1 MW"), Coal1, 1.f), TEXT("HyperPowerStorageMk1"), nullptr, 749 / 60.0, 0);
            // B1b. 1,875 MW: held at the Mk.1's cap.
            Cell(Bank(TEXT("B1b. Coal Mk.2, empty Mk.1, load 1 MW"), TEXT("HyperCoalGeneratorMk2"), 1.f), TEXT("HyperPowerStorageMk1"), nullptr, 1000 / 60.0, 0);
            // B2. No generator: a full Mk.1 feeds 10,000 MW (no output cap, as vanilla), and the fuse holds.
            Cell(Bank(TEXT("B2. full Mk.1 alone, load 10000 MW"), nullptr, 10000.f), TEXT("HyperPowerStorageMk1"), nullptr, -10000 / 60.0, 1000);
            // B3. A vanilla battery and a Mk.6 share 749 MW equally, 374.5 each, not 100 each (the game caps both at the first one it finds);
            // two grids wired the other way round, so that one of them likely finds the vanilla one first (the report checks they differ).
            for (const bool bVanillaFirst : {true, false})
            {
                FBatteryRig &Rig = Bank(bVanillaFirst ? TEXT("B3. Coal Mk.1, vanilla battery then Mk.6, load 1 MW") : TEXT("B3. Coal Mk.1, Mk.6 then vanilla battery, load 1 MW"), Coal1, 1.f);
                Rig.bOrder = true;
                AActor *First = (bVanillaFirst ? Cell(Rig, TEXT("PowerStorageMk1"), VanillaBattery, 374.5 / 60, 0) : Cell(Rig, TEXT("HyperPowerStorageMk6"), nullptr, 374.5 / 60, 0)).Battery.Get();
                if (bVanillaFirst)
                    Cell(Rig, TEXT("HyperPowerStorageMk6"), nullptr, 374.5 / 60, 0, First);
                else
                    Cell(Rig, TEXT("PowerStorageMk1"), VanillaBattery, 374.5 / 60, 0, First);
            }
            // B4. A full Mk.6 feeding 50 MW: a step's energy is under half a float step of 25,000 MWh, which the game alone would lose.
            Cell(Bank(TEXT("B4. full Mk.6 alone, load 50 MW"), nullptr, 50.f), TEXT("HyperPowerStorageMk6"), nullptr, -50 / 60.0, 25000);
            // B4b and c. A half-full Mk.6 charging at 50 MW (lost by the game alone), and at 500 (whole float steps: about 8.8 a minute alone).
            Cell(Bank(TEXT("B4b. Coal Mk.1, Mk.6 at 12500, load 700 MW"), Coal1, 700.f), TEXT("HyperPowerStorageMk6"), nullptr, 50 / 60.0, 12500);
            Cell(Bank(TEXT("B4c. Coal Mk.1, Mk.6 at 12500, load 250 MW"), Coal1, 250.f), TEXT("HyperPowerStorageMk6"), nullptr, 500 / 60.0, 12500);
            // B5. Kept over a save and load, on no grid: a Mk.6 at 20,000 MWh (not cut to vanilla's 100), a Flux typed 5,000 at 4,000, and a
            // Flux at 4,000 typed down to 1,000 (it loses the rest).
            {
                FBatteryRig &Rig = Bank(TEXT("B5. stores kept, no grid"), nullptr, 0.f);
                Cell(Rig, TEXT("HyperPowerStorageMk6"), nullptr, 0, 20000).Holds = 20000;
                FCell &Typed = Cell(Rig, TEXT("HyperPowerStorageFlux"), nullptr, 0, -1);
                SetRate(Store, Typed.Battery.Get(), 5000.f);
                FHypermachinesHooks::SetStore(Typed.Battery.Get(), 4000.f);
                Typed.Holds = 4000;
                FCell &Down = Cell(Rig, TEXT("HyperPowerStorageFlux"), nullptr, 0, -1);
                SetRate(Store, Down.Battery.Get(), 4000.f);
                FHypermachinesHooks::SetStore(Down.Battery.Get(), 4000.f);
                SetRate(Store, Down.Battery.Get(), 1000.f);
                Down.Holds = 1000;
            }
            // B6. A big grid whose generator stops: a Coal Mk.6 (18,750 MW) under 18,000 MW with a half-full Mk.6. 40 s in its fuel and water
            // go; the battery carries the whole load and the fuse holds (TickStorage).
            FBatteryRig &Big = Bank(TEXT("B6. Coal Mk.6 stops under 18000 MW, Mk.6 at 12500"), TEXT("HyperCoalGeneratorMk6"), 18000.f);
            Big.StopAt = 40;
            Cell(Big, TEXT("HyperPowerStorageMk6"), nullptr, 0, 12500).bCheckRate = false;
        }

        // 26. Machines with nothing to do draw their idle figure: with no recipe, and a Flux with one but no ore.
        const FVector Side = Up + FVector(-20000, 30000, 2000);
        for (const TCHAR *Asset : {TEXT("HyperconverterMk1"), TEXT("HyperParticleAcceleratorMk1"), TEXT("HyperQuantumEncoderMk6"), TEXT("HyperconverterFlux"), TEXT("HypersmelterFlux")})
        {
            AFGBuildableFactory *M = Machine(World, Asset, Side + FVector(8000 * Idles.Num(), 0, 0), nullptr, Idles.Num() == 4 ? Ingot : nullptr);
            Idles.Add({Asset, GetNameSafe(M), M});
        }
        // 27. Each player's own last rate, and blueprints'.
        CheckPlayers(Store, Side + FVector(0, 10000, 0));

        for (FRig &Rig : Rigs)
            Rig.Actor = GetNameSafe(Rig.Machine.Get()), Rig.SinkActor = Rig.Sink.IsValid() ? Rig.Sink->GetName() : FString();
        for (FSinkRig &Rig : Sinks)
            Rig.Actor = GetNameSafe(Rig.Sink.Get());
        for (FBatteryRig &Rig : Batteries)
        {
            Rig.GenActor = Rig.Gen.IsValid() ? Rig.Gen->GetName() : FString(), Rig.LoadActor = Rig.Load.IsValid() ? Rig.Load->GetName() : FString();
            for (FCell &C : Rig.Cells)
                C.Actor = GetNameSafe(C.Battery.Get());
        }
        for (FGenRig &Rig : Gens)
            Rig.GenActor = GetNameSafe(Rig.Gen.Get()), Rig.LoadActor = GetNameSafe(Rig.Load.Get()), Rig.bFuelByHand = Rig.Fuel != nullptr;
        Started = WindowStart = World->GetTimeSeconds();
        FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([World = TWeakObjectPtr<UWorld>(World)](float) { return World.IsValid() && Tick(World.Get()); }));
    }

    static int64 Held(AFGBuildableFactory *M)
    {
        int64 N = 0;
        TInlineComponentArray<UFGInventoryComponent *> Inventories(M);
        FInventoryStack S;
        for (UFGInventoryComponent *Inventory : Inventories)
            for (int32 I = 0; I < Inventory->GetSizeLinear(); ++I)
                if (Inventory->GetStackFromIndex(I, S) && S.HasItems() && UFGItemDescriptor::GetForm(S.Item.GetItemClass()) == EResourceForm::RF_SOLID)
                    N += S.NumItems;
        return N;
    }
    static void CheckRefund(AFGBuildableFactory *M, const TCHAR *What)
    {
        if (!M)
            return Check(false, FString::Printf(TEXT("%s: no machine"), What));
        // Only what it holds: the build cost is left out.
        const int64 Holds = Held(M);
        TArray<FInventoryStack> Refund;
        IFGDismantleInterface::Execute_GetDismantleRefund(M, Refund, true);
        int64 Back = 0;
        int32 Over = 0;
        for (const FInventoryStack &S : Refund)
            Back += S.NumItems, Over += S.NumItems > UFGItemDescriptor::GetStackSize(S.Item.GetItemClass());
        Check(Holds > 5000 && Back >= Holds && !Over,
              FString::Printf(TEXT("%s holds %lld; dismantling gives back %lld in %d stacks, %d over a stack"), What, Holds, Back, Refund.Num(), Over));
    }
    static void CheckRefunds()
    {
        if (auto *M = Cast<AFGBuildableManufacturer>(Stocked.Get()))
        {
            M->GetInputInventory()->AddStack(FInventoryStack(9000, UFGRecipe::GetIngredients(M, M->GetCurrentRecipe())[0].ItemClass), true);
            CheckRefund(M, TEXT("stocked Hypersmelter Mk.1"));
        }
        auto *X = Cast<AFGBuildableResourceExtractor>(Blocked.Get());
        Check(X && AtIndex(X->GetOutputInventory(), 0) == BigSlot, FString::Printf(TEXT("blocked Hyperminer stops at %d ore"), X ? AtIndex(X->GetOutputInventory(), 0) : -1));
        CheckRefund(X, TEXT("blocked Hyperminer Mk.6"));
    }

    /** Power: the formula's figures, the build menu's, and every rig's draw (Flux at its typed rate). The server runs with
     * FG.GameRules.NoPower, so this checks the numbers, not a grid. */
    static void CheckPower(UWorld *World)
    {
        const FMachine *Miner = Row(TEXT("Hyperminer")), *Smelter = Row(TEXT("Hypersmelter"));
        const struct { FKind Kind; float Rate, Want; } Spots[] = {
            {{Miner, 0}, 2400, 179}, {{Miner, 5}, 120000, 1873}, {{Miner, Tiers}, 240000, 2839}, {{Smelter, 0}, 2400, 55}, {{Smelter, Tiers}, 240000, 879}, {{Smelter, Tiers}, 1, 1},
            {{Row(TEXT("Hyperconstructor")), 0}, 2400, 55}, {{Row(TEXT("Hyperassembler")), 0}, 2400, 137}, {{Row(TEXT("Hyperassembler")), 5}, 120000, 1435},
            {{Row(TEXT("Hyperfoundry")), 0}, 2400, 174}, {{Row(TEXT("Hyperfoundry")), Tiers}, 240000, 2756}, {{Row(TEXT("Hypermanufacturer")), 0}, 2400, 642},
            {{Row(TEXT("Hypermanufacturer")), 5}, 120000, 6709}, {{Row(TEXT("Hypermanufacturer")), Tiers}, 240000, 10168},
            {{Row(TEXT("HyperWaterExtractor")), 0}, 1200, 80}, {{Row(TEXT("HyperWaterExtractor")), 5}, 60000, 833}, {{Row(TEXT("HyperOilExtractor")), 0}, 1200, 159},
            {{Row(TEXT("HyperOilExtractor")), Tiers}, 60000, 1665}, {{Row(TEXT("Hyperrefinery")), 0}, 2400, 416}, {{Row(TEXT("Hyperrefinery")), 5}, 120000, 4349},
            {{Row(TEXT("Hyperrefinery")), Tiers}, 240000, 6591}, {{Row(TEXT("Hyperpackager")), 0}, 2400, 91}, {{Row(TEXT("Hyperpackager")), 5}, 120000, 956},
            {{Row(TEXT("Hyperblender")), 0}, 2400, 453}, {{Row(TEXT("Hyperblender")), 5}, 120000, 4732}, {{Row(TEXT("Hyperblender")), Tiers}, 24000, 1802},
            {{Row(TEXT("HyperResourceWellPressurizer")), 0}, 1200, 905}, {{Row(TEXT("HyperResourceWellPressurizer")), 5}, 60000, 9464},
            {{Row(TEXT("HyperResourceWellPressurizer")), Tiers}, 45000, 7964}, {{Row(TEXT("HyperWaterCollector")), 0}, 1200, 80},
            {{Row(TEXT("HyperWaterCollector")), 5}, 60000, 833}, {{Row(TEXT("HyperNitrogenCollector")), 0}, 1200, 597}, {{Row(TEXT("HyperNitrogenCollector")), 5}, 60000, 6244},
            {{Row(TEXT("HyperAwesomeSink")), 0}, 2400, 45}, {{Row(TEXT("HyperAwesomeSink")), 5}, 120000, 475}, {{Row(TEXT("HyperAwesomeSink")), Tiers}, 200000, 646},
            {{Row(TEXT("HyperAwesomeSink")), Tiers}, 240000, 721}};
        for (const auto &S : Spots)
            Check(PowerFor(S.Kind, S.Rate) == S.Want, FString::Printf(TEXT("%s at %.0f draws %.0f MW, want %.0f"), *KindName(S.Kind).ToString(), S.Rate, PowerFor(S.Kind, S.Rate), S.Want));
        // Variable power: a recipe's average (MW) at the tier's rate, and the build menu's range (its rows' least and most).
        const struct { const TCHAR *Asset; int32 Tier; float Rate, MW, Want, Low, High; } Variable[] = {
            {TEXT("Hyperconverter"), 0, 2400, 250, 995, 995, 995}, {TEXT("Hyperconverter"), 5, 120000, 250, 10407, 10407, 10407},
            {TEXT("Hyperconverter"), Tiers, 240000, 250, 15774, 0, 0}, {TEXT("HyperParticleAccelerator"), 0, 2400, 500, 1149, 1149, 2297},
            {TEXT("HyperParticleAccelerator"), 0, 2400, 1000, 2297, 0, 0}, {TEXT("HyperParticleAccelerator"), 5, 120000, 1000, 24022, 12011, 24022},
            {TEXT("HyperParticleAccelerator"), Tiers, 240000, 1000, 36411, 0, 0}, {TEXT("HyperQuantumEncoder"), 0, 2400, 1000, 5888, 5888, 5888},
            {TEXT("HyperQuantumEncoder"), 5, 120000, 1000, 61569, 61569, 61569}, {TEXT("HyperQuantumEncoder"), Tiers, 240000, 1000, 93321, 0, 0}};
        for (const auto &V : Variable)
        {
            const FKind Kind{Row(V.Asset), V.Tier};
            Check(PowerFor(Kind, V.Rate, V.MW) == V.Want,
                  FString::Printf(TEXT("%s at %.0f on a %.0f MW recipe draws %.0f MW, want %.0f"), *KindName(Kind).ToString(), V.Rate, V.MW, PowerFor(Kind, V.Rate, V.MW), V.Want));
            const auto *Menu = V.High ? GetDefault<AFGBuildableManufacturerVariablePower>(Load(TEXT("Build_") + FString(V.Asset) + TierSuffix(V.Tier))) : nullptr;
            if (V.High)
                Check(Menu && Menu->mEstimatedMininumPowerConsumption == V.Low && Menu->mEstimatedMaximumPowerConsumption == V.High,
                      FString::Printf(TEXT("build menu %s: %.0f to %.0f MW, want %.0f to %.0f"), *KindName(Kind).ToString(), Menu ? Menu->mEstimatedMininumPowerConsumption : -1.f,
                                      Menu ? Menu->mEstimatedMaximumPowerConsumption : -1.f, V.Low, V.High));
        }
        // Generators: k times the vanilla building at each tier, a Flux in step with its fuel (MW at a tier's rate, and at a Flux's).
        const struct { const TCHAR *Asset; int32 Tier; float Rate, Want; } Made[] = {
            {TEXT("HyperCoalGenerator"), 0, 150, 750}, {TEXT("HyperCoalGenerator"), 5, 3750, 18750}, {TEXT("HyperFuelGenerator"), 0, 200, 2500},
            {TEXT("HyperFuelGenerator"), 5, 5000, 62500}, {TEXT("HyperNuclearPowerPlant"), 0, 2, 25000}, {TEXT("HyperNuclearPowerPlant"), 5, 50, 625000},
            {TEXT("HyperNuclearPowerPlant"), Tiers, 7, 87500}, {TEXT("HyperGeothermalGenerator"), 0, 2000, 2000}, {TEXT("HyperGeothermalGenerator"), 5, 50000, 50000}};
        for (const auto &G : Made)
        {
            const FKind Kind{Row(G.Asset), G.Tier};
            const float Rate = G.Tier == Tiers ? G.Rate : Kind.TierRate();
            Check(Rate == G.Rate && FMath::IsNearlyEqual(GeneratorMW(Kind, Rate), G.Want, G.Want * 1e-5f),
                  FString::Printf(TEXT("%s at %.1f a minute makes %.0f MW, want %.0f at %.1f"), *KindName(Kind).ToString(), Rate, GeneratorMW(Kind, Rate), G.Want, G.Rate));
        }
        // Power storage: k times vanilla's 100 MWh and 100 MW a tier, on the class default the battery info is made from; the Flux's at its
        // most, 25,000, so a load never cuts a saved charge. It draws nothing: not PowerFor's 1 MW floor.
        for (int32 Tier = 0; Tier <= Tiers; ++Tier)
        {
            const FKind Kind{Row(TEXT("HyperPowerStorage")), Tier};
            const float Want = Tier == Tiers ? 25000.f : 100.f * GeneratorScale[Tier], Rate = Kind.Machine ? (Tier == Tiers ? Kind.Most() : Kind.TierRate()) : -1.f;
            UClass *Class = Load(TEXT("Build_HyperPowerStorage") + TierSuffix(Tier));
            float Capacity = -1.f, Cap = -1.f;
            FHypermachinesHooks::DefaultCapacities(Class, Capacity, Cap);
            const auto *Defaults = Class ? GetDefault<AFGBuildableFactory>(Class) : nullptr;
            Check(Rate == Want && Capacity == Want && Cap == Want && Defaults && Defaults->GetProducingPowerConsumption() == 0.f,
                  FString::Printf(TEXT("Hyper Power Storage %s: %.0f MWh, class default %.0f MWh and %.0f MW, want %.0f; draws %.1f MW, want 0"), *TierSuffix(Tier), Rate, Capacity, Cap,
                                  Want, Defaults ? Defaults->GetProducingPowerConsumption() : -1.f));
        }
        AHypermachinesSubsystem *Subsystem = Store(World);
        // The menu shows a new Flux's starting figure: the last rate set on a Flux of that machine. The last Hyperminer Flux set is the feeder
        // of section 24's last sink rig, at 2,400 (a Nuclear Flux set to 7 rods has no say in it); a generator's is what it makes at its own
        // last rate.
        const AFGBuildableFactory *Menu = GetDefault<AFGBuildableFactory>(Load(TEXT("Build_HyperminerFlux")));
        const float MenuWant = PowerFor({Miner, Tiers}, 2400.f);
        Check(Menu && Menu->GetProducingPowerConsumption() == MenuWant,
              FString::Printf(TEXT("build menu Hyperminer Flux: %.0f MW, want %.0f"), Menu ? Menu->GetProducingPowerConsumption() : -1.f, MenuWant));
        const TPair<const TCHAR *, float> GenMenus[] = {{TEXT("HyperCoalGenerator"), 10000.f}, {TEXT("HyperFuelGenerator"), 25000.f}, {TEXT("HyperNuclearPowerPlant"), 87500.f}};
        for (const auto &[Asset, MW] : GenMenus)
        {
            const auto *G = GetDefault<AFGBuildableGenerator>(Load(TEXT("Build_") + FString(Asset) + TEXT("Flux")));
            Check(G && G->GetDefaultPowerProductionCapacity() == MW,
                  FString::Printf(TEXT("build menu %s Flux: %.0f MW, want %.0f"), Asset, G ? G->GetDefaultPowerProductionCapacity() : -1.f, MW));
        }
        for (const FRig &Rig : Rigs)
        {
            AFGBuildableFactory *M = Rig.Machine.Get();
            const FKind *Kind = KindOf(M);
            if (!Kind || !Kind->Draws() || !Subsystem)
                continue;
            // Somersloops cost their boost squared, as in the game.
            const float Want = PowerFor(*Kind, Kind->Tier == Tiers ? Subsystem->FluxRate(M) : Kind->TierRate(), FHypermachinesHooks::RecipeMW(M)) * Rig.Boost * Rig.Boost;
            const UFGPowerInfoComponent *Info = M->GetPowerInfo();
            Check(M->GetProducingPowerConsumption() == Want,
                  FString::Printf(TEXT("%s draws %.0f MW, want %.0f (grid target %.1f)"), *Rig.Name, M->GetProducingPowerConsumption(), Want, Info ? Info->GetTargetConsumption() : -1.f));
            // What it asks the grid for: that while it produces, else its idle draw.
            const float Asks = M->IsProducing() ? Want : M->GetIdlePowerConsumption();
            Check(Info && FMath::IsNearlyEqual(Info->GetTargetConsumption(), Asks, Asks * 1e-3f),
                  FString::Printf(TEXT("%s, %s: asks the grid for %.1f MW, want %.1f"), *Rig.Name, M->IsProducing() ? TEXT("producing") : TEXT("idle"), Info ? Info->GetTargetConsumption() : -1.f, Asks));
            if (Rig.Boost > 1.f)
                Check(Info && FMath::IsNearlyEqual(Info->GetTargetConsumption(), Want, Want * 1e-3f), FString::Printf(TEXT("%s: the grid gives %.1f MW, want %.1f"), *Rig.Name, Info ? Info->GetTargetConsumption() : -1.f, Want));
            // A variable-power machine's peak is its average: the grid's most is the same figure.
            if (const auto *V = Cast<AFGBuildableManufacturerVariablePower>(M))
                Check(Info && Info->GetTargetConsumption() == Want && Info->GetMaximumTargetConsumption() == Want && V->GetMinPowerConsumption() == Want && V->GetMaxPowerConsumption() == Want,
                      FString::Printf(TEXT("%s: grid target %.1f, most %.1f MW, window %.1f to %.1f, want %.0f"), *Rig.Name, Info ? Info->GetTargetConsumption() : -1.f,
                                      Info ? Info->GetMaximumTargetConsumption() : -1.f, V->GetMinPowerConsumption(), V->GetMaxPowerConsumption(), Want));
        }
        for (const FIdle &Idle : Idles)
        {
            const AFGBuildableFactory *M = Idle.Machine.Get();
            const UFGPowerInfoComponent *Info = M ? M->GetPowerInfo() : nullptr;
            const float Full = M ? M->GetProducingPowerConsumption() : -1.f, Asks = Info ? Info->GetTargetConsumption() : -1.f;
            Check(Info && !M->IsProducing() && Asks == M->GetIdlePowerConsumption() && Asks < Full && Info->GetMaximumTargetConsumption() == Full,
                  FString::Printf(TEXT("idle %s: asks the grid for %.1f MW (most %.0f), want %.1f (%.0f)"), *Idle.Name, Asks, Info ? Info->GetMaximumTargetConsumption() : -1.f,
                                  M ? M->GetIdlePowerConsumption() : -1.f, Full));
        }
    }

    /** Tops a slot up to a level (at most its size: a fuel slot holds 20 s of fuel) and gives what went in. */
    static double TopUp(UFGInventoryComponent *Inventory, int32 Slot, TSubclassOf<UFGItemDescriptor> Type, int32 To)
    {
        To = FMath::Min(To, Inventory->GetSlotSize(Slot, Type));
        const int32 Has = AtIndex(Inventory, Slot);
        if (Has < To)
            Inventory->AddStackToIndex(Slot, FInventoryStack(To - Has, Type), true);
        return double(AtIndex(Inventory, Slot) - Has);
    }
    static constexpr int32 Level = 2000; // items, or litres of water: under a grown slot, over a frame's burn
    /** Every frame: tops fuel and water up to a level and counts what went (to the MJ: the part of a piece burning counts), takes
     * the waste out, sets each load once its generator makes its full figure, and adds up the MJ the grid took. */
    static void TickGenerators(float Dt)
    {
        for (FGenRig &Rig : Gens)
        {
            AFGBuildableGenerator *G = Rig.Gen.Get();
            if (!G)
                continue;
            UFGPowerInfoComponent *Info = G->GetPowerInfo();
            auto *Fuel = Cast<AFGBuildableGeneratorFuel>(G);
            if (Fuel)
            {
                UFGInventoryComponent *Inventory = Fuel->GetFuelInventory();
                const bool bFluid = Rig.Fuel && IsFluid(Rig.Fuel);
                if (Rig.Fuel) // litres for a fluid; the piece burning counted by its MJ left
                    Rig.Burnt += TopUp(Inventory, Fuel->GetFuelInventoryIndex(), Rig.Fuel, bFluid ? Level * 100 : Level) / (bFluid ? 1000 : 1);
                if (Rig.bWater)
                    Rig.Water += TopUp(Inventory, Fuel->GetSupplementalResourceInventoryIndex(), Fuel->GetSupplementalResourceClass(), Level * 1000) / 1000;
                if (auto *Nuclear = Cast<AFGBuildableGeneratorNuclear>(G))
                {
                    Rig.Waste += AtIndex(Nuclear->GetWasteInventory(), 0);
                    Nuclear->GetWasteInventory()->Empty();
                }
            }
            // The load: once the generator makes its full figure, just under it; before that, 1 MW, and a tripped fuse reset.
            const double Capacity = Info ? Info->GetDynamicProductionCapacity() + Info->GetBaseProduction() : 0;
            if (AFGBuildableManufacturer *Load = Rig.Load.Get())
            {
                Stock(Load);
                Load->GetOutputInventory()->Empty();
                if (!Rig.bLoaded && !Cast<AFGBuildableGeneratorGeoThermal>(G) && FMath::IsNearlyEqual(Capacity, Rig.WantMW, Rig.WantMW * 1e-4))
                {
                    Rig.bLoaded = true;
                    FHypermachinesHooks::SetLoad(Load, Rig.WantMW * LoadShare);
                }
                if (!bWarm && Info && Info->GetPowerCircuit() && Info->GetPowerCircuit()->IsFuseTriggered())
                    Info->GetPowerCircuit()->ResetFuse();
            }
            if (Info)
                Rig.Energy += (Info->GetRegulatedDynamicProduction() + Info->GetBaseProduction()) * Dt;
        }
    }
    static constexpr double LoadShare = .999;
    static void ReportGenerators(double Seconds)
    {
        for (FGenRig &Rig : Gens)
        {
            AFGBuildableGenerator *G = Rig.Gen.Get();
            const UFGPowerInfoComponent *Info = G ? G->GetPowerInfo() : nullptr;
            Rig.Close();
            const double Minutes = Seconds / 60, MW = Rig.Energy / Seconds;
            const bool bFuse = Info && Info->GetPowerCircuit() && Info->GetPowerCircuit()->IsFuseTriggered();
            const double Capacity = Info ? Info->GetDynamicProductionCapacity() : 0;
            UE_LOG(LogHypermachines, Display, TEXT("Self-test: %-50s %9.1f MW of %9.1f (capacity %9.1f), fuel %9.2f a minute of %9.2f, water %9.1f of %9.1f, waste %7.1f of %7.1f%s"),
                   *Rig.Name, MW, Rig.WantMW, Capacity, Rig.Burnt / Minutes, Rig.FuelWant, Rig.Water / Minutes, Rig.WaterWant, Rig.Waste / Minutes, Rig.WasteWant,
                   bFuse ? TEXT("  FUSE") : TEXT(""));
            if (auto *Fuel = Cast<AFGBuildableGeneratorFuel>(G))
                UE_LOG(LogHypermachines, Display, TEXT("Self-test:   fuel slot %d of %d, water %d of %d; coal miner holds %d"), AtIndex(Fuel->GetFuelInventory(), Fuel->GetFuelInventoryIndex()),
                       Fuel->GetFuelInventory()->GetSlotSize(Fuel->GetFuelInventoryIndex(), nullptr), AtIndex(Fuel->GetFuelInventory(), Fuel->GetSupplementalResourceInventoryIndex()),
                       Fuel->GetFuelInventory()->GetSlotSize(Fuel->GetSupplementalResourceInventoryIndex(), nullptr),
                       CoalMiner.IsValid() ? AtIndex(CoalMiner->GetOutputInventory(), 0) : -1);
            if (!bDone && G)
            {
                if (auto *Geo = Cast<AFGBuildableGeneratorGeoThermal>(G))
                {
                    // Its curve's average at its factor: the vanilla building's times the tier's k (on a normal geyser 200 MW, k times).
                    float Factor = 0;
                    const float Average = FHypermachinesHooks::GeothermalAverage(Geo, Factor);
                    const FKind *Kind = KindOf(G);
                    const float K = Kind ? Rig.WantMW / Kind->Machine->Rate : 0;
                    Check(FMath::IsNearlyEqual(Factor, 200.f * K, 200.f * K * 1e-4f), FString::Printf(TEXT("%s: factor %.1f, want %.1f (200 times %.2f)"), *Rig.Name, Factor, 200.f * K, K));
                    Check(FMath::Abs(MW / Average - 1) <= .01 && Average > 0,
                          FString::Printf(TEXT("%s: %.1f MW on average, want its curve's %.1f (geyser %s)"), *Rig.Name, MW, Average,
                                          *UEnum::GetValueAsString(FHypermachinesHooks::Geyser(Geo) ? FHypermachinesHooks::Geyser(Geo)->GetResourcePurity() : RP_MAX)));
                    // And against the tier's own figure: WantMW on a normal geyser, half on impure, double on pure; its constant k times vanilla's.
                    const AFGResourceNode *Geyser = FHypermachinesHooks::Geyser(Geo);
                    const double Want = Rig.WantMW * (Geyser ? PurityScale(Geyser) : 0);
                    Check(Want > 0 && FMath::Abs(MW / Want - 1) <= .01, FString::Printf(TEXT("%s: %.1f MW, want %.1f (its tier's %.0f by purity)"), *Rig.Name, MW, Want, Rig.WantMW));
                    const float Constant = FHypermachinesHooks::GeothermalConstant(Geo, false), Vanilla = FHypermachinesHooks::GeothermalConstant(Geo, true);
                    Check(FMath::IsNearlyEqual(Constant, Vanilla * K, FMath::Max(1e-3f, Vanilla * K * 1e-4f)),
                          FString::Printf(TEXT("%s: constant %.1f MW, want %.1f (vanilla's %.1f times %.2f)"), *Rig.Name, Constant, Vanilla * K, Vanilla, K));
                    continue;
                }
                if (Rig.SwitchTo > 0)
                    Check(false, FString::Printf(TEXT("%s: never produced before the window, so its rate was not changed"), *Rig.Name));
                // A solid fuel slot holds 20 s of fuel or a stack of its biggest fuel, not thousands of rods.
                auto *FuelG = Cast<AFGBuildableGeneratorFuel>(G);
                const TArray<TSoftClassPtr<UFGItemDescriptor>> Fuels = FuelG ? FuelG->GetDefaultFuelClasses() : TArray<TSoftClassPtr<UFGItemDescriptor>>();
                if (UClass *First = Fuels.Num() ? Fuels[0].LoadSynchronous() : nullptr; First && !IsFluid(First))
                {
                    const int32 Slot = FuelG->GetFuelInventory()->GetSlotSize(FuelG->GetFuelInventoryIndex(), nullptr);
                    const int32 SlotWant = FMath::Max(FHypermachinesHooks::FuelStack(FuelG), FMath::CeilToInt(Rig.FuelWant / 3));
                    Check(Slot == SlotWant, FString::Printf(TEXT("%s: fuel slot holds %d, want %d (20 s at %.1f a minute, at least a stack)"), *Rig.Name, Slot, SlotWant, Rig.FuelWant));
                }
                // Full blast (all four vanilla generators): it makes its whole capacity while it runs, whatever the load draws.
                const double Want = Rig.WantMW;
                Check(!bFuse && FMath::IsNearlyEqual(Capacity, Rig.WantMW, Rig.WantMW * 1e-4), FString::Printf(TEXT("%s: capacity %.1f MW, want %.1f, fuse %s"), *Rig.Name, Capacity, Rig.WantMW, bFuse ? TEXT("tripped") : TEXT("fine")));
                Check(FMath::Abs(MW / Want - 1) <= .01, FString::Printf(TEXT("%s: made %.1f MW, want %.1f (its load %.1f)"), *Rig.Name, MW, Want, Want * LoadShare));
                if (Rig.Fuel)
                {
                    // The piece burning: what of it went this window, from the MJ it has left (counted at the window's ends).
                    Check(FMath::Abs(Rig.Burnt / Minutes / (Rig.FuelWant) - 1) <= .01,
                          FString::Printf(TEXT("%s: burns %.2f %s a minute, want %.2f"), *Rig.Name, Rig.Burnt / Minutes, *GetNameSafe(Rig.Fuel), Rig.FuelWant));
                }
                if (Rig.bWater)
                    Check(FMath::Abs(Rig.Water / Minutes / (Rig.WaterWant) - 1) <= .01,
                          FString::Printf(TEXT("%s: %.1f m³ of water a minute, want %.1f"), *Rig.Name, Rig.Water / Minutes, Rig.WaterWant));
                if (Rig.WasteWant > 0)
                    Check(FMath::Abs(Rig.Waste / Minutes - Rig.WasteWant) <= FMath::Max(Rig.WasteWant * .01, 50.0 / Minutes),
                          FString::Printf(TEXT("%s: %.1f spent rods a minute, want %.1f (within a rod's 50)"), *Rig.Name, Rig.Waste / Minutes, Rig.WasteWant));
            }
            Rig.Open();
        }
    }

    /** A battery's store (MWh): its battery info's float, else the actor's. Not the battery hook's double, which only shows the hook. */
    static double StoreOf(AFGBuildableFactory *B)
    {
        UFGPowerInfoComponent *Info = B ? B->GetPowerInfo() : nullptr;
        if (const UFGBatteryInfo *Battery = Info ? Info->GetBatteryInfo() : nullptr)
            return Battery->GetPowerStore();
        auto *Storage = Cast<AFGBuildablePowerStorage>(B);
        return Storage ? Storage->GetPowerStore() : -1;
    }
    static UFGPowerCircuit *CircuitOf(const FBatteryRig &Rig)
    {
        AFGBuildableFactory *B = Rig.Cells.Num() ? Rig.Cells[0].Battery.Get() : nullptr;
        UFGPowerInfoComponent *Info = B ? B->GetPowerInfo() : nullptr;
        return Info ? Info->GetPowerCircuit() : nullptr;
    }
    /** Every frame: the battery rigs' generators topped up and loads stocked, a fuse tripped before the window reset (a grid whose
     * generator had not started yet), and B6's generator run dry at its time, its grid checked 5 and 20 s later. */
    static void TickBatteries(double Now)
    {
        for (FBatteryRig &Rig : Batteries)
        {
            if (AFGBuildableManufacturer *Load = Rig.Load.Get())
            {
                Stock(Load);
                Load->GetOutputInventory()->Empty();
            }
            AFGBuildableGeneratorFuel *G = Rig.Gen.Get();
            UFGPowerCircuit *Circuit = CircuitOf(Rig);
            if (G && !Rig.bStopped && Rig.StopAt > 0 && Now - Started >= Rig.StopAt)
            {
                G->GetFuelInventory()->Empty();
                Rig.bStopped = true, Rig.Stopped = Now;
                UE_LOG(LogHypermachines, Display, TEXT("Self-test: %s: fuel and water taken away, %.0f s in"), *Rig.Name, Now - Started);
            }
            else if (G && !Rig.bStopped && Rig.Fuel)
            {
                UFGInventoryComponent *Inventory = G->GetFuelInventory();
                TopUp(Inventory, G->GetFuelInventoryIndex(), Rig.Fuel, Level);
                if (G->GetRequiresSupplementalResource())
                    TopUp(Inventory, G->GetSupplementalResourceInventoryIndex(), G->GetSupplementalResourceClass(), Level * 1000);
            }
            if (!bWarm && Circuit && Circuit->IsFuseTriggered())
                Circuit->ResetFuse();
            if (!Rig.bStopped || Rig.bStopChecked || !Rig.Cells.Num())
                continue;
            AFGBuildableFactory *B = Rig.Cells[0].Battery.Get();
            if (Rig.StopStore < 0 && Now - Rig.Stopped >= 5)
                Rig.StopStore = StoreOf(B), Rig.Stopped = Now;
            else if (Rig.StopStore >= 0 && Now - Rig.Stopped >= 15)
            {
                // 15 s of the whole load from the battery: 75 MWh for 18,000 MW.
                const double Fell = Rig.StopStore - StoreOf(B), Want = Rig.LoadMW * (Now - Rig.Stopped) / 3600;
                const bool bFuse = !Circuit || Circuit->IsFuseTriggered();
                Rig.bStopChecked = true;
                if (NoPowerRule(B))
                    Skip(Rig.Name + TEXT(": the battery carrying the load after its generator stops"));
                else
                    Check(!bFuse && !G->IsProducing() && FMath::Abs(Fell - Want) <= Want * .01,
                      FString::Printf(TEXT("%s: generator %s, fuse %s, battery gave %.2f MWh in %.1f s, want %.2f"), *Rig.Name, G->IsProducing() ? TEXT("STILL PRODUCING") : TEXT("stopped"),
                                      bFuse ? TEXT("TRIPPED") : TEXT("held"), Fell, Now - Rig.Stopped, Want));
            }
        }
    }
    static void OpenBatteries()
    {
        for (FBatteryRig &Rig : Batteries)
            for (FCell &C : Rig.Cells)
                C.Open = StoreOf(C.Battery.Get());
    }
    /** Each battery's MWh a minute over the window (or the store it holds), its figures (actor and battery info) against its tier's or
     * typed figure, and that it draws nothing; and B3's grids found their batteries in different orders. */
    static void ReportBatteries(UWorld *World, double Seconds)
    {
        AHypermachinesSubsystem *Rates = Store(World);
        TArray<bool> VanillaFirst;
        for (FBatteryRig &Rig : Batteries)
        {
            UFGPowerCircuit *Circuit = CircuitOf(Rig);
            const bool bFuse = Circuit && Circuit->IsFuseTriggered();
            if (Circuit)
            {
                FPowerCircuitStats Stats;
                Circuit->GetStats(Stats);
                const AFGBuildableManufacturer *L = Rig.Load.Get();
                UE_LOG(LogHypermachines, Display, TEXT("Self-test: %s: grid produced %.1f MW, consumed %.1f MW, batteries in %.1f out %.1f MW; load %s, %s, draws %.1f MW"),
                       *Rig.Name, Stats.PowerProduced, Stats.PowerConsumed, Circuit->GetBatterySumPowerInput(), Circuit->GetBatterySumPowerOutput(),
                       L ? (L->IsProducing() ? TEXT("producing") : TEXT("not producing")) : TEXT("none"), L && L->HasPower() ? TEXT("has power") : TEXT("no power"),
                       L ? L->GetProducingPowerConsumption() : 0.f);
            }
            if (Rig.bOrder)
            {
                const TArray<AActor *> Order = FHypermachinesHooks::BatteryOrder(Circuit);
                FString Names;
                for (const AActor *A : Order)
                    Names += (Names.IsEmpty() ? TEXT("") : TEXT(", ")) + (KindOf(A) ? KindName(*KindOf(A)).ToString() : FString(TEXT("vanilla Power Storage")));
                UE_LOG(LogHypermachines, Display, TEXT("Self-test: %s: the game finds %s"), *Rig.Name, *Names);
                if (Order.Num())
                    VanillaFirst.Add(!KindOf(Order[0]));
            }
            for (FCell &C : Rig.Cells)
            {
                AFGBuildableFactory *B = C.Battery.Get();
                const double Now = StoreOf(B), PerMinute = (Now - C.Open) / Seconds * 60;
                const FKind *Kind = KindOf(B);
                float Actor = -1, ActorCap = -1, Info = -1, InfoCap = -1;
                FHypermachinesHooks::Capacities(B, Actor, ActorCap, Info, InfoCap);
                const FString What = FString::Printf(TEXT("%s, %s"), *Rig.Name, Kind ? *KindName(*Kind).ToString() : TEXT("vanilla Power Storage"));
                UE_LOG(LogHypermachines, Display, TEXT("Self-test: %-70s holds %10.3f MWh of %8.0f (hook %10.3f), %+9.3f MWh a minute (want %+9.3f)%s"), *What, Now, Actor,
                       FHypermachinesHooks::HeldStore(B), PerMinute, C.Holds >= 0 ? 0.0 : C.Want, bFuse ? TEXT("  FUSE") : TEXT(""));
                C.Open = Now;
                if (bDone)
                    continue;
                if (C.Holds >= 0)
                    Check(FMath::Abs(Now - C.Holds) <= .01, FString::Printf(TEXT("%s: holds %.3f MWh, want %.0f"), *What, Now, C.Holds));
                else if (C.bCheckRate && C.Want < 0 && NoPowerRule(World))
                    Skip(What + TEXT(": discharge rate"));
                else if (C.bCheckRate)
                    Check(!bFuse && FMath::Abs(PerMinute - C.Want) <= FMath::Max(FMath::Abs(C.Want) * .01, .005),
                          FString::Printf(TEXT("%s: %+.3f MWh a minute, want %+.3f%s"), *What, PerMinute, C.Want, bFuse ? TEXT(", fuse tripped") : TEXT("")));
                if (!Kind || !B)
                    continue;
                const float Want = Kind->Tier == Tiers ? (Rates ? Rates->FluxRate(B) : -1.f) : Kind->TierRate();
                Check(Actor == Want && ActorCap == Want && (Info < 0 || (Info == Want && InfoCap == Want)) && B->GetProducingPowerConsumption() == 0.f,
                      FString::Printf(TEXT("%s: %.0f MWh and %.0f MW, battery info %.0f and %.0f, want %.0f; draws %.1f MW, want 0"), *What, Actor, ActorCap, Info, InfoCap, Want,
                                      B->GetProducingPowerConsumption()));
            }
        }
        if (!bDone && VanillaFirst.Num() == 2)
            Check(VanillaFirst[0] != VanillaFirst[1], TEXT("B3: one grid finds the vanilla battery first and the other the Mk.6"));
    }

    static void OpenSinks(UWorld *World)
    {
        const AFGResourceSinkSubsystem *Points = AFGResourceSinkSubsystem::Get(World);
        PointsAtOpen = Points ? Points->GetNumTotalPoints(EResourceSinkTrack::RST_Default) : 0;
        for (FSinkRig &Rig : Sinks)
        {
            const FSinkBudgetRef Budget = BudgetOf(Rig.Sink.Get());
            Rig.Items = Budget ? Budget->Items.load() : 0, Rig.Points = Budget ? Budget->Points.load() : 0;
        }
    }
    /** Each sink's items and points a minute over the window, and a Hyper Sink's draw (its tier's, or its Flux's typed rate's). */
    static void ReportSinks(UWorld *World, double Seconds)
    {
        const AFGResourceSinkSubsystem *Subsystem = AFGResourceSinkSubsystem::Get(World);
        const int64 Total = (Subsystem ? Subsystem->GetNumTotalPoints(EResourceSinkTrack::RST_Default) : 0) - PointsAtOpen;
        int64 Hyper = 0;
        for (const FSinkRig &Rig : Sinks)
            if (const FSinkBudgetRef Budget = BudgetOf(Rig.Sink.Get()))
                Hyper += Budget->Points - Rig.Points;
        AHypermachinesSubsystem *Rates = Store(World);
        for (FSinkRig &Rig : Sinks)
        {
            AFGBuildableFactory *S = Rig.Sink.Get();
            const FSinkBudgetRef Budget = BudgetOf(S);
            // A vanilla sink's (there is one): the game's total less every Hyper Sink's.
            const double Points = Budget ? Budget->Points - Rig.Points : Total - Hyper;
            const double Items = Budget ? Budget->Items - Rig.Items : Points / FMath::Max(OrePoints, 1);
            const double PerMinute = Items / Seconds * 60, PointsPerMinute = Points / Seconds * 60;
            UE_LOG(LogHypermachines, Display, TEXT("Self-test: %-55s target %7.0f  got %7.0f a minute, %7.0f points a minute, %s"), *Rig.Name, Rig.Target, PerMinute,
                   PointsPerMinute, S && S->IsProducing() ? TEXT("producing") : TEXT("NOT producing"));
            if (bDone || !Rig.bCheckRate)
                continue;
            Check(FMath::Abs(PerMinute - Rig.Target) <= FMath::Max(Rig.Target * .01, 1.01), FString::Printf(TEXT("%s: %.0f a minute, want %.0f"), *Rig.Name, PerMinute, Rig.Target));
            if (!Budget)
                continue;
            Check(FMath::IsNearlyEqual(PointsPerMinute, PerMinute * OrePoints, 1e-6), FString::Printf(TEXT("%s: %.0f points a minute for %.0f iron ore"), *Rig.Name, PointsPerMinute, PerMinute));
            const FKind *Kind = KindOf(S);
            const float Want = Kind && Rates ? PowerFor(*Kind, Kind->Tier == Tiers ? Rates->FluxRate(S) : Kind->TierRate()) : -1.f;
            Check(S->GetProducingPowerConsumption() == Want, FString::Printf(TEXT("%s draws %.0f MW, want %.0f"), *Rig.Name, S->GetProducingPowerConsumption(), Want));
        }
        OpenSinks(World);
    }
    /** The sink whose belt is taken away: 40 s in it loses its belt, and 3.5 s later it must have stopped producing and drawing. */
    static void TickIdleSink(double Now)
    {
        AFGBuildableFactory *S = IdleSink.Get();
        if (AFGBuildableConveyorBelt *Line = IdleBelt.Get(); S && Line && Now - Started > 40)
        {
            Check(FHypermachinesHooks::ProducingTimer(S) > 0.f, FString::Printf(TEXT("sink about to lose its belt is producing: %.2f s left"), FHypermachinesHooks::ProducingTimer(S)));
            IdleBelt = nullptr, IdleSince = Now;
            IFGDismantleInterface::Execute_Dismantle(Line);
        }
        if (S && IdleSince > 0 && Now - IdleSince >= 3.5)
        {
            const UFGPowerInfoComponent *Info = S->GetPowerInfo();
            const float Timer = FHypermachinesHooks::ProducingTimer(S), Draw = Info ? Info->GetTargetConsumption() : -1.f;
            Check(Timer == 0.f && !S->IsProducing() && Info && Draw <= S->GetIdlePowerConsumption() + 1e-3f,
                  FString::Printf(TEXT("sink %.1f s after losing its belt: %.2f s producing left, %s, draws %.1f MW (idle %.1f)"), Now - IdleSince, Timer,
                                  S->IsProducing() ? TEXT("producing") : TEXT("stopped"), Draw, S->GetIdlePowerConsumption()));
            IdleSince = 0;
        }
    }

    static bool Tick(UWorld *World)
    {
        for (FRig &Rig : Rigs)
        {
            auto *M = Cast<AFGBuildableManufacturer>(Rig.Machine.Get());
            if (Rig.bStock)
                Stock(M);
            if (AFGBuildablePipeline *Sink = Rig.Sink.Get())
            {
                Rig.Counted += Sink->GetFluidBox()->Content; // m³
                Sink->GetFluidBox()->Content = 0.f;
            }
            const TArray<FItemAmount> Products = M && M->GetCurrentRecipe() ? UFGRecipe::GetProducts(M->GetCurrentRecipe()) : TArray<FItemAmount>();
            FInventoryStack S;
            for (int32 I = 0; Rig.Drain && I < Rig.Drain->GetSizeLinear(); ++I)
                if (Rig.Drain->GetStackFromIndex(I, S) && S.HasItems())
                {
                    const bool bFirst = !Products.Num() || S.Item.GetItemClass() == Products[FMath::Min(Rig.Counts, Products.Num() - 1)].ItemClass;
                    if (const UFGPipeConnectionComponent *Out = M && IsFluid(S.Item.GetItemClass()) ? PipeOf(M, I, EPipeConnectionType::PCT_PRODUCER) : nullptr; Out && Out->IsConnected())
                        continue; // its pipe takes it (a sink counts the first product)
                    if (bFirst)
                        Rig.Counted += Units(FItemAmount(S.Item.GetItemClass(), S.NumItems));
                    Rig.Drain->RemoveAllFromIndex(I);
                }
            if (Cast<AFGBuildableManufacturerVariablePower>(M))
            {
                const double MW = M->GetProducingPowerConsumption(), Dt = World->GetDeltaSeconds();
                Rig.PowerLow = Rig.PowerTime ? FMath::Min(Rig.PowerLow, MW) : MW, Rig.PowerHigh = Rig.PowerTime ? FMath::Max(Rig.PowerHigh, MW) : MW;
                Rig.PowerSum += MW * Dt, Rig.PowerTime += Dt;
            }
        }
        TickGenerators(World->GetDeltaSeconds());
        for (const TWeakObjectPtr<AFGBuildableManufacturer> &M : Refineries)
            Stock(M.Get());
        const double Now = World->GetTimeSeconds();
        // The game's own pressurizer in place of the Hyper one, early enough that its satellites are active (16.5 s) by the window. The
        // well is freed a frame or so after the dismantle.
        if (AFGBuildableFactory *Hyper = SwapWell.Get(); Hyper && Now - Started > 5)
        {
            SwapCore = Cast<AFGResourceNodeFrackingCore>(Cast<AFGBuildableResourceExtractorBase>(Hyper)->GetExtractableResource().GetObject());
            SwapWell = nullptr;
            IFGDismantleInterface::Execute_Dismantle(Hyper);
        }
        if (AFGResourceNodeFrackingCore *Core = SwapCore.Get(); Core && (!Core->IsOccupied() || Now - Started > 10))
        {
            SwapCore = nullptr;
            UClass *Vanilla = LoadClass<UObject>(nullptr, *(FString(VanillaFactory) + TEXT("FrackingSmasher/Build_FrackingSmasher.Build_FrackingSmasher_C")));
            Check(!Core->IsOccupied() && Machine(World, TEXT("FrackingSmasher"), Core->GetActorLocation(), Core, nullptr, Vanilla) && !KindOf(Core->GetActivator().Get()),
                  TEXT("a well's Hyper pressurizer dismantled and the game's own built in its place"));
        }
        TickIdleSink(Now);
        TickBatteries(Now);
        // A Flux generator's new rate once it produces, its want with it; its load follows once the grid has the new figure.
        for (FGenRig &Rig : Gens)
            if (AFGBuildableGenerator *G = Rig.Gen.Get(); G && Rig.SwitchTo > 0 && Now - Started > 15 && G->IsProducing())
            {
                const FKind *Kind = KindOf(G);
                SetRate(Store(World), G, Rig.SwitchTo);
                Rig.WantMW = GeneratorMW(*Kind, Rig.SwitchTo), Rig.FuelWant = Rig.SwitchTo;
                Rig.WaterWant = Rig.WantMW * FHypermachinesHooks::WaterPerMJ(Cast<AFGBuildableGeneratorFuel>(G)) * 60 / 1000;
                Rig.bLoaded = false, Rig.SwitchTo = 0;
                UE_LOG(LogHypermachines, Display, TEXT("Self-test: %s set to %.0f while producing, %.0f s in"), *Rig.Name, Rig.FuelWant, Now - Started);
            }
        if (!bWarm && Now - Started > 30)
        {
            bWarm = true, WindowStart = Now;
            if (auto *M = Cast<AFGBuildableManufacturer>(Switched.Get()); M && SwitchTo)
            {
                // As the game does first (the window gives them to the player).
                M->GetInputInventory()->Empty(), M->GetOutputInventory()->Empty();
                M->SetRecipe(SwitchTo);
            }
            for (const FIdle &Idle : Idles)
                if (IsFlux(Idle.Machine.Get()))
                    SetRate(Store(World), Idle.Machine.Get(), bReloaded ? 90000.f : 60000.f);
            for (FRig &Rig : Rigs)
                Rig.Counted = Rig.PowerSum = Rig.PowerTime = 0;
            for (FGenRig &Rig : Gens)
                Rig.Open();
            OpenSinks(World);
            OpenBatteries();
        }
        if (bWarm && Now - WindowStart >= 60)
        {
            for (FRig &Rig : Rigs)
            {
                const double PerMinute = Rig.Counted / (Now - WindowStart) * 60;
                AFGBuildableFactory *M = Rig.Machine.Get();
                UE_LOG(LogHypermachines, Display, TEXT("Self-test: %-40s target %7.0f  got %7.0f a minute (%5.1f%%)  %s, cycle %.6f s"), *Rig.Name, Rig.Target, PerMinute,
                       100 * PerMinute / Rig.Target, M && M->IsProducing() ? TEXT("producing") : TEXT("NOT producing"), M ? M->GetProductionCycleTime() : 0.f);
                // What the machine window shows (Widget_ManufacturingIOSlot): the rate now and the rate it is set to.
                const TArray<FItemAmount> Products = Cast<AFGBuildableManufacturer>(M) ? UFGRecipe::GetProducts(Cast<AFGBuildableManufacturer>(M)->GetCurrentRecipe()) : TArray<FItemAmount>();
                double Current = 0, Set = 0;
                if (Products.Num())
                {
                    auto *Made = Cast<AFGBuildableManufacturer>(M);
                    Current = 60.0 * Units(Products[0]) * Made->GetCurrentProductionBoost() / FMath::Max(Made->GetProductionCycleTime(), 1e-9f);
                    Set = 60.0 * Units(Products[0]) * Made->GetPendingPotential() * Made->GetPendingProductionBoost() / FMath::Max(Made->GetDefaultProductionCycleTime(), 1e-12f);
                    FInventoryStack In;
                    Made->GetInputInventory()->GetStackFromIndex(0, In);
                    UE_LOG(LogHypermachines, Display, TEXT("Self-test:   window %.0f / min, set %.0f / min%s, progress %.2f, input %d %s of %d"), Current, Set,
                           FMath::Abs(Set / FMath::Max(Current, 1e-9) - 1) > .01 ? TEXT("  WINDOW MISMATCH") : TEXT(""), Made->GetProductionProgress(), In.NumItems,
                           *GetNameSafe(In.Item.GetItemClass()), Made->GetInputInventory()->GetSlotSize(0, nullptr));
                }
                if (!bDone)
                {
                    // A minute's count is off by up to one cycle's output either way (one item; 2 m³ for a vanilla pump).
                    const auto *Extractor = Cast<AFGBuildableResourceExtractor>(M);
                    const double Cycle = Extractor ? FMath::Max(1.f, Extractor->GetNumExtractedItemsPerCycleConverted()) : 1;
                    if (Rig.bCheckRate)
                        Check(FMath::Abs(PerMinute - Rig.Target) <= FMath::Max(Rig.Target * .01, Cycle + .01), FString::Printf(TEXT("%s: %.0f a minute, want %.0f"), *Rig.Name, PerMinute, Rig.Target));
                    // The window shows its first product's rate: a collector packing at 300 a minute shows 1,200 m³ of nitrogen.
                    const double WindowWant = Rig.Counts && Rig.Counts < Products.Num() ? Rig.Target * Units(Products[0]) / Units(Products[Rig.Counts]) : Rig.Target;
                    if (Products.Num() && Rig.bCheckRate)
                        Check(FMath::Abs(Set / FMath::Max(Current, 1e-9) - 1) <= .01 && FMath::Abs(Current / WindowWant - 1) <= .01,
                              FString::Printf(TEXT("%s window: %.0f / min, set %.0f"), *Rig.Name, Current, Set));
                    // An extractor's window: what it makes a minute, m³ for a pump.
                    if (const auto *X = Cast<AFGBuildableResourceExtractor>(M); X && Rig.bCheckRate)
                        Check(FMath::Abs(X->GetExtractionPerMinute() / (Rig.Window ? Rig.Window : Rig.Target) - 1) <= .01,
                              FString::Printf(TEXT("%s window: %.1f / min"), *Rig.Name, X->GetExtractionPerMinute()));
                    // Variable power over the window: ours steady at its figure; the game's averaging its recipe's figure over its curve.
                    if (Rig.PowerTime > 0)
                    {
                        const double Average = Rig.PowerSum / Rig.PowerTime, Want = KindOf(M) ? M->GetProducingPowerConsumption() : FHypermachinesHooks::RecipeMW(M);
                        Check(KindOf(M) ? Rig.PowerLow == Rig.PowerHigh && FMath::IsNearlyEqual(Average, Want, Want * 1e-4) : FMath::Abs(Average / Want - 1) <= .03,
                              FString::Printf(TEXT("%s power: %.1f MW on average (%.1f to %.1f), want %.1f%s"), *Rig.Name, Average, Rig.PowerLow, Rig.PowerHigh, Want,
                                              KindOf(M) ? TEXT(" steadily") : TEXT(" (its recipe's average)")));
                    }
                }
                Rig.Counted = Rig.PowerSum = Rig.PowerTime = 0;
            }
            ReportGenerators(Now - WindowStart);
            ReportSinks(World, Now - WindowStart);
            ReportBatteries(World, Now - WindowStart);
            UE_LOG(LogHypermachines, Display, TEXT("Self-test: %lld miner ticks taken over"), MinerSlices.exchange(0));
            if (auto *X = Cast<AFGBuildableResourceExtractor>(DemoMiner.Get()))
                if (auto *M = Cast<AFGBuildableManufacturer>(DemoSmelter.Get()))
                    UE_LOG(LogHypermachines, Display, TEXT("Self-test: demo miner holds %d ore (slot %d), smelter holds %d ore (slot %d)"), AtIndex(X->GetOutputInventory(), 0),
                           X->GetOutputInventory()->GetSlotSize(0, nullptr), AtIndex(M->GetInputInventory(), 0), M->GetInputInventory()->GetSlotSize(0, nullptr));
            if (!bDone)
            {
                bDone = true;
                if (!bReloaded)
                {
                    CheckRefunds();
                    CheckSloopPaste(World);
                    CheckSlots();
                    // Swapped back: the extractor's slot is the game's 50 m³ again (a grown size is saved).
                    const int32 Slot = SwapExtractor.IsValid() ? SwapExtractor->GetOutputInventory()->GetSlotSize(0, nullptr) : -1;
                    Check(Slot == 50000, FString::Printf(TEXT("extractor after its Hyper pressurizer was swapped: slot %d (thousandths of a m³), want 50000"), Slot));
                }
                CheckPower(World);
                UE_LOG(LogHypermachines, Display, TEXT("SELFTEST %s, %d passed, %d failed"),
                       bReloaded ? *FString::Printf(TEXT("loaded, %d Flux rates checked"), LoadedRates) : TEXT("done"), Passes, Failures);
            }
            WindowStart = Now;
        }
        return true;
    }
};

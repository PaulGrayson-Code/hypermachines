// In-game checks, compiled only into scripts/self-test.sh builds (HYPERMACHINES_SELFTEST=1). On a fresh dedicated server
// with Hyperbelt installed, about 20 s after the world starts: spawns Hypermachines on iron nodes, sets Flux rates, takes out
// and counts what they make, and logs "Self-test:" lines every 60 s. The first report's checks log "SELFTEST pass/FAIL" and
// end with "SELFTEST done". On a save made after that and loaded again, it checks the Flux rates came back
// (~/scratch/hypermachines-test/selftest.sh does both). Never ship it.
#include "Buildables/FGBuildableConveyorBelt.h"
#include "Containers/Ticker.h"
#include "FGDismantleInterface.h"
#include "FGPowerInfoComponent.h"
#include "FGBuildableSubsystem.h"
#include "FGFactoryConnectionComponent.h"
#include "FGRecipeManager.h"
#include "FGGameRulesSubsystem.h"
#include "FGResearchManager.h"
#include "FGResearchTreeNode.h"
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
        bool bCheckRate = true;
    };
    static inline TArray<FRig> Rigs;
    static inline double Started = 0, WindowStart = 0;
    static inline bool bWarm = false, bDone = false;
    static inline int32 Passes = 0, Failures = 0;
    static inline TWeakObjectPtr<AFGBuildableFactory> DemoMiner, DemoSmelter, Switched, Stocked, Blocked;
    static inline TSubclassOf<UFGRecipe> SwitchTo;
    static inline TSubclassOf<UFGItemDescriptor> SwitchOre;
    // Flux rates set, by machine name (names survive a save), to check after a load.
    static inline TMap<FString, float> SetRates;

    static void Check(bool bPass, const FString &What)
    {
        ++(bPass ? Passes : Failures);
        UE_LOG(LogHypermachines, Display, TEXT("SELFTEST %s %s"), bPass ? TEXT("pass") : TEXT("FAIL"), *What);
    }
    static void SetRate(AHypermachinesSubsystem *Store, AFGBuildableFactory *M, float PerMinute)
    {
        Store->SetFluxRate(M, PerMinute);
        if (M)
            SetRates.Add(M->GetName(), PerMinute);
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

    static AFGBuildableFactory *Machine(UWorld *World, const TCHAR *Asset, const FVector &At, AFGResourceNode *Node, TSubclassOf<UFGRecipe> Recipe, UClass *Class = nullptr)
    {
        AFGBuildable *B = Spawn(World, Class ? Class : Load(FString(TEXT("Build_")) + Asset), At, [&](AFGBuildable *Built) {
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

    /** The MAM tree: registered, a research per tier that costs something and unlocks that tier of both machines. On a fresh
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
            UClass *Miner = Load(TEXT("Recipe_Hyperminer") + TierSuffix(Tier)), *Smelter = Load(TEXT("Recipe_Hypersmelter") + TierSuffix(Tier));
            const int32 Costs = Node ? UFGSchematic::GetCost(Node).Num() : 0;
            Check(Node && InTree.Contains(Node) && Costs > 0 && Gives.Num() == 2 && Gives.Contains(Miner) && Gives.Contains(Smelter),
                  FString::Printf(TEXT("Research_Hypermachines%s: in the tree, %d kinds of item to pay, unlocks %d recipes"), *TierSuffix(Tier), Costs, Gives.Num()));
            if (!Node || !Miner || !Smelter)
                continue;
            if (bLegacy || bAllGiven)
            {
                Check(Schematics->IsSchematicPurchased(Node) && Recipes->IsRecipeAvailable(Miner) && Recipes->IsRecipeAvailable(Smelter),
                      FString::Printf(TEXT("%s: Research_Hypermachines%s given, recipes available"), bLegacy ? TEXT("test-build save") : TEXT("all research setting"), *TierSuffix(Tier)));
                continue;
            }
            const bool bLocked = !Recipes->IsRecipeAvailable(Miner) && !Recipes->IsRecipeAvailable(Smelter);
            Schematics->GiveAccessToSchematic(Node, nullptr, ESchematicUnlockFlags::Force | ESchematicUnlockFlags::SuppressNarrativeMessages | ESchematicUnlockFlags::BlockTelemetry);
            Check(bLocked && Recipes->IsRecipeAvailable(Miner) && Recipes->IsRecipeAvailable(Smelter),
                  FString::Printf(TEXT("Research_Hypermachines%s: recipes locked before (%d), available after"), *TierSuffix(Tier), bLocked));
        }
    }

    static void Run(AHypermachinesSubsystem *Store)
    {
        UWorld *World = Store->GetWorld();
        Rigs.Reset(); // from an earlier world, if this is a loaded save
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
            UE_LOG(LogHypermachines, Display, TEXT("SELFTEST loaded, %d Flux rates checked, %d passed, %d failed"), Loaded, Passes, Failures);
            return;
        }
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
        FRig &Smelt = AddRig(TEXT("Hypersmelter Flux 240k, ore by hand"), FluxSmelter, 240000);
        Smelt.Refill = Cast<AFGBuildableManufacturer>(FluxSmelter)->GetInputInventory(), Smelt.RefillItem = Ore;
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
            FRig &R = AddRig(FString::Printf(TEXT("Hypersmelter Mk.5 at %.0f%% clock"), Clock * 100), Mk5, 90000);
            R.Refill = Cast<AFGBuildableManufacturer>(Mk5)->GetInputInventory(), R.RefillItem = Ore;
        }
        AFGBuildableFactory *FluxClocked = Machine(World, TEXT("HypersmelterFlux"), Up + FVector(0, 2500 * ++Step, 0), nullptr, Ingot);
        SetRate(Store, FluxClocked, 60000.f);
        FHypermachinesHooks::ForcePotential(FluxClocked, 2.5f);
        FRig &FC = AddRig(TEXT("Hypersmelter Flux 60k at 250% clock"), FluxClocked, 60000);
        FC.Refill = Cast<AFGBuildableManufacturer>(FluxClocked)->GetInputInventory(), FC.RefillItem = Ore;

        // 6. Every tier at its rate: smelters with ore by hand, miners on whatever iron nodes are left.
        auto Stock = [](FRig &R) {
            if (auto *M = Cast<AFGBuildableManufacturer>(R.Machine.Get()))
                R.Refill = M->GetInputInventory();
        };
        for (int32 Tier = 0; Tier < Tiers; ++Tier)
        {
            const FString Mk = FString::Printf(TEXT("Mk%d"), Tier + 1);
            if (Tier != 4) // Mk.5 is in 5
            {
                FRig &R = AddRig(TEXT("Hypersmelter ") + Mk, Machine(World, *(TEXT("Hypersmelter") + Mk), Up + FVector(3000, 2500 * Tier, 0), nullptr, Ingot), TierRates[Tier]);
                Stock(R), R.RefillItem = Ore;
            }
            if (AFGResourceNode *Node = Free())
                AddRig(FString::Printf(TEXT("Hyperminer %s, %s node"), *Mk, *UEnum::GetValueAsString(Node->GetResourcePurity())),
                       Machine(World, *(TEXT("Hyperminer") + Mk), Node->GetActorLocation(), Node, nullptr), TierRates[Tier] * PurityScale(Node));
        }
        // 7. A Flux at its least, 1 a minute.
        AFGBuildableFactory *Slow = Machine(World, TEXT("HypersmelterFlux"), Up + FVector(6000, 0, 0), nullptr, Ingot);
        SetRate(Store, Slow, 1.f);
        FRig &SlowRig = AddRig(TEXT("Hypersmelter Flux at 1"), Slow, 1);
        Stock(SlowRig), SlowRig.RefillItem = Ore;
        // 8. A recipe change on a stocked machine, when the warm-up ends (copper from then on).
        SwitchTo = LoadClass<UFGRecipe>(nullptr, TEXT("/Game/FactoryGame/Recipes/Smelter/Recipe_IngotCopper.Recipe_IngotCopper_C"));
        SwitchOre = LoadClass<UFGItemDescriptor>(nullptr, TEXT("/Game/FactoryGame/Resource/RawResources/OreCopper/Desc_OreCopper.Desc_OreCopper_C"));
        FRig &SwitchRig = AddRig(TEXT("Hypersmelter Mk.3, iron then copper"), Machine(World, TEXT("HypersmelterMk3"), Up + FVector(6000, 2500, 0), nullptr, Ingot), 30000);
        Stock(SwitchRig), SwitchRig.RefillItem = Ore, Switched = SwitchRig.Machine;
        // 9. What is held comes back on dismantle: a smelter stocked by hand and a blocked miner (nothing taken out).
        Stocked = Machine(World, TEXT("HypersmelterMk1"), Up + FVector(6000, 5000, 0), nullptr, Ingot);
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
        const struct { FKind Kind; float Rate, Want; } Spots[] = {
            {{true, 0}, 2400, 179}, {{true, 5}, 120000, 1873}, {{true, Tiers}, 240000, 2839}, {{false, 0}, 2400, 55}, {{false, Tiers}, 240000, 879}, {{false, Tiers}, 1, 1}};
        for (const auto &S : Spots)
            Check(PowerFor(S.Kind, S.Rate) == S.Want, FString::Printf(TEXT("%s at %.0f draws %.0f MW, want %.0f"), *KindName(S.Kind).ToString(), S.Rate, PowerFor(S.Kind, S.Rate), S.Want));
        AHypermachinesSubsystem *Subsystem = Store(World);
        // The menu shows a new Flux's starting draw: the last rate typed.
        const AFGBuildableFactory *Menu = GetDefault<AFGBuildableFactory>(Load(TEXT("Build_HyperminerFlux")));
        const float MenuWant = PowerFor({true, Tiers}, Subsystem ? Subsystem->FluxRate(nullptr) : FluxDefault);
        Check(Menu && Menu->GetProducingPowerConsumption() == MenuWant,
              FString::Printf(TEXT("build menu Hyperminer Flux: %.0f MW, want %.0f"), Menu ? Menu->GetProducingPowerConsumption() : -1.f, MenuWant));
        for (const FRig &Rig : Rigs)
        {
            AFGBuildableFactory *M = Rig.Machine.Get();
            const FKind *Kind = KindOf(M);
            if (!Kind || !Subsystem)
                continue;
            const float Want = PowerFor(*Kind, Kind->Tier == Tiers ? Subsystem->FluxRate(M) : TierRates[Kind->Tier]);
            const UFGPowerInfoComponent *Info = M->GetPowerInfo();
            Check(M->GetProducingPowerConsumption() == Want,
                  FString::Printf(TEXT("%s draws %.0f MW, want %.0f (grid target %.1f)"), *Rig.Name, M->GetProducingPowerConsumption(), Want, Info ? Info->GetTargetConsumption() : -1.f));
        }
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
            if (auto *M = Cast<AFGBuildableManufacturer>(Switched.Get()); M && SwitchTo && SwitchOre)
            {
                // As the game does first (the window gives them to the player).
                M->GetInputInventory()->Empty(), M->GetOutputInventory()->Empty();
                M->SetRecipe(SwitchTo);
                for (FRig &Rig : Rigs)
                    if (Rig.Machine == Switched)
                        Rig.RefillItem = SwitchOre;
            }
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
                // What the machine window shows (Widget_ManufacturingIOSlot): the rate now and the rate it is set to.
                const TArray<FItemAmount> Products = Cast<AFGBuildableManufacturer>(M) ? UFGRecipe::GetProducts(Cast<AFGBuildableManufacturer>(M)->GetCurrentRecipe()) : TArray<FItemAmount>();
                double Current = 0, Set = 0;
                if (Products.Num())
                {
                    auto *Made = Cast<AFGBuildableManufacturer>(M);
                    Current = 60.0 * Products[0].Amount * Made->GetCurrentProductionBoost() / FMath::Max(Made->GetProductionCycleTime(), 1e-9f);
                    Set = 60.0 * Products[0].Amount * Made->GetPendingPotential() * Made->GetPendingProductionBoost() / FMath::Max(Made->GetDefaultProductionCycleTime(), 1e-12f);
                    FInventoryStack In;
                    Made->GetInputInventory()->GetStackFromIndex(0, In);
                    UE_LOG(LogHypermachines, Display, TEXT("Self-test:   window %.0f / min, set %.0f / min%s, progress %.2f, input %d %s of %d"), Current, Set,
                           FMath::Abs(Set / FMath::Max(Current, 1e-9) - 1) > .01 ? TEXT("  WINDOW MISMATCH") : TEXT(""), Made->GetProductionProgress(), In.NumItems,
                           *GetNameSafe(In.Item.GetItemClass()), Made->GetInputInventory()->GetSlotSize(0, nullptr));
                }
                if (!bDone)
                {
                    // At 1 a minute, a minute's count is off by up to one either way.
                    if (Rig.bCheckRate)
                        Check(FMath::Abs(PerMinute - Rig.Target) <= FMath::Max(Rig.Target * .01, 1.01), FString::Printf(TEXT("%s: %.0f a minute, want %.0f"), *Rig.Name, PerMinute, Rig.Target));
                    if (Products.Num())
                        Check(FMath::Abs(Set / FMath::Max(Current, 1e-9) - 1) <= .01 && FMath::Abs(Current / Rig.Target - 1) <= .01,
                              FString::Printf(TEXT("%s window: %.0f / min, set %.0f"), *Rig.Name, Current, Set));
                }
                Rig.Counted = 0;
            }
            UE_LOG(LogHypermachines, Display, TEXT("Self-test: %lld miner ticks taken over"), MinerSlices.exchange(0));
            if (auto *X = Cast<AFGBuildableResourceExtractor>(DemoMiner.Get()))
                if (auto *M = Cast<AFGBuildableManufacturer>(DemoSmelter.Get()))
                    UE_LOG(LogHypermachines, Display, TEXT("Self-test: demo miner holds %d ore (slot %d), smelter holds %d ore (slot %d)"), AtIndex(X->GetOutputInventory(), 0),
                           X->GetOutputInventory()->GetSlotSize(0, nullptr), AtIndex(M->GetInputInventory(), 0), M->GetInputInventory()->GetSlotSize(0, nullptr));
            if (!bDone)
            {
                bDone = true;
                CheckRefunds();
                CheckPower(World);
                UE_LOG(LogHypermachines, Display, TEXT("SELFTEST done, %d passed, %d failed"), Passes, Failures);
            }
            WindowStart = Now;
        }
        return true;
    }
};

#pragma once
#include "CoreMinimal.h"
#include "FGRecipe.h"
#include "FGRemoteCallObject.h"
#include "FGSaveInterface.h"
#include "FGSchematic.h"
#include "Module/GameInstanceModule.h"
#include "Module/GameWorldModule.h"
#include "Online/PlayerInfoCache.h"
#include "Resources/FGBuildingDescriptor.h"
#include "Subsystem/ModSubsystem.h"
#include "UI/FGInteractWidget.h"
#include "Unlocks/FGUnlockRecipe.h"
#include "Hypermachines.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogHypermachines, Log, All);

/** Build menu entry; one Blueprint child per building (scripts/make-assets.py). Filled in at startup. */
UCLASS(Blueprintable)
class HYPERMACHINES_API UHypermachinesDescriptor : public UFGBuildingDescriptor
{
    GENERATED_BODY()
  public:
    /** Named ours, placed just after the vanilla building it is built on, with its icons. */
    void Setup(UClass *Buildable, UClass *VanillaDescriptor, const FText &Name, const FText &Description, float Order);
};

UCLASS(Blueprintable)
class HYPERMACHINES_API UHypermachinesRecipe : public UFGRecipe
{
    GENERATED_BODY()
  public:
    UHypermachinesRecipe();
    void Setup(TSubclassOf<UFGItemDescriptor> Descriptor, const TArray<FItemAmount> &Cost)
    {
        mProduct = {FItemAmount(Descriptor, 1)};
        mIngredients = Cost;
    }
};

/** A Hyper collector's one recipe: 1 m³ of a fluid a second from nothing, made in that collector's buildings only. Filled in at
 * startup (SetUp); a collector sets it on itself. */
UCLASS(Abstract)
class HYPERMACHINES_API UHypermachinesCollectorRecipe : public UFGRecipe
{
    GENERATED_BODY()
  public:
    UHypermachinesCollectorRecipe() { mManufactoringDuration = 1; }
    // A cycle: the fluid (m³ a package holds, in thousandths) out the pipe, or, from an empty on the belt, a package of it. Whichever
    // has room and empties: the window shows the empty as an ingredient, but a collector runs without one (FBatch::bCollector).
    void Setup(TSubclassOf<UFGItemDescriptor> Product, int32 Amount, TSubclassOf<UFGItemDescriptor> Empty, TSubclassOf<UFGItemDescriptor> Packaged, UClass *ProducedIn)
    {
        if (Product)
            mProduct = {FItemAmount(Product, Amount)};
        if (Product && Empty && Packaged)
        {
            mIngredients = {FItemAmount(Empty, 1)};
            mProduct.Add(FItemAmount(Packaged, 1));
        }
        if (ProducedIn)
            mProducedIn.AddUnique(TSoftClassPtr<UObject>(ProducedIn));
    }
};
UCLASS()
class HYPERMACHINES_API UHypermachinesWaterRecipe : public UHypermachinesCollectorRecipe
{
    GENERATED_BODY()
};
UCLASS()
class HYPERMACHINES_API UHypermachinesNitrogenRecipe : public UHypermachinesCollectorRecipe
{
    GENERATED_BODY()
};

UCLASS()
class HYPERMACHINES_API UHypermachinesUnlock : public UFGUnlockRecipe
{
    GENERATED_BODY()
  public:
    void Add(TSubclassOf<UFGRecipe> Recipe) { mRecipes.AddUnique(Recipe); }
};

/** Hidden marker of a save made with a test build (which granted it to every save). It unlocks nothing; a save that has it is
 * given every research (AHypermachinesSubsystem::Unlock). Kept registered so those saves still resolve it. */
UCLASS()
class HYPERMACHINES_API UHypermachinesSchematic : public UFGSchematic
{
    GENERATED_BODY()
  public:
    UHypermachinesSchematic();
};

/** One MAM research per tier, unlocking that tier of every Hypermachine; Blueprint children are the nodes of
 * ResearchTree_Hypermachines (scripts/make-assets.py). */
UCLASS(Blueprintable)
class HYPERMACHINES_API UHypermachinesResearch : public UFGSchematic
{
    GENERATED_BODY()
  public:
    UHypermachinesResearch();
    void Setup(const FText &Name, const FText &Description, const TArray<FItemAmount> &Cost, UTexture2D *Icon);
};

/** A Flux machine's typed rate. */
USTRUCT()
struct FHypermachinesRate
{
    GENERATED_BODY()
    UPROPERTY(SaveGame)
    TObjectPtr<class AFGBuildableFactory> Machine;
    UPROPERTY(SaveGame)
    float PerMinute = 0.f;
};

/** The last rate a player gave a Flux of one machine (its Machines() asset name): what their new Flux of that machine starts at. With no
 * player it is what one who has given none, or whom the game can't identify, starts at: saves up to 0.2.0 hold the last anyone set. */
USTRUCT()
struct FHypermachinesLastRate
{
    GENERATED_BODY()
    UPROPERTY(SaveGame)
    FName Machine;
    UPROPERTY(SaveGame)
    float PerMinute = 0.f;
    UPROPERTY(SaveGame)
    FPlayerInfoHandle Player;
};

/** Keeps the Flux rates (saved, and sent to clients for the window) and sets every Hypermachine's rate on the game thread. */
UCLASS()
class HYPERMACHINES_API AHypermachinesSubsystem : public AModSubsystem, public IFGSaveInterface
{
    GENERATED_BODY()
  public:
    AHypermachinesSubsystem();
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty> &OutLifetimeProps) const override;
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual bool ShouldSave_Implementation() const override { return true; }
    virtual void PostLoadGame_Implementation(int32 SaveVersion, int32 GameVersion) override;

    /** A Flux machine's rate, or for one not yet seen what it starts at: its own from a blueprint, else its builder's last. */
    float FluxRate(const class AFGBuildableFactory *Machine) const;
    /** The last rate Player gave a Flux of a machine (its Machines() asset name), else the one kept for no player, 0 if none. */
    float LastRate(FName Machine, const FPlayerInfoHandle &Player) const;
    /** Server. */
    void SetFluxRate(class AFGBuildableFactory *Machine, float PerMinute);
    /** Server: Player's new Flux of Machine's kind start at PerMinute from now on. */
    void Remember(const FPlayerInfoHandle &Player, const class AFGBuildableFactory *Machine, float PerMinute);

  private:
    void Unlock();
    FTimerHandle Retry;
    UPROPERTY(SaveGame, Replicated)
    TArray<FHypermachinesRate> Rates;
    /** Per player and machine, the last rate they gave one of its Flux: what a new one starts at. */
    UPROPERTY(SaveGame, Replicated)
    TArray<FHypermachinesLastRate> LastRates;
};

UCLASS()
class HYPERMACHINES_API UHypermachinesGameInstanceModule : public UGameInstanceModule
{
    GENERATED_BODY()
  public:
    UHypermachinesGameInstanceModule();
    virtual void DispatchLifecycleEvent(ELifecyclePhase Phase) override;
};

UCLASS()
class HYPERMACHINES_API UHypermachinesWorldModule : public UGameWorldModule
{
    GENERATED_BODY()
  public:
    UHypermachinesWorldModule();
    virtual void DispatchLifecycleEvent(ELifecyclePhase Phase) override;
};

/** Carries a typed rate to the server. */
UCLASS(NotBlueprintable)
class HYPERMACHINES_API UHypermachinesRemoteCallObject : public UFGRemoteCallObject
{
    GENERATED_BODY()
  public:
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty> &OutLifetimeProps) const override;
    UFUNCTION(Server, Reliable)
    void Server_SetRate(class AFGBuildableFactory *Machine, float PerMinute);

  private:
    UPROPERTY(Replicated)
    bool mForceNetField_UHypermachinesRemoteCallObject = false;
};

/** A Flux machine's rate box, styled as Hyperbelt's Flux window, with a button through to the machine's own window. */
UCLASS()
class HYPERMACHINES_API UHypermachinesRateWidget : public UFGInteractWidget
{
    GENERATED_BODY()
  public:
    UHypermachinesRateWidget(const FObjectInitializer &ObjectInitializer);
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeConstruct() override;
    virtual FReply NativeOnPreviewKeyDown(const FGeometry &Geometry, const FKeyEvent &Key) override;
    virtual FReply NativeOnKeyDown(const FGeometry &Geometry, const FKeyEvent &Key) override;
    virtual void OnEscapePressed_Implementation() override { Close(); }
    virtual void ReleaseSlateResources(bool ReleaseChildren) override;

  private:
    FReply Apply();
    FReply Close();
    FReply MachineMenu();
    TSharedPtr<class SBox> ContentRoot;
    TSharedPtr<class SEditableTextBox> Field;
    bool bClosing = false;
};

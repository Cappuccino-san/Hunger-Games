#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Data/CornucopiaDataRows.h"
#include "InventoryComponent.generated.h"

class ACornucopiaProjectile;
class ALootPickupActor;
class ATributeCharacter;
class UDataTable;

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FInventoryItemSlot
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Inventory")
	FName ItemId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Inventory")
	int32 Quantity = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Inventory")
	FItemDataRow ItemRow;

	float GetTotalWeightKg() const { return ItemRow.WeightKg * static_cast<float>(FMath::Max(0, Quantity)); }
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FFocusedInteractTarget
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Inventory")
	bool bValid = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Inventory")
	bool bIsProjectileRecovery = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Inventory")
	TWeakObjectPtr<ALootPickupActor> LootActor;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Inventory")
	TWeakObjectPtr<ACornucopiaProjectile> ProjectileActor;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Inventory")
	FName ItemId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Inventory")
	FString DisplayName;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Inventory")
	int32 Quantity = 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Inventory")
	float TotalWeightKg = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Inventory")
	float DistanceCm = 0.0f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnInventoryEncumbranceChanged, float, CurrentWeightKg, float,
                                             MaxWeightKg);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnInventoryChanged);

/**
 * Weight-based Tribute Inventory & Quick-Slot Component (§1.1 / §2.2 / [M2.04]):
 *  - Authoritative item catalog backed by /Game/Cornucopia/Data/DT_Items with Data/Tables/DT_Items.csv & C++ fallback.
 *  - Sums carried weights (kg) and syncs directly into UTributeAttributeSet::Encumbrance & MaxEncumbrance
 *    (30 kg base + 8 kg when carrying GEAR_TacticalPack), driving the §2.1/-15% (>75%) & -35%/no-sprint (100%) curve.
 *  - Manages 5 quick-slots (keys 1-5) for weapons, consumables, medical items, and snare traps.
 *  - Handles world ALootPickupActor collection via ConsumePickup() and physical ground-snapped dropping.
 */
UCLASS(ClassGroup = (Cornucopia), meta = (BlueprintSpawnableComponent))
class CORNUCOPIA_API UInventoryComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	static constexpr float BaseMaxEncumbranceKg = 30.0f;
	static constexpr float TacticalPackBonusKg = 8.0f;
	static constexpr float PickupOverflowAllowanceKg = 2.5f;
	static constexpr float DefaultInteractRadiusCm = 260.0f;
	static constexpr int32 NumQuickSlots = 5;
	static constexpr int32 BackpackBonusQuickSlots = 4;
	static constexpr int32 MaxQuickSlots = NumQuickSlots + BackpackBonusQuickSlots;

	UInventoryComponent();

	virtual void BeginPlay() override;

	/** Resolves any DT_Items row by canonical RowName or friendly alias (with DataTable / CSV / C++ fallback). */
	static bool ResolveItemRow(FName QueryItemId, FName& OutCanonicalId, FItemDataRow& OutRow);

	/** Loads all 21 DT_Items rows keyed by canonical ItemId. */
	static void LoadAllItemRows(TMap<FName, FItemDataRow>& OutItems);

	/** Returns true if an item category belongs on the 1-5 quick-slot toolbar (Weapon/Consumable/Medical/Trap). */
	static bool IsQuickSlotEligibleCategory(FName Category);

	/** Returns true if an item can be activated by UGA_ConsumeItem (Consumable/Medical/MAT_MedicinalHerb). */
	static bool IsConsumableItem(FName ItemId, const FItemDataRow& Row);

	/** Adds Quantity of ItemId respecting stack caps & weight limits; syncs Encumbrance to UTributeAttributeSet. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Inventory")
	bool AddItem(FName ItemId, int32 Quantity, int32& OutAddedQuantity, bool bAutoAssignQuickSlot = true,
	             bool bAutoEquipIfUnarmed = false, bool bIgnoreWeightLimit = false);

	/** Convenience overload for Blueprint / console callers. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Inventory")
	bool AddItemSimple(FName ItemId, int32 Quantity = 1, bool bAutoEquipIfUnarmed = false);

	/** Removes up to Quantity of ItemId; returns true only if the full requested Quantity was present and removed. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Inventory")
	bool RemoveItem(FName ItemId, int32 Quantity = 1);

	/** Picks up an ALootPickupActor in the world via ConsumePickup(), adding it into inventory & syncing weight. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Inventory")
	bool PickupWorldLoot(ALootPickupActor* LootActor);

	/** Drops Quantity of ItemId as a ground-snapped ALootPickupActor in front of the tribute. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Inventory")
	bool DropItem(FName ItemId, int32 Quantity = 1);

	/** Drops the currently equipped weapon or, if unarmed, the active/first occupied quick-slot item. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Inventory")
	bool DropActiveItem();

	/** Spawns up to MaxDroppedActors ground-snapped ALootPickupActor aftermath drops at DeathLocation on death. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Inventory")
	int32 SpawnAftermathLootPack(const FVector& DeathLocation, int32 MaxDroppedActors = 3);

	/**
	 * Extracts up to MaxDroppedActors prioritized aftermath drops and clears carried inventory (idempotent).
	 * Used by UAISignificanceSubsystem to rate-limit Tier-2 offscreen aftermath spawns to <= 1 actor/frame.
	 */
	bool ExtractAftermathLootDrops(int32 MaxDroppedActors, TArray<FInventoryItemSlot>& OutDrops);

	/** Spawns a single ground-snapped aftermath ALootPickupActor for DropIndex of TotalDrops around DeathLocation. */
	static ALootPickupActor* SpawnSingleAftermathLootDrop(UWorld* World, const FVector& DeathLocation,
	                                                      const FInventoryItemSlot& Slot, int32 DropIndex,
	                                                      int32 TotalDrops, const AActor* IgnoredActor = nullptr);

	/** Marks aftermath loot count after deferred rate-limited spawning. */
	void SetLastAftermathDroppedCount(int32 InCount) { LastAftermathDroppedCount = InCount; }

	/** Queries the nearest interactable ALootPickupActor or recoverable ACornucopiaProjectile within range. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Inventory")
	FFocusedInteractTarget FindBestInteractTarget(float SearchRadiusCm = 260.0f) const;

	// --- Quick-Slot Management (Indices 0..4 => Keys 1..5) ---
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Inventory")
	bool AssignItemToQuickSlot(FName ItemId, int32 PreferredSlotIndex = -1);

	/** Activates quick-slot 0..4 (Weapon -> equip, Consumable/Medical -> GA_ConsumeItem, Trap -> deploy). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Inventory")
	bool ActivateQuickSlot(int32 SlotIndex);

	/** Cycles through weapons currently owned in inventory; returns false if no weapons are carried. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Inventory")
	bool CycleOwnedWeapons(int32 Delta = 1);

	/** Keeps ActiveQuickSlotIndex synchronized when a weapon is equipped externally or via debug command. */
	void SyncActiveQuickSlotFromEquippedWeapon(FName WeaponId);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Inventory")
	FName GetQuickSlotItemId(int32 SlotIndex) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Inventory")
	int32 GetQuickSlotQuantity(int32 SlotIndex) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Inventory")
	bool GetQuickSlotData(int32 SlotIndex, FInventoryItemSlot& OutSlot) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Inventory")
	int32 GetActiveQuickSlotIndex() const { return ActiveQuickSlotIndex; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Inventory")
	bool HasTacticalPack() const { return bHasTacticalPackEquipped; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Inventory")
	int32 GetActiveQuickSlotCapacity() const { return bHasTacticalPackEquipped ? MaxQuickSlots : NumQuickSlots; }

	// --- Queries & Weight / Encumbrance ---
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Inventory")
	int32 GetItemCount(FName ItemId) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Inventory")
	bool HasItem(FName ItemId, int32 MinQuantity = 1) const { return GetItemCount(ItemId) >= MinQuantity; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Inventory")
	const TArray<FInventoryItemSlot>& GetAllItems() const { return Items; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Inventory")
	float GetCurrentWeightKg() const { return CurrentWeightKg; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Inventory")
	float GetMaxWeightKg() const { return MaxWeightKg; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Inventory")
	float GetEncumbranceRatio() const
	{
		return (MaxWeightKg > KINDA_SMALL_NUMBER) ? FMath::Clamp(CurrentWeightKg / MaxWeightKg, 0.0f, 1.0f) : 0.0f;
	}

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Inventory")
	bool IsEncumbered() const { return GetEncumbranceRatio() > 0.75f; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Inventory")
	bool IsOverloaded() const { return GetEncumbranceRatio() >= 1.0f; }

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Inventory")
	void RecalculateAndSyncEncumbrance();

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Debug")
	FString FormatInventorySummary() const;

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|Inventory")
	FOnInventoryChanged OnInventoryChanged;

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|Inventory")
	FOnInventoryEncumbranceChanged OnEncumbranceChanged;

private:
	ATributeCharacter* GetOwnerTribute() const;
	FInventoryItemSlot* FindSlotMutable(FName CanonicalId);
	const FInventoryItemSlot* FindSlotConst(FName CanonicalId) const;
	void CleanupEmptyQuickSlots();
	void SortQuickSlotsByPriority();
	bool SpawnDroppedLootActor(FName CanonicalId, const FItemDataRow& Row, int32 Quantity) const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Inventory",
	          meta = (AllowPrivateAccess = "true"))
	TArray<FInventoryItemSlot> Items;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Inventory",
	          meta = (AllowPrivateAccess = "true"))
	TArray<FName> QuickSlots;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Inventory",
	          meta = (AllowPrivateAccess = "true"))
	int32 ActiveQuickSlotIndex = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Inventory",
	          meta = (AllowPrivateAccess = "true"))
	float CurrentWeightKg = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Inventory",
	          meta = (AllowPrivateAccess = "true"))
	float MaxWeightKg = BaseMaxEncumbranceKg;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Inventory",
	          meta = (AllowPrivateAccess = "true"))
	bool bHasTacticalPackEquipped = false;

	bool bAftermathLootDropped = false;
	int32 LastAftermathDroppedCount = 0;
};

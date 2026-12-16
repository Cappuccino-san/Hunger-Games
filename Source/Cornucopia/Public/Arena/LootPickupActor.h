#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Data/CornucopiaDataRows.h"
#include "LootPickupActor.generated.h"

class UBoxComponent;
class UDynamicMeshComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class ALootPickupActor;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnLootPickupConsumed, ALootPickupActor*, PickupActor, AActor*,
                                             CollectorActor);

/**
 * Lightweight world loot pickup actor spawned by ACornucopiaGenerator.
 * Carries authoritative DT_Items ItemID, tier, quantity, weight, and collision bounds
 * so [M2.04] UInventoryComponent and [M3.02] AI perception/reservation can bind directly.
 */
UCLASS()
class CORNUCOPIA_API ALootPickupActor : public AActor
{
	GENERATED_BODY()

public:
	ALootPickupActor();

	/** Initializes item metadata, collision half-extents, and procedural silhouette mesh from DT_Items. */
	void InitializeFromItemRow(FName InItemID, const FItemDataRow& InItemRow, int32 InQuantity, int32 InLootSlotIndex,
	                           const FVector& InHalfExtentCm, float InGroundSnapGapCm,
	                           UMaterialInterface* InVisualMaterial = nullptr);

	/** Marks this pickup as collected, disables interaction bounds, and notifies listeners ([M2.04] hook). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Loot")
	bool ConsumePickup(AActor* CollectorActor);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Loot")
	FName GetItemID() const { return ItemID; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Loot")
	const FString& GetDisplayName() const { return DisplayName; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Loot")
	FName GetCategory() const { return Category; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Loot")
	FName GetWeaponArchetype() const { return WeaponArchetype; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Loot")
	FName GetLootTier() const { return LootTier; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Loot")
	int32 GetQuantity() const { return Quantity; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Loot")
	float GetUnitWeightKg() const { return UnitWeightKg; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Loot")
	float GetTotalWeightKg() const { return UnitWeightKg * static_cast<float>(FMath::Max(0, Quantity)); }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Loot")
	int32 GetLootSlotIndex() const { return LootSlotIndex; }

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Loot")
	void SetDroppedByTributeId(int32 InTributeId) { DroppedByTributeId = InTributeId; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Loot")
	int32 GetDroppedByTributeId() const { return DroppedByTributeId; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Loot")
	bool IsConsumed() const { return bIsConsumed; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Loot")
	FVector GetItemHalfExtentCm() const { return ItemHalfExtentCm; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Loot")
	float GetGroundSnapGapCm() const { return GroundSnapGapCm; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Loot")
	UBoxComponent* GetPickupBounds() const { return PickupBounds; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Loot")
	UDynamicMeshComponent* GetVisualMeshComponent() const { return VisualMeshComponent; }

	/** True when a cooked /Game/Cornucopia/Weapons/SM_* mesh is displayed instead of the procedural silhouette. */
	bool IsUsingCookedMesh() const;

	/** Computes deterministic bounding half-extents (cm) for a DT_Items row prior to ground-snap validation. */
	static FVector ComputeHalfExtentForItem(const FItemDataRow& ItemRow);

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|Loot")
	FOnLootPickupConsumed OnLootConsumed;

private:
	void BuildProceduralItemVisual(UMaterialInterface* InVisualMaterial);
	/** Loads /Game/Cornucopia/Weapons/SM_<ItemID>; returns false (procedural fallback) when not staged. */
	bool TryApplyCookedItemVisual();
	void ApplyLootMaterials(UMaterialInterface* InVisualMaterial);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UBoxComponent> PickupBounds;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UDynamicMeshComponent> VisualMeshComponent;

	/** Cooked Blender weapon/ammo/trap mesh; preferred over VisualMeshComponent when staged. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UStaticMeshComponent> CookedMeshComponent;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> ProceduralMaterials;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot", meta = (AllowPrivateAccess = "true"))
	FName ItemID = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot", meta = (AllowPrivateAccess = "true"))
	FString DisplayName;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot", meta = (AllowPrivateAccess = "true"))
	FName Category = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot", meta = (AllowPrivateAccess = "true"))
	FName WeaponArchetype = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot", meta = (AllowPrivateAccess = "true"))
	FName LootTier = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot", meta = (AllowPrivateAccess = "true"))
	int32 Quantity = 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot", meta = (AllowPrivateAccess = "true"))
	float UnitWeightKg = 0.5f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot", meta = (AllowPrivateAccess = "true"))
	int32 LootSlotIndex = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot", meta = (AllowPrivateAccess = "true"))
	int32 DroppedByTributeId = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot", meta = (AllowPrivateAccess = "true"))
	FVector ItemHalfExtentCm = FVector(16.0f, 16.0f, 10.0f);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot", meta = (AllowPrivateAccess = "true"))
	float GroundSnapGapCm = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot", meta = (AllowPrivateAccess = "true"))
	bool bIsConsumed = false;
};

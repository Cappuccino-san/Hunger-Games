#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "GameplayTagContainer.h"
#include "Core/CornucopiaTypes.h"
#include "CornucopiaDataRows.generated.h"

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FItemDataRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Category;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName WeaponArchetype;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName LootTier;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float WeightKg = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BaseDamage = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float PoiseDamage = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BleedApplyRate = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float StaminaCost = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RangeMeters = 2.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bThrowable = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bRecoverable = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RestoreHealth = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RestoreHydration = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RestoreNutrition = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ToxicityDelta = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 MaxStack = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SpawnWeight = 1.0f;
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FCraftRecipeRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName OutputItemId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 OutputQuantity = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Ingredient1Id;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Ingredient1Count = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Ingredient2Id;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Ingredient2Count = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CraftDurationSeconds = 3.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bRequiresFireSource = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float NoiseRadiusMeters = 8.0f;
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FTributeTokenRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FGameplayTag TokenTag;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName TargetAttribute;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName ModifierOp;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ModifierMagnitude = 0.10f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName CharmSocketName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Description;
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FArenaBiomeRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EBiomeArchetype BiomeType = EBiomeArchetype::DensePineForest;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 VertexColorChannel = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ElevationMinMeters = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ElevationMaxMeters = 45.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float NoiseFrequency = 0.004f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float AmbientTempC = 18.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float HydrationDrainMult = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float TreeDensityPer100m2 = 1.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RockDensityPer100m2 = 0.8f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float StandardToxicWaterChance = 0.15f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float QuarterQuellToxicWaterChance = 0.75f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float QuarterQuellVenomHazardChance = 0.35f;
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FCornucopiaArchetypeRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) ECornucopiaArchetype Archetype = ECornucopiaArchetype::ClassicHorn;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ClearingRadiusStandardM = 65.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ClearingRadiusQuellM = 90.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float StructureFootprintM = 22.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 BaseCoverModules = 14;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 CenterLootSlotsStandard = 10;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 MidLootSlotsStandard = 16;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 OuterLootSlotsStandard = 16;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SightlineOcclusionScore = 0.45f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SelectionWeight = 1.0f;
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FZonePhaseRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) EMatchMode MatchMode = EMatchMode::Standard24;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 PhaseIndex = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float StartTimeSeconds = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float EndTimeSeconds = 60.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float StartRadiusMeters = 512.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float EndRadiusMeters = 512.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float EdgeDamagePerSecond = 0.0f;
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FGamemakerEventRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName EventType;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float StandardWeight = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float QuarterQuellWeight = 1.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MinMatchTimeSeconds = 120.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DurationSeconds = 60.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float EffectRadiusMeters = 65.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DamagePerSecond = 12.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CooldownSeconds = 150.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bTargetsCluster = true;
};

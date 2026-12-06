#pragma once

#include "CoreMinimal.h"
#include "CornucopiaTypes.generated.h"

UENUM(BlueprintType)
enum class EMatchMode : uint8
{
	Standard24 UMETA(DisplayName = "Standard (24 Tributes)"),
	QuarterQuell48 UMETA(DisplayName = "50th Quarter Quell (48 Tributes)")
};

UENUM(BlueprintType)
enum class ERenderTierPreset : uint8
{
	Tier_A_SoftwareLumen UMETA(DisplayName = "Tier A - Software Lumen + VSM + TSR"),
	Tier_B_NonRT UMETA(DisplayName = "Tier B - Non-RT SSGI + CSM + TSR")
};

UENUM(BlueprintType)
enum class ECornucopiaRNGChannel : uint8
{
	Terrain,
	Biomes,
	Cornucopia,
	Loot,
	Podiums,
	Tokens,
	AI,
	Gamemaker
};

UENUM(BlueprintType)
enum class EBiomeArchetype : uint8
{
	DensePineForest,
	RiverGorge,
	RockyHighlandRuins,
	ScorchedBasin,
	MistyMarsh
};

UENUM(BlueprintType)
enum class ECornucopiaArchetype : uint8
{
	ClassicHorn,
	RuinedAmphitheater,
	SunkenVault,
	MonolithicRing,
	SplitBridgeClearing
};

UENUM(BlueprintType)
enum class EAISignificanceTier : uint8
{
	Tier0_Full60Hz,
	Tier1_Throttled10Hz,
	Tier2_AbstractedOffscreen
};

UENUM(BlueprintType)
enum class ECornucopiaWeaponArchetype : uint8
{
	Unarmed UMETA(DisplayName = "Unarmed"),
	CombatKnife UMETA(DisplayName = "Combat Knife"),
	Spear UMETA(DisplayName = "Spear"),
	Hatchet UMETA(DisplayName = "Hatchet / Machete"),
	RecurveBow UMETA(DisplayName = "Recurve Bow"),
	ImprovisedSling UMETA(DisplayName = "Improvised Sling")
};

UENUM(BlueprintType)
enum class EMeleeSwingDirection : uint8
{
	LeftToRight UMETA(DisplayName = "Left-to-Right Slash"),
	RightToLeft UMETA(DisplayName = "Right-to-Left Slash"),
	Overhead UMETA(DisplayName = "Overhead Cleave"),
	Thrust UMETA(DisplayName = "Forward Thrust")
};

UENUM(BlueprintType)
enum class EMeleeAttackPhase : uint8
{
	None UMETA(DisplayName = "None"),
	Startup UMETA(DisplayName = "Startup / Windup"),
	Active UMETA(DisplayName = "Active Sweep"),
	Recovery UMETA(DisplayName = "Recovery / Follow-Through")
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FMatchConfiguration
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Match")
	int32 MatchSeed = 1001;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Match")
	EMatchMode MatchMode = EMatchMode::Standard24;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Match")
	FName PlayerTokenRowName = FName(TEXT("TOK_MockingjayPin"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Match")
	ERenderTierPreset RenderTier = ERenderTierPreset::Tier_A_SoftwareLumen;

	int32 GetTotalTributeCount() const { return MatchMode == EMatchMode::QuarterQuell48 ? 48 : 24; }

	float GetLootScaleMultiplier() const { return MatchMode == EMatchMode::QuarterQuell48 ? 1.8f : 1.0f; }

	float GetPodiumInnerRadiusMeters() const { return MatchMode == EMatchMode::QuarterQuell48 ? 68.0f : 45.0f; }

	float GetPodiumOuterRadiusMeters() const { return MatchMode == EMatchMode::QuarterQuell48 ? 75.0f : 45.0f; }

	float GetGamemakerStallThresholdSeconds() const { return MatchMode == EMatchMode::QuarterQuell48 ? 60.0f : 90.0f; }
};

#pragma once

#include "CoreMinimal.h"
#include "CornucopiaTypes.generated.h"

UENUM(BlueprintType)
enum class EMatchMode : uint8
{
	Standard24 UMETA(DisplayName = "Standard (24 Tributes)"),
	QuarterQuell48 UMETA(DisplayName = "50th Quarter Quell (48 Tributes)"),
	ShowcaseTest UMETA(DisplayName = "Test Showcase (24 Locked Tributes)")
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

UENUM(BlueprintType)
enum class ECornucopiaAnimWeaponGroup : uint8
{
	Unarmed UMETA(DisplayName = "Unarmed"),
	LightMelee UMETA(DisplayName = "Light Melee (Knife / Arena Sword / Sickle)"),
	HeavyMelee UMETA(DisplayName = "Heavy Melee (Machete / Hatchet / Battle Axe / Spiked Mace)"),
	Polearm UMETA(DisplayName = "Polearm (Spear / Trident)"),
	ThrownKnife UMETA(DisplayName = "Thrown Knife"),
	RecurveBow UMETA(DisplayName = "Recurve Bow"),
	Blowgun UMETA(DisplayName = "Blowgun"),
	Slingshot UMETA(DisplayName = "Slingshot"),
	Sling UMETA(DisplayName = "Improvised Sling"),
	SnareTrap UMETA(DisplayName = "Wire Snare Trap")
};

UENUM(BlueprintType)
enum class EMeleeAnimStyle : uint8
{
	Unarmed UMETA(DisplayName = "Unarmed Strike"),
	LightSlash UMETA(DisplayName = "Light Slash"),
	HeavyChop UMETA(DisplayName = "Heavy Chop / Crush"),
	PolearmThrust UMETA(DisplayName = "Polearm Thrust")
};

UENUM(BlueprintType)
enum class ERangedAnimState : uint8
{
	Idle UMETA(DisplayName = "Idle"),
	DrawOrRaise UMETA(DisplayName = "Draw or Raise"),
	HoldOrAim UMETA(DisplayName = "Hold or Aim"),
	ReleaseSnap UMETA(DisplayName = "Release Snap"),
	Recover UMETA(DisplayName = "Recover")
};

UENUM(BlueprintType)
enum class ETributeBodyVariant : uint8
{
	Male_A UMETA(DisplayName = "Male A"),
	Female_A UMETA(DisplayName = "Female A"),
	Male_B UMETA(DisplayName = "Male B"),
	Female_B UMETA(DisplayName = "Female B")
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FTributeRosterIdentity
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Roster")
	int32 TributeId = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Roster")
	int32 DistrictNumber = 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Roster")
	ETributeBodyVariant BodyVariant = ETributeBodyVariant::Male_A;
};

namespace CornucopiaRoster
{
inline constexpr int32 NumDistricts = 12;

/**
 * Deterministic District 1..12 assignment:
 *  - Standard24 (0..23): 2 tributes per District 1..12 (1 Male + 1 Female per district).
 *  - QuarterQuell48 (0..47): 4 tributes per District 1..12 (2 Males + 2 Females per district).
 */
inline int32 ResolveDistrictNumber(int32 TributeId)
{
	const int32 SafeId = FMath::Max(0, TributeId);
	const int32 InWave = SafeId % (NumDistricts * 2);
	return (InWave / 2) + 1;
}

/**
 * Deterministic Gender/BodyVariant assignment:
 *  - Even slots in each district pair = Male, odd slots = Female.
 *  - Standard24 yields exact 1M + 1F per district and 6 each of Male_A, Female_A, Male_B, Female_B.
 *  - QuarterQuell48 yields exact 2M + 2F per district with all 4 variants represented in every district.
 */
inline ETributeBodyVariant ResolveBodyVariant(int32 TributeId)
{
	const int32 SafeId = FMath::Max(0, TributeId);
	const int32 Wave = (SafeId / (NumDistricts * 2)) % 2;
	const int32 InWave = SafeId % (NumDistricts * 2);
	const int32 DistrictZeroBased = InWave / 2;
	const bool bIsFemale = (InWave % 2) == 1;
	const bool bUseVariantB = ((DistrictZeroBased + Wave) % 2) == 1;

	if (bIsFemale)
	{
		return bUseVariantB ? ETributeBodyVariant::Female_B : ETributeBodyVariant::Female_A;
	}
	return bUseVariantB ? ETributeBodyVariant::Male_B : ETributeBodyVariant::Male_A;
}

inline bool IsFemaleVariant(ETributeBodyVariant Variant)
{
	return Variant == ETributeBodyVariant::Female_A || Variant == ETributeBodyVariant::Female_B;
}

inline const TCHAR* BodyVariantToString(ETributeBodyVariant Variant)
{
	switch (Variant)
	{
	case ETributeBodyVariant::Female_A:
		return TEXT("Female_A");
	case ETributeBodyVariant::Male_B:
		return TEXT("Male_B");
	case ETributeBodyVariant::Female_B:
		return TEXT("Female_B");
	case ETributeBodyVariant::Male_A:
	default:
		return TEXT("Male_A");
	}
}

inline FString FormatDistrictLabel(int32 DistrictNumber)
{
	return FString::Printf(TEXT("DISTRICT %02d"), FMath::Clamp(DistrictNumber, 1, NumDistricts));
}

inline FString FormatDistrictShort(int32 DistrictNumber)
{
	return FString::Printf(TEXT("D%02d"), FMath::Clamp(DistrictNumber, 1, NumDistricts));
}

inline FTributeRosterIdentity BuildIdentityForTribute(int32 TributeId)
{
	FTributeRosterIdentity Identity;
	Identity.TributeId = TributeId;
	Identity.DistrictNumber = ResolveDistrictNumber(TributeId);
	Identity.BodyVariant = ResolveBodyVariant(TributeId);
	return Identity;
}
} // namespace CornucopiaRoster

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

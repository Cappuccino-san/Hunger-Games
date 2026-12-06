#pragma once

#include "CoreMinimal.h"
#include "EnvironmentQuery/EnvQueryGenerator.h"
#include "EnvironmentQuery/EnvQueryTest.h"
#include "CornucopiaEQS.generated.h"

class ACornucopiaGenerator;
class ALootPickupActor;
class ATributeCharacter;

/**
 * Deterministic C++ EQS evaluation helpers shared by both UE EQS assets (UEnvQueryGenerator_* / UEnvQueryTest_*)
 * and C++ Behavior Tree tasks for zero-latency, deterministic Tier-0 / Tier-1 tactical evaluation.
 */
struct CORNUCOPIA_API FCornucopiaEQSEvaluator
{
	/** Scores a world location against active safe zone radius and UArenaWaypointGraph connectivity [0..1]. */
	static float EvaluateZoneSafetyScore(const UWorld* World, const FVector& CandidateLocation, float SafeZoneRadiusCm);

	/** Scores an ALootPickupActor for Tribute factoring reservation cap (< 2), weapon/survival need, and distance. */
	static float EvaluateLootCandidateScore(const ATributeCharacter* Tribute, const ALootPickupActor* Pickup,
	                                        const ACornucopiaGenerator* CornucopiaGen, float RiskTolerance);

	/** Finds the best unreserved world ALootPickupActor within SearchRadiusCm. */
	static ALootPickupActor* FindBestLootInRadius(const ATributeCharacter* Tribute, float SearchRadiusCm,
	                                              float RiskTolerance, const ACornucopiaGenerator* CornucopiaGen);

	/** Finds the best cover or flee vector away from ThreatLocation while staying inside SafeZoneRadiusCm. */
	static FVector FindBestCoverOrFleeLocation(const ATributeCharacter* Tribute, const FVector& ThreatLocation,
	                                           float SafeZoneRadiusCm, FRandomStream& BotRng);

	/** Finds a lateral tactical flank position around ThreatLocation for melee/ranged combat maneuvering. */
	static FVector FindBestFlankLocation(const ATributeCharacter* Tribute, const FVector& ThreatLocation,
	                                     float DesiredRangeCm, float SafeZoneRadiusCm, FRandomStream& BotRng);

	/** Finds the nearest shallow water bank (or safe interior waypoint) for seeking water & boiling. */
	static bool FindNearestWaterBankLocation(const UWorld* World, const FVector& OriginLocation, float SafeZoneRadiusCm,
	                                         FVector& OutWaterLocation);

	/** Picks a safe, BFS-connected patrol or inward convergence point inside SafeZoneRadiusCm. */
	static FVector FindSafeZoneConvergenceLocation(const UWorld* World, const FVector& OriginLocation,
	                                               float SafeZoneRadiusCm, FRandomStream& BotRng,
	                                               bool bPreferOuterPerimeter = false);
};

/**
 * EQS Generator (§1.1 / [M3.02]): generates unconsumed world ALootPickupActor items within SearchRadiusCm
 * that have not exceeded ACornucopiaGenerator::MaxReservationsPerItem (2).
 */
UCLASS(meta = (DisplayName = "Cornucopia: Loot In Radius"))
class CORNUCOPIA_API UEnvQueryGenerator_LootInRadius : public UEnvQueryGenerator
{
	GENERATED_BODY()

public:
	UEnvQueryGenerator_LootInRadius();

	virtual void GenerateItems(FEnvQueryInstance& QueryInstance) const override;
	virtual FText GetDescriptionTitle() const override;
	virtual FText GetDescriptionDetails() const override;

	UPROPERTY(EditDefaultsOnly, Category = "Generator")
	float SearchRadiusCm = 5500.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Generator")
	bool bRespectReservationLedger = true;
};

/**
 * EQS Generator ([M3.02]): generates radial tactical ring points around the querier for cover, flank, flee, and
 * safe-zone movement queries, snapped cleanly onto cooked arena terrain.
 */
UCLASS(meta = (DisplayName = "Cornucopia: Tactical Ring Points"))
class CORNUCOPIA_API UEnvQueryGenerator_TacticalRing : public UEnvQueryGenerator
{
	GENERATED_BODY()

public:
	UEnvQueryGenerator_TacticalRing();

	virtual void GenerateItems(FEnvQueryInstance& QueryInstance) const override;
	virtual FText GetDescriptionTitle() const override;
	virtual FText GetDescriptionDetails() const override;

	UPROPERTY(EditDefaultsOnly, Category = "Generator")
	float InnerRadiusCm = 900.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Generator")
	float OuterRadiusCm = 3200.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Generator")
	int32 NumRingSamples = 12;

	UPROPERTY(EditDefaultsOnly, Category = "Generator")
	int32 NumRadialRings = 2;
};

/**
 * EQS Test (§1.1 / [M3.02]): scores and filters candidate locations against the active safe zone radius and
 * UArenaWaypointGraph::IsConnectedToCenter() walkability.
 */
UCLASS(meta = (DisplayName = "Cornucopia: Zone Safety"))
class CORNUCOPIA_API UEnvQueryTest_ZoneSafety : public UEnvQueryTest
{
	GENERATED_BODY()

public:
	UEnvQueryTest_ZoneSafety();

	virtual void RunTest(FEnvQueryInstance& QueryInstance) const override;
	virtual FText GetDescriptionTitle() const override;
	virtual FText GetDescriptionDetails() const override;

	UPROPERTY(EditDefaultsOnly, Category = "ZoneSafety")
	float SafeMarginFraction = 0.92f;
};

/**
 * EQS Test ([M3.02]): scores ALootPickupActor items by reservation ledger availability (< 2), weapon/medical need,
 * and distance.
 */
UCLASS(meta = (DisplayName = "Cornucopia: Loot Reservation Value"))
class CORNUCOPIA_API UEnvQueryTest_LootReservationValue : public UEnvQueryTest
{
	GENERATED_BODY()

public:
	UEnvQueryTest_LootReservationValue();

	virtual void RunTest(FEnvQueryInstance& QueryInstance) const override;
	virtual FText GetDescriptionTitle() const override;
	virtual FText GetDescriptionDetails() const override;
};

/**
 * EQS Test ([M3.02]): scores cover / flee / flank positions by separation from current perceived threat and
 * ECC_WorldStatic line-of-sight occlusion.
 */
UCLASS(meta = (DisplayName = "Cornucopia: Threat Exposure & Cover"))
class CORNUCOPIA_API UEnvQueryTest_ThreatExposure : public UEnvQueryTest
{
	GENERATED_BODY()

public:
	UEnvQueryTest_ThreatExposure();

	virtual void RunTest(FEnvQueryInstance& QueryInstance) const override;
	virtual FText GetDescriptionTitle() const override;
	virtual FText GetDescriptionDetails() const override;

	UPROPERTY(EditDefaultsOnly, Category = "ThreatExposure")
	bool bPreferCoverOcclusion = true;

	UPROPERTY(EditDefaultsOnly, Category = "ThreatExposure")
	float IdealDistanceFromThreatCm = 2400.0f;
};

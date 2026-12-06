#include "AI/EQS/CornucopiaEQS.h"
#include "AI/TributeAIController.h"
#include "Arena/ArenaGeneratorSubsystem.h"
#include "Arena/ArenaHazardZoneActor.h"
#include "Arena/ArenaWaypointGraph.h"
#include "Arena/CornucopiaGenerator.h"
#include "Arena/LootPickupActor.h"
#include "Character/InventoryComponent.h"
#include "Character/TributeCharacter.h"
#include "Core/CornucopiaGameState.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "EnvironmentQuery/Items/EnvQueryItemType_Actor.h"
#include "EnvironmentQuery/Items/EnvQueryItemType_Point.h"
#include "EnvironmentQuery/Items/EnvQueryItemType_VectorBase.h"
#include "GAS/TributeAttributeSet.h"

namespace
{
float ResolveWorldSafeZoneRadiusCm(const UWorld* World)
{
	if (!World)
	{
		return 42000.0f;
	}
	if (const AArenaHazardZoneActor* Zone = AArenaHazardZoneActor::FindActiveHazardZone(World))
	{
		return Zone->GetCurrentSafeRadiusCm();
	}
	if (const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
	{
		const bool bQuarterQuell = (GS->GetMatchMode() == EMatchMode::QuarterQuell48);
		switch (GS->GetActiveZonePhaseIndex())
		{
		case 0:
			return 46000.0f;
		case 1:
			return bQuarterQuell ? 38000.0f : 42000.0f;
		case 2:
			return bQuarterQuell ? 23000.0f : 28000.0f;
		case 3:
			return bQuarterQuell ? 12000.0f : 15000.0f;
		case 4:
			return bQuarterQuell ? 4500.0f : 5500.0f;
		default:
			return 2500.0f;
		}
	}
	return 42000.0f;
}

FVector ResolveWorldSafeZoneCenter(const UWorld* World)
{
	if (const AArenaHazardZoneActor* Zone = AArenaHazardZoneActor::FindActiveHazardZone(World))
	{
		return Zone->GetCurrentSafeCenter();
	}
	return FVector::ZeroVector;
}

float SampleTerrainOrFallbackZ(const UWorld* World, float WorldX, float WorldY, float FallbackZ)
{
	if (World)
	{
		if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
		{
			if (!ArenaGen->GetTerrainChunks().IsEmpty())
			{
				return ArenaGen->SampleHeightAtWorldXY(WorldX, WorldY);
			}
		}
	}
	return FallbackZ;
}

ACornucopiaGenerator* FindWorldCornucopiaGenerator(const UWorld* World)
{
	if (!World)
	{
		return nullptr;
	}
	for (TActorIterator<ACornucopiaGenerator> It(const_cast<UWorld*>(World)); It; ++It)
	{
		if (IsValid(*It))
		{
			return *It;
		}
	}
	return nullptr;
}
} // namespace

// ============================================================================
// FCornucopiaEQSEvaluator
// ============================================================================

float FCornucopiaEQSEvaluator::EvaluateZoneSafetyScore(const UWorld* World, const FVector& CandidateLocation,
                                                       float SafeZoneRadiusCm)
{
	const float EffectiveRadius = FMath::Max(1500.0f, SafeZoneRadiusCm);
	const FVector SafeCenter = ResolveWorldSafeZoneCenter(World);
	const float DistFromCenter = static_cast<float>(FVector::Dist2D(CandidateLocation, SafeCenter));

	// Strongly penalize locations outside the active safe zone
	if (DistFromCenter > EffectiveRadius)
	{
		const float Overshoot = (DistFromCenter - EffectiveRadius) / EffectiveRadius;
		return FMath::Clamp(0.10f - Overshoot * 0.25f, 0.0f, 0.10f);
	}

	float Score = 1.0f - 0.35f * FMath::Clamp(DistFromCenter / EffectiveRadius, 0.0f, 1.0f);

	if (World)
	{
		if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
		{
			if (!ArenaGen->GetTerrainChunks().IsEmpty())
			{
				const float SlopeDeg = ArenaGen->SampleSlopeDegreesAtWorldXY(static_cast<float>(CandidateLocation.X),
				                                                             static_cast<float>(CandidateLocation.Y));
				if (SlopeDeg > UArenaGeneratorSubsystem::MaxWalkableSlopeDeg)
				{
					return 0.0f;
				}
				const float WaterDepth = ArenaGen->SampleWaterDepthAtWorldXY(static_cast<float>(CandidateLocation.X),
				                                                             static_cast<float>(CandidateLocation.Y));
				if (WaterDepth > UArenaGeneratorSubsystem::MaxWadableWaterDepthCm)
				{
					return 0.0f;
				}
				if (const UArenaWaypointGraph* Graph = ArenaGen->GetWaypointGraph())
				{
					if (Graph->IsValidated() && !Graph->IsConnectedToCenter(CandidateLocation))
					{
						return 0.05f;
					}
				}
			}
		}
	}

	return FMath::Clamp(Score, 0.0f, 1.0f);
}

float FCornucopiaEQSEvaluator::EvaluateLootCandidateScore(const ATributeCharacter* Tribute,
                                                          const ALootPickupActor* Pickup,
                                                          const ACornucopiaGenerator* CornucopiaGen,
                                                          float RiskTolerance)
{
	if (!IsValid(Tribute) || !IsValid(Pickup) || Pickup->IsConsumed())
	{
		return -1.0f;
	}

	const int32 SlotIdx = Pickup->GetLootSlotIndex();
	if (CornucopiaGen && SlotIdx >= 0)
	{
		const int32 ReservedCount = CornucopiaGen->GetReservationCount(SlotIdx);
		const ATributeAIController* AICon = Cast<ATributeAIController>(Tribute->GetController());
		const bool bReservedByMe = (AICon && AICon->GetReservedLootSlotIndex() == SlotIdx);
		if (!bReservedByMe && ReservedCount >= ACornucopiaGenerator::MaxReservationsPerItem)
		{
			return -1.0f;
		}
	}

	const bool bUnarmed = (Tribute->GetEquippedWeaponArchetype() == ECornucopiaWeaponArchetype::Unarmed);
	const UTributeAttributeSet* Attrs = Tribute->GetTributeAttributeSet();
	const bool bBleedingOrHurt = Attrs && (Attrs->GetBleedRate() > 0.2f || Attrs->GetHealth() < 65.0f);
	const bool bDehydrated = Attrs && (Attrs->GetHydration() < 55.0f);

	const FName Cat = Pickup->GetCategory();
	const FName ItemId = Pickup->GetItemID();
	const FName Tier = Pickup->GetLootTier();

	float Score = 15.0f;
	if (Cat == FName(TEXT("Weapon")))
	{
		Score = bUnarmed ? 125.0f : 28.0f;
	}
	else if (ItemId == FName(TEXT("MED_Bandage")) || Cat == FName(TEXT("Medical")))
	{
		Score = bBleedingOrHurt ? 115.0f : 55.0f;
	}
	else if (ItemId == FName(TEXT("CONS_WaterPurified")))
	{
		Score = bDehydrated ? 105.0f : 52.0f;
	}
	else if (Cat == FName(TEXT("Consumable")))
	{
		Score = 46.0f;
	}
	else if (Cat == FName(TEXT("Gear")))
	{
		Score = 54.0f;
	}
	else if (Cat == FName(TEXT("Ammo")))
	{
		Score = Tribute->IsRangedWeaponEquipped() ? 75.0f : 22.0f;
	}

	const float ClampedRisk = FMath::Clamp(RiskTolerance, 0.0f, 1.0f);
	if (Tier == FName(TEXT("Center")))
	{
		Score += FMath::Lerp(-12.0f, 38.0f, ClampedRisk);
	}
	else if (Tier == FName(TEXT("Outer")))
	{
		Score += FMath::Lerp(22.0f, -4.0f, ClampedRisk);
	}

	const float DistMeters =
	    static_cast<float>(FVector::Dist2D(Tribute->GetActorLocation(), Pickup->GetActorLocation())) * 0.01f;
	Score -= DistMeters * 1.4f;
	return Score;
}

ALootPickupActor* FCornucopiaEQSEvaluator::FindBestLootInRadius(const ATributeCharacter* Tribute, float SearchRadiusCm,
                                                                float RiskTolerance,
                                                                const ACornucopiaGenerator* CornucopiaGen)
{
	if (!IsValid(Tribute) || !Tribute->GetWorld())
	{
		return nullptr;
	}

	const FVector Origin = Tribute->GetActorLocation();
	const float MaxDistSq = SearchRadiusCm * SearchRadiusCm;
	ALootPickupActor* BestPickup = nullptr;
	float BestScore = 0.0f;

	for (TActorIterator<ALootPickupActor> It(Tribute->GetWorld()); It; ++It)
	{
		ALootPickupActor* Pickup = *It;
		if (!IsValid(Pickup) || Pickup->IsConsumed())
		{
			continue;
		}
		if (FVector::DistSquared2D(Origin, Pickup->GetActorLocation()) > MaxDistSq)
		{
			continue;
		}

		const float Score = EvaluateLootCandidateScore(Tribute, Pickup, CornucopiaGen, RiskTolerance);
		if (Score > BestScore)
		{
			BestScore = Score;
			BestPickup = Pickup;
		}
	}

	return BestPickup;
}

FVector FCornucopiaEQSEvaluator::FindBestCoverOrFleeLocation(const ATributeCharacter* Tribute,
                                                             const FVector& ThreatLocation, float SafeZoneRadiusCm,
                                                             FRandomStream& BotRng)
{
	if (!IsValid(Tribute))
	{
		return FVector::ZeroVector;
	}

	const UWorld* World = Tribute->GetWorld();
	const FVector Origin = Tribute->GetActorLocation();
	FVector AwayDir = (Origin - ThreatLocation).GetSafeNormal2D();
	if (AwayDir.IsNearlyZero())
	{
		const float RandYaw = BotRng.FRandRange(0.0f, UE_TWO_PI);
		AwayDir = FVector(FMath::Cos(RandYaw), FMath::Sin(RandYaw), 0.0f);
	}

	FVector BestLocation = Origin + AwayDir * 2400.0f;
	BestLocation.Z = SampleTerrainOrFallbackZ(World, static_cast<float>(BestLocation.X),
	                                          static_cast<float>(BestLocation.Y), static_cast<float>(Origin.Z));
	float BestScore = -TNumericLimits<float>::Max();

	const FVector ThreatEye = ThreatLocation + FVector(0.0f, 0.0f, 120.0f);
	FCollisionQueryParams LosParams(SCENE_QUERY_STAT(CornucopiaEQSCoverLOS), false, Tribute);

	constexpr int32 NumAngles = 9;
	constexpr float RadiiCm[2] = {1800.0f, 3200.0f};
	for (int32 r = 0; r < 2; ++r)
	{
		for (int32 a = 0; a < NumAngles; ++a)
		{
			const float SpreadDeg = -80.0f + (static_cast<float>(a) / static_cast<float>(NumAngles - 1)) * 160.0f;
			const FVector Dir = AwayDir.RotateAngleAxis(SpreadDeg, FVector::UpVector).GetSafeNormal2D();
			FVector Candidate = Origin + Dir * RadiiCm[r];
			Candidate.Z = SampleTerrainOrFallbackZ(World, static_cast<float>(Candidate.X),
			                                       static_cast<float>(Candidate.Y), static_cast<float>(Origin.Z));

			const float ZoneScore = EvaluateZoneSafetyScore(World, Candidate, SafeZoneRadiusCm);
			if (ZoneScore <= 0.01f)
			{
				continue;
			}

			const float DistToThreatM = static_cast<float>(FVector::Dist2D(Candidate, ThreatLocation)) * 0.01f;
			float Score = ZoneScore * 60.0f + FMath::Min(DistToThreatM, 45.0f) * 1.6f;

			// Bonus if terrain or Cornucopia structure occludes line of sight from threat
			if (World)
			{
				FHitResult LosHit;
				if (World->LineTraceSingleByChannel(LosHit, ThreatEye, Candidate + FVector(0.0f, 0.0f, 110.0f),
				                                    ECC_WorldStatic, LosParams))
				{
					Score += 32.0f;
				}
			}

			if (Score > BestScore)
			{
				BestScore = Score;
				BestLocation = Candidate;
			}
		}
	}

	return BestLocation;
}

FVector FCornucopiaEQSEvaluator::FindBestFlankLocation(const ATributeCharacter* Tribute, const FVector& ThreatLocation,
                                                       float DesiredRangeCm, float SafeZoneRadiusCm,
                                                       FRandomStream& BotRng)
{
	if (!IsValid(Tribute))
	{
		return ThreatLocation;
	}

	const UWorld* World = Tribute->GetWorld();
	const FVector Origin = Tribute->GetActorLocation();
	FVector ToThreat = (ThreatLocation - Origin).GetSafeNormal2D();
	if (ToThreat.IsNearlyZero())
	{
		ToThreat = FVector::ForwardVector;
	}

	const float SideSign = (BotRng.FRand() < 0.5f) ? 1.0f : -1.0f;
	const float FlankAngles[4] = {SideSign * 55.0f, SideSign * 95.0f, -SideSign * 60.0f, 0.0f};

	FVector BestLocation = ThreatLocation - ToThreat * DesiredRangeCm;
	float BestScore = -TNumericLimits<float>::Max();

	for (const float AngleDeg : FlankAngles)
	{
		const FVector OffsetDir = (-ToThreat).RotateAngleAxis(AngleDeg, FVector::UpVector).GetSafeNormal2D();
		FVector Candidate = ThreatLocation + OffsetDir * FMath::Max(160.0f, DesiredRangeCm);
		Candidate.Z = SampleTerrainOrFallbackZ(World, static_cast<float>(Candidate.X), static_cast<float>(Candidate.Y),
		                                       static_cast<float>(Origin.Z));

		const float ZoneScore = EvaluateZoneSafetyScore(World, Candidate, SafeZoneRadiusCm);
		if (ZoneScore <= 0.01f)
		{
			continue;
		}

		const float MoveDistM = static_cast<float>(FVector::Dist2D(Origin, Candidate)) * 0.01f;
		const float Score = ZoneScore * 50.0f - MoveDistM * 0.8f + (FMath::Abs(AngleDeg) > 10.0f ? 12.0f : 0.0f);
		if (Score > BestScore)
		{
			BestScore = Score;
			BestLocation = Candidate;
		}
	}

	return BestLocation;
}

bool FCornucopiaEQSEvaluator::FindNearestWaterBankLocation(const UWorld* World, const FVector& OriginLocation,
                                                           float SafeZoneRadiusCm, FVector& OutWaterLocation)
{
	OutWaterLocation = OriginLocation;
	if (!World)
	{
		return false;
	}

	const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>();
	const UArenaWaypointGraph* Graph = ArenaGen ? ArenaGen->GetWaypointGraph() : nullptr;
	if (!ArenaGen || !Graph || !Graph->IsValidated())
	{
		return false;
	}

	const float SafeSq = SafeZoneRadiusCm * SafeZoneRadiusCm;
	float BestDistSq = TNumericLimits<float>::Max();
	bool bFound = false;

	for (const FArenaWaypointNode& Node : Graph->GetNodes())
	{
		if (!Node.bReachableFromCenter)
		{
			continue;
		}
		if (Node.WorldLocation.SizeSquared2D() > SafeSq)
		{
			continue;
		}

		const bool bHasShallowWater =
		    (Node.WaterDepthCm > 1.0f && Node.WaterDepthCm <= UArenaGeneratorSubsystem::MaxWadableWaterDepthCm) ||
		    Node.Biome == EBiomeArchetype::RiverGorge || Node.Biome == EBiomeArchetype::MistyMarsh;
		if (!bHasShallowWater)
		{
			continue;
		}

		const float DistSq = static_cast<float>(FVector::DistSquared2D(OriginLocation, Node.WorldLocation));
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			OutWaterLocation = Node.WorldLocation;
			bFound = true;
		}
	}

	return bFound;
}

FVector FCornucopiaEQSEvaluator::FindSafeZoneConvergenceLocation(const UWorld* World, const FVector& OriginLocation,
                                                                 float SafeZoneRadiusCm, FRandomStream& BotRng,
                                                                 bool bPreferOuterPerimeter)
{
	const float EffectiveSafeR = FMath::Max(2000.0f, SafeZoneRadiusCm * 0.85f);
	const FVector SafeCenter = ResolveWorldSafeZoneCenter(World);

	if (World)
	{
		if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
		{
			if (const UArenaWaypointGraph* Graph = ArenaGen->GetWaypointGraph())
			{
				if (Graph->IsValidated())
				{
					TArray<int32> Candidates;
					const float MinR = bPreferOuterPerimeter ? FMath::Min(13000.0f, EffectiveSafeR * 0.45f) : 1200.0f;
					const float MaxR = bPreferOuterPerimeter ? FMath::Min(24000.0f, EffectiveSafeR) : EffectiveSafeR;

					for (const FArenaWaypointNode& Node : Graph->GetNodes())
					{
						if (!Node.bReachableFromCenter)
						{
							continue;
						}
						const float R = static_cast<float>(FVector::Dist2D(Node.WorldLocation, SafeCenter));
						if (R >= MinR && R <= MaxR && FVector::Dist2D(OriginLocation, Node.WorldLocation) >= 1800.0f)
						{
							if (bPreferOuterPerimeter)
							{
								// Prefer bolting outward along the tribute's own radial sector to avoid crossing center
								const FVector OutwardDir = (OriginLocation - SafeCenter).GetSafeNormal2D();
								const FVector NodeDir = (Node.WorldLocation - SafeCenter).GetSafeNormal2D();
								if (!OutwardDir.IsNearlyZero() && FVector::DotProduct(OutwardDir, NodeDir) < 0.35f)
								{
									continue;
								}
							}
							Candidates.Add(Node.NodeIndex);
						}
					}

					if (!Candidates.IsEmpty())
					{
						const int32 PickedIdx = Candidates[BotRng.RandRange(0, Candidates.Num() - 1)];
						return Graph->GetNodes()[PickedIdx].WorldLocation;
					}
				}
			}
		}
	}

	// Deterministic analytic fallback when no cooked WaypointGraph is present
	if (bPreferOuterPerimeter)
	{
		FVector OutwardDir = (OriginLocation - SafeCenter).GetSafeNormal2D();
		if (OutwardDir.IsNearlyZero())
		{
			const float Yaw = BotRng.FRandRange(0.0f, UE_TWO_PI);
			OutwardDir = FVector(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.0f);
		}
		OutwardDir = OutwardDir.RotateAngleAxis(BotRng.FRandRange(-28.0f, 28.0f), FVector::UpVector).GetSafeNormal2D();
		const float TargetR = FMath::Min(EffectiveSafeR, BotRng.FRandRange(14000.0f, 21000.0f));
		FVector Goal = SafeCenter + OutwardDir * TargetR;
		Goal.Z = SampleTerrainOrFallbackZ(World, static_cast<float>(Goal.X), static_cast<float>(Goal.Y),
		                                  static_cast<float>(OriginLocation.Z));
		return Goal;
	}

	const float DistFromCenter = static_cast<float>(FVector::Dist2D(OriginLocation, SafeCenter));
	if (DistFromCenter > EffectiveSafeR)
	{
		// Pull strictly inward toward live safe zone center
		const FVector InwardDir = (SafeCenter - OriginLocation).GetSafeNormal2D();
		FVector Goal = SafeCenter - InwardDir * FMath::Max(800.0f, EffectiveSafeR * 0.45f);
		Goal.Z = SampleTerrainOrFallbackZ(World, static_cast<float>(Goal.X), static_cast<float>(Goal.Y),
		                                  static_cast<float>(OriginLocation.Z));
		return Goal;
	}

	const float RandAngle = BotRng.FRandRange(0.0f, UE_TWO_PI);
	const float StepR = BotRng.FRandRange(1800.0f, FMath::Min(5000.0f, EffectiveSafeR * 0.75f));
	FVector Goal = OriginLocation + FVector(FMath::Cos(RandAngle) * StepR, FMath::Sin(RandAngle) * StepR, 0.0f);
	if (FVector::Dist2D(Goal, SafeCenter) > EffectiveSafeR)
	{
		Goal = SafeCenter + (Goal - SafeCenter).GetSafeNormal2D() * (EffectiveSafeR * 0.80f);
	}
	Goal.Z = SampleTerrainOrFallbackZ(World, static_cast<float>(Goal.X), static_cast<float>(Goal.Y),
	                                  static_cast<float>(OriginLocation.Z));
	return Goal;
}

// ============================================================================
// UEnvQueryGenerator_LootInRadius
// ============================================================================

UEnvQueryGenerator_LootInRadius::UEnvQueryGenerator_LootInRadius()
{
	ItemType = UEnvQueryItemType_Actor::StaticClass();
}

void UEnvQueryGenerator_LootInRadius::GenerateItems(FEnvQueryInstance& QueryInstance) const
{
	UObject* QueryOwner = QueryInstance.Owner.Get();
	UWorld* World = QueryOwner ? QueryOwner->GetWorld() : nullptr;
	const AActor* OwnerActor = Cast<AActor>(QueryOwner);
	if (!World || !OwnerActor)
	{
		return;
	}

	const FVector Origin = OwnerActor->GetActorLocation();
	const float MaxDistSq = SearchRadiusCm * SearchRadiusCm;
	const ACornucopiaGenerator* CornucopiaGen =
	    bRespectReservationLedger ? FindWorldCornucopiaGenerator(World) : nullptr;
	const ATributeCharacter* Tribute = Cast<ATributeCharacter>(OwnerActor);
	const ATributeAIController* AICon = Tribute ? Cast<ATributeAIController>(Tribute->GetController()) : nullptr;

	for (TActorIterator<ALootPickupActor> It(World); It; ++It)
	{
		ALootPickupActor* Pickup = *It;
		if (!IsValid(Pickup) || Pickup->IsConsumed())
		{
			continue;
		}
		if (FVector::DistSquared2D(Origin, Pickup->GetActorLocation()) > MaxDistSq)
		{
			continue;
		}

		if (CornucopiaGen && Pickup->GetLootSlotIndex() >= 0)
		{
			const bool bAlreadyMine = (AICon && AICon->GetReservedLootSlotIndex() == Pickup->GetLootSlotIndex());
			if (!bAlreadyMine && CornucopiaGen->GetReservationCount(Pickup->GetLootSlotIndex()) >=
			                         ACornucopiaGenerator::MaxReservationsPerItem)
			{
				continue;
			}
		}

		QueryInstance.AddItemData<UEnvQueryItemType_Actor>(Pickup);
	}
}

FText UEnvQueryGenerator_LootInRadius::GetDescriptionTitle() const
{
	return NSLOCTEXT("CornucopiaEQS", "LootInRadiusTitle", "Cornucopia Loot Pickups In Radius");
}

FText UEnvQueryGenerator_LootInRadius::GetDescriptionDetails() const
{
	return FText::Format(NSLOCTEXT("CornucopiaEQS", "LootInRadiusDesc", "Radius: {0} m (Reservation Cap <= 2)"),
	                     FText::AsNumber(FMath::RoundToInt(SearchRadiusCm * 0.01f)));
}

// ============================================================================
// UEnvQueryGenerator_TacticalRing
// ============================================================================

UEnvQueryGenerator_TacticalRing::UEnvQueryGenerator_TacticalRing()
{
	ItemType = UEnvQueryItemType_Point::StaticClass();
}

void UEnvQueryGenerator_TacticalRing::GenerateItems(FEnvQueryInstance& QueryInstance) const
{
	UObject* QueryOwner = QueryInstance.Owner.Get();
	UWorld* World = QueryOwner ? QueryOwner->GetWorld() : nullptr;
	const AActor* OwnerActor = Cast<AActor>(QueryOwner);
	if (!World || !OwnerActor)
	{
		return;
	}

	const FVector Origin = OwnerActor->GetActorLocation();
	const int32 Rings = FMath::Clamp(NumRadialRings, 1, 4);
	const int32 Samples = FMath::Clamp(NumRingSamples, 4, 24);

	for (int32 r = 0; r < Rings; ++r)
	{
		const float Alpha = (Rings > 1) ? (static_cast<float>(r) / static_cast<float>(Rings - 1)) : 1.0f;
		const float Radius = FMath::Lerp(InnerRadiusCm, OuterRadiusCm, Alpha);
		for (int32 s = 0; s < Samples; ++s)
		{
			const float Angle = (static_cast<float>(s) / static_cast<float>(Samples)) * UE_TWO_PI;
			FVector Point(Origin.X + FMath::Cos(Angle) * Radius, Origin.Y + FMath::Sin(Angle) * Radius, Origin.Z);
			Point.Z = SampleTerrainOrFallbackZ(World, static_cast<float>(Point.X), static_cast<float>(Point.Y),
			                                   static_cast<float>(Origin.Z));
			QueryInstance.AddItemData<UEnvQueryItemType_Point>(FNavLocation(Point));
		}
	}
}

FText UEnvQueryGenerator_TacticalRing::GetDescriptionTitle() const
{
	return NSLOCTEXT("CornucopiaEQS", "TacticalRingTitle", "Cornucopia Tactical Ring");
}

FText UEnvQueryGenerator_TacticalRing::GetDescriptionDetails() const
{
	return FText::Format(NSLOCTEXT("CornucopiaEQS", "TacticalRingDesc", "{0} rings x {1} pts ({2}-{3} m)"),
	                     FText::AsNumber(NumRadialRings), FText::AsNumber(NumRingSamples),
	                     FText::AsNumber(FMath::RoundToInt(InnerRadiusCm * 0.01f)),
	                     FText::AsNumber(FMath::RoundToInt(OuterRadiusCm * 0.01f)));
}

// ============================================================================
// UEnvQueryTest_ZoneSafety
// ============================================================================

UEnvQueryTest_ZoneSafety::UEnvQueryTest_ZoneSafety()
{
	Cost = EEnvTestCost::Low;
	ValidItemType = UEnvQueryItemType_VectorBase::StaticClass();
}

void UEnvQueryTest_ZoneSafety::RunTest(FEnvQueryInstance& QueryInstance) const
{
	UObject* QueryOwner = QueryInstance.Owner.Get();
	const UWorld* World = QueryOwner ? QueryOwner->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}

	FloatValueMin.BindData(QueryOwner, QueryInstance.QueryID);
	FloatValueMax.BindData(QueryOwner, QueryInstance.QueryID);
	const float MinThresholdValue = FloatValueMin.GetValue();
	const float MaxThresholdValue = FloatValueMax.GetValue();

	const float SafeZoneR = ResolveWorldSafeZoneRadiusCm(World) * FMath::Clamp(SafeMarginFraction, 0.5f, 1.0f);

	for (FEnvQueryInstance::ItemIterator It(this, QueryInstance); It; ++It)
	{
		const FVector ItemLoc = GetItemLocation(QueryInstance, It.GetIndex());
		const float Score = FCornucopiaEQSEvaluator::EvaluateZoneSafetyScore(World, ItemLoc, SafeZoneR);
		It.SetScore(TestPurpose, FilterType, Score, MinThresholdValue, MaxThresholdValue);
	}
}

FText UEnvQueryTest_ZoneSafety::GetDescriptionTitle() const
{
	return NSLOCTEXT("CornucopiaEQS", "ZoneSafetyTitle", "Zone Safety & Waypoint Connectivity");
}

FText UEnvQueryTest_ZoneSafety::GetDescriptionDetails() const
{
	return DescribeFloatTestParams();
}

// ============================================================================
// UEnvQueryTest_LootReservationValue
// ============================================================================

UEnvQueryTest_LootReservationValue::UEnvQueryTest_LootReservationValue()
{
	Cost = EEnvTestCost::Low;
	ValidItemType = UEnvQueryItemType_Actor::StaticClass();
}

void UEnvQueryTest_LootReservationValue::RunTest(FEnvQueryInstance& QueryInstance) const
{
	UObject* QueryOwner = QueryInstance.Owner.Get();
	const ATributeCharacter* Tribute = Cast<ATributeCharacter>(QueryOwner);
	if (!Tribute)
	{
		if (const AController* Con = Cast<AController>(QueryOwner))
		{
			Tribute = Cast<ATributeCharacter>(Con->GetPawn());
		}
	}
	if (!Tribute)
	{
		return;
	}

	FloatValueMin.BindData(QueryOwner, QueryInstance.QueryID);
	FloatValueMax.BindData(QueryOwner, QueryInstance.QueryID);
	const float MinThresholdValue = FloatValueMin.GetValue();
	const float MaxThresholdValue = FloatValueMax.GetValue();

	const ACornucopiaGenerator* CornucopiaGen = FindWorldCornucopiaGenerator(Tribute->GetWorld());
	const ATributeAIController* AICon = Cast<ATributeAIController>(Tribute->GetController());
	const float RiskTolerance = AICon ? AICon->GetRiskTolerance() : 0.5f;

	for (FEnvQueryInstance::ItemIterator It(this, QueryInstance); It; ++It)
	{
		const ALootPickupActor* Pickup = Cast<ALootPickupActor>(GetItemActor(QueryInstance, It.GetIndex()));
		const float Score =
		    FCornucopiaEQSEvaluator::EvaluateLootCandidateScore(Tribute, Pickup, CornucopiaGen, RiskTolerance);
		It.SetScore(TestPurpose, FilterType, Score, MinThresholdValue, MaxThresholdValue);
	}
}

FText UEnvQueryTest_LootReservationValue::GetDescriptionTitle() const
{
	return NSLOCTEXT("CornucopiaEQS", "LootResValueTitle", "Loot Reservation & Need Score");
}

FText UEnvQueryTest_LootReservationValue::GetDescriptionDetails() const
{
	return DescribeFloatTestParams();
}

// ============================================================================
// UEnvQueryTest_ThreatExposure
// ============================================================================

UEnvQueryTest_ThreatExposure::UEnvQueryTest_ThreatExposure()
{
	Cost = EEnvTestCost::Medium;
	ValidItemType = UEnvQueryItemType_VectorBase::StaticClass();
}

void UEnvQueryTest_ThreatExposure::RunTest(FEnvQueryInstance& QueryInstance) const
{
	UObject* QueryOwner = QueryInstance.Owner.Get();
	const ATributeCharacter* Tribute = Cast<ATributeCharacter>(QueryOwner);
	const ATributeAIController* AICon = Cast<ATributeAIController>(QueryOwner);
	if (AICon && !Tribute)
	{
		Tribute = AICon->GetControlledTribute();
	}
	else if (Tribute && !AICon)
	{
		AICon = Cast<ATributeAIController>(Tribute->GetController());
	}

	const UWorld* World = QueryOwner ? QueryOwner->GetWorld() : nullptr;
	if (!World || !AICon)
	{
		return;
	}

	FloatValueMin.BindData(QueryOwner, QueryInstance.QueryID);
	FloatValueMax.BindData(QueryOwner, QueryInstance.QueryID);
	const float MinThresholdValue = FloatValueMin.GetValue();
	const float MaxThresholdValue = FloatValueMax.GetValue();

	const FVector ThreatLoc = AICon->HasPerceivedThreat() ? AICon->GetLastKnownThreatLocation() : FVector::ZeroVector;
	const FVector ThreatEye = ThreatLoc + FVector(0.0f, 0.0f, 120.0f);
	FCollisionQueryParams LosParams(SCENE_QUERY_STAT(CornucopiaEQSThreatExposure), false, Tribute);

	for (FEnvQueryInstance::ItemIterator It(this, QueryInstance); It; ++It)
	{
		const FVector ItemLoc = GetItemLocation(QueryInstance, It.GetIndex());
		const float DistCm = static_cast<float>(FVector::Dist2D(ItemLoc, ThreatLoc));
		float Score = 1.0f - FMath::Clamp(FMath::Abs(DistCm - IdealDistanceFromThreatCm) / 3000.0f, 0.0f, 1.0f);

		if (bPreferCoverOcclusion && AICon->HasPerceivedThreat())
		{
			FHitResult Hit;
			if (World->LineTraceSingleByChannel(Hit, ThreatEye, ItemLoc + FVector(0.0f, 0.0f, 110.0f), ECC_WorldStatic,
			                                    LosParams))
			{
				Score += 0.5f;
			}
		}

		It.SetScore(TestPurpose, FilterType, Score, MinThresholdValue, MaxThresholdValue);
	}
}

FText UEnvQueryTest_ThreatExposure::GetDescriptionTitle() const
{
	return NSLOCTEXT("CornucopiaEQS", "ThreatExposureTitle", "Threat Distance & Cover Occlusion");
}

FText UEnvQueryTest_ThreatExposure::GetDescriptionDetails() const
{
	return DescribeFloatTestParams();
}

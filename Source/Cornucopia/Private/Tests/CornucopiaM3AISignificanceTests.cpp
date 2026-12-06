#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AI/AISignificanceSubsystem.h"
#include "Arena/CornucopiaGenerator.h"
#include "Arena/LootPickupActor.h"
#include "Character/InventoryComponent.h"
#include "Character/TributeCharacter.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaTelemetrySubsystem.h"
#include "Core/CornucopiaTypes.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"
#include "GAS/TributeTokenComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/App.h"
#include "NavigationInvokerComponent.h"

namespace
{
constexpr EAutomationTestFlags CornucopiaM3TestFlags =
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

struct FScopedM3TestWorld
{
	UWorld* World = nullptr;
	AActor* FloorActor = nullptr;

	FScopedM3TestWorld()
	{
		World = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld=*/false,
		                            FName(TEXT("CornucopiaM3VerificationWorld")));
		check(World != nullptr);

		FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
		WorldContext.SetCurrentWorld(World);

		World->InitializeActorsForPlay(FURL());
		if (AWorldSettings* WS = World->GetWorldSettings())
		{
			WS->NotifyBeginPlay();
		}
		World->BeginPlay();

		// Wide 1024 m x 1024 m ECC_WorldStatic floor (top surface at Z = 0.0 cm)
		FActorSpawnParameters FloorParams;
		FloorParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		FloorActor = World->SpawnActor<AActor>(AActor::StaticClass(), FVector(0.0f, 0.0f, -50.0f),
		                                       FRotator::ZeroRotator, FloorParams);
		if (FloorActor)
		{
			UBoxComponent* FloorBox = NewObject<UBoxComponent>(FloorActor, TEXT("M3TestFloorBox"));
			FloorBox->InitBoxExtent(FVector(55000.0f, 55000.0f, 50.0f));
			FloorBox->SetCollisionObjectType(ECC_WorldStatic);
			FloorBox->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			FloorBox->SetCollisionResponseToAllChannels(ECR_Block);
			FloorActor->SetRootComponent(FloorBox);
			FloorBox->RegisterComponent();
			FloorActor->SetActorLocation(FVector(0.0f, 0.0f, -50.0f));
		}

		TickWorld(0.05f, 0.016f);
	}

	~FScopedM3TestWorld()
	{
		if (World)
		{
			World->EndPlay(EEndPlayReason::Destroyed);
			World->DestroyWorld(/*bInformEngineOfWorld=*/false);
			if (GEngine)
			{
				GEngine->DestroyWorldContext(World);
			}
			World = nullptr;
		}
	}

	ATributeCharacter* SpawnAIBot(int32 TributeId, const FVector& Location, FName WeaponId = NAME_None,
	                              FName TokenId = NAME_None) const
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ATributeCharacter* Bot = World->SpawnActor<ATributeCharacter>(ATributeCharacter::StaticClass(), Location,
		                                                              FRotator::ZeroRotator, SpawnParams);
		if (Bot)
		{
			Bot->SetTributeId(TributeId);
			Bot->SetIsAISimulatedTribute(true);
			if (!TokenId.IsNone())
			{
				Bot->EquipTributeToken(TokenId);
			}
			if (!WeaponId.IsNone())
			{
				Bot->EquipWeaponById(WeaponId, /*bGrantStarterAmmo=*/true);
			}
			if (UAISignificanceSubsystem* AISig = World->GetSubsystem<UAISignificanceSubsystem>())
			{
				AISig->RegisterAITribute(Bot);
			}
		}
		return Bot;
	}

	void TickWorld(float TotalSeconds, float StepSeconds = 0.016f) const
	{
		float Remaining = TotalSeconds;
		while (Remaining > KINDA_SMALL_NUMBER)
		{
			const float Dt = FMath::Min(StepSeconds, Remaining);
			FApp::SetDeltaTime(Dt);
			++GFrameCounter;
			World->Tick(LEVELTICK_All, Dt);
			Remaining -= Dt;
		}
	}
};

int32 CountActiveLootPickups(UWorld* World)
{
	int32 Count = 0;
	for (TActorIterator<ALootPickupActor> It(World); It; ++It)
	{
		if (IsValid(*It) && !It->IsConsumed())
		{
			++Count;
		}
	}
	return Count;
}
} // namespace

// ============================================================================
// 1. 3-Tier Partitioning (23 & 47 Bots), 150m/175m Hysteresis & Ground-Snap Wake
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM3AISignificanceTierTest,
                                 "Cornucopia.M3.AISignificance47BotPartitioningAndHysteresis", CornucopiaM3TestFlags)

bool FCornucopiaM3AISignificanceTierTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM3TestWorld Harness;
	UAISignificanceSubsystem* AISig = Harness.World->GetSubsystem<UAISignificanceSubsystem>();
	TestNotNull(TEXT("UAISignificanceSubsystem present"), AISig);
	if (!AISig)
	{
		return false;
	}

	AISig->InitializeAIRNG(1001);
	AISig->SetViewerLocationOverride(FVector(0.0f, 0.0f, 96.0f));

	// Spawn 47 bots matching QuarterQuell48:
	//  - Bots 1..8  at 20..90 m (Tier 0)
	//  - Bots 9..18 at 100..145 m (Tier 1)
	//  - Bots 19..47 at 190..470 m (Tier 2)
	TArray<ATributeCharacter*> Bots;
	Bots.Reserve(47);
	for (int32 i = 0; i < 47; ++i)
	{
		const int32 TributeId = i + 1;
		float DistCm = 0.0f;
		if (i < 8)
		{
			DistCm = 2000.0f + static_cast<float>(i) * 900.0f;
		}
		else if (i < 18)
		{
			DistCm = 10000.0f + static_cast<float>(i - 8) * 450.0f;
		}
		else
		{
			DistCm = 19000.0f + static_cast<float>(i - 18) * 950.0f;
		}

		const float Angle = (static_cast<float>(i) / 47.0f) * UE_TWO_PI;
		const FVector Loc(FMath::Cos(Angle) * DistCm, FMath::Sin(Angle) * DistCm, 96.0f);
		ATributeCharacter* Bot =
		    Harness.SpawnAIBot(TributeId, Loc, FName(TEXT("WPN_Hatchet")), FName(TEXT("TOK_MockingjayPin")));
		TestNotNull(TEXT("QuarterQuell bot spawned"), Bot);
		if (Bot)
		{
			Bots.Add(Bot);
		}
	}

	AISig->UpdateTiers(FVector(0.0f, 0.0f, 96.0f), 0.016f);
	const FAISignificanceStats Stats47 = AISig->GetStats();
	TestEqual(TEXT("47 bots registered"), Stats47.TotalRegisteredBots, 47);
	TestEqual(TEXT("47 living bots"), Stats47.LivingBots, 47);
	TestEqual(TEXT("Exact 8 Tier-0 bots"), Stats47.Tier0Count, 8);
	TestEqual(TEXT("Exact 10 Tier-1 bots"), Stats47.Tier1Count, 10);
	TestEqual(TEXT("Exact 29 Tier-2 bots"), Stats47.Tier2Count, 29);

	// Verify Tier-0 component states (60 Hz full sim)
	ATributeCharacter* Tier0Bot = Bots[0];
	TestEqual(TEXT("Bot 0 is Tier 0"), static_cast<uint8>(AISig->GetTributeTier(Tier0Bot)),
	          static_cast<uint8>(EAISignificanceTier::Tier0_Full60Hz));
	TestTrue(TEXT("Tier-0 CMC tick enabled"), Tier0Bot->GetCharacterMovement()->IsComponentTickEnabled());
	TestEqual(TEXT("Tier-0 CMC tick interval == 0.0 (60 Hz)"),
	          Tier0Bot->GetCharacterMovement()->GetComponentTickInterval(), 0.0f, 0.001f);
	TestTrue(TEXT("Tier-0 SkeletalMesh tick enabled"), Tier0Bot->GetMesh()->IsComponentTickEnabled());
	TestEqual(TEXT("Tier-0 ForcedLOD == 0 (LOD0/Auto)"), Tier0Bot->GetMesh()->GetForcedLOD(), 0);
	TestTrue(TEXT("Tier-0 NavInvoker active"), Tier0Bot->GetNavigationInvoker()->IsActive());

	// Verify Tier-1 component states (10 Hz + AnimLOD1)
	ATributeCharacter* Tier1Bot = Bots[10];
	TestEqual(TEXT("Bot 10 is Tier 1"), static_cast<uint8>(AISig->GetTributeTier(Tier1Bot)),
	          static_cast<uint8>(EAISignificanceTier::Tier1_Throttled10Hz));
	TestTrue(TEXT("Tier-1 CMC tick enabled"), Tier1Bot->GetCharacterMovement()->IsComponentTickEnabled());
	TestEqual(TEXT("Tier-1 CMC tick interval == 0.10 s (10 Hz)"),
	          Tier1Bot->GetCharacterMovement()->GetComponentTickInterval(), 0.10f, 0.001f);
	TestTrue(TEXT("Tier-1 SkeletalMesh tick enabled"), Tier1Bot->GetMesh()->IsComponentTickEnabled());
	TestEqual(TEXT("Tier-1 SkeletalMesh tick interval == 0.10 s (10 Hz)"),
	          Tier1Bot->GetMesh()->GetComponentTickInterval(), 0.10f, 0.001f);
	const int32 MeshNumLODs = FMath::Max(1, Tier1Bot->GetMesh()->GetNumLODs());
	const int32 ExpectedTier1ForcedLOD = FMath::Min(2, MeshNumLODs);
	const int32 ExpectedTier1MinLOD = FMath::Min(1, MeshNumLODs - 1);
	TestEqual(TEXT("Tier-1 ForcedLOD set to AnimLOD1 (clamped to mesh LOD count)"), Tier1Bot->GetMesh()->GetForcedLOD(),
	          ExpectedTier1ForcedLOD);
	TestTrue(TEXT("Tier-1 bOverrideMinLod enabled"), Tier1Bot->GetMesh()->bOverrideMinLod != 0);
	TestEqual(TEXT("Tier-1 MinLOD override set to AnimLOD1 (clamped to mesh LOD count)"),
	          Tier1Bot->GetMesh()->MinLodModel, ExpectedTier1MinLOD);
	TestTrue(TEXT("Tier-1 UpdateRateOptimizations enabled"), Tier1Bot->GetMesh()->bEnableUpdateRateOptimizations);
	TestTrue(TEXT("Tier-1 NavInvoker active"), Tier1Bot->GetNavigationInvoker()->IsActive());

	// Verify Tier-2 component states (CMC/Mesh/NavInvoker/Actor tick disabled; GAS/Token/Inventory alive in memory)
	ATributeCharacter* Tier2Bot = Bots[25];
	TestEqual(TEXT("Bot 25 is Tier 2"), static_cast<uint8>(AISig->GetTributeTier(Tier2Bot)),
	          static_cast<uint8>(EAISignificanceTier::Tier2_AbstractedOffscreen));
	TestFalse(TEXT("Tier-2 CMC tick disabled"), Tier2Bot->GetCharacterMovement()->IsComponentTickEnabled());
	TestFalse(TEXT("Tier-2 SkeletalMesh tick disabled"), Tier2Bot->GetMesh()->IsComponentTickEnabled());
	TestFalse(TEXT("Tier-2 NavInvoker deactivated"), Tier2Bot->GetNavigationInvoker()->IsActive());
	TestFalse(TEXT("Tier-2 Actor tick disabled"), Tier2Bot->IsActorTickEnabled());
	TestNotNull(TEXT("Tier-2 ASC remains alive"), Tier2Bot->GetTributeAbilitySystemComponent());
	TestNotNull(TEXT("Tier-2 TokenComponent remains alive"), Tier2Bot->GetTokenComponent());
	TestEqual(TEXT("Tier-2 Token preserved in memory"), Tier2Bot->GetEquippedTokenId(),
	          FName(TEXT("TOK_MockingjayPin")));
	TestNotNull(TEXT("Tier-2 InventoryComponent remains alive"), Tier2Bot->GetInventoryComponent());
	TestTrue(TEXT("Tier-2 equipped weapon preserved in memory"),
	         Tier2Bot->GetInventoryComponent()->HasItem(FName(TEXT("WPN_Hatchet"))));

	// Verify 150 m / 175 m boundary hysteresis + ground-snap wake-up on Tier1Bot (Bot 17 at 140.5 m)
	ATributeCharacter* HystBot = Bots[17];
	HystBot->SetActorLocation(FVector(14200.0f, 0.0f, 96.0f), false, nullptr, ETeleportType::TeleportPhysics);
	AISig->UpdateTiers(FVector(0.0f, 0.0f, 96.0f), 0.016f);
	TestEqual(TEXT("HystBot at 142 m starts in Tier 1"), static_cast<uint8>(AISig->GetTributeTier(HystBot)),
	          static_cast<uint8>(EAISignificanceTier::Tier1_Throttled10Hz));

	// Move to 162 m (inside 150 m - 175 m deadband): MUST remain Tier 1
	HystBot->SetActorLocation(FVector(16200.0f, 0.0f, 96.0f), false, nullptr, ETeleportType::TeleportPhysics);
	AISig->UpdateTiers(FVector(0.0f, 0.0f, 96.0f), 0.016f);
	TestEqual(TEXT("HystBot at 162 m holds Tier 1 (hysteresis < 175 m)"),
	          static_cast<uint8>(AISig->GetTributeTier(HystBot)),
	          static_cast<uint8>(EAISignificanceTier::Tier1_Throttled10Hz));

	// Move to 178 m (>= 175 m): MUST demote to Tier 2
	HystBot->SetActorLocation(FVector(17800.0f, 0.0f, 96.0f), false, nullptr, ETeleportType::TeleportPhysics);
	AISig->UpdateTiers(FVector(0.0f, 0.0f, 96.0f), 0.016f);
	TestEqual(TEXT("HystBot at 178 m demotes to Tier 2 (>= 175 m)"), static_cast<uint8>(AISig->GetTributeTier(HystBot)),
	          static_cast<uint8>(EAISignificanceTier::Tier2_AbstractedOffscreen));
	TestFalse(TEXT("Demoted HystBot CMC tick disabled"), HystBot->GetCharacterMovement()->IsComponentTickEnabled());

	// Move back to 162 m (still > 150 m while Tier 2): MUST stay Tier 2 (no thrashing)
	HystBot->SetActorLocation(FVector(16200.0f, 0.0f, 96.0f), false, nullptr, ETeleportType::TeleportPhysics);
	AISig->UpdateTiers(FVector(0.0f, 0.0f, 96.0f), 0.016f);
	TestEqual(TEXT("HystBot returning to 162 m stays Tier 2 (hysteresis > 150 m)"),
	          static_cast<uint8>(AISig->GetTributeTier(HystBot)),
	          static_cast<uint8>(EAISignificanceTier::Tier2_AbstractedOffscreen));

	// Move to 145 m (<= 150 m) while artificially elevated +600 cm to verify ECC_WorldStatic ground-snap wake-up!
	const int32 WakeSnapsBefore = AISig->GetStats().TotalWakeGroundSnaps;
	HystBot->SetActorLocation(FVector(14500.0f, 0.0f, 696.0f), false, nullptr, ETeleportType::TeleportPhysics);
	AISig->UpdateTiers(FVector(0.0f, 0.0f, 96.0f), 0.016f);
	TestEqual(TEXT("HystBot at 145 m promotes back to Tier 1 (<= 150 m)"),
	          static_cast<uint8>(AISig->GetTributeTier(HystBot)),
	          static_cast<uint8>(EAISignificanceTier::Tier1_Throttled10Hz));
	TestEqual(TEXT("Wake ground-snap counter incremented"), AISig->GetStats().TotalWakeGroundSnaps,
	          WakeSnapsBefore + 1);
	const float CapsuleHalfH = HystBot->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const float BottomZ = static_cast<float>(HystBot->GetActorLocation().Z) - CapsuleHalfH;
	TestTrue(TEXT("Waking bot snapped cleanly onto Z=0 floor without floating or clipping"),
	         BottomZ >= 0.0f && BottomZ <= 4.0f);
	TestTrue(TEXT("Waking bot re-enabled CMC tick"), HystBot->GetCharacterMovement()->IsComponentTickEnabled());
	TestTrue(TEXT("Waking bot re-enabled SkeletalMesh tick"), HystBot->GetMesh()->IsComponentTickEnabled());

	// Verify Standard24 (23 bots) partition as well
	AISig->ClearAllTrackedBots(/*bDestroyActors=*/true);
	for (int32 i = 0; i < 23; ++i)
	{
		const float DistCm = (i < 8) ? (2000.0f + i * 800.0f)
		                             : ((i < 18) ? (10000.0f + (i - 8) * 450.0f) : (20000.0f + (i - 18) * 1500.0f));
		const float Angle = (static_cast<float>(i) / 23.0f) * UE_TWO_PI;
		Harness.SpawnAIBot(i + 1, FVector(FMath::Cos(Angle) * DistCm, FMath::Sin(Angle) * DistCm, 96.0f));
	}
	AISig->UpdateTiers(FVector(0.0f, 0.0f, 96.0f), 0.016f);
	const FAISignificanceStats Stats23 = AISig->GetStats();
	TestEqual(TEXT("Standard24: 8 Tier-0 bots"), Stats23.Tier0Count, 8);
	TestEqual(TEXT("Standard24: 10 Tier-1 bots"), Stats23.Tier1Count, 10);
	TestEqual(TEXT("Standard24: 5 Tier-2 bots"), Stats23.Tier2Count, 5);

	return true;
}

// ============================================================================
// 2. Tier-2 Offscreen Graph Traversal, Deterministic RNG GAS Combat & Aftermath
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM3OffscreenCombatTest,
                                 "Cornucopia.M3.Tier2OffscreenGraphTraversalAndRNGCombat", CornucopiaM3TestFlags)

bool FCornucopiaM3OffscreenCombatTest::RunTest(const FString& /*Parameters*/)
{
	auto RunDeterministicTrial = [&](int32& OutSurvivorId, float& OutSurvivorHP, FVector& OutMovedPos,
	                                 int32& OutAftermathCount) -> bool
	{
		FScopedM3TestWorld Harness;
		UAISignificanceSubsystem* AISig = Harness.World->GetSubsystem<UAISignificanceSubsystem>();
		if (!AISig)
		{
			return false;
		}

		AISig->InitializeAIRNG(1001);
		AISig->SetViewerLocationOverride(FVector(0.0f, 0.0f, 96.0f));

		// Spawn 2 Tier-2 combatants 250 m from viewer (within 48 m encounter range of each other)
		ATributeCharacter* BotA = Harness.SpawnAIBot(101, FVector(25000.0f, 0.0f, 96.0f), FName(TEXT("WPN_Machete")),
		                                             FName(TEXT("TOK_IronRing")));
		ATributeCharacter* BotB = Harness.SpawnAIBot(102, FVector(25800.0f, 0.0f, 96.0f),
		                                             FName(TEXT("WPN_CombatKnife")), FName(TEXT("TOK_CoalCharm")));
		// Plus a lone Tier-2 traveler far away at (-300 m, 0) to verify pure waypoint traversal
		ATributeCharacter* Traveler =
		    Harness.SpawnAIBot(103, FVector(-30000.0f, 0.0f, 96.0f), FName(TEXT("WPN_HuntingSpear")));
		if (!BotA || !BotB || !Traveler)
		{
			return false;
		}

		BotA->GetInventoryComponent()->AddItemSimple(FName(TEXT("MED_Bandage")), 2, false);
		BotB->GetInventoryComponent()->AddItemSimple(FName(TEXT("CONS_RationPack")), 2, false);

		const FVector TravelerStart = Traveler->GetActorLocation();
		const int32 LootBefore = CountActiveLootPickups(Harness.World);

		// Partition into Tier 2
		AISig->UpdateTiers(FVector(0.0f, 0.0f, 96.0f), 0.016f);
		TestEqual(TEXT("All 3 far bots placed in Tier 2"), AISig->GetStats().Tier2Count, 3);

		// Step Tier-2 offscreen simulation at 2 Hz until an offscreen elimination occurs (max 40 steps = 20 s)
		for (int32 Step = 0; Step < 40; ++Step)
		{
			AISig->ForceStepTier2OffscreenSim(UAISignificanceSubsystem::Tier2SimStepSeconds);
			if (BotA->IsDead() || BotB->IsDead())
			{
				break;
			}
		}

		OutMovedPos = Traveler->GetActorLocation();
		const float TravelerDispCm = static_cast<float>(FVector::Dist2D(TravelerStart, OutMovedPos));
		TestTrue(TEXT("Tier-2 offscreen bot traversed deterministically (> 100 cm)"), TravelerDispCm > 100.0f);

		const bool bSomeoneEliminated = BotA->IsDead() || BotB->IsDead();
		TestTrue(TEXT("Tier-2 offscreen GAS combat produced a real elimination"), bSomeoneEliminated);
		TestTrue(TEXT("Offscreen encounter counter >= 1"), AISig->GetStats().TotalOffscreenEncounters >= 1);
		TestTrue(TEXT("Offscreen elimination counter >= 1"), AISig->GetStats().TotalOffscreenEliminations >= 1);

		const ATributeCharacter* Victim = BotA->IsDead() ? BotA : BotB;
		const ATributeCharacter* Survivor = BotA->IsDead() ? BotB : BotA;

		TestTrue(TEXT("Eliminated Tier-2 bot owns State.Dead GAS tag"),
		         Victim->GetTributeAbilitySystemComponent()->HasMatchingGameplayTag(CornucopiaTags::State_Dead));
		TestEqual(TEXT("Eliminated Tier-2 bot Health == 0"), Victim->GetTributeAttributeSet()->GetHealth(), 0.0f,
		          0.01f);

		OutAftermathCount = CountActiveLootPickups(Harness.World) - LootBefore;
		TestTrue(TEXT("Offscreen elimination spawned lootable aftermath pack at death location"),
		         OutAftermathCount >= 1);
		TestTrue(TEXT("Aftermath loot stat >= 1"), AISig->GetStats().TotalAftermathLootSpawned >= 1);

		OutSurvivorId = Survivor->GetTributeId();
		OutSurvivorHP = Survivor->GetTributeAttributeSet()->GetHealth();
		return true;
	};

	int32 SurvivorA = INDEX_NONE;
	float SurvivorHpA = 0.0f;
	FVector MovedPosA = FVector::ZeroVector;
	int32 AftermathA = 0;

	int32 SurvivorB = INDEX_NONE;
	float SurvivorHpB = 0.0f;
	FVector MovedPosB = FVector::ZeroVector;
	int32 AftermathB = 0;

	TestTrue(TEXT("Deterministic Run A completed"),
	         RunDeterministicTrial(SurvivorA, SurvivorHpA, MovedPosA, AftermathA));
	TestTrue(TEXT("Deterministic Run B completed"),
	         RunDeterministicTrial(SurvivorB, SurvivorHpB, MovedPosB, AftermathB));

	TestEqual(TEXT("Run A vs Run B identical offscreen combat survivor"), SurvivorA, SurvivorB);
	TestEqual(TEXT("Run A vs Run B identical survivor remaining HP"), SurvivorHpA, SurvivorHpB, 0.01f);
	TestEqual(TEXT("Run A vs Run B identical offscreen traveler X"), MovedPosA.X, MovedPosB.X, 0.05);
	TestEqual(TEXT("Run A vs Run B identical offscreen traveler Y"), MovedPosA.Y, MovedPosB.Y, 0.05);
	TestEqual(TEXT("Run A vs Run B identical aftermath loot count"), AftermathA, AftermathB);

	return true;
}

// ============================================================================
// 3. M2 Polish Verification: Cornucopia Guaranteed Bow + Arrows Across Seeds
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM3GuaranteedBowLootTest, "Cornucopia.M3.CornucopiaGuaranteedBowAndArrows",
                                 CornucopiaM3TestFlags)

bool FCornucopiaM3GuaranteedBowLootTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM3TestWorld Harness;
	ACornucopiaGenerator* Gen = Harness.World->SpawnActor<ACornucopiaGenerator>(
	    ACornucopiaGenerator::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator);
	TestNotNull(TEXT("ACornucopiaGenerator spawned"), Gen);
	if (!Gen)
	{
		return false;
	}

	const int32 TestSeeds[] = {1001, 1002, 1003};
	FString Hash1001RunA;

	for (const int32 Seed : TestSeeds)
	{
		TestTrue(FString::Printf(TEXT("GenerateForMatch(Seed=%d) succeeded"), Seed),
		         Gen->GenerateForMatch(Seed, EMatchMode::Standard24));

		bool bFoundBow = false;
		bool bFoundArrows = false;
		int32 MaxArrowStack = 0;

		for (const FSpawnedLootRecord& Rec : Gen->GetSpawnedLootRecords())
		{
			if (Rec.ItemID == FName(TEXT("WPN_RecurveBow")))
			{
				bFoundBow = true;
			}
			else if (Rec.ItemID == FName(TEXT("AMMO_Arrow")))
			{
				bFoundArrows = true;
				MaxArrowStack = FMath::Max(MaxArrowStack, Rec.Quantity);
			}
		}

		TestTrue(FString::Printf(TEXT("Seed %d guarantees WPN_RecurveBow in Cornucopia"), Seed), bFoundBow);
		TestTrue(FString::Printf(TEXT("Seed %d guarantees AMMO_Arrow quiver in Cornucopia"), Seed), bFoundArrows);
		TestTrue(FString::Printf(TEXT("Seed %d arrow quiver has >= 6 arrows"), Seed), MaxArrowStack >= 6);

		if (Seed == 1001)
		{
			Hash1001RunA = Gen->GetLootManifestHash();
		}
	}

	// Re-run Seed 1001 and verify bit-identical LootManifestHash
	TestTrue(TEXT("Re-run GenerateForMatch(Seed=1001) succeeded"), Gen->GenerateForMatch(1001, EMatchMode::Standard24));
	TestEqual(TEXT("Seed 1001 LootManifestHash bit-identical across runs"), Gen->GetLootManifestHash(), Hash1001RunA);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

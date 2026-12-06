#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AI/AISignificanceSubsystem.h"
#include "AI/TributeAIController.h"
#include "AI/TributeTrustSubsystem.h"
#include "Character/InventoryComponent.h"
#include "Character/TributeCharacter.h"
#include "Components/BoxComponent.h"
#include "Core/CornucopiaGameMode.h"
#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaTelemetrySubsystem.h"
#include "Core/CornucopiaTypes.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/App.h"
#include "Perception/AISense_Sight.h"

namespace
{
constexpr EAutomationTestFlags CornucopiaM3TrustTestFlags =
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

struct FScopedM3TrustTestWorld
{
	UWorld* World = nullptr;
	AActor* FloorActor = nullptr;
	ACornucopiaGameMode* GameMode = nullptr;
	ACornucopiaGameState* GameState = nullptr;
	UTributeTrustSubsystem* TrustSub = nullptr;
	UCornucopiaTelemetrySubsystem* Telemetry = nullptr;

	FScopedM3TrustTestWorld()
	{
		UWorld::InitializationValues IVS = UWorld::InitializationValues()
		                                       .CreatePhysicsScene(true)
		                                       .ShouldSimulatePhysics(true)
		                                       .EnableTraceCollision(true)
		                                       .CreateNavigation(true)
		                                       .CreateAISystem(true);
		World = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld=*/false,
		                            FName(TEXT("CornucopiaM3TrustVerificationWorld")), nullptr, /*bAddToRoot=*/true,
		                            ERHIFeatureLevel::Num, &IVS);
		check(World != nullptr);

		FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
		WorldContext.SetCurrentWorld(World);

		World->CreateAISystem();
		World->InitializeActorsForPlay(FURL());
		if (AWorldSettings* WS = World->GetWorldSettings())
		{
			WS->NotifyBeginPlay();
		}
		World->BeginPlay();

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		GameMode = World->SpawnActor<ACornucopiaGameMode>(ACornucopiaGameMode::StaticClass(), FVector::ZeroVector,
		                                                  FRotator::ZeroRotator, SpawnParams);
		GameState = World->GetGameState<ACornucopiaGameState>();
		if (!GameState)
		{
			GameState = World->SpawnActor<ACornucopiaGameState>(
			    ACornucopiaGameState::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
			World->SetGameState(GameState);
		}

		// Flat ECC_WorldStatic floor at Z = 0
		FloorActor = World->SpawnActor<AActor>(AActor::StaticClass(), FVector(0.0f, 0.0f, -50.0f),
		                                       FRotator::ZeroRotator, SpawnParams);
		if (FloorActor)
		{
			UBoxComponent* FloorBox = NewObject<UBoxComponent>(FloorActor, TEXT("M3TrustTestFloorBox"));
			FloorBox->InitBoxExtent(FVector(55000.0f, 55000.0f, 50.0f));
			FloorBox->SetCollisionObjectType(ECC_WorldStatic);
			FloorBox->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			FloorBox->SetCollisionResponseToAllChannels(ECR_Block);
			FloorActor->SetRootComponent(FloorBox);
			FloorBox->RegisterComponent();
			FloorActor->SetActorLocation(FVector(0.0f, 0.0f, -50.0f));
		}

		TrustSub = World->GetSubsystem<UTributeTrustSubsystem>();
		Telemetry = World->GetSubsystem<UCornucopiaTelemetrySubsystem>();

		FMatchConfiguration Config;
		Config.MatchSeed = 1001;
		Config.MatchMode = EMatchMode::Standard24;
		if (GameState)
		{
			GameState->InitializeMatchState(Config, TEXT("TrustTestHash"), TEXT("ClassicHorn"), TEXT("TrustLootHash"));
			GameState->BeginPodiumCountdown(0.0f); // Immediate ActiveMatch
		}

		TickWorld(0.04f, 0.02f);
	}

	~FScopedM3TrustTestWorld()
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

	ATributeCharacter* SpawnPossessedAIBot(int32 TributeId, int32 MatchSeed, const FVector& Location,
	                                       const FRotator& Rotation, ATributeAIController*& OutController,
	                                       FName WeaponId = NAME_None) const
	{
		OutController = nullptr;
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		ATributeCharacter* Bot =
		    World->SpawnActor<ATributeCharacter>(ATributeCharacter::StaticClass(), Location, Rotation, Params);
		if (!Bot)
		{
			return nullptr;
		}
		Bot->SetTributeId(TributeId);
		Bot->SetIsAISimulatedTribute(true);

		OutController =
		    World->SpawnActor<ATributeAIController>(ATributeAIController::StaticClass(), Location, Rotation, Params);
		if (OutController)
		{
			OutController->InitializeForMatch(MatchSeed, TributeId);
			OutController->Possess(Bot);
		}
		if (!WeaponId.IsNone())
		{
			Bot->EquipWeaponById(WeaponId, /*bGrantStarterAmmo=*/true);
		}
		if (TrustSub)
		{
			TrustSub->RegisterTribute(Bot);
		}
		return Bot;
	}

	ATributeCharacter* SpawnHumanTribute(int32 TributeId, const FVector& Location, const FRotator& Rotation,
	                                     FName WeaponId = NAME_None) const
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		ATributeCharacter* PlayerChar =
		    World->SpawnActor<ATributeCharacter>(ATributeCharacter::StaticClass(), Location, Rotation, Params);
		if (!PlayerChar)
		{
			return nullptr;
		}
		PlayerChar->SetTributeId(TributeId);
		PlayerChar->SetIsAISimulatedTribute(false);
		if (!WeaponId.IsNone())
		{
			PlayerChar->EquipWeaponById(WeaponId, /*bGrantStarterAmmo=*/true);
		}
		if (TrustSub)
		{
			TrustSub->RegisterTribute(PlayerChar);
		}
		return PlayerChar;
	}

	void TickWorld(float TotalSeconds, float StepSeconds = 0.02f) const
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
} // namespace

// ============================================================================
// 1. Dynamic 24x24 & 48x48 Matrix Scaling, Clamping & Seeded AI Determinism
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM3TrustMatrixScalingTest, "Cornucopia.M3.TrustMatrixScalingAndDeterminism",
                                 CornucopiaM3TrustTestFlags)

bool FCornucopiaM3TrustMatrixScalingTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM3TrustTestWorld Harness;
	UTributeTrustSubsystem* TrustSub = Harness.TrustSub;
	TestNotNull(TEXT("UTributeTrustSubsystem valid"), TrustSub);
	if (!TrustSub)
	{
		return false;
	}

	// Standard24: 24 x 24 = 576 directed floats
	TrustSub->InitializeMatrix(24, 1001);
	TestTrue(TEXT("Standard24 matrix initialized"), TrustSub->IsMatrixInitialized());
	TestEqual(TEXT("Standard24 dimension == 24"), TrustSub->GetMatrixDimension(), 24);
	TestEqual(TEXT("Standard24 element count == 576"), TrustSub->GetMatrixElementCount(), 24 * 24);

	TArray<float> Snapshot24RunA;
	Snapshot24RunA.Reserve(24 * 24);
	bool bAllWithinBounds24 = true;
	bool bAsymmetricDirected = false;
	for (int32 i = 0; i < 24; ++i)
	{
		TestEqual(TEXT("Diagonal self-trust == 1.0"), TrustSub->GetTrust(i, i), 1.0f, 0.0001f);
		for (int32 j = 0; j < 24; ++j)
		{
			const float T = TrustSub->GetTrust(i, j);
			Snapshot24RunA.Add(T);
			if (T < -1.0f || T > 1.0f)
			{
				bAllWithinBounds24 = false;
			}
			if (i != j && !FMath::IsNearlyEqual(T, TrustSub->GetTrust(j, i), 0.001f))
			{
				bAsymmetricDirected = true;
			}
		}
	}
	TestTrue(TEXT("All 576 Standard24 trust entries clamped to [-1.0, +1.0]"), bAllWithinBounds24);
	TestTrue(TEXT("Trust matrix is genuinely directed (T[i][j] != T[j][i])"), bAsymmetricDirected);

	// Verify clamping on extreme updates
	TestEqual(TEXT("SetTrust clamps upper bound to +1.0"), TrustSub->SetTrust(1, 2, 5.25f), 1.0f, 0.0001f);
	TestEqual(TEXT("SetTrust clamps lower bound to -1.0"), TrustSub->SetTrust(1, 2, -9.5f), -1.0f, 0.0001f);

	// Re-initialize Standard24 with Seed 1001 -> must be bit-identical
	TrustSub->InitializeMatrix(24, 1001);
	bool bBitIdentical24 = true;
	for (int32 i = 0; i < 24; ++i)
	{
		for (int32 j = 0; j < 24; ++j)
		{
			if (!FMath::IsNearlyEqual(TrustSub->GetTrust(i, j), Snapshot24RunA[i * 24 + j], 0.00001f))
			{
				bBitIdentical24 = false;
			}
		}
	}
	TestTrue(TEXT("Standard24 Seed 1001 trust matrix is bit-identical across runs"), bBitIdentical24);

	// QuarterQuell48: 48 x 48 = 2304 directed floats
	TrustSub->InitializeMatrix(48, 1001);
	TestEqual(TEXT("QuarterQuell48 dimension == 48"), TrustSub->GetMatrixDimension(), 48);
	TestEqual(TEXT("QuarterQuell48 element count == 2304"), TrustSub->GetMatrixElementCount(), 48 * 48);

	TArray<float> Snapshot48RunA;
	Snapshot48RunA.Reserve(48 * 48);
	for (int32 i = 0; i < 48; ++i)
	{
		for (int32 j = 0; j < 48; ++j)
		{
			const float T = TrustSub->GetTrust(i, j);
			TestTrue(TEXT("QuarterQuell48 entry in [-1.0, +1.0]"), T >= -1.0f && T <= 1.0f);
			Snapshot48RunA.Add(T);
		}
	}

	TrustSub->InitializeMatrix(48, 1001);
	bool bBitIdentical48 = true;
	for (int32 k = 0; k < Snapshot48RunA.Num(); ++k)
	{
		if (!FMath::IsNearlyEqual(TrustSub->GetTrust(k / 48, k % 48), Snapshot48RunA[k], 0.00001f))
		{
			bBitIdentical48 = false;
			break;
		}
	}
	TestTrue(TEXT("QuarterQuell48 Seed 1001 trust matrix is bit-identical across runs"), bBitIdentical48);

	return true;
}

// ============================================================================
// 2. Organic 2-4 Pack Formation, <= 4 Cap, Target Sharing & Friendly-Fire Suppression
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM3AlliancePackAndFriendlyFireTest,
                                 "Cornucopia.M3.AlliancePackCapAndFriendlyFireSuppression", CornucopiaM3TrustTestFlags)

bool FCornucopiaM3AlliancePackAndFriendlyFireTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM3TrustTestWorld Harness;
	UTributeTrustSubsystem* TrustSub = Harness.TrustSub;
	UAISignificanceSubsystem* AISig = Harness.World->GetSubsystem<UAISignificanceSubsystem>();
	TestNotNull(TEXT("TrustSub valid"), TrustSub);
	TestNotNull(TEXT("AISig valid"), AISig);
	if (!TrustSub || !AISig)
	{
		return false;
	}

	TrustSub->InitializeMatrix(24, 1001);

	// Spawn 5 bots (IDs 1..5) + 1 enemy bot (ID 10)
	TArray<ATributeCharacter*> Bots;
	TArray<ATributeAIController*> Ctrls;
	for (int32 Id = 1; Id <= 5; ++Id)
	{
		ATributeAIController* Ctrl = nullptr;
		ATributeCharacter* Bot = Harness.SpawnPossessedAIBot(Id, 1001, FVector(Id * 180.0f, 0.0f, 96.0f),
		                                                     FRotator::ZeroRotator, Ctrl, FName(TEXT("WPN_Hatchet")));
		TestNotNull(TEXT("Pack candidate bot spawned"), Bot);
		TestNotNull(TEXT("Pack candidate AI controller spawned"), Ctrl);
		if (!Bot || !Ctrl)
		{
			return false;
		}
		Bots.Add(Bot);
		Ctrls.Add(Ctrl);
	}

	ATributeAIController* EnemyCtrl = nullptr;
	ATributeCharacter* EnemyBot = Harness.SpawnPossessedAIBot(
	    10, 1001, FVector(2200.0f, 0.0f, 96.0f), FRotator(0.0f, 180.0f, 0.0f), EnemyCtrl, FName(TEXT("WPN_Hatchet")));
	TestNotNull(TEXT("EnemyBot spawned"), EnemyBot);
	if (!EnemyBot)
	{
		return false;
	}

	// A. Organic alliance formation via loot drop/trade + mutual threat crossing >= 0.65
	TrustSub->SetTrust(1, 2, 0.25f);
	TrustSub->SetTrust(2, 1, 0.25f);
	TrustSub->RecordLootDropOrTrade(1, 2, 0.35f);
	TrustSub->RecordMutualThreat(1, 2, 10, 0.25f);
	TestTrue(TEXT("Tribute 1 & 2 formed organic alliance after loot trade + mutual threat"),
	         TrustSub->AreTributesAllied(1, 2));
	TestEqual(TEXT("Pack size is 2"), TrustSub->GetPackSizeForTribute(1), 2);

	// B. Grow pack organically to 3 and 4 via peaceful proximity + trust gain, then verify 5th tribute is REJECTED!
	TrustSub->SetTrust(1, 3, 0.70f);
	TrustSub->SetTrust(3, 1, 0.70f);
	TestTrue(TEXT("Tribute 3 joins pack cleanly (size -> 3)"), TrustSub->TryFormOrJoinAlliance(1, 3));
	TestEqual(TEXT("Pack size is 3"), TrustSub->GetPackSizeForTribute(1), 3);

	TrustSub->SetTrust(2, 4, 0.72f);
	TrustSub->SetTrust(4, 2, 0.72f);
	TestTrue(TEXT("Tribute 4 joins pack cleanly (size -> 4)"), TrustSub->TryFormOrJoinAlliance(2, 4));
	TestEqual(TEXT("Pack size capped at 4"), TrustSub->GetPackSizeForTribute(1), 4);

	TrustSub->SetTrust(1, 5, 0.90f);
	TrustSub->SetTrust(5, 1, 0.90f);
	TestFalse(TEXT("5th tribute strictly rejected by <= 4 pack cap"), TrustSub->TryFormOrJoinAlliance(1, 5));
	TestFalse(TEXT("Tribute 5 is NOT allied with pack"), TrustSub->AreTributesAllied(1, 5));
	TestEqual(TEXT("Pack size remains strictly <= 4"), TrustSub->GetPackSizeForTribute(1), 4);

	// C. Friendly-fire suppression in ATributeAIController perception & active melee swing
	FAIStimulus AllySightStim(*GetDefault<UAISense_Sight>(), 1.0f, Bots[1]->GetActorLocation(),
	                          Bots[0]->GetActorLocation(), FAIStimulus::SensingSucceeded);
	Ctrls[0]->HandleTargetPerceptionUpdated(Bots[1], AllySightStim);
	Ctrls[0]->EvaluateAndSyncTacticalState();
	TestFalse(TEXT("AI perception ignores allied packmate as threat"), Ctrls[0]->HasPerceivedThreat());
	TestTrue(TEXT("ShouldSuppressFriendlyFire returns true for AI ally pair"),
	         TrustSub->ShouldSuppressFriendlyFire(Bots[0], Bots[1]));

	// Direct melee swing from Bot 1 standing right next to allied Bot 2 must deal 0 friendly-fire damage
	Bots[0]->SetActorLocation(FVector(0.0f, 0.0f, 96.0f), false, nullptr, ETeleportType::TeleportPhysics);
	Bots[1]->SetActorLocation(FVector(140.0f, 0.0f, 96.0f), false, nullptr, ETeleportType::TeleportPhysics);
	Bots[0]->SetActorRotation(FRotator::ZeroRotator);
	const float AllyStartHP = Bots[1]->GetTributeAttributeSet()->GetHealth();
	TestTrue(TEXT("Bot 1 swings melee near allied Bot 2"), Bots[0]->RequestMeleeAttack(/*bHeavy=*/false));
	Harness.TickWorld(0.55f, 0.02f);
	TestEqual(TEXT("Friendly-fire suppression prevented AI melee damage to ally"),
	          Bots[1]->GetTributeAttributeSet()->GetHealth(), AllyStartHP, 0.01f);
	TestTrue(TEXT("Allies remain allied after suppressed stray swing"), TrustSub->AreTributesAllied(1, 2));

	// D. Shared target callout: Bot 1 spots EnemyBot (ID 10) -> allied Bot 2 receives shared target callout!
	// Move unallied Bot 5 out of immediate sightline and clear prior threats so EnemyBot (ID 10) is isolated.
	Bots[4]->SetActorLocation(FVector(-9000.0f, 0.0f, 96.0f), false, nullptr, ETeleportType::TeleportPhysics);
	Ctrls[0]->ClearThreatIfActor(Ctrls[0]->GetCurrentThreatActor());
	Ctrls[1]->ClearThreatIfActor(Ctrls[1]->GetCurrentThreatActor());
	FAIStimulus EnemySightStim(*GetDefault<UAISense_Sight>(), 1.0f, EnemyBot->GetActorLocation(),
	                           Bots[0]->GetActorLocation(), FAIStimulus::SensingSucceeded);
	Ctrls[0]->HandleTargetPerceptionUpdated(EnemyBot, EnemySightStim);
	TestEqual(TEXT("Pack shared target updated to EnemyBot ID 10"), TrustSub->GetPackSharedTargetId(1), 10);
	TestEqual(TEXT("Allied Bot 2 adopted shared target callout for EnemyBot"), Ctrls[1]->GetCurrentThreatActor(),
	          static_cast<AActor*>(EnemyBot));

	// E. Tier-2 offscreen simulation respects AreTributesAllied(): two allied Tier-2 bots next to each other must NOT
	// fight!
	AISig->ClearAllTrackedBots(false);
	AISig->InitializeAIRNG(1001);
	AISig->SetViewerLocationOverride(FVector(0.0f, 0.0f, 96.0f));
	Bots[2]->SetActorLocation(FVector(32000.0f, 0.0f, 96.0f), false, nullptr, ETeleportType::TeleportPhysics);
	Bots[3]->SetActorLocation(FVector(32200.0f, 0.0f, 96.0f), false, nullptr, ETeleportType::TeleportPhysics);
	AISig->RegisterAITribute(Bots[2]);
	AISig->RegisterAITribute(Bots[3]);
	AISig->UpdateTiers(FVector(0.0f, 0.0f, 96.0f), 0.0f);

	const float Bot3StartHP = Bots[2]->GetTributeAttributeSet()->GetHealth();
	const float Bot4StartHP = Bots[3]->GetTributeAttributeSet()->GetHealth();
	const int32 EncountersBefore = AISig->GetStats().TotalOffscreenEncounters;
	for (int32 Step = 0; Step < 4; ++Step)
	{
		AISig->ForceStepTier2OffscreenSim(0.50f);
	}
	TestEqual(TEXT("Tier-2 offscreen combat skipped allied pair (0 encounters)"),
	          AISig->GetStats().TotalOffscreenEncounters, EncountersBefore);
	TestEqual(TEXT("Tier-2 allied Bot 3 took 0 offscreen damage"), Bots[2]->GetTributeAttributeSet()->GetHealth(),
	          Bot3StartHP, 0.01f);
	TestEqual(TEXT("Tier-2 allied Bot 4 took 0 offscreen damage"), Bots[3]->GetTributeAttributeSet()->GetHealth(),
	          Bot4StartHP, 0.01f);

	return true;
}

// ============================================================================
// 3. Immediate Betrayal on Ally Damage (-1.0) & Player Truce Proposal/Break
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM3BetrayalAndPlayerTruceTest,
                                 "Cornucopia.M3.ImmediateBetrayalOnAllyDamageAndPlayerTruce",
                                 CornucopiaM3TrustTestFlags)

bool FCornucopiaM3BetrayalAndPlayerTruceTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM3TrustTestWorld Harness;
	UTributeTrustSubsystem* TrustSub = Harness.TrustSub;
	UCornucopiaTelemetrySubsystem* Telemetry = Harness.Telemetry;
	TestNotNull(TEXT("TrustSub valid"), TrustSub);
	TestNotNull(TEXT("Telemetry valid"), Telemetry);
	if (!TrustSub || !Telemetry)
	{
		return false;
	}

	TrustSub->InitializeMatrix(24, 1001);

	ATributeCharacter* PlayerChar =
	    Harness.SpawnHumanTribute(0, FVector(0.0f, 0.0f, 96.0f), FRotator::ZeroRotator, FName(TEXT("WPN_Hatchet")));
	ATributeAIController* AllyCtrl = nullptr;
	ATributeCharacter* AllyBot = Harness.SpawnPossessedAIBot(
	    3, 1001, FVector(450.0f, 0.0f, 96.0f), FRotator(0.0f, 180.0f, 0.0f), AllyCtrl, FName(TEXT("WPN_CombatKnife")));
	TestNotNull(TEXT("PlayerChar spawned"), PlayerChar);
	TestNotNull(TEXT("AllyBot spawned"), AllyBot);
	TestNotNull(TEXT("AllyCtrl spawned"), AllyCtrl);
	if (!PlayerChar || !AllyBot || !AllyCtrl)
	{
		return false;
	}

	// Ensure bot is receptive and test diegetic player truce prompt + acceptance
	TrustSub->SetTrust(3, 0, 0.25f);
	const FTruceInteractionInfo PromptBefore = TrustSub->EvaluatePlayerTrucePrompt(PlayerChar, AllyBot);
	TestTrue(TEXT("Nearby non-hostile bot yields valid truce prompt"), PromptBefore.bValid && PromptBefore.bCanPropose);

	FString Feedback;
	TestTrue(TEXT("Player truce proposal accepted by non-hostile bot"),
	         TrustSub->HandlePlayerTruceAction(PlayerChar, AllyBot, Feedback));
	TestTrue(TEXT("Player and Bot #3 are now allied"), TrustSub->AreTributesAllied(0, 3));

	const FTruceInteractionInfo PromptAllied = TrustSub->EvaluatePlayerTrucePrompt(PlayerChar, AllyBot);
	TestTrue(TEXT("Allied bot prompt switches to Break Truce"), PromptAllied.bValid && PromptAllied.bIsAllied);

	// Test clean player truce break
	TestTrue(TEXT("Player breaks truce cleanly via HandlePlayerTruceAction"),
	         TrustSub->HandlePlayerTruceAction(PlayerChar, AllyBot, Feedback));
	TestFalse(TEXT("Player and Bot #3 no longer allied after breaking truce"), TrustSub->AreTributesAllied(0, 3));

	// Re-establish truce, then deal real GAS combat damage from Player -> AllyBot => IMMEDIATE BETRAYAL (-1.0)!
	TrustSub->SetTrust(3, 0, 0.30f);
	TestTrue(TEXT("Re-formed truce before betrayal damage test"),
	         TrustSub->HandlePlayerTruceAction(PlayerChar, AllyBot, Feedback));
	TestTrue(TEXT("Player and Bot #3 allied before strike"), TrustSub->AreTributesAllied(0, 3));

	const int32 BetrayalsBefore = TrustSub->GetStats().TotalBetrayals;
	const FCombatDamageResult StrikeRes = AllyBot->GetTributeAbilitySystemComponent()->ApplyCombatDamageViaGAS(
	    18.0f, CornucopiaTags::Damage_Melee_Light, PlayerChar, PlayerChar, 10.0f, 0.0f, 0.0f, FName(TEXT("spine_02")));
	TestTrue(TEXT("Deliberate player melee damage connected against ally"), StrikeRes.FinalHealthDamage > 0.0f);

	TestFalse(TEXT("Alliance shattered immediately on ally combat damage"), TrustSub->AreTributesAllied(0, 3));
	TestEqual(TEXT("Victim directed trust toward betrayer severed to -1.0"), TrustSub->GetTrust(3, 0), -1.0f, 0.0001f);
	TestEqual(TEXT("Betrayer directed trust toward victim severed to -1.0"), TrustSub->GetTrust(0, 3), -1.0f, 0.0001f);
	TestEqual(TEXT("TotalBetrayals incremented cleanly"), TrustSub->GetStats().TotalBetrayals, BetrayalsBefore + 1);
	TestEqual(TEXT("Betrayed AI immediately locked onto betrayer as CurrentThreatActor"),
	          AllyCtrl->GetCurrentThreatActor(), static_cast<AActor*>(PlayerChar));

	// Verify HUD betrayal alert & telemetry logging
	FString WarnText;
	float WarnAlpha = 0.0f;
	TestTrue(TEXT("HUD betrayal warning active after betrayal"),
	         TrustSub->GetRecentBetrayalWarning(5.0f, WarnText, WarnAlpha));

	bool bLoggedFormed = false;
	bool bLoggedBetrayalDamage = false;
	for (const FAllianceTelemetryRecord& Rec : Telemetry->GetAllianceEvents())
	{
		if (Rec.EventType == TEXT("Formed"))
		{
			bLoggedFormed = true;
		}
		if (Rec.EventType == TEXT("BetrayalDamage"))
		{
			bLoggedBetrayalDamage = true;
		}
	}
	TestTrue(TEXT("Telemetry recorded alliance Formed event"), bLoggedFormed);
	TestTrue(TEXT("Telemetry recorded BetrayalDamage event"), bLoggedBetrayalDamage);

	return true;
}

// ============================================================================
// 4. Endgame Betrayal Decay (<= 6 Alive) & Guaranteed Forced Dissolution (<= 2)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM3EndgameBetrayalTest,
                                 "Cornucopia.M3.EndgameBetrayalDecayAndForcedDissolution", CornucopiaM3TrustTestFlags)

bool FCornucopiaM3EndgameBetrayalTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM3TrustTestWorld Harness;
	UTributeTrustSubsystem* TrustSub = Harness.TrustSub;
	ACornucopiaGameState* GS = Harness.GameState;
	TestNotNull(TEXT("TrustSub valid"), TrustSub);
	TestNotNull(TEXT("GameState valid"), GS);
	if (!TrustSub || !GS)
	{
		return false;
	}

	TrustSub->InitializeMatrix(24, 1001);

	// Spawn a 3-bot alliance pack (IDs 1, 2, 3) plus a separate 2-bot pack (IDs 4, 5)
	TArray<ATributeCharacter*> Bots;
	TArray<ATributeAIController*> Ctrls;
	for (int32 Id = 1; Id <= 5; ++Id)
	{
		ATributeAIController* Ctrl = nullptr;
		ATributeCharacter* Bot = Harness.SpawnPossessedAIBot(Id, 1001, FVector(Id * 250.0f, 0.0f, 96.0f),
		                                                     FRotator::ZeroRotator, Ctrl, FName(TEXT("WPN_Hatchet")));
		TestNotNull(TEXT("Endgame test bot spawned"), Bot);
		if (!Bot || !Ctrl)
		{
			return false;
		}
		Bots.Add(Bot);
		Ctrls.Add(Ctrl);
	}

	// Give Bot 1 high HP & weapon advantage vs. wounded Bot 2 to verify advantage-modulated decay
	Bots[1]->GetTributeAbilitySystemComponent()->DebugSetVitalByName(FName(TEXT("Health")), 35.0f);
	Bots[1]->UnequipWeapon();

	// Form Pack 1 [1, 2, 3] and Pack 2 [4, 5] while Alive == 24 (> 6)
	GS->DebugSetAliveTributeCount(24);
	TrustSub->SetTrust(1, 2, 0.72f);
	TrustSub->SetTrust(2, 1, 0.72f);
	TrustSub->SetTrust(1, 3, 0.72f);
	TrustSub->SetTrust(3, 1, 0.72f);
	TestTrue(TEXT("Formed Pack 1 [1,2]"), TrustSub->TryFormOrJoinAlliance(1, 2));
	TestTrue(TEXT("Expanded Pack 1 [1,2,3]"), TrustSub->TryFormOrJoinAlliance(1, 3));

	TrustSub->SetTrust(4, 5, 0.90f);
	TrustSub->SetTrust(5, 4, 0.90f);
	TestTrue(TEXT("Formed Pack 2 [4,5]"), TrustSub->TryFormOrJoinAlliance(4, 5));
	TestEqual(TEXT("2 active packs before endgame"), TrustSub->GetActivePacks().Num(), 2);

	// Enter Endgame Betrayal phase: AliveTributeCount = 6
	GS->DebugSetAliveTributeCount(6);
	TestTrue(TEXT("Endgame betrayal phase active at Alive == 6"), TrustSub->IsEndgameBetrayalPhaseActive());

	// Verify NO new organic alliances can form when Alive <= 6
	TrustSub->SetTrust(6, 7, 0.95f);
	TrustSub->SetTrust(7, 6, 0.95f);
	TestFalse(TEXT("New alliances blocked once Alive <= 6"), TrustSub->TryFormOrJoinAlliance(6, 7));

	// Step simulation at Alive == 6 -> verify trust decays faster for stronger Bot 1 -> wounded Bot 2 than vice versa
	const float Trust12Before = TrustSub->GetTrust(1, 2);
	const float Trust21Before = TrustSub->GetTrust(2, 1);
	TrustSub->ForceStepTrustSimulation(1.0f);
	const float Decay12 = Trust12Before - TrustSub->GetTrust(1, 2);
	const float Decay21 = Trust21Before - TrustSub->GetTrust(2, 1);
	TestTrue(TEXT("Endgame trust strictly decays at Alive == 6"), Decay12 > 0.01f && Decay21 > 0.01f);

	// Step until Pack 1 fractures organically via endgame betrayal (guaranteed within seconds)
	for (int32 Step = 0; Step < 20 && TrustSub->AreTributesAllied(1, 2); ++Step)
	{
		TrustSub->ForceStepTrustSimulation(0.50f);
	}
	TestFalse(TEXT("Pack 1 fractured cleanly under <= 6 endgame betrayal decay"), TrustSub->AreTributesAllied(1, 2));
	TestTrue(TEXT("At least one endgame betrayal recorded"), TrustSub->GetStats().TotalBetrayals >= 1);

	// Now test forced dissolution at Alive == 2 with a fresh high-trust pack [4, 5] (even at max trust 1.0!)
	GS->DebugSetAliveTributeCount(10);
	TrustSub->SetTrust(4, 5, 1.0f);
	TrustSub->SetTrust(5, 4, 1.0f);
	TestTrue(TEXT("Re-ensured Pack [4,5] active at max trust 1.0"), TrustSub->TryFormOrJoinAlliance(4, 5));
	TestTrue(TEXT("Tributes 4 & 5 allied before Alive == 2"), TrustSub->AreTributesAllied(4, 5));

	GS->DebugSetAliveTributeCount(2);
	TrustSub->ForceStepTrustSimulation(0.50f);
	TestEqual(TEXT("All active packs forcefully dissolved at Alive <= 2"), TrustSub->GetActivePacks().Num(), 0);
	TestFalse(TEXT("Final 2 tributes cannot remain allied (zero soft-lock)"), TrustSub->AreTributesAllied(4, 5));
	TestEqual(TEXT("Forced dissolution severs trust to -1.0"), TrustSub->GetTrust(4, 5), -1.0f, 0.0001f);
	TestTrue(TEXT("Forced dissolution stat incremented"), TrustSub->GetStats().TotalEndgameDissolutions >= 1);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

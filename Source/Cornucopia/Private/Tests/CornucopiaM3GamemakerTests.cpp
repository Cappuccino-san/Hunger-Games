#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AI/AISignificanceSubsystem.h"
#include "AI/EQS/CornucopiaEQS.h"
#include "AI/TributeAIController.h"
#include "Arena/ArenaHazardZoneActor.h"
#include "Arena/LootPickupActor.h"
#include "Character/TributeCharacter.h"
#include "Components/BoxComponent.h"
#include "Core/CornucopiaGameMode.h"
#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaTelemetrySubsystem.h"
#include "Core/CornucopiaTypes.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/WorldSettings.h"
#include "Gamemaker/GamemakerDirectorSubsystem.h"
#include "Gamemaker/HazardFirestormActor.h"
#include "Gamemaker/HazardToxicFogActor.h"
#include "Gamemaker/MuttationCharacter.h"
#include "Gamemaker/SponsorParachuteActor.h"
#include "HAL/FileManager.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
constexpr EAutomationTestFlags CornucopiaM3GamemakerTestFlags =
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

struct FScopedM3GamemakerTestWorld
{
	UWorld* World = nullptr;
	AActor* FloorActor = nullptr;
	ACornucopiaGameMode* GameMode = nullptr;
	ACornucopiaGameState* GameState = nullptr;
	AArenaHazardZoneActor* HazardZone = nullptr;
	UGamemakerDirectorSubsystem* GMDirector = nullptr;
	UCornucopiaTelemetrySubsystem* Telemetry = nullptr;

	FScopedM3GamemakerTestWorld(EMatchMode InMode = EMatchMode::Standard24, int32 InSeed = 1001)
	{
		UWorld::InitializationValues IVS = UWorld::InitializationValues()
		                                       .CreatePhysicsScene(true)
		                                       .ShouldSimulatePhysics(true)
		                                       .EnableTraceCollision(true)
		                                       .CreateNavigation(true)
		                                       .CreateAISystem(true);
		World = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld=*/false,
		                            FName(TEXT("CornucopiaM3GamemakerVerificationWorld")), nullptr, /*bAddToRoot=*/true,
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
			UBoxComponent* FloorBox = NewObject<UBoxComponent>(FloorActor, TEXT("M3GMTestFloorBox"));
			FloorBox->InitBoxExtent(FVector(55000.0f, 55000.0f, 50.0f));
			FloorBox->SetCollisionObjectType(ECC_WorldStatic);
			FloorBox->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			FloorBox->SetCollisionResponseToAllChannels(ECR_Block);
			FloorActor->SetRootComponent(FloorBox);
			FloorBox->RegisterComponent();
			FloorActor->SetActorLocation(FVector(0.0f, 0.0f, -50.0f));
		}

		FMatchConfiguration Config;
		Config.MatchSeed = InSeed;
		Config.MatchMode = InMode;
		if (GameState)
		{
			GameState->InitializeMatchState(Config, TEXT("GMTestArenaHash"), TEXT("ClassicHorn"),
			                                TEXT("GMTestLootHash"));
			GameState->BeginPodiumCountdown(0.0f);
		}

		HazardZone = World->SpawnActor<AArenaHazardZoneActor>(AArenaHazardZoneActor::StaticClass(), FVector::ZeroVector,
		                                                      FRotator::ZeroRotator, SpawnParams);
		if (HazardZone)
		{
			HazardZone->InitializeForMatch(InSeed, InMode);
		}

		GMDirector = World->GetSubsystem<UGamemakerDirectorSubsystem>();
		if (GMDirector)
		{
			GMDirector->InitializeForMatch(InSeed, InMode);
		}

		Telemetry = World->GetSubsystem<UCornucopiaTelemetrySubsystem>();
		if (Telemetry)
		{
			TMap<int32, FString> Tokens;
			Tokens.Add(0, TEXT("TOK_MockingjayPin"));
			Telemetry->BeginMatchSession(Config, TEXT("GMTestArenaHash"), TEXT("ClassicHorn"), TEXT("GMTestLootHash"),
			                             Tokens);
		}

		TickWorld(0.04f, 0.02f);

		// Ensure GameState is in ActiveMatch even if GameMode's OnArenaReady reset countdown to 60 s during TickWorld.
		if (GameState)
		{
			GameState->BeginPodiumCountdown(0.0f);
		}
	}

	~FScopedM3GamemakerTestWorld()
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

	ATributeCharacter* SpawnTribute(int32 TributeId, const FVector& Location, bool bAsAIBot = true)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		ATributeCharacter* Tribute = World->SpawnActor<ATributeCharacter>(ATributeCharacter::StaticClass(), Location,
		                                                                  FRotator::ZeroRotator, Params);
		if (!Tribute)
		{
			return nullptr;
		}
		Tribute->SetTributeId(TributeId);
		Tribute->SetIsAISimulatedTribute(bAsAIBot);
		Tribute->ReleaseFromPodium();
		if (bAsAIBot)
		{
			ATributeAIController* AICon = World->SpawnActor<ATributeAIController>(
			    ATributeAIController::StaticClass(), Location, FRotator::ZeroRotator, Params);
			if (AICon)
			{
				AICon->InitializeForMatch(1001, TributeId);
				AICon->Possess(Tribute);
			}
		}
		return Tribute;
	}

	void TickWorld(float TotalSeconds, float StepSeconds = 0.02f) const
	{
		if (!World)
		{
			return;
		}
		const int32 Steps = FMath::Max(1, FMath::CeilToInt(TotalSeconds / StepSeconds));
		for (int32 s = 0; s < Steps; ++s)
		{
			FApp::SetDeltaTime(StepSeconds);
			++GFrameCounter;
			World->Tick(LEVELTICK_All, StepSeconds);
		}
	}
};
} // namespace

// ============================================================================
// Test 1: DT_ZonePhases Collapse Curves (Standard24 & QuarterQuell48) + Out-of-Zone GAS DPS (Player & Tier-2)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM3ZoneCollapseAndGASDamageTest,
                                 "Cornucopia.M3.ZoneCollapseCurvesAndOutOfZoneGASDamage",
                                 CornucopiaM3GamemakerTestFlags)

bool FCornucopiaM3ZoneCollapseAndGASDamageTest::RunTest(const FString& /*Parameters*/)
{
	// 1. Standard24 curve verification (monotone collapse to 0 m at 1080 s)
	{
		FScopedM3GamemakerTestWorld Env(EMatchMode::Standard24, 1001);
		TestNotNull(TEXT("AArenaHazardZoneActor spawned"), Env.HazardZone);
		if (!Env.HazardZone)
		{
			return false;
		}

		TestEqual(TEXT("Standard24 loads 6 DT_ZonePhases rows"), Env.HazardZone->GetLoadedPhases().Num(), 6);

		Env.HazardZone->EvaluateZoneAtTime(0.0f, false);
		TestEqual(TEXT("Std24 t=0s Phase 0"), Env.HazardZone->GetCurrentPhaseIndex(), 0);
		TestTrue(TEXT("Std24 t=0s Radius == 512 m"),
		         FMath::IsNearlyEqual(Env.HazardZone->GetCurrentSafeRadiusMeters(), 512.0f, 0.25f));
		TestTrue(TEXT("Std24 t=0s EdgeDPS == 0.0"), FMath::IsNearlyZero(Env.HazardZone->GetCurrentEdgeDPS()));

		Env.HazardZone->EvaluateZoneAtTime(240.0f, false);
		TestTrue(TEXT("Std24 t=240s Radius == 420 m"),
		         FMath::IsNearlyEqual(Env.HazardZone->GetCurrentSafeRadiusMeters(), 420.0f, 0.5f));

		Env.HazardZone->EvaluateZoneAtTime(660.0f, false);
		TestTrue(TEXT("Std24 t=660s Radius == 150 m"),
		         FMath::IsNearlyEqual(Env.HazardZone->GetCurrentSafeRadiusMeters(), 150.0f, 0.5f));

		Env.HazardZone->EvaluateZoneAtTime(1080.0f, false);
		TestEqual(TEXT("Std24 t=1080s Phase 5"), Env.HazardZone->GetCurrentPhaseIndex(), 5);
		TestTrue(TEXT("Std24 t=1080s Radius == 0.0 m hard cap"),
		         FMath::IsNearlyEqual(Env.HazardZone->GetCurrentSafeRadiusMeters(), 0.0f, 0.05f));
		TestTrue(TEXT("Std24 t=1080s EdgeDPS == 25.0"),
		         FMath::IsNearlyEqual(Env.HazardZone->GetCurrentEdgeDPS(), 25.0f, 0.1f));
	}

	// 2. QuarterQuell48 accelerated curve + Out-of-Zone GAS DPS (including Tier-2 offscreen bot + toxic edge)
	{
		FScopedM3GamemakerTestWorld Env(EMatchMode::QuarterQuell48, 1001);
		TestNotNull(TEXT("QuarterQuell48 AArenaHazardZoneActor spawned"), Env.HazardZone);
		if (!Env.HazardZone)
		{
			return false;
		}

		// Jump to Phase 3 midpoint (t = 495 s -> radius ~175 m, EdgeDPS = 11.0)
		Env.HazardZone->EvaluateZoneAtTime(495.0f, true);
		TestEqual(TEXT("QQ48 t=495s Phase 3"), Env.HazardZone->GetCurrentPhaseIndex(), 3);
		TestTrue(TEXT("QQ48 t=495s EdgeDPS == 11.0"),
		         FMath::IsNearlyEqual(Env.HazardZone->GetCurrentEdgeDPS(), 11.0f, 0.1f));

		const FVector SafeCenter = Env.HazardZone->GetCurrentSafeCenter();
		const float SafeRadiusCm = Env.HazardZone->GetCurrentSafeRadiusCm();

		ATributeCharacter* InsideTribute =
		    Env.SpawnTribute(0, SafeCenter + FVector(200.0f, 0.0f, 95.0f), /*bAsAIBot=*/false);
		ATributeCharacter* OutsidePlayer =
		    Env.SpawnTribute(1, SafeCenter + FVector(SafeRadiusCm + 4500.0f, 0.0f, 95.0f), /*bAsAIBot=*/false);
		ATributeCharacter* OutsideTier2Bot =
		    Env.SpawnTribute(2, SafeCenter + FVector(-(SafeRadiusCm + 6000.0f), 0.0f, 95.0f), /*bAsAIBot=*/true);

		TestNotNull(TEXT("InsideTribute spawned"), InsideTribute);
		TestNotNull(TEXT("OutsidePlayer spawned"), OutsidePlayer);
		TestNotNull(TEXT("OutsideTier2Bot spawned"), OutsideTier2Bot);
		if (!InsideTribute || !OutsidePlayer || !OutsideTier2Bot)
		{
			return false;
		}

		// Force OutsideTier2Bot into simulated Tier-2 offscreen state (actor tick disabled!)
		OutsideTier2Bot->SetAISignificanceTier(EAISignificanceTier::Tier2_AbstractedOffscreen);
		OutsideTier2Bot->SetActorTickEnabled(false);

		const float InsideHpBefore = InsideTribute->GetTributeAttributeSet()->GetHealth();
		const float OutsideHpBefore = OutsidePlayer->GetTributeAttributeSet()->GetHealth();
		const float OutsideToxBefore = OutsidePlayer->GetTributeAttributeSet()->GetToxicity();
		const float Tier2HpBefore = OutsideTier2Bot->GetTributeAttributeSet()->GetHealth();

		const int32 Affected = Env.HazardZone->ApplyHazardDamagePulse(1.0f);
		TestEqual(TEXT("Exactly 2 outside tributes damaged by hazard pulse"), Affected, 2);

		TestTrue(TEXT("Inside tribute takes zero zone damage"),
		         FMath::IsNearlyEqual(InsideTribute->GetTributeAttributeSet()->GetHealth(), InsideHpBefore, 0.05f));
		TestFalse(
		    TEXT("Inside tribute does NOT have State.InHazard"),
		    InsideTribute->GetTributeAbilitySystemComponent()->HasMatchingGameplayTag(CornucopiaTags::State_InHazard));

		TestTrue(TEXT("Outside tribute takes ~11 HP zone damage"),
		         OutsidePlayer->GetTributeAttributeSet()->GetHealth() <= OutsideHpBefore - 10.0f);
		TestTrue(
		    TEXT("Outside tribute receives State.InHazard tag"),
		    OutsidePlayer->GetTributeAbilitySystemComponent()->HasMatchingGameplayTag(CornucopiaTags::State_InHazard));
		TestTrue(TEXT("QuarterQuell48 toxic edge increases Toxicity"),
		         OutsidePlayer->GetTributeAttributeSet()->GetToxicity() > OutsideToxBefore + 0.5f);

		TestTrue(TEXT("Tier-2 offscreen bot ALSO takes out-of-zone GAS damage"),
		         OutsideTier2Bot->GetTributeAttributeSet()->GetHealth() <= Tier2HpBefore - 10.0f);
		TestTrue(TEXT("Tier-2 offscreen bot receives State.InHazard tag"),
		         OutsideTier2Bot->GetTributeAbilitySystemComponent()->HasMatchingGameplayTag(
		             CornucopiaTags::State_InHazard));

		// Verify QQ48 collapses to 0.0 m at 1080 s
		Env.HazardZone->EvaluateZoneAtTime(1080.0f, true);
		TestTrue(TEXT("QQ48 t=1080s Radius == 0.0 m hard cap"),
		         FMath::IsNearlyEqual(Env.HazardZone->GetCurrentSafeRadiusMeters(), 0.0f, 0.05f));
		TestTrue(TEXT("QQ48 t=1080s EdgeDPS == 35.0"),
		         FMath::IsNearlyEqual(Env.HazardZone->GetCurrentEdgeDPS(), 35.0f, 0.1f));
	}

	return true;
}

// ============================================================================
// Test 2: Pure Time-Based Gamemaker Schedule (>= 180 s, Independent of Alive Count/Kills) & >= 300 s Firestorm Gate
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM3GamemakerStallThresholdsTest,
                                 "Cornucopia.M3.GamemakerTimeBasedScheduleAndFirestormGate",
                                 CornucopiaM3GamemakerTestFlags)

bool FCornucopiaM3GamemakerStallThresholdsTest::RunTest(const FString& /*Parameters*/)
{
	// 1. Standard24: Zero autonomous spawns before 180 s (even with clustering or long stall);
	//    deterministic time-based spawns at 180 s, 345 s, 510 s regardless of recent kills or alive count (> 1).
	{
		FScopedM3GamemakerTestWorld Env(EMatchMode::Standard24, 2001);
		TestNotNull(TEXT("Standard24 GamemakerDirector exists"), Env.GMDirector);
		if (!Env.GMDirector)
		{
			return false;
		}

		TestTrue(TEXT("Standard24 cadence == 165 s"),
		         FMath::IsNearlyEqual(Env.GMDirector->GetEventCadenceSeconds(), 165.0f, 0.01f));

		// Spawn 4 clustered tributes to prove clustering no longer causes early (< 180 s) spawns
		for (int32 i = 0; i < 4; ++i)
		{
			Env.SpawnTribute(i, FVector(3000.0f + i * 300.0f, 1500.0f, 95.0f), i > 0);
		}

		// Zero spawns before 180 s even with 170 s elapsed since last kill
		Env.GMDirector->SetLastEliminationMatchTimeForTest(0.0f);
		TestFalse(TEXT("Zero autonomous spawns at t=120 s (< 180 s)"),
		          Env.GMDirector->EvaluatePacing(120.0f).bTriggered);
		TestFalse(TEXT("Zero autonomous spawns at t=179 s (< 180 s)"),
		          Env.GMDirector->EvaluatePacing(179.0f).bTriggered);

		// First autonomous spawn at t = 180 s EVEN WITH a kill 1 second earlier (independent of stall timer!)
		Env.GMDirector->SetLastEliminationMatchTimeForTest(179.0f);
		const FGamemakerDispatchResult FirstEval = Env.GMDirector->EvaluatePacing(180.0f);
		TestTrue(TEXT("Standard24 triggers first autonomous event at t=180 s (3:00)"), FirstEval.bTriggered);
		TestTrue(TEXT("TriggerReason records TimeSchedule"), FirstEval.TriggerReason.Contains(TEXT("TimeSchedule")));
		TestNotEqual(TEXT("First 3:00 event is never GM_Firestorm"), FirstEval.EventRowName,
		             FName(TEXT("GM_Firestorm")));

		// Target location must be strictly inside the active safe zone
		if (Env.HazardZone)
		{
			const float DistCm =
			    static_cast<float>(FVector::Dist2D(FirstEval.TargetLocation, Env.HazardZone->GetCurrentSafeCenter()));
			TestTrue(TEXT("Autonomous event target lies inside active safe zone"),
			         DistCm <= Env.HazardZone->GetCurrentSafeRadiusCm());
		}

		// Must NOT trigger again before 180 + 165 = 345 s
		TestFalse(TEXT("No second spawn at t=340 s (< 345 s)"), Env.GMDirector->EvaluatePacing(340.0f).bTriggered);

		// Second deterministic spawn at t = 345 s
		Env.GMDirector->SetLastEliminationMatchTimeForTest(344.0f);
		const FGamemakerDispatchResult SecondEval = Env.GMDirector->EvaluatePacing(345.0f);
		TestTrue(TEXT("Standard24 triggers second autonomous event at t=345 s"), SecondEval.bTriggered);

		// Third deterministic spawn at t = 510 s
		const FGamemakerDispatchResult ThirdEval = Env.GMDirector->EvaluatePacing(510.0f);
		TestTrue(TEXT("Standard24 triggers third autonomous event at t=510 s"), ThirdEval.bTriggered);
	}

	// 2. QuarterQuell48: Tighter 120 s cadence starting at 180 s (180 s -> 300 s -> 420 s),
	//    and requires > 1 alive tribute (suppresses when only 1 tribute remains).
	{
		FScopedM3GamemakerTestWorld Env(EMatchMode::QuarterQuell48, 3001);
		TestNotNull(TEXT("QuarterQuell48 GamemakerDirector exists"), Env.GMDirector);
		if (!Env.GMDirector)
		{
			return false;
		}

		TestTrue(TEXT("QuarterQuell48 cadence == 120 s"),
		         FMath::IsNearlyEqual(Env.GMDirector->GetEventCadenceSeconds(), 120.0f, 0.01f));

		ATributeCharacter* T0 = Env.SpawnTribute(0, FVector(0.0f, 0.0f, 95.0f), false);
		ATributeCharacter* T1 = Env.SpawnTribute(1, FVector(6000.0f, 0.0f, 95.0f), true);
		TestNotNull(TEXT("T0 spawned"), T0);
		TestNotNull(TEXT("T1 spawned"), T1);

		TestFalse(TEXT("QQ48 zero spawns before 180 s"), Env.GMDirector->EvaluatePacing(175.0f).bTriggered);
		TestTrue(TEXT("QQ48 triggers at t=180 s with only 2 alive tributes"),
		         Env.GMDirector->EvaluatePacing(180.0f).bTriggered);
		TestFalse(TEXT("QQ48 waits 120 s cadence (t=295 s blocked)"),
		          Env.GMDirector->EvaluatePacing(295.0f).bTriggered);
		TestTrue(TEXT("QQ48 triggers second event at t=300 s"), Env.GMDirector->EvaluatePacing(300.0f).bTriggered);

		// Reduce to 1 alive tribute -> autonomous spawning must stop cleanly
		if (T1)
		{
			T1->Destroy();
		}
		TestFalse(TEXT("Autonomous Gamemaker does NOT trigger with <= 1 alive tribute"),
		          Env.GMDirector->EvaluatePacing(450.0f).bTriggered);
	}

	// 3. Autonomous GM_Firestorm 300 s (5:00) gate verification (< 300 s suppressed, >= 300 s eligible).
	{
		FScopedM3GamemakerTestWorld Env(EMatchMode::Standard24, 2002);
		Env.SpawnTribute(0, FVector(2000.0f, 1500.0f, 95.0f), false);
		Env.SpawnTribute(1, FVector(4500.0f, 1500.0f, 95.0f), true);

		// Sweep 20 seeds at t = 180 s & t = 295 s (< 300 s) -> GM_Firestorm must NEVER trigger autonomously
		int32 Pre300FirestormCount = 0;
		int32 Pre300TriggeredCount = 0;
		for (int32 Seed = 2100; Seed < 2120; ++Seed)
		{
			Env.GMDirector->InitializeForMatch(Seed, EMatchMode::Standard24);
			const FGamemakerDispatchResult PreEval = Env.GMDirector->EvaluatePacing(295.0f);
			if (PreEval.bTriggered)
			{
				++Pre300TriggeredCount;
				if (PreEval.EventRowName == FName(TEXT("GM_Firestorm")))
				{
					++Pre300FirestormCount;
				}
			}
		}
		TestEqual(TEXT("All 20 seeds trigger a non-Firestorm event at t=295 s"), Pre300TriggeredCount, 20);
		TestEqual(TEXT("Autonomous GM_Firestorm never triggers across 20 seeds at t < 300 s"), Pre300FirestormCount, 0);

		// Sweep 20 seeds at t = 360 s (>= 300 s) -> GM_Firestorm MUST be eligible and trigger autonomously
		int32 Post300FirestormCount = 0;
		for (int32 Seed = 2100; Seed < 2120; ++Seed)
		{
			Env.GMDirector->InitializeForMatch(Seed, EMatchMode::Standard24);
			const FGamemakerDispatchResult PostEval = Env.GMDirector->EvaluatePacing(360.0f);
			if (PostEval.bTriggered && PostEval.EventRowName == FName(TEXT("GM_Firestorm")))
			{
				++Post300FirestormCount;
			}
		}
		TestTrue(TEXT("Autonomous GM_Firestorm activates cleanly at t >= 300 s across 20 seeds"),
		         Post300FirestormCount > 0);
	}

	return true;
}

// ============================================================================
// Test 3: All 4 Core Gamemaker Events (+ AcidSquall) + JSON Telemetry Export
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM3GamemakerAllEventsAndTelemetryTest,
                                 "Cornucopia.M3.GamemakerAllEventsAndTelemetryExport", CornucopiaM3GamemakerTestFlags)

bool FCornucopiaM3GamemakerAllEventsAndTelemetryTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM3GamemakerTestWorld Env(EMatchMode::Standard24, 1042);
	if (!Env.GMDirector || !Env.HazardZone || !Env.Telemetry)
	{
		AddError(TEXT("Missing core M3.04 subsystems in test world"));
		return false;
	}

	ATributeCharacter* Victim = Env.SpawnTribute(0, FVector(4000.0f, 0.0f, 95.0f), /*bAsAIBot=*/false);
	TestNotNull(TEXT("Victim tribute spawned"), Victim);
	if (!Victim)
	{
		return false;
	}

	// 1. Firestorm
	{
		const float HpBefore = Victim->GetTributeAttributeSet()->GetHealth();
		const FGamemakerDispatchResult Res =
		    Env.GMDirector->ForceTriggerEvent(FName(TEXT("GM_Firestorm")), /*bUseExplicitLocation=*/true,
		                                      Victim->GetActorLocation(), TEXT("TestFirestorm"));
		TestTrue(TEXT("GM_Firestorm triggered"), Res.bTriggered);
		AHazardFirestormActor* Fire =
		    Res.SpawnedActors.Num() > 0 ? Cast<AHazardFirestormActor>(Res.SpawnedActors[0].Get()) : nullptr;
		TestNotNull(TEXT("AHazardFirestormActor spawned"), Fire);
		if (Fire)
		{
			const int32 HitCount = Fire->ApplyHazardPulse(1.0f);
			TestEqual(TEXT("Firestorm hits 1 tribute inside radius"), HitCount, 1);
			TestTrue(TEXT("Firestorm deals GAS burn damage"),
			         Victim->GetTributeAttributeSet()->GetHealth() < HpBefore - 10.0f);
			TestTrue(
			    TEXT("Firestorm grants State.InHazard"),
			    Victim->GetTributeAbilitySystemComponent()->HasMatchingGameplayTag(CornucopiaTags::State_InHazard));
			Fire->Destroy();
		}
	}

	// Restore HP for next event check
	Victim->GetTributeAbilitySystemComponent()->DebugSetVitalByName(FName(TEXT("Health")), 100.0f);
	Victim->GetTributeAbilitySystemComponent()->DebugSetVitalByName(FName(TEXT("Toxicity")), 0.0f);

	// 2. Toxic Fog
	{
		const float HpBefore = Victim->GetTributeAttributeSet()->GetHealth();
		const FGamemakerDispatchResult Res =
		    Env.GMDirector->ForceTriggerEvent(FName(TEXT("GM_ToxicFog")), /*bUseExplicitLocation=*/true,
		                                      Victim->GetActorLocation(), TEXT("TestToxicFog"));
		TestTrue(TEXT("GM_ToxicFog triggered"), Res.bTriggered);
		AHazardToxicFogActor* Fog =
		    Res.SpawnedActors.Num() > 0 ? Cast<AHazardToxicFogActor>(Res.SpawnedActors[0].Get()) : nullptr;
		TestNotNull(TEXT("AHazardToxicFogActor spawned"), Fog);
		if (Fog)
		{
			const int32 HitCount = Fog->ApplyFogPulse(1.0f);
			TestEqual(TEXT("ToxicFog hits 1 tribute"), HitCount, 1);
			TestTrue(TEXT("ToxicFog deals GAS damage"),
			         Victim->GetTributeAttributeSet()->GetHealth() < HpBefore - 5.0f);
			TestTrue(TEXT("ToxicFog increases Toxicity"), Victim->GetTributeAttributeSet()->GetToxicity() >= 5.0f);
			Fog->Destroy();
		}
	}

	// 3. Muttation Pack (3 fast predatory hounds)
	{
		const int32 AliveBefore = Env.GameState->GetAliveTributeCount();
		const FGamemakerDispatchResult Res =
		    Env.GMDirector->ForceTriggerEvent(FName(TEXT("GM_MuttationPack")), /*bUseExplicitLocation=*/true,
		                                      Victim->GetActorLocation(), TEXT("TestMuttation"));
		TestTrue(TEXT("GM_MuttationPack triggered"), Res.bTriggered);
		TestEqual(TEXT("Muttation pack spawns exactly 3 hounds"), Res.SpawnedActors.Num(), 3);

		AMuttationCharacter* Hound0 =
		    Res.SpawnedActors.Num() > 0 ? Cast<AMuttationCharacter>(Res.SpawnedActors[0].Get()) : nullptr;
		TestNotNull(TEXT("Hound 0 is AMuttationCharacter"), Hound0);
		if (Hound0)
		{
			TestTrue(TEXT("Muttation hound runs faster than tribute sprint (> 640 cm/s)"),
			         Hound0->GetCharacterMovement()->MaxWalkSpeed > ATributeCharacter::SprintSpeedCmPerSec);

			// Move Hound 0 into bite range and verify GAS bite deals damage + Bleed
			Hound0->SetActorLocation(Victim->GetActorLocation() + FVector(120.0f, 0.0f, 0.0f));
			const float HpBeforeBite = Victim->GetTributeAttributeSet()->GetHealth();
			const bool bBit = Hound0->TryExecuteBite(Victim);
			TestTrue(TEXT("Muttation hound bite lands"), bBit);
			TestTrue(TEXT("Muttation bite reduces victim HP"),
			         Victim->GetTributeAttributeSet()->GetHealth() < HpBeforeBite - 10.0f);
			TestTrue(TEXT("Muttation bite applies BleedRate"), Victim->GetTributeAttributeSet()->GetBleedRate() > 0.5f);

			// Slaying a hound via GAS must NOT decrement AliveTributeCount
			UTributeAbilitySystemComponent* HoundASC =
			    Cast<UTributeAbilitySystemComponent>(Hound0->GetAbilitySystemComponent());
			TestNotNull(TEXT("Hound exposes GAS ASC"), HoundASC);
			if (HoundASC)
			{
				HoundASC->ApplyDamageViaGAS(200.0f, CornucopiaTags::Damage_Melee_Heavy, Victim, Victim);
				TestTrue(TEXT("Hound dies when slain via GAS"), Hound0->IsDead());
				TestEqual(TEXT("Slaying a Muttation Hound never corrupts AliveTributeCount"),
				          Env.GameState->GetAliveTributeCount(), AliveBefore);
			}
		}
	}

	// 4. Silver Parachute Sponsor Drop (chime + compass beacon + contested loot on touchdown)
	{
		const FVector DropTarget = Victim->GetActorLocation() + FVector(1800.0f, 0.0f, 0.0f);
		const FGamemakerDispatchResult Res = Env.GMDirector->ForceTriggerEvent(
		    FName(TEXT("GM_SponsorDrop")), /*bUseExplicitLocation=*/true, DropTarget, TEXT("TestSponsorDrop"));
		TestTrue(TEXT("GM_SponsorDrop triggered"), Res.bTriggered);
		ASponsorParachuteActor* Drop =
		    Res.SpawnedActors.Num() > 0 ? Cast<ASponsorParachuteActor>(Res.SpawnedActors[0].Get()) : nullptr;
		TestNotNull(TEXT("ASponsorParachuteActor spawned"), Drop);
		if (Drop)
		{
			TestTrue(TEXT("Sponsor Drop emitted audible/hearing chime"), Drop->HasEmittedSponsorChime());

			FVector CompassLoc;
			bool bCompassLanded = false;
			TestTrue(TEXT("GamemakerDirector exposes active Sponsor Drop location for compass HUD"),
			         Env.GMDirector->GetActiveSponsorDropLocation(CompassLoc, bCompassLanded));
			TestFalse(TEXT("Sponsor Drop starts airborne before touchdown"), bCompassLanded);

			const int32 SpawnedLoot = Drop->ForceTouchdownAndSpawnSupplies();
			TestTrue(TEXT("Sponsor Drop spawns >= 2 contested supplies on touchdown"), SpawnedLoot >= 2);
			TestTrue(TEXT("Sponsor Drop reports HasLanded == true"), Drop->HasLanded());
		}
	}

	// 5. Acid Squall (5th row in DT_GamemakerEvents.csv)
	{
		const FGamemakerDispatchResult Res = Env.GMDirector->ForceTriggerEvent(
		    FName(TEXT("GM_AcidSquall")), /*bUseExplicitLocation=*/true,
		    Victim->GetActorLocation() + FVector(3000.0f, 0.0f, 0.0f), TEXT("TestAcidSquall"));
		TestTrue(TEXT("GM_AcidSquall triggered"), Res.bTriggered);
	}

	// Force a zone phase transition and export telemetry JSON to verify GamemakerTriggers & GamemakerEvents arrays
	Env.HazardZone->ForceZonePhase(3);

	FString ExportPath;
	const bool bExported = Env.Telemetry->FinalizeAndExportJson(0, 320.0f, ExportPath, TEXT("_m304_test"));
	TestTrue(TEXT("Telemetry JSON exported cleanly"), bExported);

	FString JsonText;
	TestTrue(TEXT("Exported telemetry JSON readable"), FFileHelper::LoadFileToString(JsonText, *ExportPath));

	TSharedPtr<FJsonObject> RootObj;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
	TestTrue(TEXT("Exported telemetry JSON valid"), FJsonSerializer::Deserialize(Reader, RootObj) && RootObj.IsValid());
	if (RootObj.IsValid())
	{
		const TArray<TSharedPtr<FJsonValue>>* TriggersArr = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* EventsArr = nullptr;
		TestTrue(TEXT("JSON contains GamemakerTriggers array"),
		         RootObj->TryGetArrayField(TEXT("GamemakerTriggers"), TriggersArr));
		TestTrue(TEXT("JSON contains GamemakerEvents array"),
		         RootObj->TryGetArrayField(TEXT("GamemakerEvents"), EventsArr));
		if (TriggersArr)
		{
			TestEqual(TEXT("GamemakerTriggers recorded all 5 dispatched Gamemaker events"), TriggersArr->Num(), 5);
		}
		if (EventsArr)
		{
			TestTrue(TEXT("GamemakerEvents includes both Gamemaker triggers and zone phase transitions (>= 6)"),
			         EventsArr->Num() >= 6);
		}
	}

	// Clean up temporary test JSON so Saved/Telemetry stays tidy
	IFileManager::Get().Delete(*ExportPath);
	return true;
}

// ============================================================================
// Test 4: Zone ForcePhase, AI Controller Safe-Zone Sync, & EQS ZoneSafety Scoring
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM3ZoneForcePhaseAndEQSTest, "Cornucopia.M3.ZoneForcePhaseAndEQSAwareness",
                                 CornucopiaM3GamemakerTestFlags)

bool FCornucopiaM3ZoneForcePhaseAndEQSTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM3GamemakerTestWorld Env(EMatchMode::Standard24, 1007);
	if (!Env.HazardZone || !Env.GameState)
	{
		return false;
	}

	const bool bForced = Env.HazardZone->ForceZonePhase(4);
	TestTrue(TEXT("ForceZonePhase(4) succeeded"), bForced);
	TestEqual(TEXT("GameState synced to ActiveZonePhaseIndex == 4"), Env.GameState->GetActiveZonePhaseIndex(), 4);
	TestTrue(TEXT("Phase 4 start radius == 150 m"),
	         FMath::IsNearlyEqual(Env.HazardZone->GetCurrentSafeRadiusMeters(), 150.0f, 0.5f));

	const FVector LiveCenter = Env.HazardZone->GetCurrentSafeCenter();
	const float LiveRadiusCm = Env.HazardZone->GetCurrentSafeRadiusCm();

	ATributeCharacter* Bot = Env.SpawnTribute(1, LiveCenter + FVector(LiveRadiusCm + 2500.0f, 0.0f, 95.0f), true);
	TestNotNull(TEXT("AI Bot spawned"), Bot);
	ATributeAIController* AICon = Bot ? Cast<ATributeAIController>(Bot->GetController()) : nullptr;
	TestNotNull(TEXT("ATributeAIController attached"), AICon);
	if (!AICon)
	{
		return false;
	}

	TestTrue(TEXT("AIController queries live AArenaHazardZoneActor radius"),
	         FMath::IsNearlyEqual(AICon->GetCurrentSafeZoneRadiusCm(), LiveRadiusCm, 1.0f));
	TestTrue(TEXT("AIController queries live AArenaHazardZoneActor center"),
	         FVector::Dist2D(AICon->GetCurrentSafeZoneCenter(), LiveCenter) < 1.0f);

	const float InsideScore = FCornucopiaEQSEvaluator::EvaluateZoneSafetyScore(
	    Env.World, LiveCenter + FVector(1000.0f, 0.0f, 0.0f), LiveRadiusCm);
	const float OutsideScore = FCornucopiaEQSEvaluator::EvaluateZoneSafetyScore(
	    Env.World, LiveCenter + FVector(LiveRadiusCm + 5000.0f, 0.0f, 0.0f), LiveRadiusCm);
	TestTrue(TEXT("EQS ZoneSafety scores inside-ring strictly higher than outside-ring"),
	         InsideScore > OutsideScore + 0.5f);

	return true;
}

// ============================================================================
// Test 5: Muttation Aggro, Autonomous Pursuit & Bite + Storm-Kill Victory Detection
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM3MuttationAggroAndStormVictoryTest,
                                 "Cornucopia.M3.MuttationAggroPursuitAndStormVictory", CornucopiaM3GamemakerTestFlags)

bool FCornucopiaM3MuttationAggroAndStormVictoryTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM3GamemakerTestWorld Env(EMatchMode::Standard24, 1088);
	if (!Env.GameMode || !Env.GameState || !Env.GMDirector)
	{
		AddError(TEXT("Missing GameMode/GameState/GMDirector in test harness"));
		return false;
	}

	// Headless guard must always bypass Main Menu during UE Automation runs
	TestTrue(TEXT("GameMode::ShouldBypassMainMenu() returns true in headless automation tests"),
	         Env.GameMode->ShouldBypassMainMenu());

	// 1. Muttation Aggro, Autonomous Pursuit, Bite + Bleed & Immediate Re-Acquisition on Target Death
	ATributeCharacter* PlayerTribute = Env.SpawnTribute(0, FVector(0.0f, 0.0f, 95.0f), /*bAsAIBot=*/false);
	ATributeCharacter* DeadDecoy = Env.SpawnTribute(1, FVector(150.0f, 0.0f, 95.0f), /*bAsAIBot=*/false);
	ATributeCharacter* FarSurvivor = Env.SpawnTribute(2, FVector(1600.0f, 0.0f, 95.0f), /*bAsAIBot=*/false);
	TestNotNull(TEXT("Player tribute spawned"), PlayerTribute);
	TestNotNull(TEXT("Dead decoy tribute spawned"), DeadDecoy);
	TestNotNull(TEXT("Far survivor tribute spawned"), FarSurvivor);
	if (!PlayerTribute || !DeadDecoy || !FarSurvivor)
	{
		return false;
	}

	// Kill DeadDecoy right next to the hound spawn so we prove Muttations strictly ignore State.Dead tributes
	DeadDecoy->GetTributeAbilitySystemComponent()->ApplyDamageViaGAS(500.0f, CornucopiaTags::Damage_Melee_Heavy,
	                                                                 PlayerTribute, PlayerTribute);
	TestTrue(TEXT("Dead decoy is dead before hound spawns"), DeadDecoy->IsDead());

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AMuttationCharacter* Hound = Env.World->SpawnActor<AMuttationCharacter>(
	    AMuttationCharacter::StaticClass(), FVector(520.0f, 0.0f, 60.0f), FRotator(0.0f, 180.0f, 0.0f), SpawnParams);
	TestNotNull(TEXT("AMuttationCharacter spawned"), Hound);
	if (!Hound)
	{
		return false;
	}

	Hound->InitializeHound(0, 60.0f, 110.0f, 18.0f, /*InPreferredTarget=*/nullptr);
	TestEqual(TEXT("Hound immediately ignores DeadDecoy and locks onto nearest living PlayerTribute"),
	          Hound->GetCurrentTargetTribute(), PlayerTribute);

	const float StartDist =
	    static_cast<float>(FVector::Dist2D(Hound->GetActorLocation(), PlayerTribute->GetActorLocation()));
	const float HpBeforePursuit = PlayerTribute->GetTributeAttributeSet()->GetHealth();

	// Tick world autonomously for 2.2 s so hound closes 520 cm and lands an autonomous GAS bite + Bleed
	Env.TickWorld(2.2f, 0.05f);

	const float EndDist =
	    static_cast<float>(FVector::Dist2D(Hound->GetActorLocation(), PlayerTribute->GetActorLocation()));
	TestTrue(TEXT("Muttation hound actively closed distance during autonomous pursuit"), EndDist < StartDist - 150.0f);
	TestTrue(TEXT("Muttation hound landed >= 1 autonomous bite in Tick"), Hound->GetTotalBitesLanded() >= 1);
	TestTrue(TEXT("Muttation autonomous bite reduced living tribute HP"),
	         PlayerTribute->GetTributeAttributeSet()->GetHealth() < HpBeforePursuit - 10.0f);
	TestTrue(TEXT("Muttation autonomous bite applied BleedRate"),
	         PlayerTribute->GetTributeAttributeSet()->GetBleedRate() > 0.5f);

	// Kill FarSurvivor with storm (Damage.Hazard.Zone) when AliveTributeCount == 2 -> PlayerTribute (ID 0) wins!
	Hound->Destroy();
	PlayerTribute->GetTributeAbilitySystemComponent()->DebugSetVitalByName(FName(TEXT("Health")), 100.0f);
	PlayerTribute->GetTributeAbilitySystemComponent()->DebugSetVitalByName(FName(TEXT("BleedRate")), 0.0f);
	Env.GameState->DebugSetAliveTributeCount(2);
	TestEqual(TEXT("MatchPhase is ActiveMatch before final storm kill"), Env.GameState->GetMatchPhase(),
	          EMatchPhase::ActiveMatch);

	FarSurvivor->GetTributeAbilitySystemComponent()->ApplyDamageViaGAS(500.0f, CornucopiaTags::Damage_Hazard_Zone,
	                                                                   nullptr, Env.HazardZone);
	// Minimal test worlds spawn ACornucopiaGameMode without World->SetGameMode(), so dispatch NotifyTributeEliminated
	// directly when GetAuthGameMode() is null to exercise the exact GameMode storm-kill victory path.
	if (!Env.World->GetAuthGameMode<ACornucopiaGameMode>())
	{
		Env.GameMode->NotifyTributeEliminated(FarSurvivor, nullptr, Env.HazardZone, CornucopiaTags::Damage_Hazard_Zone);
	}
	TestTrue(TEXT("Last enemy died to Damage.Hazard.Zone (storm)"), FarSurvivor->IsDead());
	TestEqual(TEXT("AliveTributeCount decremented to 1 after storm kill"), Env.GameState->GetAliveTributeCount(), 1);
	TestEqual(TEXT("GameState immediately transitioned to MatchEnded on final storm kill"),
	          Env.GameState->GetMatchPhase(), EMatchPhase::MatchEnded);
	TestEqual(TEXT("GameState recorded sole surviving PlayerTribute (ID 0) as VictorTributeId"),
	          Env.GameState->GetVictorTributeId(), 0);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

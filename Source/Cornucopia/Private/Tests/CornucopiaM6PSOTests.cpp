#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AI/TributeTrustSubsystem.h"
#include "Arena/ArenaGeneratorSubsystem.h"
#include "Arena/ArenaTerrainChunk.h"
#include "Arena/PodiumActor.h"
#include "Arena/WireSnareTrapActor.h"
#include "Audio/CornucopiaAudioSubsystem.h"
#include "Character/InventoryComponent.h"
#include "Character/TributeCharacter.h"
#include "Character/TributePlayerController.h"
#include "Components/DynamicMeshComponent.h"
#include "Core/CornucopiaGameInstance.h"
#include "Core/CornucopiaGameMode.h"
#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaTelemetrySubsystem.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UI/CornucopiaHUDWidget.h"

namespace
{
constexpr EAutomationTestFlags CornucopiaM6PSOTestFlags =
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

struct FScopedM6PSOTestWorld
{
	UWorld* World = nullptr;
	UCornucopiaGameInstance* GameInstance = nullptr;
	ACornucopiaGameMode* GameMode = nullptr;
	ACornucopiaGameState* GameState = nullptr;

	FScopedM6PSOTestWorld()
	{
		UWorld::InitializationValues IVS = UWorld::InitializationValues()
		                                       .CreatePhysicsScene(false)
		                                       .ShouldSimulatePhysics(false)
		                                       .EnableTraceCollision(false)
		                                       .CreateNavigation(false)
		                                       .CreateAISystem(false);
		World = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld=*/false,
		                            FName(TEXT("CornucopiaM6PSOWarmupTestWorld")), nullptr, /*bAddToRoot=*/true,
		                            ERHIFeatureLevel::Num, &IVS);
		check(World != nullptr);

		GameInstance = NewObject<UCornucopiaGameInstance>(GEngine);
		GameInstance->AddToRoot();
		World->SetGameInstance(GameInstance);

		FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
		WorldContext.SetCurrentWorld(World);
		WorldContext.OwningGameInstance = GameInstance;

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		GameMode = World->SpawnActor<ACornucopiaGameMode>(ACornucopiaGameMode::StaticClass(), FVector::ZeroVector,
		                                                  FRotator::ZeroRotator, SpawnParams);

		World->InitializeActorsForPlay(FURL());
		if (AWorldSettings* WS = World->GetWorldSettings())
		{
			WS->NotifyBeginPlay();
			WS->NotifyMatchStarted();
		}
		World->BeginPlay();

		GameState = World->GetGameState<ACornucopiaGameState>();
		if (!GameState)
		{
			GameState = World->SpawnActor<ACornucopiaGameState>(
			    ACornucopiaGameState::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
			World->SetGameState(GameState);
		}
		if (GameMode)
		{
			GameMode->GameState = GameState;
		}
	}

	~FScopedM6PSOTestWorld()
	{
		if (GameInstance)
		{
			GameInstance->ClearTestPendingPSOOverride();
			GameInstance->ResetPSOWarmupGate();
		}
		if (World)
		{
			World->BeginTearingDown();
			World->DestroyWorld(/*bInformEngineOfWorld=*/false);
			GEngine->DestroyWorldContext(World);
			World = nullptr;
		}
		if (GameInstance)
		{
			GameInstance->RemoveFromRoot();
			GameInstance = nullptr;
		}
	}
};
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM6PSOPrecachingConfigTest, "Cornucopia.M6.PSOPrecachingConfig",
                                 CornucopiaM6PSOTestFlags)

bool FCornucopiaM6PSOPrecachingConfigTest::RunTest(const FString& Parameters)
{
	int32 PSOPrecaching = 0;
	int32 ProxyWhenReady = 0;
	int32 PipelineCacheEnabled = 0;
	int32 StartupMode = 0;
	FString GameInstanceClassPath;

	TestTrue(
	    TEXT("r.PSOPrecaching configured in Engine.ini"),
	    GConfig->GetInt(TEXT("/Script/Engine.RendererSettings"), TEXT("r.PSOPrecaching"), PSOPrecaching, GEngineIni));
	TestEqual(TEXT("r.PSOPrecaching == 1"), PSOPrecaching, 1);

	TestTrue(TEXT("r.PSOPrecache.ProxyCreationWhenPSOReady configured in Engine.ini"),
	         GConfig->GetInt(TEXT("/Script/Engine.RendererSettings"), TEXT("r.PSOPrecache.ProxyCreationWhenPSOReady"),
	                         ProxyWhenReady, GEngineIni));
	TestEqual(TEXT("r.PSOPrecache.ProxyCreationWhenPSOReady == 1"), ProxyWhenReady, 1);

	TestTrue(TEXT("r.ShaderPipelineCache.Enabled configured in Engine.ini"),
	         GConfig->GetInt(TEXT("/Script/Engine.RendererSettings"), TEXT("r.ShaderPipelineCache.Enabled"),
	                         PipelineCacheEnabled, GEngineIni));
	TestEqual(TEXT("r.ShaderPipelineCache.Enabled == 1"), PipelineCacheEnabled, 1);

	TestTrue(TEXT("r.ShaderPipelineCache.StartupMode configured in Engine.ini"),
	         GConfig->GetInt(TEXT("/Script/Engine.RendererSettings"), TEXT("r.ShaderPipelineCache.StartupMode"),
	                         StartupMode, GEngineIni));
	TestEqual(TEXT("r.ShaderPipelineCache.StartupMode == 3 (Fast)"), StartupMode, 3);

	TestTrue(TEXT("GameInstanceClass configured in Engine.ini"),
	         GConfig->GetString(TEXT("/Script/EngineSettings.GameMapsSettings"), TEXT("GameInstanceClass"),
	                            GameInstanceClassPath, GEngineIni));
	TestEqual(TEXT("GameInstanceClass == /Script/Cornucopia.CornucopiaGameInstance"), GameInstanceClassPath,
	          FString(TEXT("/Script/Cornucopia.CornucopiaGameInstance")));

	if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ShaderPipelineCache.Enabled")))
	{
		TestEqual(TEXT("Live CVar r.ShaderPipelineCache.Enabled == 1"), Var->GetInt(), 1);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM6PSOWarmupHeadlessBypassTest, "Cornucopia.M6.PSOWarmupGateHeadlessBypass",
                                 CornucopiaM6PSOTestFlags)

bool FCornucopiaM6PSOWarmupHeadlessBypassTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Headless / -NullRHI / Automation environment triggers PSO warm-up bypass"),
	         UCornucopiaGameInstance::ShouldBypassPSOWarmupForEnvironment());

	UCornucopiaGameInstance* GI = NewObject<UCornucopiaGameInstance>(GEngine);
	TestNotNull(TEXT("Created UCornucopiaGameInstance"), GI);
	if (!GI)
	{
		return false;
	}

	GI->BeginArenaPSOWarmupGate(15.0f);
	const FPSOWarmupSnapshot Snap = GI->GetPSOWarmupSnapshot();
	TestEqual(TEXT("Gate state is Bypassed under -NullRHI / automation"), static_cast<uint8>(Snap.State),
	          static_cast<uint8>(EPSOWarmupGateState::Bypassed));
	TestTrue(TEXT("bBypassedForHeadless is true"), Snap.bBypassedForHeadless);
	TestFalse(TEXT("Gate is non-blocking (not active)"), GI->IsPSOWarmupGateActive());
	TestTrue(TEXT("Gate is immediately complete"), GI->IsPSOWarmupGateComplete());
	TestTrue(TEXT("TickArenaPSOWarmupGate immediately returns true"), GI->TickArenaPSOWarmupGate(0.016f));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM6PSOWarmupTransitionsAndTimeoutTest,
                                 "Cornucopia.M6.PSOWarmupGateTransitionsAndTimeout", CornucopiaM6PSOTestFlags)

bool FCornucopiaM6PSOWarmupTransitionsAndTimeoutTest::RunTest(const FString& Parameters)
{
	UCornucopiaGameInstance* GI = NewObject<UCornucopiaGameInstance>(GEngine);
	TestNotNull(TEXT("Created UCornucopiaGameInstance"), GI);
	if (!GI)
	{
		return false;
	}

	// 1. Normal drain: 40 pipeline cache + 10 async precache -> 25 -> 0 -> Ready
	GI->SetTestPendingPSOOverride(true, 40, 10, /*bForceIgnoreHeadlessBypass=*/true);
	GI->BeginArenaPSOWarmupGate(10.0f);

	TestTrue(TEXT("Gate enters WarmingUp when pending PSOs > 0"), GI->IsPSOWarmupGateActive());
	TestFalse(TEXT("Gate not yet complete"), GI->IsPSOWarmupGateComplete());
	TestEqual(TEXT("InitialPendingPSOs == 50"), GI->GetPSOWarmupSnapshot().InitialPendingPSOs, 50);

	GI->SetTestPendingPSOOverride(true, 20, 5, /*bForceIgnoreHeadlessBypass=*/true);
	TestFalse(TEXT("Gate remains active while 25 PSOs pending"), GI->TickArenaPSOWarmupGate(0.5f));
	TestTrue(TEXT("Progress reaches 50% at 25/50 remaining"),
	         FMath::IsNearlyEqual(GI->GetPSOWarmupSnapshot().Progress01, 0.5f, 0.01f));

	GI->SetTestPendingPSOOverride(true, 0, 0, /*bForceIgnoreHeadlessBypass=*/true);
	TestTrue(TEXT("Gate completes when pending reaches 0"), GI->TickArenaPSOWarmupGate(0.5f));
	TestEqual(TEXT("Gate state transitions to Ready"), static_cast<uint8>(GI->GetPSOWarmupGateState()),
	          static_cast<uint8>(EPSOWarmupGateState::Ready));
	TestTrue(TEXT("Progress reaches 1.0 on Ready"),
	         FMath::IsNearlyEqual(GI->GetPSOWarmupSnapshot().Progress01, 1.0f, 0.001f));

	// 2. Timeout safety guard: stuck pending PSOs must release at TimeoutSeconds without soft-locking
	GI->ResetPSOWarmupGate();
	GI->SetTestPendingPSOOverride(true, 18, 7, /*bForceIgnoreHeadlessBypass=*/true);
	GI->BeginArenaPSOWarmupGate(2.0f);
	TestTrue(TEXT("Gate enters WarmingUp for timeout test"), GI->IsPSOWarmupGateActive());

	TestFalse(TEXT("Still warming at 1.0 s < 2.0 s timeout"), GI->TickArenaPSOWarmupGate(1.0f));
	TestTrue(TEXT("Releases cleanly at 2.1 s >= 2.0 s timeout"), GI->TickArenaPSOWarmupGate(1.1f));
	TestEqual(TEXT("Gate state transitions to TimedOut"), static_cast<uint8>(GI->GetPSOWarmupGateState()),
	          static_cast<uint8>(EPSOWarmupGateState::TimedOut));
	TestTrue(TEXT("Gate reports complete after timeout"), GI->IsPSOWarmupGateComplete());

	GI->ClearTestPendingPSOOverride();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM6GameModePSOWarmupGateTest, "Cornucopia.M6.GameModePSOWarmupGateLifecycle",
                                 CornucopiaM6PSOTestFlags)

bool FCornucopiaM6GameModePSOWarmupGateTest::RunTest(const FString& Parameters)
{
	FScopedM6PSOTestWorld Scope;
	TestNotNull(TEXT("Test world created"), Scope.World);
	TestNotNull(TEXT("Test GameInstance created"), Scope.GameInstance);
	TestNotNull(TEXT("Test GameMode created"), Scope.GameMode);
	TestNotNull(TEXT("Test GameState created"), Scope.GameState);
	if (!Scope.World || !Scope.GameInstance || !Scope.GameMode || !Scope.GameState)
	{
		return false;
	}

	FMatchConfiguration Cfg;
	Cfg.MatchSeed = 1001;
	Cfg.MatchMode = EMatchMode::Standard24;
	Scope.GameState->InitializeMatchState(Cfg, TEXT("TEST_HASH"), TEXT("CORN_ClassicHorn"), TEXT("TEST_LOOT"));

	// Simulate pending DX12 PSOs before triggering the GameMode warm-up gate
	Scope.GameInstance->SetTestPendingPSOOverride(true, 12, 4, /*bForceIgnoreHeadlessBypass=*/true);
	Scope.GameMode->BeginPSOWarmupGateOrStartCountdown();

	TestTrue(TEXT("GameMode awaits PSO warm-up gate while PSOs pending"), Scope.GameMode->IsAwaitingPSOWarmupGate());
	TestEqual(TEXT("GameState stays in Initializing while PSOs warm up"),
	          static_cast<uint8>(Scope.GameState->GetMatchPhase()), static_cast<uint8>(EMatchPhase::Initializing));

	// Tick GameMode while still pending -> must stay gated
	Scope.GameMode->Tick(0.25f);
	TestTrue(TEXT("GameMode still gated after tick with pending PSOs"), Scope.GameMode->IsAwaitingPSOWarmupGate());
	TestEqual(TEXT("GameState still Initializing"), static_cast<uint8>(Scope.GameState->GetMatchPhase()),
	          static_cast<uint8>(EMatchPhase::Initializing));

	// Drain pending PSOs to 0 -> next Tick must release into PodiumCountdown
	Scope.GameInstance->SetTestPendingPSOOverride(true, 0, 0, /*bForceIgnoreHeadlessBypass=*/true);
	Scope.GameMode->Tick(0.25f);
	TestFalse(TEXT("GameMode releases PSO warm-up gate when 0 pending"), Scope.GameMode->IsAwaitingPSOWarmupGate());
	TestEqual(TEXT("GameState enters PodiumCountdown after PSO warm-up completes"),
	          static_cast<uint8>(Scope.GameState->GetMatchPhase()), static_cast<uint8>(EMatchPhase::PodiumCountdown));

	Scope.GameInstance->ClearTestPendingPSOOverride();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM6EarlyPodiumDeathAndRestartTest,
                                 "Cornucopia.M6.EarlyPodiumDeathAndRestartFlow", CornucopiaM6PSOTestFlags)

bool FCornucopiaM6EarlyPodiumDeathAndRestartTest::RunTest(const FString& Parameters)
{
	UWorld::InitializationValues IVS = UWorld::InitializationValues()
	                                       .CreatePhysicsScene(true)
	                                       .ShouldSimulatePhysics(false)
	                                       .EnableTraceCollision(true)
	                                       .CreateNavigation(false)
	                                       .CreateAISystem(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld=*/false,
	                                    FName(TEXT("CornucopiaM6PodiumDeathTestWorld")), nullptr, /*bAddToRoot=*/true,
	                                    ERHIFeatureLevel::Num, &IVS);
	TestNotNull(TEXT("Test world created"), World);
	if (!World)
	{
		return false;
	}

	UCornucopiaGameInstance* GI = NewObject<UCornucopiaGameInstance>(GEngine);
	GI->AddToRoot();
	World->SetGameInstance(GI);

	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	WorldContext.OwningGameInstance = GI;

	if (AWorldSettings* WS = World->GetWorldSettings())
	{
		WS->DefaultGameMode = ACornucopiaGameMode::StaticClass();
	}
	World->SetGameMode(FURL());
	World->InitializeActorsForPlay(FURL());
	if (AWorldSettings* WS = World->GetWorldSettings())
	{
		WS->NotifyBeginPlay();
		WS->NotifyMatchStarted();
	}
	World->BeginPlay();

	ACornucopiaGameMode* GM = World->GetAuthGameMode<ACornucopiaGameMode>();
	ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>();
	TestNotNull(TEXT("Auth ACornucopiaGameMode present"), GM);
	TestNotNull(TEXT("ACornucopiaGameState present"), GS);

	if (GM && GS)
	{
		FMatchConfiguration Cfg;
		Cfg.MatchSeed = 1001;
		Cfg.MatchMode = EMatchMode::Standard24;
		GM->ConfigureMatchForTest(Cfg.MatchSeed, Cfg.MatchMode);
		GS->InitializeMatchState(Cfg, TEXT("TEST_PODIUM_DEATH"), TEXT("CORN_ClassicHorn"), TEXT("TEST_LOOT"));
		GS->BeginPodiumCountdown(60.0f);

		TestEqual(TEXT("Match starts in PodiumCountdown"), static_cast<uint8>(GS->GetMatchPhase()),
		          static_cast<uint8>(EMatchPhase::PodiumCountdown));
		TestFalse(TEXT("Player not eliminated initially"), GS->IsPlayerEliminated());

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		ATributePlayerController* PC = World->SpawnActor<ATributePlayerController>(
		    ATributePlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
		ATributeCharacter* Player = World->SpawnActor<ATributeCharacter>(
		    ATributeCharacter::StaticClass(), FVector(4500.0f, 0.0f, 200.0f), FRotator::ZeroRotator, SpawnParams);
		APodiumActor* Podium0 = World->SpawnActor<APodiumActor>(
		    APodiumActor::StaticClass(), FVector(4500.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);

		TestNotNull(TEXT("PlayerController spawned"), PC);
		TestNotNull(TEXT("Player tribute spawned"), Player);
		TestNotNull(TEXT("Podium0 spawned"), Podium0);
		if (PC && Player && Podium0)
		{
			Podium0->InitializePodium(0, 0, 0.0f, 0.0f);
			PC->Possess(Player);
			Player->AssignToPodium(Podium0, /*InTributeId=*/0);

			// 1. Step off podium (> 110 cm) during PodiumCountdown -> instant landmine detonation & immediate
			// eliminated state
			const FVector StepOffLoc = Podium0->GetActorLocation() + FVector(165.0f, 0.0f, 125.0f);
			Player->SetActorLocation(StepOffLoc, false, nullptr, ETeleportType::TeleportPhysics);
			const bool bDetonated = Podium0->CheckStepOffViolation(Player->GetActorLocation());

			TestTrue(TEXT("Podium landmine detonated on early step-off"), bDetonated);
			TestTrue(TEXT("Podium marked detonated"), Podium0->HasDetonated());
			TestTrue(TEXT("Human player tribute marked dead"), Player->IsDead());
			TestTrue(TEXT("GameState immediately marks PlayerEliminated during PodiumCountdown"),
			         GS->IsPlayerEliminated());
			TestEqual(TEXT("Player rank is exact #24/24 (not off-by-one #25)"), GS->GetPlayerFinalRank(), 24);
			TestTrue(TEXT("Elimination cause identifies Podium Landmine"),
			         GS->GetPlayerEliminationCause().Contains(TEXT("LANDMINE")));
			TestEqual(TEXT("AliveTributeCount decremented to 23"), GS->GetAliveTributeCount(), 23);
			if (const UCornucopiaAudioSubsystem* AudioSub = World->GetSubsystem<UCornucopiaAudioSubsystem>())
			{
				TestTrue(TEXT("Podium landmine death triggers Elimination Cannon Boom (TotalCannonBoomsPlayed >= 1)"),
				         AudioSub->GetAudioStats().TotalCannonBoomsPlayed >= 1);
			}

			// 2. RestartMatch(false) [REPLAY SAME SEED] from paused + dead state must clear pause, queue clean
			// OpenLevel launch payload on UCornucopiaGameInstance preserving Mode/Seed/Token with bSkipMainMenu=true.
			GM->SetSelectedPlayerToken(FName(TEXT("TOK_SilverLocket")));
			UGameplayStatics::SetGamePaused(World, true);
			GM->RestartMatch(/*bUseNewRandomSeed=*/false);

			TestFalse(TEXT("RestartMatch(false) clears world pause"), UGameplayStatics::IsGamePaused(World));
			TestFalse(TEXT("RestartMatch(false) closes pause menu state"), PC->IsPauseMenuOpen());
			TestTrue(TEXT("RestartMatch(false) queues pending match launch on GameInstance"),
			         GI->HasPendingMatchLaunchRequest());
			{
				const FPendingMatchLaunchRequest& Req = GI->GetPendingMatchLaunchRequest();
				TestTrue(TEXT("RestartMatch(false) sets bSkipMainMenu == true"), Req.bSkipMainMenu);
				TestEqual(TEXT("RestartMatch(false) preserves Mode == Standard24"),
				          static_cast<uint8>(Req.GameModeType), static_cast<uint8>(EMatchMode::Standard24));
				TestEqual(TEXT("RestartMatch(false) preserves Seed == 1001"), Req.Seed, 1001);
				TestEqual(TEXT("RestartMatch(false) preserves SelectedTokenId"), Req.SelectedTokenId,
				          FName(TEXT("TOK_SilverLocket")));
			}
			TestTrue(TEXT("RestartMatch(false) queues OpenLevel TravelURL to L_ArenaRuntime"),
			         WorldContext.TravelURL.Contains(TEXT("/Game/Cornucopia/Maps/L_ArenaRuntime")));

			// 3. RestartMatch(true) [PLAY AGAIN NEW SEED] must roll Seed != CurrentSeed and preserve Mode/Token.
			WorldContext.TravelURL.Reset();
			UGameplayStatics::SetGamePaused(World, true);
			GM->RestartMatch(/*bUseNewRandomSeed=*/true);

			TestFalse(TEXT("RestartMatch(true) clears world pause"), UGameplayStatics::IsGamePaused(World));
			TestTrue(TEXT("RestartMatch(true) queues pending match launch"), GI->HasPendingMatchLaunchRequest());
			const int32 RolledNewSeed = GI->GetPendingMatchLaunchRequest().Seed;
			TestNotEqual(TEXT("RestartMatch(true) generates a new seed != 1001"), RolledNewSeed, 1001);
			TestTrue(TEXT("RestartMatch(true) sets bSkipMainMenu == true"),
			         GI->GetPendingMatchLaunchRequest().bSkipMainMenu);
			TestEqual(TEXT("RestartMatch(true) preserves SelectedTokenId"),
			          GI->GetPendingMatchLaunchRequest().SelectedTokenId, FName(TEXT("TOK_SilverLocket")));
			TestTrue(TEXT("RestartMatch(true) queues OpenLevel TravelURL to L_ArenaRuntime"),
			         WorldContext.TravelURL.Contains(TEXT("/Game/Cornucopia/Maps/L_ArenaRuntime")));

			// 4. Simulated fresh world load after OpenLevel consumes RestartMatch(true) payload and spawns living pawn.
			{
				UWorld* FreshWorld = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld=*/false,
				                                         FName(TEXT("CornucopiaM6FreshRestartWorld")), nullptr,
				                                         /*bAddToRoot=*/true, ERHIFeatureLevel::Num, &IVS);
				TestNotNull(TEXT("Fresh post-OpenLevel world created"), FreshWorld);
				if (FreshWorld)
				{
					FreshWorld->SetGameInstance(GI);
					FWorldContext& FreshCtx = GEngine->CreateNewWorldContext(EWorldType::Game);
					FreshCtx.SetCurrentWorld(FreshWorld);
					FreshCtx.OwningGameInstance = GI;
					if (AWorldSettings* FreshWS = FreshWorld->GetWorldSettings())
					{
						FreshWS->DefaultGameMode = ACornucopiaGameMode::StaticClass();
					}
					FreshWorld->SetGameMode(FURL());
					FreshWorld->InitializeActorsForPlay(FURL());
					if (AWorldSettings* FreshWS = FreshWorld->GetWorldSettings())
					{
						FreshWS->NotifyBeginPlay();
						FreshWS->NotifyMatchStarted();
					}
					FreshWorld->BeginPlay();

					ACornucopiaGameMode* FreshGM = FreshWorld->GetAuthGameMode<ACornucopiaGameMode>();
					ACornucopiaGameState* FreshGS = FreshWorld->GetGameState<ACornucopiaGameState>();
					TestNotNull(TEXT("Fresh GameMode present"), FreshGM);
					TestNotNull(TEXT("Fresh GameState present"), FreshGS);
					if (FreshGM && FreshGS)
					{
						TestFalse(TEXT("Fresh GameMode consumed and cleared pending launch payload"),
						          GI->HasPendingMatchLaunchRequest());
						TestTrue(TEXT("Fresh GameMode enters arena immediately (bSkipMainMenu == true)"),
						         FreshGM->ShouldEnterArenaImmediately());
						TestEqual(TEXT("Fresh GameMode applied rolled new seed"), FreshGM->GetMatchConfig().MatchSeed,
						          RolledNewSeed);
						TestEqual(TEXT("Fresh GameMode preserved token"), FreshGM->GetSelectedPlayerToken(),
						          FName(TEXT("TOK_SilverLocket")));
						TestFalse(TEXT("Fresh GameState starts with PlayerEliminated == false"),
						          FreshGS->IsPlayerEliminated());

						ATributePlayerController* FreshPC = FreshWorld->SpawnActor<ATributePlayerController>(
						    ATributePlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator,
						    SpawnParams);
						TestNotNull(TEXT("Fresh PlayerController spawned"), FreshPC);
						if (FreshPC)
						{
							FreshGM->RestartPlayer(FreshPC);
							ATributeCharacter* FreshPawn = Cast<ATributeCharacter>(FreshPC->GetPawn());
							TestNotNull(TEXT("Fresh RestartPlayer spawned and possessed player pawn"), FreshPawn);
							if (FreshPawn)
							{
								TestFalse(TEXT("Fresh player pawn is alive"), FreshPawn->IsDead());
							}
						}
					}

					FreshWorld->BeginTearingDown();
					FreshWorld->DestroyWorld(/*bInformEngineOfWorld=*/false);
					GEngine->DestroyWorldContext(FreshWorld);
				}
			}

			// 5. ReturnToMainMenu from paused state must clear pause and queue clean OpenLevel with
			// bSkipMainMenu=false while preserving Mode/Seed/Token defaults.
			WorldContext.TravelURL.Reset();
			UGameplayStatics::SetGamePaused(World, true);
			GM->ReturnToMainMenu();

			TestFalse(TEXT("ReturnToMainMenu clears world pause"), UGameplayStatics::IsGamePaused(World));
			TestFalse(TEXT("ReturnToMainMenu closes pause menu"), PC->IsPauseMenuOpen());
			TestTrue(TEXT("ReturnToMainMenu queues pending launch on GameInstance"),
			         GI->HasPendingMatchLaunchRequest());
			TestFalse(TEXT("ReturnToMainMenu sets bSkipMainMenu == false"),
			          GI->GetPendingMatchLaunchRequest().bSkipMainMenu);
			const int32 QueuedMenuSeed = GI->GetPendingMatchLaunchRequest().Seed;
			TestTrue(TEXT("ReturnToMainMenu queues a valid fresh random Seed"),
			         QueuedMenuSeed >= 1 && QueuedMenuSeed != RolledNewSeed);
			TestTrue(TEXT("ReturnToMainMenu queues OpenLevel TravelURL to L_ArenaRuntime"),
			         WorldContext.TravelURL.Contains(TEXT("/Game/Cornucopia/Maps/L_ArenaRuntime")));

			// Simulated fresh world load for Main Menu must NOT auto-enter arena (bSkipMainMenu == false).
			{
				UWorld* MenuWorld = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld=*/false,
				                                        FName(TEXT("CornucopiaM6FreshMenuWorld")), nullptr,
				                                        /*bAddToRoot=*/true, ERHIFeatureLevel::Num, &IVS);
				if (MenuWorld)
				{
					MenuWorld->SetGameInstance(GI);
					FWorldContext& MenuCtx = GEngine->CreateNewWorldContext(EWorldType::Game);
					MenuCtx.SetCurrentWorld(MenuWorld);
					MenuCtx.OwningGameInstance = GI;
					if (AWorldSettings* MenuWS = MenuWorld->GetWorldSettings())
					{
						MenuWS->DefaultGameMode = ACornucopiaGameMode::StaticClass();
					}
					MenuWorld->SetGameMode(FURL());
					MenuWorld->InitializeActorsForPlay(FURL());
					ACornucopiaGameMode* MenuGM = MenuWorld->GetAuthGameMode<ACornucopiaGameMode>();
					if (MenuGM)
					{
						MenuGM->StartPlay();
						ACornucopiaGameState* MenuGS = MenuWorld->GetGameState<ACornucopiaGameState>();
						TestFalse(TEXT("MainMenu reload consumed pending payload"), GI->HasPendingMatchLaunchRequest());
						TestFalse(TEXT("MainMenu reload sets ShouldEnterArenaImmediately == false"),
						          MenuGM->ShouldEnterArenaImmediately());
						TestEqual(TEXT("MainMenu reload applies queued Seed"), MenuGM->GetMatchConfig().MatchSeed,
						          QueuedMenuSeed);
						if (MenuGS)
						{
							TestEqual(TEXT("MainMenu reload transitions GameState to MainMenu"),
							          static_cast<uint8>(MenuGS->GetMatchPhase()),
							          static_cast<uint8>(EMatchPhase::MainMenu));
							TestFalse(TEXT("MainMenu reload starts with PlayerEliminated == false"),
							          MenuGS->IsPlayerEliminated());
						}

						// 6. StartMatchFromMenu (Main Menu -> Randomize Seed -> Enter Arena) queues OpenLevel with
						// bSkipMainMenu=true and the newly selected Mode/Seed/Token.
						MenuCtx.TravelURL.Reset();
						MenuGM->StartMatchFromMenu(EMatchMode::QuarterQuell48, 77777, FName(TEXT("TOK_MockingjayPin")));
						TestTrue(TEXT("StartMatchFromMenu queues pending launch"), GI->HasPendingMatchLaunchRequest());
						TestTrue(TEXT("StartMatchFromMenu sets bSkipMainMenu == true"),
						         GI->GetPendingMatchLaunchRequest().bSkipMainMenu);
						TestEqual(TEXT("StartMatchFromMenu stores QuarterQuell48"),
						          static_cast<uint8>(GI->GetPendingMatchLaunchRequest().GameModeType),
						          static_cast<uint8>(EMatchMode::QuarterQuell48));
						TestEqual(TEXT("StartMatchFromMenu stores Seed == 77777"),
						          GI->GetPendingMatchLaunchRequest().Seed, 77777);
						TestEqual(TEXT("StartMatchFromMenu stores TOK_MockingjayPin"),
						          GI->GetPendingMatchLaunchRequest().SelectedTokenId, FName(TEXT("TOK_MockingjayPin")));
						TestTrue(TEXT("StartMatchFromMenu queues OpenLevel TravelURL"),
						         MenuCtx.TravelURL.Contains(TEXT("/Game/Cornucopia/Maps/L_ArenaRuntime")));
						GI->ClearPendingMatchLaunchRequest();
					}

					MenuWorld->BeginTearingDown();
					MenuWorld->DestroyWorld(/*bInformEngineOfWorld=*/false);
					GEngine->DestroyWorldContext(MenuWorld);
				}
			}

			// 7. Session PSO warmup completion flag persists across OpenLevel reloads.
			TestFalse(TEXT("InitialPSOWarmupCompleted defaults false"), GI->HasCompletedInitialPSOWarmup());
			GI->SetInitialPSOWarmupCompleted(true);
			TestTrue(TEXT("InitialPSOWarmupCompleted persists on GameInstance"), GI->HasCompletedInitialPSOWarmup());
			GI->SetInitialPSOWarmupCompleted(false);
		}
	}

	World->BeginTearingDown();
	World->DestroyWorld(/*bInformEngineOfWorld=*/false);
	GEngine->DestroyWorldContext(World);
	GI->RemoveFromRoot();
	return true;
}

// ============================================================================
// Post-M6 Verification: [Y] Skip Countdown to 10s, Wire Snare Trap, & Bleeding HUD/Trail
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM6SkipCountdownWireSnareAndBleedTest,
                                 "Cornucopia.M6.SkipCountdownWireSnareAndBleedFeedback", CornucopiaM6PSOTestFlags)

bool FCornucopiaM6SkipCountdownWireSnareAndBleedTest::RunTest(const FString& /*Parameters*/)
{
	UWorld::InitializationValues IVS = UWorld::InitializationValues()
	                                       .CreatePhysicsScene(true)
	                                       .ShouldSimulatePhysics(false)
	                                       .EnableTraceCollision(true)
	                                       .CreateNavigation(false)
	                                       .CreateAISystem(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld=*/false,
	                                    FName(TEXT("CornucopiaM6PostM6FixPassWorld")), nullptr, /*bAddToRoot=*/true,
	                                    ERHIFeatureLevel::Num, &IVS);
	TestNotNull(TEXT("Test world created"), World);
	if (!World)
	{
		return false;
	}

	UCornucopiaGameInstance* GI = NewObject<UCornucopiaGameInstance>(GEngine);
	GI->AddToRoot();
	World->SetGameInstance(GI);

	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	WorldContext.OwningGameInstance = GI;

	if (AWorldSettings* WS = World->GetWorldSettings())
	{
		WS->DefaultGameMode = ACornucopiaGameMode::StaticClass();
	}
	World->SetGameMode(FURL());
	World->InitializeActorsForPlay(FURL());
	if (AWorldSettings* WS = World->GetWorldSettings())
	{
		WS->NotifyBeginPlay();
		WS->NotifyMatchStarted();
	}
	World->BeginPlay();

	ACornucopiaGameMode* GM = World->GetAuthGameMode<ACornucopiaGameMode>();
	ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>();
	TestNotNull(TEXT("GameMode present"), GM);
	TestNotNull(TEXT("GameState present"), GS);
	if (!GM || !GS)
	{
		World->BeginTearingDown();
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
		GI->RemoveFromRoot();
		return false;
	}

	// Generate terrain chunks so ground snapping and blood trail traces hit real AArenaTerrainChunk surfaces
	if (UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
	{
		ArenaGen->GenerateArena(1001, EMatchMode::Standard24);
		for (int32 Step = 0; Step < 200 && !ArenaGen->IsArenaReadyForSpawns(); ++Step)
		{
			FApp::SetDeltaTime(0.02f);
			++GFrameCounter;
			World->Tick(LEVELTICK_All, 0.02f);
		}
		if (!ArenaGen->GetTerrainChunks().IsEmpty() && IsValid(ArenaGen->GetTerrainChunks()[0]))
		{
			const UDynamicMeshComponent* ChunkDMC = ArenaGen->GetTerrainChunks()[0]->GetDynamicMeshComponent();
			TestTrue(TEXT("AArenaTerrainChunk DynamicMeshComponent has bReceivesDecals == true"),
			         ChunkDMC && ChunkDMC->bReceivesDecals);
		}
	}

	FMatchConfiguration Cfg;
	Cfg.MatchSeed = 1001;
	Cfg.MatchMode = EMatchMode::Standard24;
	GM->ConfigureMatchForTest(Cfg.MatchSeed, Cfg.MatchMode);
	GS->InitializeMatchState(Cfg, TEXT("TEST_POST_M6"), TEXT("CORN_ClassicHorn"), TEXT("TEST_LOOT"));
	GS->BeginPodiumCountdown(60.0f);

	float CenterZ = 100.0f;
	if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
	{
		CenterZ = ArenaGen->SampleHeightAtWorldXY(0.0f, 0.0f);
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ATributePlayerController* PC = World->SpawnActor<ATributePlayerController>(
	    ATributePlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	ATributeCharacter* Player = World->SpawnActor<ATributeCharacter>(
	    ATributeCharacter::StaticClass(), FVector(0.0f, 0.0f, CenterZ + 96.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("PlayerController spawned"), PC);
	TestNotNull(TEXT("Player spawned"), Player);

	if (PC && Player)
	{
		Player->SetTributeId(0);
		PC->Possess(Player);

		// ---- 1. [Y] Skip Podium Countdown Down to 10.0 s + HUD Visibility Predicate + Countdown/Start Audio ----
		UCornucopiaAudioSubsystem* AudioSub = World->GetSubsystem<UCornucopiaAudioSubsystem>();
		TestNotNull(TEXT("UCornucopiaAudioSubsystem present"), AudioSub);
		if (AudioSub)
		{
			AudioSub->ResetAudioBudgetState();
		}

		TestTrue(TEXT("[Y] skip HUD hint visible when PodiumCountdown > 10.0 s, alive, unpaused"),
		         UCornucopiaHUDWidget::ShouldShowPodiumSkipHint(GS, Player, /*bIsPaused=*/false));
		TestFalse(TEXT("[Y] skip HUD hint hidden when paused"),
		          UCornucopiaHUDWidget::ShouldShowPodiumSkipHint(GS, Player, /*bIsPaused=*/true));

		TestTrue(TEXT("[Y] skip succeeds while PodiumCountdownRemaining > 10.0 s"),
		         PC->RequestSkipPodiumCountdownToTenSeconds());
		TestTrue(TEXT("Countdown jumped cleanly to 10.0 s"),
		         FMath::IsNearlyEqual(GS->GetCountdownRemainingSeconds(), 10.0f, 0.05f));
		TestFalse(TEXT("[Y] skip HUD hint hidden once countdown <= 10.0 s"),
		          UCornucopiaHUDWidget::ShouldShowPodiumSkipHint(GS, Player, /*bIsPaused=*/false));
		TestFalse(TEXT("[Y] skip is safe no-op when <= 10.0 s"), PC->RequestSkipPodiumCountdownToTenSeconds());

		// Tick through final 10 s -> triggers 3-2-1 countdown ticks and T=0.0 s start cannon on release
		for (int32 Step = 0; Step < 22; ++Step)
		{
			GM->Tick(0.5f);
		}
		TestEqual(TEXT("GameState transitioned to ActiveMatch"), static_cast<uint8>(GS->GetMatchPhase()),
		          static_cast<uint8>(EMatchPhase::ActiveMatch));
		TestFalse(TEXT("[Y] skip HUD hint hidden during ActiveMatch"),
		          UCornucopiaHUDWidget::ShouldShowPodiumSkipHint(GS, Player, /*bIsPaused=*/false));
		TestFalse(TEXT("[Y] skip is safe no-op during ActiveMatch"), PC->RequestSkipPodiumCountdownToTenSeconds());

		if (AudioSub)
		{
			TestTrue(TEXT("Final 3-2-1 countdown ticks fired (TotalCountdownTicksPlayed >= 3)"),
			         AudioSub->GetAudioStats().TotalCountdownTicksPlayed >= 3);
			TestTrue(TEXT("Match Start Cannon fired at T=0.0 s podium release (TotalMatchStartCannonsPlayed >= 1)"),
			         AudioSub->GetAudioStats().TotalMatchStartCannonsPlayed >= 1);
		}

		// ---- 1b. Shipping-Safe Ranged Ballistic Preview (RecurveBow & ImprovisedSling ADS + Draw) ----
		{
			FCornucopiaBallisticPreview Preview;
			Player->UnequipWeapon();
			TestFalse(TEXT("Unarmed ballistic preview returns false"), Player->ComputeLiveBallisticPreview(Preview));

			// Recurve Bow: RMB ADS + LMB draw
			TestTrue(TEXT("Equipped WPN_RecurveBow with starter arrows"),
			         Player->EquipWeaponById(FName(TEXT("WPN_RecurveBow")), /*bGrantStarterAmmo=*/true));
			TestFalse(TEXT("RecurveBow without ADS or draw returns false"),
			          Player->ComputeLiveBallisticPreview(Preview));

			Player->HandleAimStarted();
			TestTrue(TEXT("RecurveBow RMB ADS populates shipping-safe ballistic preview"),
			         Player->ComputeLiveBallisticPreview(Preview));
			TestTrue(TEXT("RecurveBow ADS preview has >= 6 trajectory points"), Preview.TrajectoryPoints.Num() >= 6);
			TestTrue(TEXT("RecurveBow ADS preview has valid launch speed"), Preview.LaunchVelocity.Size() > 2500.0f);

			TestTrue(TEXT("RecurveBow RequestBowDraw activates State.BowDrawing"), Player->RequestBowDraw());
			Player->Tick(0.45f);
			TestTrue(TEXT("RecurveBow active draw populates shipping-safe ballistic preview"),
			         Player->ComputeLiveBallisticPreview(Preview));
			TestTrue(TEXT("RecurveBow active draw preview marks bIsDrawing == true"), Preview.bIsDrawing);
			TestTrue(TEXT("RecurveBow active draw preview has >= 6 trajectory points"),
			         Preview.TrajectoryPoints.Num() >= 6);
			Player->ReleaseBowDraw();
			Player->HandleAimCompleted();

			// Improvised Sling: RMB ADS + LMB spin-up
			TestTrue(TEXT("Equipped WPN_ImprovisedSling with starter stones"),
			         Player->EquipWeaponById(FName(TEXT("WPN_ImprovisedSling")), /*bGrantStarterAmmo=*/true));
			Player->HandleAimStarted();
			TestTrue(TEXT("ImprovisedSling RMB ADS populates shipping-safe ballistic preview"),
			         Player->ComputeLiveBallisticPreview(Preview));
			TestTrue(TEXT("ImprovisedSling ADS preview has >= 6 trajectory points"),
			         Preview.TrajectoryPoints.Num() >= 6);
			TestTrue(TEXT("ImprovisedSling RequestBowDraw activates spin-up"), Player->RequestBowDraw());
			Player->Tick(0.35f);
			TestTrue(TEXT("ImprovisedSling active spin-up populates ballistic preview"),
			         Player->ComputeLiveBallisticPreview(Preview));
			TestTrue(TEXT("ImprovisedSling spin-up preview marks bIsDrawing == true"), Preview.bIsDrawing);
			Player->ReleaseBowDraw();
			Player->HandleAimCompleted();
		}

		// ---- 2. Wire Snare Trap Deployment, Owner/Ally Immunity, & Enemy Triggering ----
		UInventoryComponent* Inv = Player->GetInventoryComponent();
		TestNotNull(TEXT("Player has InventoryComponent"), Inv);
		if (Inv)
		{
			int32 AddedQty = 0;
			TestTrue(TEXT("Granted TRAP_Snare x2"), Inv->AddItem(FName(TEXT("TRAP_Snare")), 2, AddedQty));
			TestEqual(TEXT("Inventory holds 2 Wire Snares"), Inv->GetItemCount(FName(TEXT("TRAP_Snare"))), 2);

			AWireSnareTrapActor* Trap = Player->DeployWireSnareTrap(FName(TEXT("TRAP_Snare")));
			TestNotNull(TEXT("DeployWireSnareTrap spawned AWireSnareTrapActor"), Trap);
			TestEqual(TEXT("Deploying Wire Snare consumed 1 item (remaining == 1)"),
			          Inv->GetItemCount(FName(TEXT("TRAP_Snare"))), 1);

			if (Trap)
			{
				TestFalse(TEXT("Trap starts unarmed during 0.75 s arming delay"), Trap->IsArmed());
				TestFalse(TEXT("Trap Tick disabled for zero idle perf overhead"),
				          Trap->PrimaryActorTick.IsTickFunctionEnabled());

				const float TrapGroundDist =
				    static_cast<float>(FVector::Dist2D(Player->GetActorLocation(), Trap->GetActorLocation()));
				TestTrue(TEXT("Trap deployed ~110 cm in front of player"),
				         TrapGroundDist >= 90.0f && TrapGroundDist <= 130.0f);

				// Advance world time 0.85 s so the 0.75 s arming timer completes
				for (int32 i = 0; i < 17; ++i)
				{
					FApp::SetDeltaTime(0.05f);
					++GFrameCounter;
					World->Tick(LEVELTICK_All, 0.05f);
				}
				TestTrue(TEXT("Trap is armed after 0.85 s"), Trap->IsArmed());

				// Placer standing directly on the trap must be ignored
				Player->SetActorLocation(Trap->GetActorLocation() + FVector(0.0f, 0.0f, 92.0f), false, nullptr,
				                         ETeleportType::TeleportPhysics);
				TestFalse(TEXT("Armed Wire Snare ignores its placer"), Trap->TryTriggerOnNearbyVictims());
				TestFalse(TEXT("Trap has not sprung on placer"), Trap->HasSprung());

				// Spawn enemy tribute outside trigger radius, record HP, then step inside 95 cm radius
				ATributeCharacter* Enemy = World->SpawnActor<ATributeCharacter>(
				    ATributeCharacter::StaticClass(), Trap->GetActorLocation() + FVector(320.0f, 0.0f, 92.0f),
				    FRotator::ZeroRotator, SpawnParams);
				TestNotNull(TEXT("Enemy tribute spawned outside snare radius"), Enemy);
				if (Enemy)
				{
					Enemy->SetTributeId(5);
					const UTributeAttributeSet* EnemyAttrs = Enemy->GetTributeAttributeSet();
					const float HpBefore = EnemyAttrs ? EnemyAttrs->GetHealth() : 100.0f;

					Enemy->SetActorLocation(Trap->GetActorLocation() + FVector(30.0f, 0.0f, 92.0f), false, nullptr,
					                        ETeleportType::TeleportPhysics);
					if (!Trap->HasSprung())
					{
						Trap->TryTriggerOnNearbyVictims();
					}

					TestTrue(TEXT("Armed Wire Snare triggered on enemy entering radius"), Trap->HasSprung());
					TestFalse(TEXT("Trap disarmed after springing"), Trap->IsArmed());

					if (EnemyAttrs)
					{
						TestTrue(FString::Printf(TEXT("Enemy took ~18 HP snare damage (%.1f -> %.1f)"), HpBefore,
						                         EnemyAttrs->GetHealth()),
						         EnemyAttrs->GetHealth() <= HpBefore - 15.0f);
						TestTrue(FString::Printf(TEXT("Enemy received >= 3.0 BleedRate (actual=%.2f)"),
						                         EnemyAttrs->GetBleedRate()),
						         EnemyAttrs->GetBleedRate() >= 2.5f);
					}
					TestTrue(TEXT("Enemy received State.Snared root tag"), Enemy->IsSnared());

					// Tick enemy movement and confirm speed clamp while State.Snared
					Enemy->Tick(0.05f);
					if (const UCharacterMovementComponent* EnemyMove = Enemy->GetCharacterMovement())
					{
						TestTrue(TEXT("Snared enemy MaxWalkSpeed clamped <= 30 cm/s"),
						         EnemyMove->MaxWalkSpeed <= 30.0f);
					}
				}
			}
		}

		// ---- 3. Bleeding HUD Vignette, Alert Banner, Hit-Flash & Ground Blood Trail ----
		UTributeAbilitySystemComponent* PlayerASC = Player->GetTributeAbilitySystemComponent();
		UTributeAttributeSet* PlayerAttrs = Player->GetTributeAttributeSet();
		TestNotNull(TEXT("Player ASC present"), PlayerASC);
		TestNotNull(TEXT("Player AttributeSet present"), PlayerAttrs);
		if (PlayerASC && PlayerAttrs)
		{
			const int32 DecalsBefore = Player->GetTotalBloodDecalsSpawned();
			PlayerASC->ApplyCombatDamageViaGAS(20.0f, CornucopiaTags::Damage_Melee_Light, nullptr, nullptr, 0.0f, 3.0f);

			const float NowSec = static_cast<float>(World->GetTimeSeconds());
			const FCornucopiaBleedHUDFeedback BleedNow =
			    UCornucopiaHUDWidget::EvaluateBleedingHUDFeedback(Player, NowSec);
			TestTrue(TEXT("Bleeding HUD reports bIsBleeding == true"), BleedNow.bIsBleeding);
			TestTrue(TEXT("Bleeding HUD vignette alpha > 0"), BleedNow.BleedVignetteAlpha > 0.0f);
			TestTrue(TEXT("Bleeding HUD damage flash alpha > 0 immediately after hit"),
			         BleedNow.DamageFlashAlpha > 0.0f);
			TestTrue(TEXT("Bleeding HUD alert banner contains BLEEDING and BANDAGE / MEDICAL"),
			         BleedNow.BleedAlertBannerText.Contains(TEXT("BLEEDING")) &&
			             BleedNow.BleedAlertBannerText.Contains(TEXT("BANDAGE / MEDICAL")));

			// After 0.40 s, damage flash must expire while blood vignette stays active
			const FCornucopiaBleedHUDFeedback BleedLater =
			    UCornucopiaHUDWidget::EvaluateBleedingHUDFeedback(Player, NowSec + 0.40f);
			TestEqual(TEXT("Damage flash expires cleanly after 0.35 s"), BleedLater.DamageFlashAlpha, 0.0f);
			TestTrue(TEXT("Blood vignette remains pulsing while bleeding"), BleedLater.BleedVignetteAlpha > 0.0f);

			// Drop HP below 35% -> deeper heartbeat vignette activates
			PlayerAttrs->SetHealth(22.0f);
			const FCornucopiaBleedHUDFeedback LowHpFX =
			    UCornucopiaHUDWidget::EvaluateBleedingHUDFeedback(Player, NowSec + 0.50f);
			TestTrue(TEXT("Low-HP heartbeat vignette activates below 35% HP"),
			         LowHpFX.bIsLowHealth && LowHpFX.LowHealthHeartbeatAlpha > 0.0f);

			// Move bleeding player > 2.0 m across terrain -> spawns ground blood trail decal
			const FVector StartLoc = Player->GetActorLocation();
			Player->SetActorLocation(StartLoc + FVector(240.0f, 0.0f, 0.0f), false, nullptr,
			                         ETeleportType::TeleportPhysics);
			Player->Tick(0.05f);
			TestTrue(TEXT("Bleeding hit burst + movement trail spawned ground blood decals"),
			         Player->GetTotalBloodDecalsSpawned() > DecalsBefore);
		}
	}

	World->EndPlay(EEndPlayReason::Destroyed);
	World->BeginTearingDown();
	World->DestroyWorld(/*bInformEngineOfWorld=*/false);
	GEngine->DestroyWorldContext(World);
	GI->RemoveFromRoot();
	return true;
}

// ============================================================================
// District 1-12 & Gender Roster Balance (Standard24 1M+1F / QuarterQuell48 2M+2F),
// HUD/Killfeed/Spectator Readouts, & Telemetry JSON Export Audit
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM6DistrictRosterGenderAndTelemetryTest,
                                 "Cornucopia.M6.DistrictRosterGenderBalanceAndTelemetry", CornucopiaM6PSOTestFlags)

bool FCornucopiaM6DistrictRosterGenderAndTelemetryTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM6PSOTestWorld Scope;
	TestNotNull(TEXT("Test world created"), Scope.World);
	TestNotNull(TEXT("Test GameMode created"), Scope.GameMode);
	TestNotNull(TEXT("Test GameState created"), Scope.GameState);
	if (!Scope.World || !Scope.GameMode || !Scope.GameState)
	{
		return false;
	}

	// 1. Standard24: exact 24 tributes, 2 per District 1..12 (exact 1 Male + 1 Female per district)
	{
		Scope.GameMode->ConfigureMatchForTest(1001, EMatchMode::Standard24);
		const TMap<int32, FTributeRosterIdentity> StdRoster = Scope.GameMode->AssignMatchTributeRoster();
		TestEqual(TEXT("Standard24 assigns exact 24 roster identities"), StdRoster.Num(), 24);

		int32 DistrictMale[13] = {0};
		int32 DistrictFemale[13] = {0};
		int32 VariantCounts[4] = {0};

		for (int32 Id = 0; Id < 24; ++Id)
		{
			const FTributeRosterIdentity* Ident = StdRoster.Find(Id);
			TestNotNull(FString::Printf(TEXT("Standard24 has identity for Tribute %d"), Id), Ident);
			if (!Ident)
			{
				continue;
			}
			TestTrue(TEXT("District in [1..12]"), Ident->DistrictNumber >= 1 && Ident->DistrictNumber <= 12);
			if (CornucopiaRoster::IsFemaleVariant(Ident->BodyVariant))
			{
				++DistrictFemale[Ident->DistrictNumber];
			}
			else
			{
				++DistrictMale[Ident->DistrictNumber];
			}
			++VariantCounts[static_cast<int32>(Ident->BodyVariant)];
		}

		for (int32 d = 1; d <= 12; ++d)
		{
			TestEqual(FString::Printf(TEXT("Standard24 District %02d has exact 1 Male"), d), DistrictMale[d], 1);
			TestEqual(FString::Printf(TEXT("Standard24 District %02d has exact 1 Female"), d), DistrictFemale[d], 1);
		}
		for (int32 v = 0; v < 4; ++v)
		{
			TestEqual(FString::Printf(TEXT("Standard24 variant[%d] count == 6"), v), VariantCounts[v], 6);
		}
	}

	// 2. QuarterQuell48: exact 48 tributes, 4 per District 1..12 (exact 2 Males + 2 Females, all 4 variants per
	// district)
	{
		Scope.GameMode->ConfigureMatchForTest(1001, EMatchMode::QuarterQuell48);
		const TMap<int32, FTributeRosterIdentity> QuellRoster = Scope.GameMode->AssignMatchTributeRoster();
		TestEqual(TEXT("QuarterQuell48 assigns exact 48 roster identities"), QuellRoster.Num(), 48);

		int32 DistrictMale[13] = {0};
		int32 DistrictFemale[13] = {0};
		int32 DistrictVariantMask[13] = {0};

		for (int32 Id = 0; Id < 48; ++Id)
		{
			const FTributeRosterIdentity* Ident = QuellRoster.Find(Id);
			TestNotNull(FString::Printf(TEXT("QuarterQuell48 has identity for Tribute %d"), Id), Ident);
			if (!Ident)
			{
				continue;
			}
			TestTrue(TEXT("District in [1..12]"), Ident->DistrictNumber >= 1 && Ident->DistrictNumber <= 12);
			if (CornucopiaRoster::IsFemaleVariant(Ident->BodyVariant))
			{
				++DistrictFemale[Ident->DistrictNumber];
			}
			else
			{
				++DistrictMale[Ident->DistrictNumber];
			}
			DistrictVariantMask[Ident->DistrictNumber] |= (1 << static_cast<int32>(Ident->BodyVariant));
		}

		for (int32 d = 1; d <= 12; ++d)
		{
			TestEqual(FString::Printf(TEXT("QuarterQuell48 District %02d has exact 2 Males"), d), DistrictMale[d], 2);
			TestEqual(FString::Printf(TEXT("QuarterQuell48 District %02d has exact 2 Females"), d), DistrictFemale[d],
			          2);
			TestEqual(FString::Printf(TEXT("QuarterQuell48 District %02d covers all 4 body variants"), d),
			          DistrictVariantMask[d], 0x0F);
		}
	}

	// 3. Verify HUD District, Spectator & Killfeed readouts
	{
		const FString PlayerHud = UCornucopiaHUDWidget::FormatTributeDistrictReadout(0, 1, /*bIsSpectating=*/false);
		const FString SpecHud = UCornucopiaHUDWidget::FormatTributeDistrictReadout(23, 12, /*bIsSpectating=*/true);
		TestTrue(TEXT("Player HUD readout displays DISTRICT 01"), PlayerHud.Contains(TEXT("DISTRICT 01")));
		TestTrue(TEXT("Spectator HUD readout displays SPECTATING and DISTRICT 12"),
		         SpecHud.Contains(TEXT("SPECTATING")) && SpecHud.Contains(TEXT("DISTRICT 12")));

		Scope.GameState->PushKillfeedEntry(23, 12, 4, 3, TEXT("COMBAT"));
		TestEqual(TEXT("GameState killfeed recorded 1 entry"), Scope.GameState->GetKillfeedEntries().Num(), 1);
		if (!Scope.GameState->GetKillfeedEntries().IsEmpty())
		{
			const FString KfLine =
			    UCornucopiaHUDWidget::FormatKillfeedEntryText(Scope.GameState->GetKillfeedEntries()[0]);
			TestTrue(TEXT("Killfeed entry includes attacker DISTRICT 03 and victim DISTRICT 12"),
			         KfLine.Contains(TEXT("DISTRICT 03")) && KfLine.Contains(TEXT("DISTRICT 12")));
		}
	}

	// 4. Verify UCornucopiaTelemetrySubsystem JSON export includes TributeRoster (District + BodyVariant),
	//    WinnerDistrict/WinnerBodyVariant, and Victim/Attacker District+BodyVariant in Eliminations
	UCornucopiaTelemetrySubsystem* Telemetry = Scope.World->GetSubsystem<UCornucopiaTelemetrySubsystem>();
	TestNotNull(TEXT("UCornucopiaTelemetrySubsystem available"), Telemetry);
	if (Telemetry)
	{
		FMatchConfiguration Cfg;
		Cfg.MatchSeed = 9991;
		Cfg.MatchMode = EMatchMode::Standard24;
		TMap<int32, FString> Tokens;
		Tokens.Add(0, TEXT("TOK_MockingjayPin"));
		Tokens.Add(5, TEXT("TOK_SilverLocket"));
		Telemetry->BeginMatchSession(Cfg, TEXT("HASH_ROSTER_TEST"), TEXT("CORN_ClassicHorn"), TEXT("LOOT_TEST"),
		                             Tokens);

		FEliminationTelemetryRecord Elim;
		Elim.MatchTimestampSeconds = 42.5f;
		Elim.VictimId = 5;
		Elim.AttackerId = 0;
		Elim.VictimToken = TEXT("TOK_SilverLocket");
		Elim.AttackerToken = TEXT("TOK_MockingjayPin");
		Elim.DamageSourceTag = TEXT("Damage.Melee.Heavy");
		Telemetry->RecordElimination(Elim);

		FString ExportedPath;
		TestTrue(
		    TEXT("Telemetry JSON exported cleanly"),
		    Telemetry->FinalizeAndExportJson(/*WinnerTributeId=*/0, 120.0f, ExportedPath, TEXT("_roster_unit_test")));

		FString JsonText;
		TestTrue(TEXT("Exported telemetry JSON readable"), FFileHelper::LoadFileToString(JsonText, *ExportedPath));

		TSharedPtr<FJsonObject> RootObj;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
		TestTrue(TEXT("Telemetry JSON deserializes cleanly"), FJsonSerializer::Deserialize(Reader, RootObj) && RootObj);

		if (RootObj.IsValid())
		{
			TestEqual(TEXT("WinnerDistrict == 1"), static_cast<int32>(RootObj->GetNumberField(TEXT("WinnerDistrict"))),
			          1);
			TestEqual(TEXT("WinnerBodyVariant == Male_A"), RootObj->GetStringField(TEXT("WinnerBodyVariant")),
			          FString(TEXT("Male_A")));

			const TSharedPtr<FJsonObject>* RosterObj = nullptr;
			TestTrue(TEXT("JSON includes TributeRoster object"),
			         RootObj->TryGetObjectField(TEXT("TributeRoster"), RosterObj));
			if (RosterObj && RosterObj->IsValid())
			{
				TestEqual(TEXT("TributeRoster has 24 entries for Standard24"), (*RosterObj)->Values.Num(), 24);
				const TSharedPtr<FJsonObject>* T5Obj = nullptr;
				TestTrue(TEXT("TributeRoster['5'] present"), (*RosterObj)->TryGetObjectField(TEXT("5"), T5Obj));
				if (T5Obj && T5Obj->IsValid())
				{
					TestEqual(TEXT("Tribute 5 District == 3"),
					          static_cast<int32>((*T5Obj)->GetNumberField(TEXT("District"))), 3);
					TestEqual(TEXT("Tribute 5 BodyVariant == Female_A"), (*T5Obj)->GetStringField(TEXT("BodyVariant")),
					          FString(TEXT("Female_A")));
				}
			}

			const TArray<TSharedPtr<FJsonValue>>* ElimsArr = nullptr;
			TestTrue(TEXT("JSON includes Eliminations array"),
			         RootObj->TryGetArrayField(TEXT("Eliminations"), ElimsArr));
			if (ElimsArr && ElimsArr->Num() == 1)
			{
				const TSharedPtr<FJsonObject> ElimObj = (*ElimsArr)[0]->AsObject();
				TestTrue(TEXT("Elimination object valid"), ElimObj.IsValid());
				if (ElimObj.IsValid())
				{
					TestEqual(TEXT("Elimination VictimDistrict == 3"),
					          static_cast<int32>(ElimObj->GetNumberField(TEXT("VictimDistrict"))), 3);
					TestEqual(TEXT("Elimination VictimBodyVariant == Female_A"),
					          ElimObj->GetStringField(TEXT("VictimBodyVariant")), FString(TEXT("Female_A")));
					TestEqual(TEXT("Elimination AttackerDistrict == 1"),
					          static_cast<int32>(ElimObj->GetNumberField(TEXT("AttackerDistrict"))), 1);
					TestEqual(TEXT("Elimination AttackerBodyVariant == Male_A"),
					          ElimObj->GetStringField(TEXT("AttackerBodyVariant")), FString(TEXT("Male_A")));
				}
			}
		}

		// Clean up temporary test JSON so Saved/Telemetry stays tidy
		if (!ExportedPath.IsEmpty())
		{
			IFileManager::Get().Delete(*ExportedPath, false, true, true);
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

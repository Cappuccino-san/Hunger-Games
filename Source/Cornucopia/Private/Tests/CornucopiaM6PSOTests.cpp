#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Arena/PodiumActor.h"
#include "Character/TributeCharacter.h"
#include "Character/TributePlayerController.h"
#include "Core/CornucopiaGameInstance.h"
#include "Core/CornucopiaGameMode.h"
#include "Core/CornucopiaGameState.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"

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
			TestEqual(TEXT("ReturnToMainMenu preserves current Seed"), GI->GetPendingMatchLaunchRequest().Seed,
			          RolledNewSeed);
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
						TestEqual(TEXT("MainMenu reload preserves Seed"), MenuGM->GetMatchConfig().MatchSeed,
						          RolledNewSeed);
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

#endif // WITH_DEV_AUTOMATION_TESTS

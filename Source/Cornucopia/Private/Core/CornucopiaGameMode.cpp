#include "Core/CornucopiaGameMode.h"
#include "AI/AISignificanceSubsystem.h"
#include "AI/TributeAIController.h"
#include "AI/TributeTrustSubsystem.h"
#include "Arena/ArenaBiomeScatterActor.h"
#include "Arena/ArenaGeneratorSubsystem.h"
#include "Arena/ArenaHazardZoneActor.h"
#include "Arena/CornucopiaGenerator.h"
#include "Arena/LootPickupActor.h"
#include "Arena/PodiumActor.h"
#include "Arena/WireSnareTrapActor.h"
#include "Audio/CornucopiaAudioSubsystem.h"
#include "Character/BallisticProjectile.h"
#include "Gamemaker/GamemakerDirectorSubsystem.h"
#include "Gamemaker/HazardFirestormActor.h"
#include "Gamemaker/HazardToxicFogActor.h"
#include "Gamemaker/MuttationCharacter.h"
#include "Gamemaker/SponsorParachuteActor.h"
#include "Character/TributeCharacter.h"
#include "Character/TributePlayerController.h"
#include "Core/CornucopiaGameInstance.h"
#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaModule.h"
#include "Core/CornucopiaPerfProfilerSubsystem.h"
#include "Core/CornucopiaRNGSubsystem.h"
#include "Core/CornucopiaTelemetrySubsystem.h"
#include "BrainComponent.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/MiscTrace.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"
#include "GAS/TributeTokenComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"

ACornucopiaGameMode::ACornucopiaGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	GameStateClass = ACornucopiaGameState::StaticClass();
	DefaultPawnClass = ATributeCharacter::StaticClass();
	PlayerControllerClass = ATributePlayerController::StaticClass();
}

void ACornucopiaGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	const TCHAR* CmdLine = FCommandLine::Get();
	int32 ParsedSeed = MatchConfig.MatchSeed;
	if (FParse::Value(CmdLine, TEXT("-MatchSeed="), ParsedSeed))
	{
		MatchConfig.MatchSeed = ParsedSeed;
	}

	FString ParsedMode;
	if (FParse::Value(CmdLine, TEXT("-MatchMode="), ParsedMode))
	{
		if (ParsedMode.Equals(TEXT("QuarterQuell48"), ESearchCase::IgnoreCase))
		{
			MatchConfig.MatchMode = EMatchMode::QuarterQuell48;
		}
		else if (ParsedMode.Equals(TEXT("ShowcaseTest"), ESearchCase::IgnoreCase) ||
		         ParsedMode.Equals(TEXT("Test"), ESearchCase::IgnoreCase))
		{
			MatchConfig.MatchMode = EMatchMode::ShowcaseTest;
		}
		else
		{
			MatchConfig.MatchMode = EMatchMode::Standard24;
		}
	}

	FString ParsedTier;
	if (FParse::Value(CmdLine, TEXT("-RenderTier="), ParsedTier))
	{
		if (ParsedTier.Equals(TEXT("Tier_B_NonRT"), ESearchCase::IgnoreCase))
		{
			MatchConfig.RenderTier = ERenderTierPreset::Tier_B_NonRT;
		}
		else
		{
			MatchConfig.RenderTier = ERenderTierPreset::Tier_A_SoftwareLumen;
		}
	}

	bAutoSoakAllBots = FParse::Param(CmdLine, TEXT("AutoSoakAllBots"));
	bAutoSpectateBloodbath = FParse::Param(CmdLine, TEXT("AutoSpectateBloodbath"));
	bCollectPSOCacheTour = FParse::Param(CmdLine, TEXT("CollectPSOCache"));
	bAutoVerifyRestartFlow = FParse::Param(CmdLine, TEXT("AutoVerifyRestartFlow"));
	bPendingLaunchConsumed = false;
	bSkipMainMenuForThisLoad = false;
	bAutoVerifyTransitionRequested = false;
	AutoVerifyStageElapsedSeconds = 0.0f;
	AutoVerifyCountdownStartSeconds = -1.0f;
	TelemetryFileSuffix.Reset();
	FParse::Value(CmdLine, TEXT("-TelemetrySuffix="), TelemetryFileSuffix);
	ProfileOutputPrefix.Reset();
	FParse::Value(CmdLine, TEXT("-ProfilePrefix="), ProfileOutputPrefix);
	FParse::Value(CmdLine, TEXT("-ProfileWarmup="), ProfileWarmupSeconds);
	FParse::Value(CmdLine, TEXT("-ProfileDuration="), ProfileDurationSeconds);
	FParse::Value(CmdLine, TEXT("-ProfileFirestormDelay="), ProfileFirestormDelaySeconds);
	FParse::Value(CmdLine, TEXT("-PSOTourDuration="), PSOTourDurationSeconds);
	PSOTourElapsedSeconds = 0.0f;
	PSOTourStageIndex = 0;
	CachedSpawnedLootCount = 0;
	bAwaitingPSOWarmupGate = false;
	bSoakMatchRunning = false;
	bSoakTelemetryExported = false;
	LastEliminatedTributeId = INDEX_NONE;
	LastCountdownTickSecond = INDEX_NONE;

	if (bAutoSoakAllBots && !bAutoSpectateBloodbath)
	{
		// Deterministic 20 Hz fixed simulation step in headless -NullRHI soak runs:
		// eliminates wall-clock frame jitter (bit-identical Seed 1001 runs) while simulating full 18-min matches fast.
		FApp::SetUseFixedTimeStep(true);
		FApp::SetFixedDeltaTime(1.0 / 20.0);
	}

	bExplicitPlayerTokenSpecified = false;
	FString ParsedPlayerToken;
	if (!FParse::Value(CmdLine, TEXT("-PlayerToken="), ParsedPlayerToken))
	{
		ParsedPlayerToken = UGameplayStatics::ParseOption(Options, TEXT("PlayerToken"));
	}
	if (!ParsedPlayerToken.IsEmpty())
	{
		if (SetSelectedPlayerToken(FName(*ParsedPlayerToken)))
		{
			bExplicitPlayerTokenSpecified = true;
		}
		else
		{
			UE_LOG(LogCornucopia, Warning,
			       TEXT("ACornucopiaGameMode::InitGame: invalid PlayerToken '%s'; keeping default '%s'."),
			       *ParsedPlayerToken, *MatchConfig.PlayerTokenRowName.ToString());
		}
	}

	// Consume any pending clean-reload launch payload queued on UCornucopiaGameInstance before initializing RNG.
	ConsumePendingGameInstanceLaunchRequest();

	if (UGameInstance* GI = GetGameInstance())
	{
		if (UCornucopiaRNGSubsystem* RNG = GI->GetSubsystem<UCornucopiaRNGSubsystem>())
		{
			RNG->InitializeMatchSeed(MatchConfig.MatchSeed);
		}
	}

	// Prefer the thin Data-Only BP_TributeCharacter subclass when present; fallback cleanly to C++ ATributeCharacter.
	if (DefaultPawnClass == ATributeCharacter::StaticClass())
	{
		static const FSoftClassPath TributeBPClassPath(
		    TEXT("/Game/Cornucopia/Blueprints/BP_TributeCharacter.BP_TributeCharacter_C"));
		const FString BPPkgName = TributeBPClassPath.GetLongPackageName();
		if (!BPPkgName.IsEmpty() && FPackageName::DoesPackageExist(BPPkgName))
		{
			if (UClass* LoadedBPClass = TributeBPClassPath.TryLoadClass<ATributeCharacter>())
			{
				DefaultPawnClass = LoadedBPClass;
				UE_LOG(LogCornucopia, Log, TEXT("ACornucopiaGameMode using DefaultPawnClass=%s"),
				       *LoadedBPClass->GetPathName());
			}
		}
	}

	UE_LOG(LogCornucopia, Log, TEXT("ACornucopiaGameMode::InitGame Seed=%d Mode=%d Tributes=%d"), MatchConfig.MatchSeed,
	       static_cast<int32>(MatchConfig.MatchMode), MatchConfig.GetTotalTributeCount());
}

bool ACornucopiaGameMode::ShouldBypassMainMenu() const
{
	const TCHAR* CmdLine = FCommandLine::Get();
	return bAutoSoakAllBots || bAutoSpectateBloodbath || bCollectPSOCacheTour ||
	       FParse::Param(CmdLine, TEXT("NullRHI")) || IsRunningCommandlet() || FApp::IsUnattended() ||
	       GIsAutomationTesting || !GEngine || !GEngine->GameViewport;
}

bool ACornucopiaGameMode::ShouldEnterArenaImmediately() const
{
	if (bAutoSoakAllBots || bAutoSpectateBloodbath || bCollectPSOCacheTour)
	{
		return true;
	}
	if (bPendingLaunchConsumed)
	{
		return bSkipMainMenuForThisLoad;
	}
	if (bAutoVerifyRestartFlow)
	{
		return true;
	}
	return ShouldBypassMainMenu();
}

void ACornucopiaGameMode::ConsumePendingGameInstanceLaunchRequest()
{
	if (bPendingLaunchConsumed)
	{
		return;
	}

	// Headless soak, perf profile, and PSO collection CLI flags always take precedence over interactive requests.
	if (bAutoSoakAllBots || bAutoSpectateBloodbath || bCollectPSOCacheTour)
	{
		return;
	}

	UCornucopiaGameInstance* CornGI = Cast<UCornucopiaGameInstance>(GetGameInstance());
	if (!CornGI)
	{
		return;
	}

	FPendingMatchLaunchRequest Pending;
	if (!CornGI->ConsumePendingMatchLaunchRequest(Pending))
	{
		return;
	}

	bPendingLaunchConsumed = true;
	bSkipMainMenuForThisLoad = Pending.bSkipMainMenu;
	MatchConfig.MatchMode = Pending.GameModeType;
	MatchConfig.MatchSeed = FMath::Max(1, Pending.Seed);
	if (!Pending.SelectedTokenId.IsNone())
	{
		SetSelectedPlayerToken(Pending.SelectedTokenId);
	}

	if (UCornucopiaRNGSubsystem* RNG = CornGI->GetSubsystem<UCornucopiaRNGSubsystem>())
	{
		RNG->InitializeMatchSeed(MatchConfig.MatchSeed);
	}

	UE_LOG(LogCornucopia, Log,
	       TEXT("ACornucopiaGameMode::ConsumePendingGameInstanceLaunchRequest | SkipMainMenu=%d | Mode=%s | Seed=%d | "
	            "Token=%s"),
	       bSkipMainMenuForThisLoad ? 1 : 0,
	       MatchConfig.MatchMode == EMatchMode::QuarterQuell48 ? TEXT("QuarterQuell48") : TEXT("Standard24"),
	       MatchConfig.MatchSeed, *MatchConfig.PlayerTokenRowName.ToString());
}

void ACornucopiaGameMode::BeginPlay()
{
	Super::BeginPlay();
	ConsumePendingGameInstanceLaunchRequest();
	if (ACornucopiaGameState* GS = GetGameState<ACornucopiaGameState>())
	{
		GS->OnPodiumCountdownReleased.RemoveDynamic(this, &ACornucopiaGameMode::HandleCountdownReleased);
		GS->OnPodiumCountdownReleased.AddDynamic(this, &ACornucopiaGameMode::HandleCountdownReleased);
	}
}

void ACornucopiaGameMode::CleanupDynamicMatchActors()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	auto DestroyAllOfClass = [World](UClass* ActorClass)
	{
		TArray<AActor*> ToDestroy;
		for (TActorIterator<AActor> It(World, ActorClass); It; ++It)
		{
			if (IsValid(*It))
			{
				ToDestroy.Add(*It);
			}
		}
		for (AActor* Actor : ToDestroy)
		{
			if (IsValid(Actor))
			{
				Actor->Destroy();
			}
		}
	};

	DestroyAllOfClass(AMuttationCharacter::StaticClass());
	DestroyAllOfClass(AHazardFirestormActor::StaticClass());
	DestroyAllOfClass(AHazardToxicFogActor::StaticClass());
	DestroyAllOfClass(ASponsorParachuteActor::StaticClass());
	DestroyAllOfClass(ABallisticProjectile::StaticClass());
	DestroyAllOfClass(ALootPickupActor::StaticClass());
	DestroyAllOfClass(AWireSnareTrapActor::StaticClass());
}

void ACornucopiaGameMode::UnlockLocalPlayerCursorForOverlay()
{
	if (ShouldBypassMainMenu())
	{
		return;
	}
	if (UWorld* World = GetWorld())
	{
		if (ATributePlayerController* PC = Cast<ATributePlayerController>(World->GetFirstPlayerController()))
		{
			PC->SetOverlayCursorMode(true);
		}
	}
}

FString ACornucopiaGameMode::FormatEliminationCauseLabel(const FGameplayTag& DamageSourceTag, int32 AttackerId)
{
	if (DamageSourceTag == CornucopiaTags::Damage_Hazard_Zone)
	{
		return TEXT("ARENA STORM / HAZARD ZONE");
	}
	if (DamageSourceTag == CornucopiaTags::Damage_Hazard_Muttation)
	{
		return TEXT("CAPITOL MUTTATION HOUND");
	}
	if (DamageSourceTag == CornucopiaTags::Damage_Trap_Snare)
	{
		return TEXT("WIRE SNARE TRAP");
	}
	if (DamageSourceTag == CornucopiaTags::Damage_Hazard_Firestorm)
	{
		return TEXT("GAMEMAKER FIRESTORM");
	}
	if (DamageSourceTag == CornucopiaTags::Damage_Hazard_ToxicFog)
	{
		return TEXT("TOXIC FOG BANK");
	}
	if (DamageSourceTag == CornucopiaTags::Damage_Hazard_AcidSquall)
	{
		return TEXT("CORROSIVE ACID SQUALL");
	}
	if (DamageSourceTag == CornucopiaTags::Damage_Hazard_Landmine)
	{
		return TEXT("PODIUM LANDMINE VIOLATION");
	}
	if (DamageSourceTag == CornucopiaTags::Damage_Survival_Bleed)
	{
		return TEXT("EXSANGUINATION (BLEED)");
	}
	if (DamageSourceTag == CornucopiaTags::Damage_Survival_Toxicity)
	{
		return TEXT("SEVERE TOXICITY");
	}
	if (DamageSourceTag == CornucopiaTags::Damage_Survival_Dehydration)
	{
		return TEXT("SEVERE DEHYDRATION");
	}
	if (DamageSourceTag == CornucopiaTags::Damage_Survival_Starvation)
	{
		return TEXT("STARVATION");
	}
	if (AttackerId != INDEX_NONE)
	{
		const int32 AttackerDistrict = CornucopiaRoster::ResolveDistrictNumber(AttackerId);
		return FString::Printf(TEXT("ELIMINATED BY TRIBUTE #%d (%s)"), AttackerId,
		                       *CornucopiaRoster::FormatDistrictLabel(AttackerDistrict));
	}
	return DamageSourceTag.IsValid() ? DamageSourceTag.ToString().ToUpper() : TEXT("ARENA ELIMINATION");
}

void ACornucopiaGameMode::RequestCleanLevelReload(bool bSkipMainMenu, EMatchMode TargetMode, int32 TargetSeed,
                                                  FName TargetTokenRowName)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// Always close pause menu & clear pause state before requesting OpenLevel so travel ticks cleanly.
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		if (ATributePlayerController* PC = Cast<ATributePlayerController>(It->Get()))
		{
			PC->SetPauseMenuOpen(false);
		}
	}
	UGameplayStatics::SetGamePaused(World, false);

	const int32 SanitizedSeed = FMath::Max(1, TargetSeed);
	const FName EffectiveToken = !TargetTokenRowName.IsNone() ? TargetTokenRowName : MatchConfig.PlayerTokenRowName;

	MatchConfig.MatchMode = TargetMode;
	MatchConfig.MatchSeed = SanitizedSeed;
	if (!EffectiveToken.IsNone())
	{
		SetSelectedPlayerToken(EffectiveToken);
	}
	LastEliminatedTributeId = INDEX_NONE;
	bAwaitingPSOWarmupGate = false;

	if (UCornucopiaGameInstance* CornGI = Cast<UCornucopiaGameInstance>(GetGameInstance()))
	{
		CornGI->ResetPSOWarmupGate();
		CornGI->QueueMatchLaunchRequest(bSkipMainMenu, TargetMode, SanitizedSeed, MatchConfig.PlayerTokenRowName);
	}

	UE_LOG(LogCornucopia, Log,
	       TEXT("ACornucopiaGameMode::RequestCleanLevelReload -> OpenLevel(%s) | SkipMainMenu=%d | Mode=%s | Seed=%d "
	            "| Token=%s"),
	       UCornucopiaGameInstance::ArenaRuntimeMapPath, bSkipMainMenu ? 1 : 0,
	       TargetMode == EMatchMode::QuarterQuell48 ? TEXT("QuarterQuell48") : TEXT("Standard24"), SanitizedSeed,
	       *MatchConfig.PlayerTokenRowName.ToString());

	UGameplayStatics::OpenLevel(World, FName(UCornucopiaGameInstance::ArenaRuntimeMapPath), /*bAbsolute=*/true);
}

void ACornucopiaGameMode::RestartMatch(bool bUseNewRandomSeed)
{
	const int32 CurrentSeed = FMath::Max(1, MatchConfig.MatchSeed);
	int32 TargetSeed = CurrentSeed;
	if (bUseNewRandomSeed)
	{
		for (int32 Attempt = 0; Attempt < 16 && TargetSeed == CurrentSeed; ++Attempt)
		{
			TargetSeed = FMath::RandRange(1000, 999999);
		}
		if (TargetSeed == CurrentSeed)
		{
			TargetSeed = (CurrentSeed >= 999999) ? 1001 : (CurrentSeed + 1);
		}
	}

	RequestCleanLevelReload(/*bSkipMainMenu=*/true, MatchConfig.MatchMode, TargetSeed, MatchConfig.PlayerTokenRowName);
}

void ACornucopiaGameMode::StartMatchFromMenu(EMatchMode SelectedMode, int32 SelectedSeed, FName SelectedTokenRowName)
{
	const FName EffectiveToken = !SelectedTokenRowName.IsNone() ? SelectedTokenRowName : MatchConfig.PlayerTokenRowName;
	RequestCleanLevelReload(/*bSkipMainMenu=*/true, SelectedMode, FMath::Max(1, SelectedSeed), EffectiveToken);
}

void ACornucopiaGameMode::ReturnToMainMenu()
{
	RequestCleanLevelReload(/*bSkipMainMenu=*/false, EMatchMode::Standard24, FMath::RandRange(1000, 999999),
	                        FName(TEXT("TOK_CoalCharm")));
}

bool ACornucopiaGameMode::TrySkipPodiumCountdownToTenSeconds(APlayerController* RequestingPlayer)
{
	// Keep headless soak / automated profiling runs completely untouched.
	if (bAutoSoakAllBots || bAutoSpectateBloodbath || bCollectPSOCacheTour)
	{
		return false;
	}

	UWorld* World = GetWorld();
	ACornucopiaGameState* GS = GetGameState<ACornucopiaGameState>();
	if (!World || !GS || UGameplayStatics::IsGamePaused(World))
	{
		return false;
	}

	if (GS->GetMatchPhase() != EMatchPhase::PodiumCountdown ||
	    GS->GetCountdownRemainingSeconds() <= ACornucopiaGameState::SkipCountdownTargetSeconds)
	{
		return false;
	}

	APlayerController* EffectivePC = RequestingPlayer ? RequestingPlayer : World->GetFirstPlayerController();
	if (const ATributePlayerController* TributePC = Cast<ATributePlayerController>(EffectivePC))
	{
		if (TributePC->IsPauseMenuOpen())
		{
			return false;
		}
	}

	ATributeCharacter* PlayerTribute = EffectivePC ? Cast<ATributeCharacter>(EffectivePC->GetPawn()) : nullptr;
	if (!PlayerTribute || PlayerTribute->IsDead() || GS->IsPlayerEliminated())
	{
		return false;
	}

	if (!GS->SkipPodiumCountdownTo(ACornucopiaGameState::SkipCountdownTargetSeconds))
	{
		return false;
	}

	PlayerTribute->SetLastCombatEventSummary(TEXT("COUNTDOWN SKIPPED TO 10s — PREPARE FOR RELEASE"));
	return true;
}

void ACornucopiaGameMode::StartPlay()
{
	ConsumePendingGameInstanceLaunchRequest();
	ApplyRenderTierPreset(MatchConfig.RenderTier);

	const bool bEnterArenaNow = ShouldEnterArenaImmediately();
	if (bEnterArenaNow)
	{
		if (ACornucopiaGameState* GS = GetGameState<ACornucopiaGameState>())
		{
			GS->SetMatchPhaseInitializing();
		}
		if (UWorld* World = GetWorld())
		{
			if (UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
			{
				ArenaGenerationStartSeconds = FPlatformTime::Seconds();
				// Bind Stage 2 (Cornucopia + loot) strictly behind [M1.01] 64/64 terrain collision completion.
				ArenaGen->OnArenaReady.RemoveDynamic(this, &ACornucopiaGameMode::HandleArenaReady);
				ArenaGen->OnArenaReady.AddDynamic(this, &ACornucopiaGameMode::HandleArenaReady);
				CachedArenaLayoutHash = ArenaGen->GenerateArena(MatchConfig.MatchSeed, MatchConfig.MatchMode);
			}
		}
	}
	else if (ACornucopiaGameState* GS = GetGameState<ACornucopiaGameState>())
	{
		GS->SetMatchPhaseMainMenu();
		if (!IsRunningCommandlet() && !FApp::IsUnattended())
		{
			if (UWorld* World = GetWorld())
			{
				if (UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
				{
					ArenaGen->OnArenaReady.RemoveDynamic(this, &ACornucopiaGameMode::HandleMainMenuBackdropReady);
					ArenaGen->OnArenaReady.AddDynamic(this, &ACornucopiaGameMode::HandleMainMenuBackdropReady);
					ArenaGen->GenerateArena(1001, EMatchMode::Standard24);
				}
			}
		}
	}

	Super::StartPlay();

	if (UWorld* World = GetWorld())
	{
		UGameplayStatics::SetGamePaused(World, false);
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (ATributePlayerController* PC = Cast<ATributePlayerController>(It->Get()))
			{
				PC->ResetIgnoreInputFlags();
				PC->SetPauseMenuOpen(false);
				PC->SetOverlayCursorMode(!bEnterArenaNow);
			}
		}
	}
}

void ACornucopiaGameMode::HandleArenaReady(const FString& ArenaLayoutHash, UArenaWaypointGraph* /*WaypointGraph*/)
{
	CachedArenaLayoutHash = ArenaLayoutHash;

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	if (UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
	{
		ArenaGen->OnArenaReady.RemoveDynamic(this, &ACornucopiaGameMode::HandleArenaReady);
	}

	// Reuse a level-placed ACornucopiaGenerator if present; otherwise spawn at arena center (0, 0, GroundZ).
	if (!IsValid(CornucopiaGenerator))
	{
		for (TActorIterator<ACornucopiaGenerator> It(World); It; ++It)
		{
			CornucopiaGenerator = *It;
			break;
		}
	}

	if (!IsValid(CornucopiaGenerator))
	{
		float CenterZ = 0.0f;
		if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
		{
			CenterZ = ArenaGen->SampleHeightAtWorldXY(0.0f, 0.0f);
		}

		const FTransform SpawnTransform(FRotator::ZeroRotator, FVector(0.0f, 0.0f, CenterZ));
		CornucopiaGenerator =
		    World->SpawnActorDeferred<ACornucopiaGenerator>(ACornucopiaGenerator::StaticClass(), SpawnTransform, this,
		                                                    nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (IsValid(CornucopiaGenerator))
		{
			CornucopiaGenerator->FinishSpawning(SpawnTransform);
		}
	}

	if (IsValid(CornucopiaGenerator))
	{
		CornucopiaGenerator->OnCornucopiaGenerated.RemoveDynamic(this, &ACornucopiaGameMode::HandleCornucopiaGenerated);
		CornucopiaGenerator->OnCornucopiaGenerated.AddDynamic(this, &ACornucopiaGameMode::HandleCornucopiaGenerated);
		CornucopiaGenerator->GenerateForMatch(MatchConfig.MatchSeed, MatchConfig.MatchMode);
	}
}

void ACornucopiaGameMode::HandleCornucopiaGenerated(const FString& ArchetypeRowName, const FString& LootManifestHash,
                                                    int32 SpawnedLootCount)
{
	CachedArchetypeRowName = ArchetypeRowName;
	CachedLootManifestHash = LootManifestHash;
	CachedSpawnedLootCount = SpawnedLootCount;

	// Assign deterministic match tokens & District 1..12 / Gender roster
	AssignMatchTributeTokens();
	AssignMatchTributeRoster();

	if (UWorld* World = GetWorld())
	{
		if (UCornucopiaTelemetrySubsystem* Telemetry = World->GetSubsystem<UCornucopiaTelemetrySubsystem>())
		{
			Telemetry->BeginMatchSession(MatchConfig, CachedArenaLayoutHash, ArchetypeRowName, LootManifestHash,
			                             AssignedTokensByTributeId);
			Telemetry->RecordTributeRoster(AssignedRosterByTributeId);
		}
	}

	UE_LOG(LogCornucopia, Log,
	       TEXT("ACornucopiaGameMode Stage 2 complete: Archetype=%s | SpawnedLoot=%d | LootManifestHash=%s"),
	       *ArchetypeRowName, SpawnedLootCount, *LootManifestHash);

	// Stage 3: Place 24 (Standard24) or 48 (QuarterQuell48) radial podium blocks, scatter collision-gated PCG biome
	// props with clearing+podium exclusions, seat player & AI tributes, initialize Trust matrix, & start countdown.
	PlacePodiums();
	if (UWorld* ScatterWorld = GetWorld())
	{
		if (!IsValid(BiomeScatterActor))
		{
			FActorSpawnParameters ScatterParams;
			ScatterParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			BiomeScatterActor = ScatterWorld->SpawnActor<AArenaBiomeScatterActor>(
			    AArenaBiomeScatterActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, ScatterParams);
		}
		if (IsValid(BiomeScatterActor))
		{
			TArray<FVector> PodiumLocs;
			PodiumLocs.Reserve(SpawnedPodiums.Num());
			for (const TObjectPtr<APodiumActor>& Podium : SpawnedPodiums)
			{
				if (IsValid(Podium))
				{
					PodiumLocs.Add(Podium->GetActorLocation());
				}
			}
			BiomeScatterActor->GenerateBiomeScatter(MatchConfig.MatchSeed, MatchConfig.MatchMode, PodiumLocs);
		}
	}
	SeatPlayerTributesOnPodiums();
	SpawnAITributesOnPodiums();
	if (bAutoSoakAllBots || bAutoSpectateBloodbath || bCollectPSOCacheTour)
	{
		ConvertPlayerTributeToAIBotForSoak();
	}
	if (bAutoSpectateBloodbath || bCollectPSOCacheTour)
	{
		ConfigureSpectatorBloodbathCamera();
	}

	if (UWorld* World = GetWorld())
	{
		if (UTributeTrustSubsystem* TrustSub = World->GetSubsystem<UTributeTrustSubsystem>())
		{
			TrustSub->InitializeMatrix(MatchConfig.GetTotalTributeCount(), MatchConfig.MatchSeed);
		}

		// Spawn/initialize AArenaHazardZoneActor (DT_ZonePhases 1080 s collapse) & UGamemakerDirectorSubsystem
		// ([M3.04])
		if (!IsValid(ArenaHazardZone))
		{
			ArenaHazardZone = AArenaHazardZoneActor::FindActiveHazardZone(World);
		}
		if (!IsValid(ArenaHazardZone))
		{
			FActorSpawnParameters ZoneParams;
			ZoneParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			ArenaHazardZone = World->SpawnActor<AArenaHazardZoneActor>(
			    AArenaHazardZoneActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, ZoneParams);
		}
		if (IsValid(ArenaHazardZone))
		{
			ArenaHazardZone->InitializeForMatch(MatchConfig.MatchSeed, MatchConfig.MatchMode);
		}

		if (UGamemakerDirectorSubsystem* GMDirector = World->GetSubsystem<UGamemakerDirectorSubsystem>())
		{
			GMDirector->InitializeForMatch(MatchConfig.MatchSeed, MatchConfig.MatchMode);
		}
	}

	if (ACornucopiaGameState* GS = GetGameState<ACornucopiaGameState>())
	{
		GS->InitializeMatchState(MatchConfig, CachedArenaLayoutHash, CachedArchetypeRowName, CachedLootManifestHash);
		GS->OnPodiumCountdownReleased.RemoveDynamic(this, &ACornucopiaGameMode::HandleCountdownReleased);
		GS->OnPodiumCountdownReleased.AddDynamic(this, &ACornucopiaGameMode::HandleCountdownReleased);
	}

	// Gate match entry / podium countdown on runtime PSO warm-up ([M6.01]).
	// Completes synchronously under -NullRHI, headless soak, automation tests, or when 0 PSOs are pending.
	BeginPSOWarmupGateOrStartCountdown();
}

void ACornucopiaGameMode::BeginPSOWarmupGateOrStartCountdown()
{
	if (UCornucopiaGameInstance* CornGI = Cast<UCornucopiaGameInstance>(GetGameInstance()))
	{
		CornGI->BeginArenaPSOWarmupGate(UCornucopiaGameInstance::DefaultWarmupTimeoutSeconds);
		if (CornGI->IsPSOWarmupGateActive())
		{
			bAwaitingPSOWarmupGate = true;
			if (ACornucopiaGameState* GS = GetGameState<ACornucopiaGameState>())
			{
				GS->SetMatchPhaseInitializing();
			}
			TRACE_BOOKMARK(TEXT("Cornucopia_PSOWarmupStart"));
			return;
		}
	}

	bAwaitingPSOWarmupGate = false;
	StartPodiumCountdownAfterPSOWarmup();
}

void ACornucopiaGameMode::StartPodiumCountdownAfterPSOWarmup()
{
	LastCountdownTickSecond = INDEX_NONE;
	if (ACornucopiaGameState* GS = GetGameState<ACornucopiaGameState>())
	{
		// In ShowcaseTest or headless soak/spectate/PSO runs, skip the podium countdown immediately (T=0.0 s).
		const bool bSkipCountdown = (MatchConfig.MatchMode == EMatchMode::ShowcaseTest) || bAutoSoakAllBots ||
		                            bAutoSpectateBloodbath || bCollectPSOCacheTour;
		GS->BeginPodiumCountdown(bSkipCountdown ? 0.0f : ACornucopiaGameState::DefaultCountdownSeconds);
	}

	TRACE_BOOKMARK(TEXT("Cornucopia_ArenaReady"));

	if (bAutoSpectateBloodbath)
	{
		if (UWorld* ProfWorld = GetWorld())
		{
			if (UCornucopiaPerfProfilerSubsystem* PerfSub = ProfWorld->GetSubsystem<UCornucopiaPerfProfilerSubsystem>())
			{
				PerfSub->BeginCapture(MatchConfig, ProfileOutputPrefix, ProfileWarmupSeconds, ProfileDurationSeconds,
				                      ProfileFirestormDelaySeconds, /*bInAutoExitOnComplete=*/true);
			}
		}
	}

	const float GenerationTimeSeconds = (ArenaGenerationStartSeconds > 0.0)
	                                        ? static_cast<float>(FPlatformTime::Seconds() - ArenaGenerationStartSeconds)
	                                        : 0.0f;
	uint32 HeightfieldCRC32 = 0;
	if (const UWorld* World = GetWorld())
	{
		if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
		{
			HeightfieldCRC32 = ArenaGen->GetHeightfieldCRC32();
		}

		if (UCornucopiaTelemetrySubsystem* Telemetry = World->GetSubsystem<UCornucopiaTelemetrySubsystem>())
		{
			Telemetry->RecordArenaMetrics(HeightfieldCRC32, SpawnedPodiums.Num(), GenerationTimeSeconds);

			if (bAutoSoakAllBots)
			{
				bSoakMatchRunning = true;
				bSoakTelemetryExported = false;
				UE_LOG(LogCornucopia, Log,
				       TEXT("[Soak] Arena ready — starting full AI match | Seed=%d Mode=%s Archetype=%s ArenaHash=%s "
				            "CRC32=%08x LootHash=%s Loot=%d Dropped=%d MaxGap=%.2f cm Podiums=%d GenTime=%.3f s"),
				       MatchConfig.MatchSeed,
				       MatchConfig.MatchMode == EMatchMode::QuarterQuell48 ? TEXT("QuarterQuell48")
				                                                           : TEXT("Standard24"),
				       *CachedArchetypeRowName, *CachedArenaLayoutHash, HeightfieldCRC32, *CachedLootManifestHash,
				       CachedSpawnedLootCount, Telemetry->GetDroppedLootSlots(), Telemetry->GetMaxLootGroundGapCm(),
				       SpawnedPodiums.Num(), GenerationTimeSeconds);
			}
		}
	}
}

void ACornucopiaGameMode::TickPSOCollectionTour(float DeltaSeconds)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	PSOTourElapsedSeconds += FMath::Max(0.0f, DeltaSeconds);

	auto MoveTourCameraAndTrigger =
	    [&](const FVector2D& TargetXY, const FVector2D& CamOffsetXY, float CamHeightCm, const FName& HazardEventId)
	{
		float GroundZ = 0.0f;
		if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
		{
			GroundZ = ArenaGen->SampleHeightAtWorldXY(TargetXY.X, TargetXY.Y);
		}
		const FVector LookTarget(TargetXY.X, TargetXY.Y, GroundZ + 180.0f);
		const FVector CamLoc(TargetXY.X + CamOffsetXY.X, TargetXY.Y + CamOffsetXY.Y, GroundZ + CamHeightCm);
		const FRotator CamRot = (LookTarget - CamLoc).Rotation();

		if (IsValid(PSOTourCamera))
		{
			PSOTourCamera->SetActorLocationAndRotation(CamLoc, CamRot);
		}
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (APlayerController* PC = It->Get())
			{
				if (IsValid(PSOTourCamera))
				{
					PC->SetViewTarget(PSOTourCamera);
				}
				PC->SetControlRotation(CamRot);
			}
		}
		if (UAISignificanceSubsystem* AISig = World->GetSubsystem<UAISignificanceSubsystem>())
		{
			AISig->SetViewerLocationOverride(CamLoc);
		}
		if (!HazardEventId.IsNone())
		{
			if (UGamemakerDirectorSubsystem* GMDirector = World->GetSubsystem<UGamemakerDirectorSubsystem>())
			{
				GMDirector->ForceTriggerEvent(HazardEventId, /*bUseExplicitLocation=*/true,
				                              FVector(TargetXY.X, TargetXY.Y, GroundZ), TEXT("PSOCollectTour"));
			}
		}
	};

	const float StageStep = FMath::Max(2.5f, PSOTourDurationSeconds / 6.5f);
	if (PSOTourStageIndex == 0 && PSOTourElapsedSeconds >= 1.0f)
	{
		PSOTourStageIndex = 1;
		MoveTourCameraAndTrigger(FVector2D(1500.0f, 0.0f), FVector2D(-3200.0f, 1200.0f), 1400.0f,
		                         FName(TEXT("GM_Firestorm")));
	}
	else if (PSOTourStageIndex == 1 && PSOTourElapsedSeconds >= StageStep * 1.3f)
	{
		PSOTourStageIndex = 2;
		MoveTourCameraAndTrigger(FVector2D(18000.0f, 18000.0f), FVector2D(-3500.0f, -2500.0f), 1600.0f,
		                         FName(TEXT("GM_ToxicFog")));
	}
	else if (PSOTourStageIndex == 2 && PSOTourElapsedSeconds >= StageStep * 2.4f)
	{
		PSOTourStageIndex = 3;
		MoveTourCameraAndTrigger(FVector2D(-18000.0f, 18000.0f), FVector2D(3500.0f, -2500.0f), 1600.0f,
		                         FName(TEXT("GM_AcidSquall")));
	}
	else if (PSOTourStageIndex == 3 && PSOTourElapsedSeconds >= StageStep * 3.5f)
	{
		PSOTourStageIndex = 4;
		MoveTourCameraAndTrigger(FVector2D(-18000.0f, -18000.0f), FVector2D(3500.0f, 2500.0f), 1600.0f,
		                         FName(TEXT("GM_SponsorDrop")));
	}
	else if (PSOTourStageIndex == 4 && PSOTourElapsedSeconds >= StageStep * 4.6f)
	{
		PSOTourStageIndex = 5;
		MoveTourCameraAndTrigger(FVector2D(18000.0f, -18000.0f), FVector2D(-3500.0f, 2500.0f), 1600.0f,
		                         FName(TEXT("GM_MuttationPack")));
	}
	else if (PSOTourStageIndex == 5 && PSOTourElapsedSeconds >= StageStep * 5.6f)
	{
		PSOTourStageIndex = 6;
		MoveTourCameraAndTrigger(FVector2D(0.0f, 0.0f), FVector2D(-2200.0f, 1400.0f), 900.0f, NAME_None);
	}
	else if (PSOTourElapsedSeconds >= PSOTourDurationSeconds)
	{
		bCollectPSOCacheTour = false;
		UE_LOG(LogCornucopia, Log,
		       TEXT("[PSOCollect] Tour COMPLETE | Seed=%d Archetype=%s Duration=%.1fs — requesting clean exit to flush "
		            "Saved/CollectedPSOs."),
		       MatchConfig.MatchSeed, *CachedArchetypeRowName, PSOTourElapsedSeconds);
		FPlatformMisc::RequestExit(/*Force=*/false);
	}
}

AActor* ACornucopiaGameMode::ChoosePlayerStart_Implementation(AController* Player)
{
	if (APodiumActor* Podium0 = GetPodiumForTribute(0))
	{
		return Podium0;
	}
	return Super::ChoosePlayerStart_Implementation(Player);
}

APawn* ACornucopiaGameMode::SpawnDefaultPawnAtTransform_Implementation(AController* NewPlayer,
                                                                       const FTransform& SpawnTransform)
{
	UWorld* World = GetWorld();
	UClass* PawnClass = GetDefaultPawnClassForController(NewPlayer);
	if (!World || !PawnClass)
	{
		return nullptr;
	}

	FActorSpawnParameters SpawnInfo;
	SpawnInfo.Instigator = GetInstigator();
	SpawnInfo.ObjectFlags |= RF_Transient;
	// AlwaysSpawn guarantees RestartPlayer can never silently fail on a procedural runtime map with no APlayerStart.
	SpawnInfo.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	APawn* ResultPawn = World->SpawnActor<APawn>(PawnClass, SpawnTransform, SpawnInfo);
	if (!ResultPawn)
	{
		UE_LOG(LogCornucopia, Error, TEXT("ACornucopiaGameMode::SpawnDefaultPawnAtTransform failed to spawn %s at %s"),
		       *GetNameSafe(PawnClass), *SpawnTransform.ToHumanReadableString());
	}
	return ResultPawn;
}

void ACornucopiaGameMode::RestartPlayer(AController* NewPlayer)
{
	Super::RestartPlayer(NewPlayer);

	if (!IsValid(NewPlayer))
	{
		return;
	}

	if (ATributeCharacter* Tribute = Cast<ATributeCharacter>(NewPlayer->GetPawn()))
	{
		const FTributeRosterIdentity PlayerIdent = GetAssignedRosterForTribute(0);
		Tribute->SetTributeIdentity(0, PlayerIdent.DistrictNumber, PlayerIdent.BodyVariant);
		if (APodiumActor* Podium0 = GetPodiumForTribute(0))
		{
			Tribute->AssignToPodium(Podium0, /*InTributeId=*/0);
			const FName AssignedToken = GetAssignedTokenForTribute(0);
			if (!AssignedToken.IsNone())
			{
				Tribute->EquipTributeToken(AssignedToken);
			}
		}
		else
		{
			// Hold player safely suspended above arena center until Stage 1-3 terrain cook & PlacePodiums complete.
			Tribute->SetAwaitingArenaGeneration(true);
			Tribute->SetActorLocationAndRotation(FVector(-3800.0f, 0.0f, 1400.0f), FRotator(-15.0f, 0.0f, 0.0f), false,
			                                     nullptr, ETeleportType::TeleportPhysics);
			if (APlayerController* PC = Cast<APlayerController>(NewPlayer))
			{
				PC->SetControlRotation(FRotator(-15.0f, 0.0f, 0.0f));
			}
		}
	}
}

void ACornucopiaGameMode::SeatPlayerTributesOnPodiums()
{
	UWorld* World = GetWorld();
	APodiumActor* PlayerPodium = GetPodiumForTribute(0);
	if (!World || !IsValid(PlayerPodium))
	{
		return;
	}

	int32 NextPodiumIdx = 0;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PC = It->Get();
		if (!IsValid(PC))
		{
			continue;
		}

		if (!IsValid(PC->GetPawn()))
		{
			RestartPlayer(PC);
		}

		if (ATributeCharacter* Tribute = Cast<ATributeCharacter>(PC->GetPawn()))
		{
			APodiumActor* Assigned = GetPodiumForTribute(NextPodiumIdx);
			if (IsValid(Assigned))
			{
				const FTributeRosterIdentity Ident = GetAssignedRosterForTribute(NextPodiumIdx);
				Tribute->SetTributeIdentity(NextPodiumIdx, Ident.DistrictNumber, Ident.BodyVariant);
				Tribute->AssignToPodium(Assigned, NextPodiumIdx);
				const FName AssignedToken = GetAssignedTokenForTribute(NextPodiumIdx);
				if (!AssignedToken.IsNone())
				{
					Tribute->EquipTributeToken(AssignedToken);
				}
				++NextPodiumIdx;
			}
		}
	}
}

void ACornucopiaGameMode::ConvertPlayerTributeToAIBotForSoak()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	ATributeCharacter* Tribute0 = nullptr;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PC = It->Get();
		if (IsValid(PC))
		{
			if (ATributeCharacter* PawnTribute = Cast<ATributeCharacter>(PC->GetPawn()))
			{
				Tribute0 = PawnTribute;
				PC->UnPossess();
				break;
			}
		}
	}

	if (!IsValid(Tribute0))
	{
		if (APodiumActor* Podium0 = GetPodiumForTribute(0))
		{
			UClass* BotClass = (DefaultPawnClass && DefaultPawnClass->IsChildOf(ATributeCharacter::StaticClass()))
			                       ? DefaultPawnClass.Get()
			                       : ATributeCharacter::StaticClass();
			FActorSpawnParameters PawnParams;
			PawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			const FTransform SpawnXform =
			    Podium0->GetTributeSpawnTransform(ATributeCharacter::DefaultCapsuleHalfHeightCm);
			Tribute0 = World->SpawnActor<ATributeCharacter>(BotClass, SpawnXform.GetLocation(),
			                                                SpawnXform.GetRotation().Rotator(), PawnParams);
			if (IsValid(Tribute0))
			{
				Tribute0->AssignToPodium(Podium0, /*InTributeId=*/0);
				const FName AssignedToken = GetAssignedTokenForTribute(0);
				if (!AssignedToken.IsNone())
				{
					Tribute0->EquipTributeToken(AssignedToken);
				}
			}
		}
	}

	if (IsValid(Tribute0))
	{
		Tribute0->SetTributeId(0);
		Tribute0->SetIsAISimulatedTribute(true);

		FActorSpawnParameters CtrlParams;
		CtrlParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ATributeAIController* AIController =
		    World->SpawnActor<ATributeAIController>(ATributeAIController::StaticClass(), Tribute0->GetActorLocation(),
		                                            Tribute0->GetActorRotation(), CtrlParams);
		if (IsValid(AIController))
		{
			AIController->InitializeForMatch(MatchConfig.MatchSeed, 0);
			AIController->Possess(Tribute0);
		}

		if (UAISignificanceSubsystem* AISig = World->GetSubsystem<UAISignificanceSubsystem>())
		{
			AISig->RegisterAITribute(Tribute0);
			// Pin deterministic spectator focus to arena center so Tier-0/1/2 partitioning is reproducible across runs.
			AISig->SetViewerLocationOverride(FVector::ZeroVector);
			AISig->UpdateTiers(FVector::ZeroVector, 0.0f);
		}
	}
}

void ACornucopiaGameMode::ConfigureSpectatorBloodbathCamera()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	float CenterZ = 0.0f;
	if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
	{
		CenterZ = ArenaGen->SampleHeightAtWorldXY(0.0f, 0.0f);
	}

	// Elevated overview framing the Cornucopia, 48-tribute opening bloodbath, Firestorm, and 5-biome treeline.
	const FVector CameraLoc(-3400.0f, 0.0f, CenterZ + 1450.0f);
	const FVector LookTarget(0.0f, 0.0f, CenterZ + 150.0f);
	const FRotator CameraRot = (LookTarget - CameraLoc).Rotation();

	FActorSpawnParameters CamParams;
	CamParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACameraActor* SpectatorCam =
	    World->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), CameraLoc, CameraRot, CamParams);
	PSOTourCamera = SpectatorCam;
	if (IsValid(SpectatorCam))
	{
		if (UCameraComponent* CamComp = SpectatorCam->GetCameraComponent())
		{
			CamComp->SetFieldOfView(80.0f);
			CamComp->bConstrainAspectRatio = false;
		}
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (APlayerController* PC = It->Get())
			{
				PC->SetViewTarget(SpectatorCam);
				PC->SetControlRotation(CameraRot);
			}
		}
	}

	if (UAISignificanceSubsystem* AISig = World->GetSubsystem<UAISignificanceSubsystem>())
	{
		AISig->SetViewerLocationOverride(CameraLoc);
		AISig->UpdateTiers(CameraLoc, 0.0f);
	}
}

void ACornucopiaGameMode::FinalizeSoakTelemetryAndExit(int32 WinnerId)
{
	if (!bAutoSoakAllBots || bSoakTelemetryExported)
	{
		return;
	}

	bSoakTelemetryExported = true;
	bSoakMatchRunning = false;

	UWorld* World = GetWorld();
	const ACornucopiaGameState* GS = World ? World->GetGameState<ACornucopiaGameState>() : nullptr;
	const float ZoneTime =
	    GS ? FMath::Max(0.0f, GS->GetMatchClockSeconds() + AArenaHazardZoneActor::PodiumDurationOffsetSeconds) : 0.0f;
	const float TotalDurationSeconds = FMath::Clamp(ZoneTime, 0.0f, AArenaHazardZoneActor::HardMatchCapSeconds);

	FString ExportedPath;
	int32 ElimCount = 0;
	int32 GmCount = 0;
	FString WinnerToken;
	if (UCornucopiaTelemetrySubsystem* Telemetry =
	        World ? World->GetSubsystem<UCornucopiaTelemetrySubsystem>() : nullptr)
	{
		ElimCount = Telemetry->GetEliminations().Num();
		GmCount = Telemetry->GetGamemakerTriggers().Num();
		WinnerToken = Telemetry->GetEquippedTokenForTribute(WinnerId);
		Telemetry->FinalizeAndExportJson(WinnerId, TotalDurationSeconds, ExportedPath, TelemetryFileSuffix);
	}

	UE_LOG(LogCornucopia, Log,
	       TEXT("[Soak] COMPLETE | Seed=%d Mode=%s Winner=%d (%s) Duration=%.1f s Elims=%d GM=%d -> %s"),
	       MatchConfig.MatchSeed,
	       MatchConfig.MatchMode == EMatchMode::QuarterQuell48 ? TEXT("QuarterQuell48") : TEXT("Standard24"), WinnerId,
	       *WinnerToken, TotalDurationSeconds, ElimCount, GmCount, *ExportedPath);

	FPlatformMisc::RequestExit(/*Force=*/false);
}

void ACornucopiaGameMode::EvaluateMatchTermination(float /*DeltaSeconds*/)
{
	UWorld* World = GetWorld();
	ACornucopiaGameState* GS = World ? World->GetGameState<ACornucopiaGameState>() : nullptr;
	if (!World || !GS || GS->GetMatchPhase() != EMatchPhase::ActiveMatch)
	{
		return;
	}

	TArray<ATributeCharacter*> Living;
	for (TActorIterator<ATributeCharacter> It(World); It; ++It)
	{
		ATributeCharacter* T = *It;
		if (IsValid(T) && !T->IsDead() && !T->IsTrainingDummy())
		{
			Living.Add(T);
		}
	}

	Living.Sort([](const ATributeCharacter& A, const ATributeCharacter& B)
	            { return A.GetTributeId() < B.GetTributeId(); });

	const float ZoneTime =
	    FMath::Max(0.0f, GS->GetMatchClockSeconds() + AArenaHazardZoneActor::PodiumDurationOffsetSeconds);

	// Hard 1080 s (18-minute) sudden-death finale enforcement: if >1 tributes cling to slivers of HP at 1078.5 s,
	// apply lethal sudden-death zone collapse to all but the healthiest remaining tribute (deterministic ID tiebreak).
	if (Living.Num() > 1 && ZoneTime >= (AArenaHazardZoneActor::HardMatchCapSeconds - 1.5f))
	{
		ATributeCharacter* BestSurvivor = Living[0];
		float BestHealth =
		    BestSurvivor->GetTributeAttributeSet() ? BestSurvivor->GetTributeAttributeSet()->GetHealth() : 0.0f;
		for (int32 i = 1; i < Living.Num(); ++i)
		{
			const float Hp =
			    Living[i]->GetTributeAttributeSet() ? Living[i]->GetTributeAttributeSet()->GetHealth() : 0.0f;
			if (Hp > BestHealth + KINDA_SMALL_NUMBER)
			{
				BestHealth = Hp;
				BestSurvivor = Living[i];
			}
		}

		for (ATributeCharacter* Candidate : Living)
		{
			if (Candidate != BestSurvivor && IsValid(Candidate) && !Candidate->IsDead())
			{
				if (UTributeAbilitySystemComponent* ASC = Candidate->GetTributeAbilitySystemComponent())
				{
					ASC->ApplyDamageViaGAS(500.0f, CornucopiaTags::Damage_Hazard_Zone, nullptr, ArenaHazardZone);
				}
			}
		}

		Living.Reset();
		if (IsValid(BestSurvivor) && !BestSurvivor->IsDead())
		{
			Living.Add(BestSurvivor);
		}
	}

	if (Living.Num() <= 1)
	{
		const int32 WinnerId = (Living.Num() == 1) ? Living[0]->GetTributeId() : LastEliminatedTributeId;
		GS->MarkMatchEnded(WinnerId);
		UnlockLocalPlayerCursorForOverlay();
		FinalizeSoakTelemetryAndExit(WinnerId);
	}
}

void ACornucopiaGameMode::Tick(float DeltaSeconds)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(Cornucopia_GameMode_Tick);
	Super::Tick(DeltaSeconds);

	if (bAwaitingPSOWarmupGate)
	{
		UCornucopiaGameInstance* CornGI = Cast<UCornucopiaGameInstance>(GetGameInstance());
		if (!CornGI || CornGI->TickArenaPSOWarmupGate(DeltaSeconds))
		{
			bAwaitingPSOWarmupGate = false;
			TRACE_BOOKMARK(TEXT("Cornucopia_PSOWarmupComplete"));
			StartPodiumCountdownAfterPSOWarmup();
		}
		return;
	}

	if (bCollectPSOCacheTour)
	{
		TickPSOCollectionTour(DeltaSeconds);
	}

	if (ACornucopiaGameState* GS = GetGameState<ACornucopiaGameState>())
	{
		GS->AdvanceMatchClock(DeltaSeconds);
		if (GS->GetMatchPhase() == EMatchPhase::PodiumCountdown)
		{
			const float RemSec = GS->GetCountdownRemainingSeconds();
			if (RemSec > 0.05f && RemSec <= 3.05f)
			{
				const int32 CeilSec = FMath::Clamp(FMath::CeilToInt(RemSec), 1, 3);
				if (CeilSec != LastCountdownTickSecond)
				{
					LastCountdownTickSecond = CeilSec;
					if (UWorld* World = GetWorld())
					{
						if (UCornucopiaAudioSubsystem* AudioSub = World->GetSubsystem<UCornucopiaAudioSubsystem>())
						{
							AudioSub->PlayCountdownTick(CeilSec);
						}
					}
				}
			}
		}
	}

	EvaluateMatchTermination(DeltaSeconds);

	if (bAutoVerifyRestartFlow)
	{
		TickAutoVerifyRestartFlow(DeltaSeconds);
	}
}

void ACornucopiaGameMode::TickAutoVerifyRestartFlow(float DeltaSeconds)
{
	if (bAutoVerifyTransitionRequested)
	{
		return;
	}

	UWorld* World = GetWorld();
	UCornucopiaGameInstance* CornGI = Cast<UCornucopiaGameInstance>(GetGameInstance());
	ACornucopiaGameState* GS = GetGameState<ACornucopiaGameState>();
	if (!World || !CornGI || !GS)
	{
		return;
	}

	AutoVerifyStageElapsedSeconds += FMath::Max(0.0f, DeltaSeconds);
	const int32 Stage = CornGI->GetAutoVerifyRestartStage();

	if (AutoVerifyStageElapsedSeconds >= AutoVerifyStageTimeoutSeconds)
	{
		bAutoVerifyTransitionRequested = true;
		UE_LOG(LogCornucopia, Error,
		       TEXT("[AutoVerifyRestart] FAILED_TIMEOUT at Stage=%d | Phase=%d | Seed=%d | Eliminated=%d | Paused=%d"),
		       Stage, static_cast<int32>(GS->GetMatchPhase()), MatchConfig.MatchSeed, GS->IsPlayerEliminated() ? 1 : 0,
		       UGameplayStatics::IsGamePaused(World) ? 1 : 0);
		FPlatformMisc::RequestExit(/*Force=*/false);
		return;
	}

	ATributePlayerController* PC = Cast<ATributePlayerController>(World->GetFirstPlayerController());
	ATributeCharacter* Player = PC ? Cast<ATributeCharacter>(PC->GetPawn()) : nullptr;
	APodiumActor* Podium0 = GetPodiumForTribute(0);

	if (Stage == 0)
	{
		// Pass 1: wait for PodiumCountdown with living player on Podium 0, then trigger early podium landmine death
		// and execute RestartMatch(true) -> clean OpenLevel reload.
		if (GS->GetMatchPhase() != EMatchPhase::PodiumCountdown || !IsValid(Player) || Player->IsDead() ||
		    !IsValid(Podium0))
		{
			return;
		}
		if (AutoVerifyCountdownStartSeconds < 0.0f)
		{
			AutoVerifyCountdownStartSeconds = GS->GetCountdownRemainingSeconds();
			return;
		}
		if (GS->GetCountdownRemainingSeconds() > AutoVerifyCountdownStartSeconds - 0.35f)
		{
			return;
		}

		const bool bDetonated = Player->DebugTriggerPodiumStepOff();
		const bool bDead = Player->IsDead();
		const bool bEliminated = GS->IsPlayerEliminated();
		const int32 Rank = GS->GetPlayerFinalRank();
		const FString Cause = GS->GetPlayerEliminationCause();

		if (!bDetonated || !bDead || !bEliminated || Rank != MatchConfig.GetTotalTributeCount() ||
		    !Cause.Contains(TEXT("LANDMINE")))
		{
			bAutoVerifyTransitionRequested = true;
			UE_LOG(LogCornucopia, Error,
			       TEXT("[AutoVerifyRestart] PASS1_FAILED | Detonated=%d Dead=%d Eliminated=%d Rank=%d Cause=%s"),
			       bDetonated ? 1 : 0, bDead ? 1 : 0, bEliminated ? 1 : 0, Rank, *Cause);
			FPlatformMisc::RequestExit(/*Force=*/false);
			return;
		}

		UE_LOG(LogCornucopia, Log,
		       TEXT("[AutoVerifyRestart] PASS1_PODIUM_DEATH_OK | Seed=%d | Dead=%d | Eliminated=%d | Rank=%d | "
		            "Cause=%s"),
		       MatchConfig.MatchSeed, bDead ? 1 : 0, bEliminated ? 1 : 0, Rank, *Cause);

		CornGI->SetAutoVerifyPreviousSeed(MatchConfig.MatchSeed);
		CornGI->SetAutoVerifyRestartStage(1);
		bAutoVerifyTransitionRequested = true;
		RestartMatch(/*bUseNewRandomSeed=*/true);
	}
	else if (Stage == 1)
	{
		// Pass 2: verify OpenLevel reloaded L_ArenaRuntime cleanly with a new seed, living possessed player on
		// Podium 0, unpaused, and actively ticking PodiumCountdown.
		if (GS->GetMatchPhase() != EMatchPhase::PodiumCountdown || !IsValid(Player) || !IsValid(Podium0))
		{
			return;
		}
		if (AutoVerifyCountdownStartSeconds < 0.0f)
		{
			AutoVerifyCountdownStartSeconds = GS->GetCountdownRemainingSeconds();
			return;
		}
		if (GS->GetCountdownRemainingSeconds() > AutoVerifyCountdownStartSeconds - 0.8f)
		{
			return;
		}

		const int32 PrevSeed = CornGI->GetAutoVerifyPreviousSeed();
		const float DistToPodiumCm =
		    static_cast<float>(FVector::Dist2D(Player->GetActorLocation(), Podium0->GetActorLocation()));
		const bool bSeedChanged = (MatchConfig.MatchSeed != PrevSeed);
		const bool bAlive = !Player->IsDead();
		const bool bNotElim = !GS->IsPlayerEliminated();
		const bool bUnpaused = !UGameplayStatics::IsGamePaused(World);
		const bool bOnPodium = (DistToPodiumCm <= 150.0f);

		if (!bSeedChanged || !bAlive || !bNotElim || !bUnpaused || !bOnPodium)
		{
			bAutoVerifyTransitionRequested = true;
			UE_LOG(LogCornucopia, Error,
			       TEXT("[AutoVerifyRestart] PASS2_FAILED | PrevSeed=%d NewSeed=%d Alive=%d NotElim=%d Unpaused=%d "
			            "PodiumDistCm=%.1f"),
			       PrevSeed, MatchConfig.MatchSeed, bAlive ? 1 : 0, bNotElim ? 1 : 0, bUnpaused ? 1 : 0,
			       DistToPodiumCm);
			FPlatformMisc::RequestExit(/*Force=*/false);
			return;
		}

		UE_LOG(LogCornucopia, Log,
		       TEXT("[AutoVerifyRestart] PASS2_RESTART_OPENLEVEL_OK | PrevSeed=%d | NewSeed=%d | PlayerAlive=%d | "
		            "PodiumDistCm=%.1f | CountdownStart=%.2f | CountdownNow=%.2f | Paused=%d"),
		       PrevSeed, MatchConfig.MatchSeed, bAlive ? 1 : 0, DistToPodiumCm, AutoVerifyCountdownStartSeconds,
		       GS->GetCountdownRemainingSeconds(), bUnpaused ? 0 : 1);

		CornGI->SetAutoVerifyPreviousSeed(MatchConfig.MatchSeed);
		CornGI->SetAutoVerifyRestartStage(2);
		bAutoVerifyTransitionRequested = true;
		ReturnToMainMenu();
	}
	else if (Stage == 2)
	{
		// Pass 3: verify ReturnToMainMenu loaded a clean MainMenu world, then launch Enter Arena with a new seed.
		if (AutoVerifyStageElapsedSeconds < 0.3f)
		{
			return;
		}
		const bool bInMainMenu = (GS->GetMatchPhase() == EMatchPhase::MainMenu);
		const bool bNotElim = !GS->IsPlayerEliminated();
		const bool bUnpaused = !UGameplayStatics::IsGamePaused(World);
		if (!bInMainMenu || !bNotElim || !bUnpaused)
		{
			bAutoVerifyTransitionRequested = true;
			UE_LOG(LogCornucopia, Error, TEXT("[AutoVerifyRestart] PASS3_FAILED | Phase=%d NotElim=%d Unpaused=%d"),
			       static_cast<int32>(GS->GetMatchPhase()), bNotElim ? 1 : 0, bUnpaused ? 1 : 0);
			FPlatformMisc::RequestExit(/*Force=*/false);
			return;
		}

		UE_LOG(LogCornucopia, Log,
		       TEXT("[AutoVerifyRestart] PASS3_MAINMENU_OPENLEVEL_OK | Phase=MainMenu | PreservedSeed=%d | "
		            "Eliminated=%d"),
		       MatchConfig.MatchSeed, GS->IsPlayerEliminated() ? 1 : 0);

		int32 RandomizedSeed = MatchConfig.MatchSeed;
		for (int32 Attempt = 0; Attempt < 16 && RandomizedSeed == MatchConfig.MatchSeed; ++Attempt)
		{
			RandomizedSeed = FMath::RandRange(1000, 999999);
		}
		if (RandomizedSeed == MatchConfig.MatchSeed)
		{
			RandomizedSeed = MatchConfig.MatchSeed + 17;
		}

		CornGI->SetAutoVerifyPreviousSeed(MatchConfig.MatchSeed);
		CornGI->SetAutoVerifyRestartStage(3);
		bAutoVerifyTransitionRequested = true;
		StartMatchFromMenu(MatchConfig.MatchMode, RandomizedSeed, MatchConfig.PlayerTokenRowName);
	}
	else if (Stage == 3)
	{
		// Pass 4: verify Main Menu -> Randomize Seed -> Enter Arena loaded a clean working match via OpenLevel.
		if (GS->GetMatchPhase() != EMatchPhase::PodiumCountdown || !IsValid(Player) || !IsValid(Podium0))
		{
			return;
		}
		if (AutoVerifyCountdownStartSeconds < 0.0f)
		{
			AutoVerifyCountdownStartSeconds = GS->GetCountdownRemainingSeconds();
			return;
		}
		if (GS->GetCountdownRemainingSeconds() > AutoVerifyCountdownStartSeconds - 0.8f)
		{
			return;
		}

		const int32 PrevSeed = CornGI->GetAutoVerifyPreviousSeed();
		const float DistToPodiumCm =
		    static_cast<float>(FVector::Dist2D(Player->GetActorLocation(), Podium0->GetActorLocation()));
		const bool bSeedChanged = (MatchConfig.MatchSeed != PrevSeed);
		const bool bAlive = !Player->IsDead();
		const bool bNotElim = !GS->IsPlayerEliminated();
		const bool bUnpaused = !UGameplayStatics::IsGamePaused(World);
		const bool bOnPodium = (DistToPodiumCm <= 150.0f);

		bAutoVerifyTransitionRequested = true;
		if (!bSeedChanged || !bAlive || !bNotElim || !bUnpaused || !bOnPodium)
		{
			UE_LOG(LogCornucopia, Error,
			       TEXT("[AutoVerifyRestart] PASS4_FAILED | PrevSeed=%d NewSeed=%d Alive=%d NotElim=%d Unpaused=%d "
			            "PodiumDistCm=%.1f"),
			       PrevSeed, MatchConfig.MatchSeed, bAlive ? 1 : 0, bNotElim ? 1 : 0, bUnpaused ? 1 : 0,
			       DistToPodiumCm);
		}
		else
		{
			UE_LOG(LogCornucopia, Log,
			       TEXT("[AutoVerifyRestart] PASS4_MAINMENU_ENTER_ARENA_OK | PrevSeed=%d | NewSeed=%d | PlayerAlive=%d "
			            "| PodiumDistCm=%.1f | CountdownStart=%.2f | CountdownNow=%.2f | ALL_CHECKS_PASSED"),
			       PrevSeed, MatchConfig.MatchSeed, bAlive ? 1 : 0, DistToPodiumCm, AutoVerifyCountdownStartSeconds,
			       GS->GetCountdownRemainingSeconds());
		}

		FPlatformMisc::RequestExit(/*Force=*/false);
	}
}

void ACornucopiaGameMode::HandleCountdownReleased()
{
	LastCountdownTickSecond = INDEX_NONE;
	const bool bShowcaseTest = (MatchConfig.MatchMode == EMatchMode::ShowcaseTest);
	if (bShowcaseTest)
	{
		// In ShowcaseTest, unlock only the player's podium (index 0) and keep all 23 AI tributes locked on their
		// launch platforms with MOVE_None and AI movement/aggro/combat disabled.
		if (APodiumActor* PlayerPodium = GetPodiumForTribute(0))
		{
			PlayerPodium->ReleasePodiumLock();
		}
		for (TObjectPtr<ATributeCharacter>& Bot : SpawnedAITributes)
		{
			if (IsValid(Bot))
			{
				if (UCharacterMovementComponent* MoveComp = Bot->GetCharacterMovement())
				{
					MoveComp->StopMovementImmediately();
					MoveComp->SetMovementMode(MOVE_None);
				}
				if (ATributeAIController* AICtrl = Cast<ATributeAIController>(Bot->GetController()))
				{
					AICtrl->StopMovement();
					if (UBrainComponent* Brain = AICtrl->GetBrainComponent())
					{
						Brain->StopLogic(TEXT("ShowcaseTest"));
					}
					AICtrl->SetActorTickEnabled(false);
				}
			}
		}
		UE_LOG(LogCornucopia, Log,
		       TEXT("ACornucopiaGameMode[ShowcaseTest]: unlocked player podium 0; %d AI tributes remain locked "
		            "(MOVE_None)."),
		       SpawnedAITributes.Num());
		return;
	}

	for (TObjectPtr<APodiumActor>& Podium : SpawnedPodiums)
	{
		if (IsValid(Podium))
		{
			Podium->ReleasePodiumLock();
		}
	}

	if (UWorld* World = GetWorld())
	{
		if (UCornucopiaAudioSubsystem* AudioSub = World->GetSubsystem<UCornucopiaAudioSubsystem>())
		{
			AudioSub->PlayMatchStartCannon();
		}
	}

	UE_LOG(LogCornucopia, Log, TEXT("ACornucopiaGameMode released %d podium locks at T=0.0 s (start cannon fired)."),
	       SpawnedPodiums.Num());
}

void ACornucopiaGameMode::ClearPodiums()
{
	for (TObjectPtr<APodiumActor>& Podium : SpawnedPodiums)
	{
		if (IsValid(Podium))
		{
			Podium->Destroy();
		}
	}
	SpawnedPodiums.Reset();
}

APodiumActor* ACornucopiaGameMode::GetPodiumForTribute(int32 TributeIndex) const
{
	return SpawnedPodiums.IsValidIndex(TributeIndex) ? SpawnedPodiums[TributeIndex].Get() : nullptr;
}

void ACornucopiaGameMode::ConfigureMatchForTest(int32 InSeed, EMatchMode InMode)
{
	MatchConfig.MatchSeed = InSeed;
	MatchConfig.MatchMode = InMode;
}

void ACornucopiaGameMode::ClearSpawnedAITributes()
{
	for (TObjectPtr<ATributeCharacter>& Bot : SpawnedAITributes)
	{
		if (IsValid(Bot))
		{
			if (AController* Ctrl = Bot->GetController())
			{
				Ctrl->UnPossess();
				Ctrl->Destroy();
			}
			Bot->Destroy();
		}
	}
	SpawnedAITributes.Reset();
}

int32 ACornucopiaGameMode::SpawnAITributesOnPodiums()
{
	ClearSpawnedAITributes();

	UWorld* World = GetWorld();
	if (!World || SpawnedPodiums.Num() < 2)
	{
		return 0;
	}

	const int32 TotalTributes = MatchConfig.GetTotalTributeCount();
	const int32 TargetAICount = FMath::Min(TotalTributes - 1, SpawnedPodiums.Num() - 1);
	if (TargetAICount <= 0)
	{
		return 0;
	}

	if (AssignedTokensByTributeId.Num() < TotalTributes)
	{
		AssignMatchTributeTokens();
	}
	if (AssignedRosterByTributeId.Num() < TotalTributes)
	{
		AssignMatchTributeRoster();
	}

	UClass* BotClass = (DefaultPawnClass && DefaultPawnClass->IsChildOf(ATributeCharacter::StaticClass()))
	                       ? DefaultPawnClass.Get()
	                       : ATributeCharacter::StaticClass();

	UAISignificanceSubsystem* AISig = World->GetSubsystem<UAISignificanceSubsystem>();
	if (AISig)
	{
		AISig->InitializeAIRNG(MatchConfig.MatchSeed);
	}

	FActorSpawnParameters PawnParams;
	PawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	FActorSpawnParameters CtrlParams;
	CtrlParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	SpawnedAITributes.Reserve(TargetAICount);
	int32 RushBotCount = 0;

	for (int32 TributeId = 1; TributeId <= TargetAICount; ++TributeId)
	{
		APodiumActor* Podium = GetPodiumForTribute(TributeId);
		if (!IsValid(Podium))
		{
			continue;
		}

		const FTransform SpawnXform = Podium->GetTributeSpawnTransform(ATributeCharacter::DefaultCapsuleHalfHeightCm);
		ATributeCharacter* Bot = World->SpawnActor<ATributeCharacter>(BotClass, SpawnXform.GetLocation(),
		                                                              SpawnXform.GetRotation().Rotator(), PawnParams);
		if (!IsValid(Bot))
		{
			continue;
		}

		const FTributeRosterIdentity BotIdent = GetAssignedRosterForTribute(TributeId);
		Bot->SetTributeIdentity(TributeId, BotIdent.DistrictNumber, BotIdent.BodyVariant);
		Bot->SetIsAISimulatedTribute(true);

		ATributeAIController* AIController =
		    World->SpawnActor<ATributeAIController>(ATributeAIController::StaticClass(), SpawnXform.GetLocation(),
		                                            SpawnXform.GetRotation().Rotator(), CtrlParams);
		if (IsValid(AIController))
		{
			AIController->InitializeForMatch(MatchConfig.MatchSeed, TributeId);
			AIController->Possess(Bot);
			if (AIController->WantsCornucopiaRush())
			{
				++RushBotCount;
			}
		}

		// Lock AI tribute safely atop launch pedestal facing inward during -60 s -> 0 s countdown
		Bot->AssignToPodium(Podium, TributeId);

		if (MatchConfig.MatchMode == EMatchMode::ShowcaseTest)
		{
			if (UCharacterMovementComponent* MoveComp = Bot->GetCharacterMovement())
			{
				MoveComp->StopMovementImmediately();
				MoveComp->SetMovementMode(MOVE_None);
			}
			if (IsValid(AIController))
			{
				AIController->StopMovement();
				if (UBrainComponent* Brain = AIController->GetBrainComponent())
				{
					Brain->StopLogic(TEXT("ShowcaseTest"));
				}
				AIController->SetActorTickEnabled(false);
			}
		}

		const FName AssignedToken = GetAssignedTokenForTribute(TributeId);
		if (!AssignedToken.IsNone())
		{
			Bot->EquipTributeToken(AssignedToken);
		}

		if (AISig)
		{
			AISig->RegisterAITribute(Bot);
		}

		SpawnedAITributes.Add(Bot);
	}

	if (AISig && !SpawnedAITributes.IsEmpty())
	{
		FVector ViewerLoc = FVector::ZeroVector;
		if (const APodiumActor* Podium0 = GetPodiumForTribute(0))
		{
			ViewerLoc = Podium0->GetActorLocation();
		}
		AISig->UpdateTiers(ViewerLoc, 0.0f);
	}

	UE_LOG(LogCornucopia, Log,
	       TEXT("ACornucopiaGameMode::SpawnAITributesOnPodiums READY | Mode=%s | SpawnedAI=%d/%d | RushSplit=%d rush "
	            "/ %d bolt"),
	       MatchConfig.MatchMode == EMatchMode::QuarterQuell48 ? TEXT("QuarterQuell48") : TEXT("Standard24"),
	       SpawnedAITributes.Num(), TargetAICount, RushBotCount, SpawnedAITributes.Num() - RushBotCount);

	return SpawnedAITributes.Num();
}

int32 ACornucopiaGameMode::PlacePodiums()
{
	ClearPodiums();

	UWorld* World = GetWorld();
	if (!World)
	{
		return 0;
	}

	UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>();
	UCornucopiaTelemetrySubsystem* Telemetry = World->GetSubsystem<UCornucopiaTelemetrySubsystem>();

	// Obtain isolated Podiums RNG channel for deterministic ring phase offset.
	FRandomStream LocalPodiumRng(
	    UCornucopiaRNGSubsystem::DeriveChannelSeed(MatchConfig.MatchSeed, ECornucopiaRNGChannel::Podiums));
	FRandomStream* PodiumRng = &LocalPodiumRng;
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UCornucopiaRNGSubsystem* RNG = GI->GetSubsystem<UCornucopiaRNGSubsystem>())
		{
			PodiumRng = &RNG->GetStream(ECornucopiaRNGChannel::Podiums);
			PodiumRng->Initialize(
			    UCornucopiaRNGSubsystem::DeriveChannelSeed(MatchConfig.MatchSeed, ECornucopiaRNGChannel::Podiums));
		}
	}

	const bool bIsQuarterQuell = (MatchConfig.MatchMode == EMatchMode::QuarterQuell48);
	const int32 TotalPodiums = MatchConfig.GetTotalTributeCount();
	const float InnerRadiusCm = MatchConfig.GetPodiumInnerRadiusMeters() * 100.0f; // 4500 cm or 6800 cm
	const float OuterRadiusCm = MatchConfig.GetPodiumOuterRadiusMeters() * 100.0f; // 4500 cm or 7500 cm
	const float BaseAngleOffsetDeg = FMath::RoundToFloat(PodiumRng->FRandRange(0.0f, 360.0f) * 10.0f) * 0.1f;

	const FVector ArenaCenter =
	    IsValid(CornucopiaGenerator) ? CornucopiaGenerator->GetActorLocation() : FVector::ZeroVector;
	FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(CornucopiaPodiumSnap), /*bTraceComplex=*/true);
	TraceParams.bReturnPhysicalMaterial = false;

	SpawnedPodiums.Reserve(TotalPodiums);

	float MaxMeasuredSlopeDeg = 0.0f;
	int32 FlattenedPadCount = 0;
	int32 WaterViolationCount = 0;

	auto TraceGroundAtXY = [&](float WX, float WY, float FallbackZ, FHitResult& OutHit) -> bool
	{
		return World->LineTraceSingleByChannel(OutHit, FVector(WX, WY, FallbackZ + 3500.0f),
		                                       FVector(WX, WY, FallbackZ - 3500.0f), ECC_WorldStatic, TraceParams) &&
		       !OutHit.bStartPenetrating;
	};

	for (int32 Idx = 0; Idx < TotalPodiums; ++Idx)
	{
		int32 RingTier = 0;
		float RadiusCm = InnerRadiusCm;
		float AngleDeg = BaseAngleOffsetDeg;

		if (bIsQuarterQuell)
		{
			// 48 tributes: staggered dual-arc ring (24 inner @ 68 m + 24 outer @ 75 m offset by +7.5 deg -> >=11.67 m).
			RingTier = (Idx >= 24) ? 1 : 0;
			const int32 ArcSlot = Idx % 24;
			RadiusCm = (RingTier == 0) ? InnerRadiusCm : OuterRadiusCm;
			AngleDeg = BaseAngleOffsetDeg + static_cast<float>(ArcSlot) * 15.0f + ((RingTier == 1) ? 7.5f : 0.0f);
		}
		else
		{
			// 24 tributes: single 45 m circle (~11.78 m chord spacing).
			AngleDeg = BaseAngleOffsetDeg + static_cast<float>(Idx) * 15.0f;
		}

		const float AngleRad = FMath::DegreesToRadians(AngleDeg);
		const float WorldX = ArenaCenter.X + FMath::Cos(AngleRad) * RadiusCm;
		const float WorldY = ArenaCenter.Y + FMath::Sin(AngleRad) * RadiusCm;

		const float AnalyticZ = ArenaGen ? ArenaGen->SampleHeightAtWorldXY(WorldX, WorldY) : ArenaCenter.Z;
		FHitResult CenterHit;
		bool bHitGround = TraceGroundAtXY(WorldX, WorldY, AnalyticZ, CenterHit);

		float SurfaceZ = bHitGround ? CenterHit.ImpactPoint.Z : AnalyticZ;
		float SlopeDeg = 0.0f;
		if (bHitGround)
		{
			const float UpDot = static_cast<float>(FMath::Clamp(
			    FVector::DotProduct(CenterHit.ImpactNormal.GetSafeNormal(), FVector::UpVector), -1.0, 1.0));
			SlopeDeg = FMath::RadiansToDegrees(FMath::Acos(UpDot));
		}
		else if (ArenaGen)
		{
			SlopeDeg = ArenaGen->SampleSlopeDegreesAtWorldXY(WorldX, WorldY);
		}

		float WaterDepthCm = ArenaGen ? ArenaGen->SampleWaterDepthAtWorldXY(WorldX, WorldY) : 0.0f;

		// §1.4 Stage 3: if slope > 22 deg or water > 0 m, apply deterministic local 4 m terrain flattening pad.
		if (ArenaGen && (SlopeDeg > APodiumActor::MaxAllowedSlopeDegrees || WaterDepthCm > 0.0f))
		{
			if (ArenaGen->FlattenLocalTerrainPad(FVector2D(WorldX, WorldY), 400.0f))
			{
				++FlattenedPadCount;
				const float NewAnalyticZ = ArenaGen->SampleHeightAtWorldXY(WorldX, WorldY);
				bHitGround = TraceGroundAtXY(WorldX, WorldY, NewAnalyticZ, CenterHit);
				SurfaceZ = bHitGround ? CenterHit.ImpactPoint.Z : NewAnalyticZ;
				SlopeDeg = bHitGround
				               ? FMath::RadiansToDegrees(FMath::Acos(static_cast<float>(FMath::Clamp(
				                     FVector::DotProduct(CenterHit.ImpactNormal.GetSafeNormal(), FVector::UpVector),
				                     -1.0, 1.0))))
				               : ArenaGen->SampleSlopeDegreesAtWorldXY(WorldX, WorldY);
				WaterDepthCm = ArenaGen->SampleWaterDepthAtWorldXY(WorldX, WorldY);
			}
		}

		if (WaterDepthCm > 0.0f)
		{
			++WaterViolationCount;
			if (Telemetry)
			{
				Telemetry->RecordUnnavigableSpawn(Idx, FVector(WorldX, WorldY, SurfaceZ));
			}
		}

		// Sample 8 perimeter points around the podium base so the buried skirt always extends >= -85 cm below the
		// lowest terrain corner beneath the pedestal.
		float MinPerimeterDeltaZ = 0.0f;
		constexpr int32 RimSamples = 8;
		for (int32 s = 0; s < RimSamples; ++s)
		{
			const float SA = (static_cast<float>(s) / static_cast<float>(RimSamples)) * UE_TWO_PI;
			const float RX = WorldX + FMath::Cos(SA) * APodiumActor::PedestalRimRadiusCm;
			const float RY = WorldY + FMath::Sin(SA) * APodiumActor::PedestalRimRadiusCm;
			FHitResult RimHit;
			const float RimAnalytic = ArenaGen ? ArenaGen->SampleHeightAtWorldXY(RX, RY) : SurfaceZ;
			const float RimZ = TraceGroundAtXY(RX, RY, RimAnalytic, RimHit) ? RimHit.ImpactPoint.Z : RimAnalytic;
			MinPerimeterDeltaZ = FMath::Min(MinPerimeterDeltaZ, RimZ - SurfaceZ);
		}

		// Face strictly inward toward the Cornucopia center (0, 0).
		const FVector ToCenter = (ArenaCenter - FVector(WorldX, WorldY, SurfaceZ)).GetSafeNormal2D();
		const FRotator InwardRot = ToCenter.Rotation();
		const FTransform PodiumTransform(InwardRot, FVector(WorldX, WorldY, SurfaceZ));

		APodiumActor* Podium =
		    World->SpawnActorDeferred<APodiumActor>(APodiumActor::StaticClass(), PodiumTransform, this, nullptr,
		                                            ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (IsValid(Podium))
		{
			Podium->FinishSpawning(PodiumTransform);
			Podium->InitializePodium(Idx, RingTier, MinPerimeterDeltaZ, SlopeDeg);
			SpawnedPodiums.Add(Podium);
		}

		MaxMeasuredSlopeDeg = FMath::Max(MaxMeasuredSlopeDeg, SlopeDeg);
	}

	// Compute verified minimum pairwise inter-tribute spacing across all placed podiums (must be >= 10.2 m).
	float MinSpacingCm = TNumericLimits<float>::Max();
	for (int32 i = 0; i < SpawnedPodiums.Num(); ++i)
	{
		for (int32 j = i + 1; j < SpawnedPodiums.Num(); ++j)
		{
			const float D = static_cast<float>(
			    FVector::Dist2D(SpawnedPodiums[i]->GetActorLocation(), SpawnedPodiums[j]->GetActorLocation()));
			MinSpacingCm = FMath::Min(MinSpacingCm, D);
		}
	}
	const float MinSpacingM = (SpawnedPodiums.Num() >= 2) ? (MinSpacingCm * 0.01f) : 0.0f;

	UE_LOG(LogCornucopia, Log,
	       TEXT("ACornucopiaGameMode::PlacePodiums READY | Mode=%s | Podiums=%d/%d | MinSpacing=%.2f m | MaxSlope=%.2f "
	            "deg | WaterViolations=%d | FlattenedPads=%d"),
	       bIsQuarterQuell ? TEXT("QuarterQuell48") : TEXT("Standard24"), SpawnedPodiums.Num(), TotalPodiums,
	       MinSpacingM, MaxMeasuredSlopeDeg, WaterViolationCount, FlattenedPadCount);

	if (ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
	{
		GS->OnPodiumCountdownReleased.RemoveDynamic(this, &ACornucopiaGameMode::HandleCountdownReleased);
		GS->OnPodiumCountdownReleased.AddDynamic(this, &ACornucopiaGameMode::HandleCountdownReleased);
	}

	OnPodiumsPlaced.Broadcast(SpawnedPodiums.Num());
	return SpawnedPodiums.Num();
}

static FAutoConsoleCommand GSetRenderTierCmd(
    TEXT("Cornucopia.RenderTier"),
    TEXT("Switch runtime lighting/render preset: 0 = Tier_A_SoftwareLumen, 1 = Tier_B_NonRT"),
    FConsoleCommandWithArgsDelegate::CreateLambda(
        [](const TArray<FString>& Args)
        {
	        const int32 TierIdx = (Args.Num() > 0) ? FCString::Atoi(*Args[0]) : 0;
	        const ERenderTierPreset Preset =
	            (TierIdx == 1) ? ERenderTierPreset::Tier_B_NonRT : ERenderTierPreset::Tier_A_SoftwareLumen;
	        if (ACornucopiaGameMode* GM = GetMutableDefault<ACornucopiaGameMode>())
	        {
		        GM->ApplyRenderTierPreset(Preset);
	        }
        }));

void ACornucopiaGameMode::ApplyRenderTierPreset(ERenderTierPreset TierPreset)
{
	auto SetCVarInt = [](const TCHAR* Name, int32 Value)
	{
		if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			// Use ECVF_SetByConsole so runtime Tier_A/Tier_B toggling cleanly overrides DefaultEngine.ini
			// ProjectSettings
			Var->Set(Value, ECVF_SetByConsole);
		}
	};

	auto SetCVarFloat = [](const TCHAR* Name, float Value)
	{
		if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			Var->Set(Value, ECVF_SetByConsole);
		}
	};

	if (TierPreset == ERenderTierPreset::Tier_B_NonRT)
	{
		// UE 5.9 Tier_B_NonRT: replace deprecated SSGI with Lumen Irradiance Volume (FinalGatherMethod=0) + CSM depth
		// reuse.
		SetCVarInt(TEXT("r.DynamicGlobalIlluminationMethod"), 1);
		SetCVarInt(TEXT("r.Lumen.FinalGatherMethod"), 0);
		SetCVarInt(TEXT("r.Lumen.HardwareRayTracing"), 0);
		SetCVarInt(TEXT("r.Lumen.DiffuseIndirect.Allow"), 1);
		SetCVarInt(TEXT("r.Lumen.TraceMeshSDFs.Allow"), 0);
		SetCVarInt(TEXT("r.LumenScene.SurfaceCache.AtlasSize"), 2048);
		SetCVarInt(TEXT("r.LumenScene.SurfaceCache.CardTexelDensityScale"), 50);
		SetCVarInt(TEXT("r.LumenScene.SurfaceCache.CardMinResolution"), 2);
		SetCVarInt(TEXT("r.LumenScene.SurfaceCache.CardMaxResolution"), 256);
		SetCVarInt(TEXT("r.LumenScene.SurfaceCache.CardClipSphereCulling.Radius"), 2500);
		SetCVarInt(TEXT("r.LumenScene.DirectLighting.MaxLightsPerTile"), 4);
		SetCVarInt(TEXT("r.LumenScene.DirectLighting.UpdateFactor"), 128);
		SetCVarInt(TEXT("r.LumenScene.Radiosity.UpdateFactor"), 128);
		SetCVarInt(TEXT("r.LumenScene.Radiosity.ProbeSpacing"), 4);
		SetCVarInt(TEXT("r.LumenScene.Radiosity.HemisphereProbeResolution"), 3);
		SetCVarInt(TEXT("r.Lumen.ScreenProbeGather.ShortRangeAO.DownsampleFactor"), 1);
		SetCVarInt(TEXT("r.Lumen.ScreenProbeGather.ShortRangeAO.HorizonSearch.SliceCount"), 1);
		SetCVarInt(TEXT("r.Lumen.ScreenProbeGather.ShortRangeAO.BentNormal"), 0);
		SetCVarInt(TEXT("r.Lumen.TranslucencyVolume.GridPixelSize"), 128);
		SetCVarInt(TEXT("r.Lumen.TranslucencyVolume.ShareRadianceCacheWithOpaque"), 1);
		SetCVarInt(TEXT("r.Lumen.TranslucencyVolume.SpatialFilter"), 0);
		SetCVarInt(TEXT("r.ReflectionMethod"), 2);
		SetCVarInt(TEXT("r.Lumen.Reflections.Allow"), 0);
		SetCVarInt(TEXT("r.Shadow.Virtual.Enable"), 0);
		SetCVarInt(TEXT("r.DistanceFieldShadowing"), 0);
		SetCVarInt(TEXT("r.Shadow.CSM.MaxCascades"), 3);
		SetCVarInt(TEXT("r.Shadow.MaxCSMResolution"), 2048);
		SetCVarFloat(TEXT("r.Shadow.DistanceScale"), 0.75f);
		SetCVarInt(TEXT("r.Shadow.CSMShadowDepthReuse"), 1);
		SetCVarInt(TEXT("r.Shadow.CSMShadowDepthReuse.Interval"), 2);
		SetCVarInt(TEXT("r.Shadow.CSMShadowDepthReuse.FarInterval"), 4);
		SetCVarInt(TEXT("r.AntiAliasingMethod"), 4);
		SetCVarFloat(TEXT("r.ScreenPercentage"), 72.0f);
		SetCVarInt(TEXT("r.Streaming.PoolSize"), 2000);
		SetCVarInt(TEXT("r.VolumetricFog.GridPixelSize"), 24);
		SetCVarFloat(TEXT("r.Foliage.LODDistanceScale"), 0.70f);
		UE_LOG(LogCornucopia, Log,
		       TEXT("Applied Render Preset: Tier_B_NonRT (Lumen IrradianceVolume + SSR + CSM Reuse + TSR)"));
	}
	else
	{
		SetCVarInt(TEXT("r.DynamicGlobalIlluminationMethod"), 1);
		SetCVarInt(TEXT("r.Lumen.FinalGatherMethod"), 1);
		SetCVarInt(TEXT("r.ReflectionMethod"), 1);
		SetCVarInt(TEXT("r.Lumen.HardwareRayTracing"), 0);
		SetCVarInt(TEXT("r.Lumen.DiffuseIndirect.Allow"), 1);
		SetCVarInt(TEXT("r.Lumen.Reflections.Allow"), 1);
		SetCVarInt(TEXT("r.LumenScene.SurfaceCache.AtlasSize"), 3584);
		SetCVarInt(TEXT("r.LumenScene.SurfaceCache.CardTexelDensityScale"), 100);
		SetCVarInt(TEXT("r.LumenScene.SurfaceCache.CardMinResolution"), 4);
		SetCVarInt(TEXT("r.LumenScene.SurfaceCache.CardMaxResolution"), 512);
		SetCVarInt(TEXT("r.LumenScene.SurfaceCache.CardClipSphereCulling.Radius"), 0);
		SetCVarInt(TEXT("r.LumenScene.DirectLighting.UpdateFactor"), 64);
		SetCVarInt(TEXT("r.Lumen.TranslucencyVolume.GridPixelSize"), 64);
		SetCVarInt(TEXT("r.Lumen.TranslucencyVolume.ShareRadianceCacheWithOpaque"), 0);
		SetCVarInt(TEXT("r.Lumen.TranslucencyVolume.SpatialFilter"), 1);
		SetCVarInt(TEXT("r.Lumen.ScreenProbeGather.DownsampleFactor"), 32);
		SetCVarInt(TEXT("r.Lumen.ScreenProbeGather.TracingOctahedronResolution"), 6);
		SetCVarInt(TEXT("r.Lumen.ScreenProbeGather.Temporal.MaxFramesAccumulated"), 10);
		SetCVarInt(TEXT("r.LumenScene.Radiosity.ProbeSpacing"), 6);
		SetCVarInt(TEXT("r.Lumen.Reflections.DownsampleFactor"), 2);
		SetCVarFloat(TEXT("r.Lumen.Reflections.MaxRoughnessToTrace"), 0.35f);
		SetCVarInt(TEXT("r.Shadow.CSMShadowDepthReuse"), 0);
		SetCVarInt(TEXT("r.Shadow.Virtual.Enable"), 1);
		SetCVarInt(TEXT("r.DistanceFieldShadowing"), 0);
		SetCVarInt(TEXT("r.Shadow.Virtual.MaxPhysicalPages"), 1024);
		SetCVarFloat(TEXT("r.Shadow.Virtual.ResolutionLodBiasDirectional"), 0.5f);
		SetCVarInt(TEXT("r.Shadow.Virtual.Clipmap.LastLevel"), 21);
		SetCVarInt(TEXT("r.AntiAliasingMethod"), 4);
		SetCVarFloat(TEXT("r.ScreenPercentage"), 75.0f);
		SetCVarInt(TEXT("r.Streaming.PoolSize"), 2500);
		SetCVarInt(TEXT("r.VolumetricFog.GridPixelSize"), 24);
		SetCVarFloat(TEXT("r.Foliage.LODDistanceScale"), 0.80f);
		UE_LOG(LogCornucopia, Log, TEXT("Applied Render Preset: Tier_A_SoftwareLumen (Software Lumen + VSM + TSR)"));
	}
}

bool ACornucopiaGameMode::SetSelectedPlayerToken(FName TokenRowName)
{
	FNamedTributeTokenEntry Resolved;
	if (!UTributeTokenComponent::ResolveTokenEntry(TokenRowName, nullptr, Resolved))
	{
		return false;
	}

	MatchConfig.PlayerTokenRowName = Resolved.TokenId;
	bExplicitPlayerTokenSpecified = true;
	AssignedTokensByTributeId.Add(0, Resolved.TokenId.ToString());

	if (UWorld* World = GetWorld())
	{
		if (UCornucopiaTelemetrySubsystem* Telemetry = World->GetSubsystem<UCornucopiaTelemetrySubsystem>())
		{
			Telemetry->RecordEquippedToken(0, Resolved.TokenId.ToString());
		}

		// If the local player tribute is already spawned (e.g. pre-match lobby or podium countdown), update live
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			if (ATributeCharacter* PlayerTribute = Cast<ATributeCharacter>(PC->GetPawn()))
			{
				PlayerTribute->EquipTributeToken(Resolved.TokenId);
			}
		}
	}

	UE_LOG(LogCornucopia, Log, TEXT("ACornucopiaGameMode::SetSelectedPlayerToken -> %s (%s)"),
	       *Resolved.TokenId.ToString(), *Resolved.Row.DisplayName);
	return true;
}

TMap<int32, FString> ACornucopiaGameMode::AssignMatchTributeTokens()
{
	AssignedTokensByTributeId.Reset();

	TArray<FNamedTributeTokenEntry> SortedTokens;
	UTributeTokenComponent::LoadAllTokenEntries(nullptr, SortedTokens);
	if (SortedTokens.IsEmpty())
	{
		return AssignedTokensByTributeId;
	}

	// Obtain isolated Tokens RNG channel deterministically derived from MatchSeed so other channels are never perturbed
	FRandomStream LocalTokensRng(
	    UCornucopiaRNGSubsystem::DeriveChannelSeed(MatchConfig.MatchSeed, ECornucopiaRNGChannel::Tokens));
	FRandomStream* TokensRng = &LocalTokensRng;
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UCornucopiaRNGSubsystem* RNG = GI->GetSubsystem<UCornucopiaRNGSubsystem>())
		{
			TokensRng = &RNG->GetStream(ECornucopiaRNGChannel::Tokens);
			TokensRng->Initialize(
			    UCornucopiaRNGSubsystem::DeriveChannelSeed(MatchConfig.MatchSeed, ECornucopiaRNGChannel::Tokens));
		}
	}

	const int32 TotalTributes = MatchConfig.GetTotalTributeCount();
	AssignedTokensByTributeId.Reserve(TotalTributes);

	// Validate player pre-match selection (fallback to TOK_MockingjayPin if unset/invalid)
	FNamedTributeTokenEntry ResolvedPlayerToken;
	if (!UTributeTokenComponent::ResolveTokenEntry(MatchConfig.PlayerTokenRowName, nullptr, ResolvedPlayerToken))
	{
		ResolvedPlayerToken = SortedTokens[0];
		for (const FNamedTributeTokenEntry& Candidate : SortedTokens)
		{
			if (Candidate.TokenId == FName(TEXT("TOK_MockingjayPin")))
			{
				ResolvedPlayerToken = Candidate;
				break;
			}
		}
		MatchConfig.PlayerTokenRowName = ResolvedPlayerToken.TokenId;
	}

	for (int32 TributeId = 0; TributeId < TotalTributes; ++TributeId)
	{
		const int32 RolledIndex = TokensRng->RandRange(0, SortedTokens.Num() - 1);
		FName SelectedTokenId = SortedTokens[RolledIndex].TokenId;

		// Tribute 0 uses the pre-match player selection in interactive play or whenever -PlayerToken= was explicit.
		if (TributeId == 0 && (!bAutoSoakAllBots || bExplicitPlayerTokenSpecified))
		{
			SelectedTokenId = ResolvedPlayerToken.TokenId;
		}

		AssignedTokensByTributeId.Add(TributeId, SelectedTokenId.ToString());
	}

	UE_LOG(LogCornucopia, Log,
	       TEXT("ACornucopiaGameMode::AssignMatchTributeTokens READY | Seed=%d | Tributes=%d | Tribute0=%s | "
	            "CatalogSize=%d"),
	       MatchConfig.MatchSeed, TotalTributes, *AssignedTokensByTributeId.FindRef(0), SortedTokens.Num());

	return AssignedTokensByTributeId;
}

FName ACornucopiaGameMode::GetAssignedTokenForTribute(int32 TributeId) const
{
	if (const FString* Found = AssignedTokensByTributeId.Find(TributeId))
	{
		return FName(**Found);
	}
	return (TributeId == 0) ? MatchConfig.PlayerTokenRowName : NAME_None;
}

TMap<int32, FTributeRosterIdentity> ACornucopiaGameMode::AssignMatchTributeRoster()
{
	AssignedRosterByTributeId.Reset();
	const int32 TotalTributes = MatchConfig.GetTotalTributeCount();
	AssignedRosterByTributeId.Reserve(TotalTributes);

	for (int32 TributeId = 0; TributeId < TotalTributes; ++TributeId)
	{
		AssignedRosterByTributeId.Add(TributeId, CornucopiaRoster::BuildIdentityForTribute(TributeId));
	}

	UE_LOG(LogCornucopia, Log,
	       TEXT("ACornucopiaGameMode::AssignMatchTributeRoster READY | Mode=%s | Tributes=%d | Districts=1..12"),
	       MatchConfig.MatchMode == EMatchMode::QuarterQuell48 ? TEXT("QuarterQuell48") : TEXT("Standard24"),
	       TotalTributes);

	return AssignedRosterByTributeId;
}

FTributeRosterIdentity ACornucopiaGameMode::GetAssignedRosterForTribute(int32 TributeId) const
{
	if (const FTributeRosterIdentity* Found = AssignedRosterByTributeId.Find(TributeId))
	{
		return *Found;
	}
	return CornucopiaRoster::BuildIdentityForTribute(TributeId);
}

void ACornucopiaGameMode::NotifyTributeEliminated(ATributeCharacter* Victim, AActor* InstigatorActor,
                                                  AActor* CauserActor, const FGameplayTag& DamageSourceTag)
{
	if (!IsValid(Victim))
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>();
	const bool bAlreadyRecordedLandmine =
	    (DamageSourceTag == CornucopiaTags::Damage_Hazard_Landmine && Cast<APodiumActor>(CauserActor) != nullptr);

	LastEliminatedTributeId = Victim->GetTributeId();

	const ATributeCharacter* AttackerTribute = Cast<ATributeCharacter>(InstigatorActor);
	const int32 AttackerId =
	    (AttackerTribute && AttackerTribute != Victim) ? AttackerTribute->GetTributeId() : INDEX_NONE;

	if (GS)
	{
		if (AttackerId == 0 && Victim->GetTributeId() != 0)
		{
			GS->IncrementPlayerEliminations();
		}
		if (Victim->GetTributeId() == 0)
		{
			// At this point GS->RecordTributeEliminated() has not been called yet for either landmine or combat deaths,
			// so AliveTributeCount equals the player's exact placement rank (e.g. #24/24 or #48/48 on first death).
			const int32 Rank = FMath::Clamp(GS->GetAliveTributeCount(), 2, FMath::Max(2, GS->GetTotalTributeCount()));
			GS->RecordPlayerEliminatedOutcome(Rank, FormatEliminationCauseLabel(DamageSourceTag, AttackerId),
			                                  FMath::Max(0.0f, GS->GetMatchClockSeconds()));
			// Close any active Pause overlay and immediately unlock cursor for the TRIBUTE ELIMINATED screen
			// (covers both PodiumCountdown landmine step-off deaths and ActiveMatch deaths).
			for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
			{
				if (ATributePlayerController* PC = Cast<ATributePlayerController>(It->Get()))
				{
					PC->SetPauseMenuOpen(false);
				}
			}
			UnlockLocalPlayerCursorForOverlay();
		}
	}

	// APodiumActor::DetonateLandmine already records telemetry & decrements AliveTributeCount for landmine step-offs.
	if (!bAlreadyRecordedLandmine)
	{
		const int32 VictimDistrict = Victim->GetDistrictNumber();
		const int32 AttackerDistrict =
		    (AttackerTribute && AttackerId != INDEX_NONE)
		        ? AttackerTribute->GetDistrictNumber()
		        : (AttackerId != INDEX_NONE ? CornucopiaRoster::ResolveDistrictNumber(AttackerId) : 0);

		if (UCornucopiaTelemetrySubsystem* Telemetry = World->GetSubsystem<UCornucopiaTelemetrySubsystem>())
		{
			FEliminationTelemetryRecord Record;
			if (GS)
			{
				Record.MatchTimestampSeconds = GS->GetMatchClockSeconds();
			}
			Record.VictimId = Victim->GetTributeId();
			Record.VictimDistrict = VictimDistrict;
			Record.VictimBodyVariant = CornucopiaRoster::BodyVariantToString(Victim->GetBodyVariant());
			Record.AttackerId = AttackerId;
			Record.AttackerDistrict = AttackerDistrict;
			if (AttackerTribute && AttackerId != INDEX_NONE)
			{
				Record.AttackerBodyVariant = CornucopiaRoster::BodyVariantToString(AttackerTribute->GetBodyVariant());
			}
			const FName VictimTokenId = Victim->GetEquippedTokenId();
			Record.VictimToken =
			    !VictimTokenId.IsNone() ? VictimTokenId.ToString() : AssignedTokensByTributeId.FindRef(Record.VictimId);
			if (AttackerTribute && AttackerId != INDEX_NONE)
			{
				const FName AttackerTokenId = AttackerTribute->GetEquippedTokenId();
				Record.AttackerToken = !AttackerTokenId.IsNone() ? AttackerTokenId.ToString()
				                                                 : AssignedTokensByTributeId.FindRef(AttackerId);
			}
			Record.DamageSourceTag = DamageSourceTag.IsValid() ? DamageSourceTag.ToString() : TEXT("Damage.Unknown");
			Record.WorldLocation = Victim->GetActorLocation();
			Telemetry->RecordElimination(Record);
		}

		if (GS)
		{
			GS->PushKillfeedEntry(Victim->GetTributeId(), VictimDistrict, AttackerId, AttackerDistrict,
			                      FormatEliminationCauseLabel(DamageSourceTag, AttackerId));
			GS->RecordTributeEliminated();
		}
	}

	if (UTributeTrustSubsystem* TrustSub = World->GetSubsystem<UTributeTrustSubsystem>())
	{
		TrustSub->NotifyTributeEliminated(Victim->GetTributeId());
	}

	if (UGamemakerDirectorSubsystem* GMDirector = World->GetSubsystem<UGamemakerDirectorSubsystem>())
	{
		float EffTime = 0.0f;
		if (GS)
		{
			EffTime = FMath::Max(0.0f, GS->GetMatchClockSeconds() + AArenaHazardZoneActor::PodiumDurationOffsetSeconds);
		}
		GMDirector->NotifyEliminationOccurred(EffTime);
	}

	if (UCornucopiaAudioSubsystem* AudioSub = World->GetSubsystem<UCornucopiaAudioSubsystem>())
	{
		AudioSub->PlayCannonBoom(Victim->GetActorLocation(), Victim->GetTributeId());
	}

	// Reliable Victory / Match-End Detection (including player combat, AI combat, Muttations, and Storm / Hazard Zone):
	// whenever AliveTributeCount <= 1 during an ActiveMatch, immediately transition GameState to MatchEnded,
	// record VictorTributeId (sole surviving tribute), and unlock cursor for the Victory / Elimination overlay.
	if (GS && GS->GetMatchPhase() == EMatchPhase::ActiveMatch && GS->GetAliveTributeCount() <= 1)
	{
		int32 VictorId = INDEX_NONE;
		for (TActorIterator<ATributeCharacter> It(World); It; ++It)
		{
			const ATributeCharacter* Candidate = *It;
			if (IsValid(Candidate) && Candidate != Victim && !Candidate->IsDead() && !Candidate->IsTrainingDummy())
			{
				if (VictorId == INDEX_NONE || Candidate->GetTributeId() < VictorId)
				{
					VictorId = Candidate->GetTributeId();
				}
			}
		}
		if (VictorId == INDEX_NONE)
		{
			VictorId = LastEliminatedTributeId;
		}
		GS->MarkMatchEnded(VictorId);
		UnlockLocalPlayerCursorForOverlay();
		FinalizeSoakTelemetryAndExit(VictorId);
	}

	UE_LOG(LogCornucopia, Warning, TEXT("ACornucopiaGameMode::NotifyTributeEliminated Victim=%d Attacker=%d Tag=%s"),
	       Victim->GetTributeId(), AttackerId,
	       DamageSourceTag.IsValid() ? *DamageSourceTag.ToString() : TEXT("Damage.Unknown"));
}

void ACornucopiaGameMode::HandleMainMenuBackdropReady(const FString& /*ArenaLayoutHash*/,
                                                      UArenaWaypointGraph* /*WaypointGraph*/)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	if (UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
	{
		ArenaGen->OnArenaReady.RemoveDynamic(this, &ACornucopiaGameMode::HandleMainMenuBackdropReady);
	}

	const ACornucopiaGameState* GS = GetGameState<ACornucopiaGameState>();
	if (!GS || GS->GetMatchPhase() != EMatchPhase::MainMenu)
	{
		return;
	}

	if (!IsValid(CornucopiaGenerator))
	{
		float CenterZ = 0.0f;
		if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
		{
			if (!ArenaGen->GetTerrainChunks().IsEmpty())
			{
				CenterZ = ArenaGen->SampleHeightAtWorldXY(0.0f, 0.0f);
			}
		}
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		CornucopiaGenerator = World->SpawnActor<ACornucopiaGenerator>(
		    ACornucopiaGenerator::StaticClass(), FVector(0.0f, 0.0f, CenterZ), FRotator::ZeroRotator, SpawnParams);
	}

	if (IsValid(CornucopiaGenerator))
	{
		const int32 PrevSeed = MatchConfig.MatchSeed;
		const EMatchMode PrevMode = MatchConfig.MatchMode;
		MatchConfig.MatchSeed = 1001;
		MatchConfig.MatchMode = EMatchMode::Standard24;
		CornucopiaGenerator->GenerateForMatch(MatchConfig.MatchSeed, MatchConfig.MatchMode);
		MatchConfig.MatchSeed = PrevSeed;
		MatchConfig.MatchMode = PrevMode;
		// Keep the Main Menu Cornucopia showcase clean with zero loot items on the ground
		CleanupDynamicMatchActors();
	}
}

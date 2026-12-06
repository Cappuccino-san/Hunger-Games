#include "Core/CornucopiaGameMode.h"
#include "Arena/ArenaGeneratorSubsystem.h"
#include "Arena/CornucopiaGenerator.h"
#include "Core/CornucopiaModule.h"
#include "Core/CornucopiaRNGSubsystem.h"
#include "Core/CornucopiaTelemetrySubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

ACornucopiaGameMode::ACornucopiaGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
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

	if (UGameInstance* GI = GetGameInstance())
	{
		if (UCornucopiaRNGSubsystem* RNG = GI->GetSubsystem<UCornucopiaRNGSubsystem>())
		{
			RNG->InitializeMatchSeed(MatchConfig.MatchSeed);
		}
	}

	UE_LOG(LogCornucopia, Log, TEXT("ACornucopiaGameMode::InitGame Seed=%d Mode=%d Tributes=%d"), MatchConfig.MatchSeed,
	       static_cast<int32>(MatchConfig.MatchMode), MatchConfig.GetTotalTributeCount());
}

void ACornucopiaGameMode::StartPlay()
{
	ApplyRenderTierPreset(MatchConfig.RenderTier);

	if (UWorld* World = GetWorld())
	{
		if (UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
		{
			// Bind Stage 2 (Cornucopia + loot) strictly behind [M1.01] 64/64 terrain collision completion.
			ArenaGen->OnArenaReady.RemoveDynamic(this, &ACornucopiaGameMode::HandleArenaReady);
			ArenaGen->OnArenaReady.AddDynamic(this, &ACornucopiaGameMode::HandleArenaReady);
			CachedArenaLayoutHash = ArenaGen->GenerateArena(MatchConfig.MatchSeed, MatchConfig.MatchMode);
		}
	}

	Super::StartPlay();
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
	if (UWorld* World = GetWorld())
	{
		if (UCornucopiaTelemetrySubsystem* Telemetry = World->GetSubsystem<UCornucopiaTelemetrySubsystem>())
		{
			TMap<int32, FString> EmptyTokens;
			Telemetry->BeginMatchSession(MatchConfig, CachedArenaLayoutHash, ArchetypeRowName, LootManifestHash,
			                             EmptyTokens);
		}
	}

	UE_LOG(LogCornucopia, Log,
	       TEXT("ACornucopiaGameMode Stage 2 complete: Archetype=%s | SpawnedLoot=%d | LootManifestHash=%s"),
	       *ArchetypeRowName, SpawnedLootCount, *LootManifestHash);
}

void ACornucopiaGameMode::ApplyRenderTierPreset(ERenderTierPreset TierPreset)
{
	auto SetCVarInt = [](const TCHAR* Name, int32 Value)
	{
		if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			Var->Set(Value, ECVF_SetByGameSetting);
		}
	};

	auto SetCVarFloat = [](const TCHAR* Name, float Value)
	{
		if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			Var->Set(Value, ECVF_SetByGameSetting);
		}
	};

	if (TierPreset == ERenderTierPreset::Tier_B_NonRT)
	{
		SetCVarInt(TEXT("r.DynamicGlobalIlluminationMethod"), 2);
		SetCVarInt(TEXT("r.ReflectionMethod"), 2);
		SetCVarInt(TEXT("r.Lumen.DiffuseIndirect.Allow"), 0);
		SetCVarInt(TEXT("r.Shadow.Virtual.Enable"), 0);
		SetCVarInt(TEXT("r.Shadow.CSM.MaxCascades"), 3);
		SetCVarInt(TEXT("r.AntiAliasingMethod"), 4);
		SetCVarFloat(TEXT("r.ScreenPercentage"), 72.0f);
		SetCVarInt(TEXT("r.Streaming.PoolSize"), 2000);
		UE_LOG(LogCornucopia, Log, TEXT("Applied Render Preset: Tier_B_NonRT (SSGI + CSM + TSR)"));
	}
	else
	{
		SetCVarInt(TEXT("r.DynamicGlobalIlluminationMethod"), 1);
		SetCVarInt(TEXT("r.ReflectionMethod"), 1);
		SetCVarInt(TEXT("r.Lumen.HardwareRayTracing"), 0);
		SetCVarInt(TEXT("r.Lumen.DiffuseIndirect.Allow"), 1);
		SetCVarInt(TEXT("r.Shadow.Virtual.Enable"), 1);
		SetCVarInt(TEXT("r.AntiAliasingMethod"), 4);
		SetCVarFloat(TEXT("r.ScreenPercentage"), 75.0f);
		SetCVarInt(TEXT("r.Streaming.PoolSize"), 2500);
		UE_LOG(LogCornucopia, Log, TEXT("Applied Render Preset: Tier_A_SoftwareLumen (Software Lumen + VSM + TSR)"));
	}
}

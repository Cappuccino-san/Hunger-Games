#include "Core/CornucopiaGameMode.h"
#include "Arena/ArenaGeneratorSubsystem.h"
#include "Core/CornucopiaModule.h"
#include "Core/CornucopiaRNGSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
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
			ArenaGen->GenerateArena(MatchConfig.MatchSeed, MatchConfig.MatchMode);
		}
	}

	Super::StartPlay();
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

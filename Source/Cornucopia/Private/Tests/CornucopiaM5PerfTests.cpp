#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AI/AISignificanceSubsystem.h"
#include "Audio/CornucopiaAudioSubsystem.h"
#include "Core/CornucopiaPerfProfilerSubsystem.h"
#include "Core/CornucopiaTypes.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
constexpr EAutomationTestFlags CornucopiaM5PerfTestFlags =
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

struct FScopedM5PerfTestWorld
{
	UWorld* World = nullptr;

	FScopedM5PerfTestWorld()
	{
		UWorld::InitializationValues IVS = UWorld::InitializationValues()
		                                       .CreatePhysicsScene(true)
		                                       .ShouldSimulatePhysics(true)
		                                       .EnableTraceCollision(true)
		                                       .CreateNavigation(false)
		                                       .CreateAISystem(false);
		World = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld=*/false,
		                            FName(TEXT("CornucopiaM5PerfVerificationWorld")), nullptr, /*bAddToRoot=*/true,
		                            ERHIFeatureLevel::Num, &IVS);
		check(World != nullptr);

		FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
		WorldContext.SetCurrentWorld(World);

		World->InitializeActorsForPlay(FURL());
		if (AWorldSettings* WS = World->GetWorldSettings())
		{
			WS->NotifyBeginPlay();
			WS->NotifyMatchStarted();
		}
		World->BeginPlay();
	}

	~FScopedM5PerfTestWorld()
	{
		if (World)
		{
			if (UAISignificanceSubsystem* AISig = World->GetSubsystem<UAISignificanceSubsystem>())
			{
				AISig->ClearAllTrackedBots(/*bDestroyActors=*/true);
			}
			World->BeginTearingDown();
			World->DestroyWorld(/*bInformEngineOfWorld=*/false);
			GEngine->DestroyWorldContext(World);
			World = nullptr;
		}
	}
};
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM5PerfProfilerContractTest, "Cornucopia.M5.PerfProfilerAndCaptureContract",
                                 CornucopiaM5PerfTestFlags)

bool FCornucopiaM5PerfProfilerContractTest::RunTest(const FString& Parameters)
{
	FScopedM5PerfTestWorld Scope;
	UWorld* World = Scope.World;
	TestNotNull(TEXT("Test world created"), World);

	UCornucopiaPerfProfilerSubsystem* PerfSub = World->GetSubsystem<UCornucopiaPerfProfilerSubsystem>();
	UAISignificanceSubsystem* AISig = World->GetSubsystem<UAISignificanceSubsystem>();
	UCornucopiaAudioSubsystem* AudioSub = World->GetSubsystem<UCornucopiaAudioSubsystem>();
	TestNotNull(TEXT("UCornucopiaPerfProfilerSubsystem available"), PerfSub);
	TestNotNull(TEXT("UAISignificanceSubsystem available"), AISig);
	TestNotNull(TEXT("UCornucopiaAudioSubsystem available"), AudioSub);
	if (!PerfSub || !AISig || !AudioSub)
	{
		return false;
	}

	TestFalse(TEXT("PerfProfiler is idle by default"), PerfSub->IsCapturing());

	// Spawn 47 AI tributes (QuarterQuell48 budget: <=8 Tier-0, <=10 Tier-1, 29 Tier-2)
	AISig->InitializeAIRNG(1001);
	const int32 SpawnedBots = AISig->SpawnBotTributes(47, /*bDistributeAcrossArena=*/true);
	TestEqual(TEXT("Spawned 47 QuarterQuell48 bots"), SpawnedBots, 47);
	AISig->SetViewerLocationOverride(FVector::ZeroVector);
	AISig->UpdateTiers(FVector::ZeroVector, 0.016f);

	// Emit a few audio requests so audio concurrency stats are non-zero and bounded <=32
	AudioSub->ResetAudioBudgetState();
	AudioSub->PlayCannonBoom(FVector::ZeroVector, 1);
	AudioSub->PlayWeaponImpact(FVector(500.0f, 0.0f, 0.0f), nullptr, ECornucopiaWeaponArchetype::Spear, false);

	FMatchConfiguration Config;
	Config.MatchMode = EMatchMode::QuarterQuell48;
	Config.MatchSeed = 1001;
	Config.RenderTier = ERenderTierPreset::Tier_A_SoftwareLumen;

	const FString Prefix = TEXT("_autotest_m5_perf_verify");
	PerfSub->BeginCapture(Config, Prefix, /*InWarmupSeconds=*/0.0f, /*InDurationSeconds=*/10.0f,
	                      /*InFirestormTriggerSeconds=*/5.0f, /*bInAutoExitOnComplete=*/false);
	TestTrue(TEXT("PerfProfiler active after BeginCapture"), PerfSub->IsCapturing());

	for (int32 i = 0; i < 8; ++i)
	{
		PerfSub->Tick(1.0f / 60.0f);
	}

	const FCornucopiaPerfSummary Summary = PerfSub->ComputeSummary();
	TestEqual(TEXT("Sampled 8 post-warmup frames"), Summary.SampledFrames, 8);
	TestEqual(TEXT("Summary MatchMode is QuarterQuell48"), Summary.MatchMode, FString(TEXT("QuarterQuell48")));
	TestEqual(TEXT("Summary RenderTier is Tier_A_SoftwareLumen"), Summary.RenderTier,
	          FString(TEXT("Tier_A_SoftwareLumen")));
	TestTrue(TEXT("PeakTier0Bots <= 8"), Summary.PeakTier0Bots <= UAISignificanceSubsystem::MaxTier0Bots);
	TestTrue(TEXT("PeakTier1Bots <= 10"), Summary.PeakTier1Bots <= UAISignificanceSubsystem::MaxTier1Bots);
	TestEqual(TEXT("PeakTier2Bots == 29 in QuarterQuell48"), Summary.PeakTier2Bots, 29);
	TestTrue(TEXT("PeakAudioVoices <= 32"),
	         Summary.PeakAudioVoices <= UCornucopiaPerfProfilerSubsystem::MaxAudioVoicesBudget);
	TestTrue(TEXT("PassAIBudgets gate true"), Summary.bPassAIBudgets);
	TestTrue(TEXT("PassAudioBudget gate true"), Summary.bPassAudioBudget);

	FString CsvPath;
	FString JsonPath;
	const bool bExported = PerfSub->StopCaptureAndExport(CsvPath, JsonPath);
	TestTrue(TEXT("StopCaptureAndExport succeeded"), bExported);
	TestFalse(TEXT("PerfProfiler stopped after StopCaptureAndExport"), PerfSub->IsCapturing());

	FString CsvText;
	FString JsonText;
	TestTrue(TEXT("CSV file exists and readable"), FFileHelper::LoadFileToString(CsvText, *CsvPath));
	TestTrue(TEXT("JSON file exists and readable"), FFileHelper::LoadFileToString(JsonText, *JsonPath));
	TestTrue(TEXT("CSV has expected header"),
	         CsvText.StartsWith(TEXT("FrameIndex,ElapsedSec,MatchTimeSec,Phase,FrameMs")));

	TSharedPtr<FJsonObject> ParsedJson;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
	TestTrue(TEXT("JSON summary parses cleanly"),
	         FJsonSerializer::Deserialize(Reader, ParsedJson) && ParsedJson.IsValid());
	if (ParsedJson.IsValid())
	{
		TestEqual(TEXT("JSON SampledFrames == 8"),
		          static_cast<int32>(ParsedJson->GetNumberField(TEXT("SampledFrames"))), 8);
		TestEqual(TEXT("JSON PeakTier2Bots == 29"),
		          static_cast<int32>(ParsedJson->GetNumberField(TEXT("PeakTier2Bots"))), 29);
	}

	// Clean up temporary test artifacts
	IFileManager::Get().Delete(*CsvPath, false, true);
	IFileManager::Get().Delete(*JsonPath, false, true);

	return !HasAnyErrors();
}

#endif // WITH_DEV_AUTOMATION_TESTS

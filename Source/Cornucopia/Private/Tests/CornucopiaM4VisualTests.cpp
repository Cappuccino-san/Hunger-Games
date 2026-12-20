#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Arena/ArenaBiomeScatterActor.h"
#include "Arena/ArenaGeneratorSubsystem.h"
#include "Arena/ArenaHazardZoneActor.h"
#include "Arena/ArenaTerrainChunk.h"
#include "Arena/CornucopiaGenerator.h"
#include "Arena/LootPickupActor.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Audio/CornucopiaAudioSubsystem.h"
#include "Character/InventoryComponent.h"
#include "Character/TributeAnimInstance.h"
#include "Character/TributeCharacter.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/CornucopiaGameMode.h"
#include "Core/CornucopiaTypes.h"
#include "HAL/IConsoleManager.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "GameFramework/WorldSettings.h"
#include "Gamemaker/HazardFirestormActor.h"
#include "Gamemaker/HazardToxicFogActor.h"
#include "Gamemaker/MuttationCharacter.h"
#include "Gamemaker/SponsorParachuteActor.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "GAS/TributeTokenComponent.h"
#include "Misc/App.h"
#include "PCGGraph.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundConcurrency.h"
#include "Sound/SoundWave.h"

namespace
{
constexpr EAutomationTestFlags CornucopiaM4VisualTestFlags =
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

struct FScopedM4VisualTestWorld
{
	UWorld* World = nullptr;

	FScopedM4VisualTestWorld()
	{
		UWorld::InitializationValues IVS = UWorld::InitializationValues()
		                                       .CreatePhysicsScene(true)
		                                       .ShouldSimulatePhysics(true)
		                                       .EnableTraceCollision(true)
		                                       .CreateNavigation(false)
		                                       .CreateAISystem(false);
		World = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld=*/false,
		                            FName(TEXT("CornucopiaM4VisualVerificationWorld")), nullptr, /*bAddToRoot=*/true,
		                            ERHIFeatureLevel::Num, &IVS);
		check(World != nullptr);

		FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
		WorldContext.SetCurrentWorld(World);

		World->InitializeActorsForPlay(FURL());
		if (AWorldSettings* WS = World->GetWorldSettings())
		{
			WS->NotifyBeginPlay();
		}
		World->BeginPlay();
	}

	~FScopedM4VisualTestWorld()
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
};
} // namespace

// ============================================================================
// Test 1: M_ArenaTerrainMaster & M_HazardEmissive Load Cleanly + Bound to All 64 Chunks & Hazards
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM4MaterialsAndChunkBindingTest,
                                 "Cornucopia.M4.MaterialsLoadAndBindToAll64Chunks", CornucopiaM4VisualTestFlags)

bool FCornucopiaM4MaterialsAndChunkBindingTest::RunTest(const FString& /*Parameters*/)
{
	// 1. Verify M_ArenaTerrainMaster loads cleanly and exposes expected parameters
	UMaterialInterface* TerrainMatIface = LoadObject<UMaterialInterface>(
	    nullptr, TEXT("/Game/Cornucopia/Materials/M_ArenaTerrainMaster.M_ArenaTerrainMaster"));
	TestNotNull(TEXT("M_ArenaTerrainMaster loads cleanly"), TerrainMatIface);
	if (!TerrainMatIface)
	{
		return false;
	}

	const UMaterial* TerrainMat = TerrainMatIface->GetMaterial();
	TestNotNull(TEXT("M_ArenaTerrainMaster resolves base UMaterial"), TerrainMat);
	if (TerrainMat)
	{
		TestEqual(TEXT("M_ArenaTerrainMaster BlendMode is Opaque"), TerrainMat->GetBlendMode(), BLEND_Opaque);
		float ScalarVal = 0.0f;
		TestTrue(TEXT("M_ArenaTerrainMaster exposes UseExternalTextures scalar"),
		         TerrainMatIface->GetScalarParameterValue(FName(TEXT("UseExternalTextures")), ScalarVal));
		TestTrue(TEXT("M_ArenaTerrainMaster exposes WaterTableZCm scalar"),
		         TerrainMatIface->GetScalarParameterValue(FName(TEXT("WaterTableZCm")), ScalarVal));
		TestTrue(TEXT("M_ArenaTerrainMaster exposes CliffSlopeStartZ scalar"),
		         TerrainMatIface->GetScalarParameterValue(FName(TEXT("CliffSlopeStartZ")), ScalarVal));
		FLinearColor VecVal;
		TestTrue(TEXT("M_ArenaTerrainMaster exposes BiomeR_Forest_ColorDark vector"),
		         TerrainMatIface->GetVectorParameterValue(FName(TEXT("BiomeR_Forest_ColorDark")), VecVal));
	}

	// 2. Verify M_HazardEmissive loads cleanly (two-sided, unlit, translucent, TintColor/EmissiveStrength/Opacity)
	UMaterialInterface* HazardMatIface =
	    LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Cornucopia/Materials/M_HazardEmissive.M_HazardEmissive"));
	TestNotNull(TEXT("M_HazardEmissive loads cleanly"), HazardMatIface);
	if (!HazardMatIface)
	{
		return false;
	}

	const UMaterial* HazardMat = HazardMatIface->GetMaterial();
	TestNotNull(TEXT("M_HazardEmissive resolves base UMaterial"), HazardMat);
	if (HazardMat)
	{
		TestEqual(TEXT("M_HazardEmissive BlendMode is Translucent"), HazardMat->GetBlendMode(), BLEND_Translucent);
		TestTrue(TEXT("M_HazardEmissive is TwoSided"), HazardMat->IsTwoSided());
		TestTrue(TEXT("M_HazardEmissive ShadingModel is Unlit"),
		         HazardMat->GetShadingModels().HasShadingModel(MSM_Unlit));

		FLinearColor TintVal;
		float EmissiveVal = 0.0f;
		float OpacityVal = 0.0f;
		TestTrue(TEXT("M_HazardEmissive exposes TintColor"),
		         HazardMatIface->GetVectorParameterValue(FName(TEXT("TintColor")), TintVal));
		TestTrue(TEXT("M_HazardEmissive exposes EmissiveStrength"),
		         HazardMatIface->GetScalarParameterValue(FName(TEXT("EmissiveStrength")), EmissiveVal));
		TestTrue(TEXT("M_HazardEmissive exposes Opacity"),
		         HazardMatIface->GetScalarParameterValue(FName(TEXT("Opacity")), OpacityVal));
	}

	// 3. Generate a full 64-chunk arena and verify M_ArenaTerrainMaster is bound to every chunk
	FScopedM4VisualTestWorld Env;
	UArenaGeneratorSubsystem* ArenaGen = Env.World ? Env.World->GetSubsystem<UArenaGeneratorSubsystem>() : nullptr;
	TestNotNull(TEXT("UArenaGeneratorSubsystem exists"), ArenaGen);
	if (!ArenaGen)
	{
		return false;
	}

	const FString LayoutHash = ArenaGen->GenerateArena(1001, EMatchMode::Standard24);
	TestFalse(TEXT("Arena generated with non-empty hash"), LayoutHash.IsEmpty());

	const TArray<TObjectPtr<AArenaTerrainChunk>>& Chunks = ArenaGen->GetTerrainChunks();
	TestEqual(TEXT("Exactly 64 terrain chunks spawned"), Chunks.Num(), UArenaGeneratorSubsystem::TotalChunks);

	int32 BoundChunkCount = 0;
	for (const AArenaTerrainChunk* Chunk : Chunks)
	{
		if (!IsValid(Chunk))
		{
			continue;
		}
		const UDynamicMeshComponent* DMC = Chunk->GetDynamicMeshComponent();
		if (DMC && DMC->GetMaterial(0) == TerrainMatIface)
		{
			++BoundChunkCount;
		}
	}
	TestEqual(TEXT("All 64/64 terrain chunks have M_ArenaTerrainMaster bound on slot 0"), BoundChunkCount,
	          UArenaGeneratorSubsystem::TotalChunks);

	// 4. Verify Storm Wall binds M_HazardEmissive MID cleanly
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AArenaHazardZoneActor* Zone = Env.World->SpawnActor<AArenaHazardZoneActor>(
	    AArenaHazardZoneActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("AArenaHazardZoneActor spawned"), Zone);
	if (Zone)
	{
		Zone->InitializeForMatch(1001, EMatchMode::Standard24);
		const UDynamicMeshComponent* WallDMC = Zone->FindComponentByClass<UDynamicMeshComponent>();
		TestNotNull(TEXT("Zone exposes HazardWallMesh"), WallDMC);
		if (WallDMC)
		{
			const UMaterialInterface* Mat0 = WallDMC->GetMaterial(0);
			const UMaterialInterface* Mat1 = WallDMC->GetMaterial(1);
			TestTrue(TEXT("Storm wall slot 0 uses M_HazardEmissive"), Mat0 && Mat0->GetMaterial() == HazardMat);
			TestTrue(TEXT("Storm ground ring slot 1 uses M_HazardEmissive"), Mat1 && Mat1->GetMaterial() == HazardMat);
		}
	}

	return true;
}

// ============================================================================
// Test 2: Enforce <= 2048 px Texture Ceiling Across /Game/Cornucopia & /Game/External
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM4TextureCeilingAuditTest, "Cornucopia.M4.TextureCeilingMax2048Audit",
                                 CornucopiaM4VisualTestFlags)

bool FCornucopiaM4TextureCeilingAuditTest::RunTest(const FString& /*Parameters*/)
{
	constexpr int32 MaxAllowedPx = 2048;

	FAssetRegistryModule& AssetRegistryModule =
	    FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();

	FARFilter Filter;
	Filter.ClassPaths.Add(UTexture2D::StaticClass()->GetClassPathName());
	Filter.bRecursivePaths = true;
	Filter.PackagePaths.Add(FName(TEXT("/Game/Cornucopia")));
	Filter.PackagePaths.Add(FName(TEXT("/Game/External")));

	TArray<FAssetData> TextureAssets;
	AssetRegistry.GetAssets(Filter, TextureAssets);

	int32 Violations = 0;
	for (const FAssetData& AssetData : TextureAssets)
	{
		if (const UTexture2D* Tex = Cast<UTexture2D>(AssetData.GetAsset()))
		{
			const int32 SizeX = Tex->GetSizeX();
			const int32 SizeY = Tex->GetSizeY();
#if WITH_EDITORONLY_DATA
			const int32 MaxCap = Tex->MaxTextureSize;
#else
			const int32 MaxCap = 0;
#endif
			const int32 EffectiveX = (MaxCap > 0) ? FMath::Min(SizeX, MaxCap) : SizeX;
			const int32 EffectiveY = (MaxCap > 0) ? FMath::Min(SizeY, MaxCap) : SizeY;
			if (EffectiveX > MaxAllowedPx || EffectiveY > MaxAllowedPx)
			{
				AddError(FString::Printf(TEXT("Texture '%s' exceeds 2048 px ceiling (%dx%d, MaxTextureSize=%d)"),
				                         *AssetData.GetObjectPathString(), EffectiveX, EffectiveY, MaxCap));
				++Violations;
			}
		}
	}

	TestEqual(TEXT("Zero project/external textures exceed 2048 px ceiling"), Violations, 0);
	return true;
}

// ============================================================================
// Test 3: [M4.02] PCG_ArenaBiomeScatter Asset, 5-Biome Determinism, Exclusion Zones & HISM Cull Budget
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM4BiomePCGScatterTest,
                                 "Cornucopia.M4.BiomePCGScatterExclusionAndHISMBudget", CornucopiaM4VisualTestFlags)

bool FCornucopiaM4BiomePCGScatterTest::RunTest(const FString& /*Parameters*/)
{
	// 1. Verify /Game/Cornucopia/PCG/PCG_ArenaBiomeScatter loads cleanly
	UPCGGraphInterface* PCGGraph = LoadObject<UPCGGraphInterface>(
	    nullptr, TEXT("/Game/Cornucopia/PCG/PCG_ArenaBiomeScatter.PCG_ArenaBiomeScatter"));
	TestNotNull(TEXT("PCG_ArenaBiomeScatter asset loads cleanly"), PCGGraph);

	// 2. Generate full 64-chunk arena on Seed 1001 and wait for collision-cook completion
	FScopedM4VisualTestWorld Env;
	UArenaGeneratorSubsystem* ArenaGen = Env.World ? Env.World->GetSubsystem<UArenaGeneratorSubsystem>() : nullptr;
	TestNotNull(TEXT("UArenaGeneratorSubsystem exists"), ArenaGen);
	if (!ArenaGen)
	{
		return false;
	}

	ArenaGen->GenerateArena(1001, EMatchMode::Standard24);
	for (int32 Step = 0; Step < 200 && !ArenaGen->IsArenaReadyForSpawns(); ++Step)
	{
		FApp::SetDeltaTime(0.02f);
		++GFrameCounter;
		Env.World->Tick(LEVELTICK_All, 0.02f);
	}
	TestTrue(TEXT("Arena 64/64 collision cook completed before PCG scatter"), ArenaGen->IsArenaReadyForSpawns());

	// 24 launch podium coordinates on 45 m ring
	TArray<FVector> PodiumLocs;
	PodiumLocs.Reserve(24);
	for (int32 i = 0; i < 24; ++i)
	{
		const float Ang = (static_cast<float>(i) / 24.0f) * UE_TWO_PI;
		PodiumLocs.Add(FVector(FMath::Cos(Ang) * 4500.0f, FMath::Sin(Ang) * 4500.0f, 0.0f));
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AArenaBiomeScatterActor* ScatterActor = Env.World->SpawnActor<AArenaBiomeScatterActor>(
	    AArenaBiomeScatterActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("AArenaBiomeScatterActor spawned"), ScatterActor);
	if (!ScatterActor)
	{
		return false;
	}

	// Run A on Seed 1001
	TestTrue(TEXT("GenerateBiomeScatter(Seed=1001, Standard24) succeeded"),
	         ScatterActor->GenerateBiomeScatter(1001, EMatchMode::Standard24, PodiumLocs));
	const FBiomeScatterStats StatsA = ScatterActor->GetScatterStats();

	TestTrue(FString::Printf(TEXT("Seed 1001 spawned dense high-cover HISM instances (>= 10000, actual=%d)"),
	                         StatsA.TotalInstances),
	         StatsA.TotalInstances >= 10000);
	TestTrue(TEXT("Total HISM components strictly within <= 16 (zero extra draw calls, << 350 budget)"),
	         StatsA.TotalHISMComponents > 0 && StatsA.TotalHISMComponents <= 16 &&
	             StatsA.TotalHISMComponents <= AArenaBiomeScatterActor::MaxHISMDrawCallBudget);

	// Verify ALL 5 biomes spawn >= 200 distinct HISM instances on Seed 1001 alone
	TestTrue(FString::Printf(TEXT("Seed 1001 PineForest >= 200 (actual=%d)"), StatsA.PineForestInstances),
	         StatsA.PineForestInstances >= 200);
	TestTrue(FString::Printf(TEXT("Seed 1001 RiverGorge/Alpine >= 200 (actual=%d)"), StatsA.RiverGorgeInstances),
	         StatsA.RiverGorgeInstances >= 200);
	TestTrue(FString::Printf(TEXT("Seed 1001 HighlandRuins >= 200 (actual=%d)"), StatsA.HighlandRuinsInstances),
	         StatsA.HighlandRuinsInstances >= 200);
	TestTrue(
	    FString::Printf(TEXT("Seed 1001 ScorchedBasin/Badlands >= 200 (actual=%d)"), StatsA.ScorchedBasinInstances),
	    StatsA.ScorchedBasinInstances >= 200);
	TestTrue(FString::Printf(TEXT("Seed 1001 MistyMarsh >= 200 (actual=%d)"), StatsA.MistyMarshInstances),
	         StatsA.MistyMarshInstances >= 200);

	// 3. Audit EVERY HISM instance for clearing exclusion, podium exclusion, and non-zero EndCullDistance ceilings
	const float ClearingMinCm = ArenaGen->GetClearingRadiusCm() + AArenaBiomeScatterActor::ClearingExclusionBufferCm;
	int32 ClearingIntrusions = 0;
	int32 PodiumIntrusions = 0;
	int32 InvalidCullHISMs = 0;

	for (const TObjectPtr<UHierarchicalInstancedStaticMeshComponent>& HISM : ScatterActor->GetScatterHISMs())
	{
		if (!IsValid(HISM))
		{
			continue;
		}
		if (HISM->InstanceEndCullDistance <= 0 ||
		    HISM->InstanceEndCullDistance > AArenaBiomeScatterActor::CanopyEndCullCm)
		{
			++InvalidCullHISMs;
		}

		const int32 Count = HISM->GetInstanceCount();
		for (int32 idx = 0; idx < Count; ++idx)
		{
			FTransform InstXform;
			if (!HISM->GetInstanceTransform(idx, InstXform, /*bWorldSpace=*/true))
			{
				continue;
			}
			const FVector Loc = InstXform.GetLocation();
			if (Loc.Size2D() < ClearingMinCm - 1.0f)
			{
				++ClearingIntrusions;
			}
			for (const FVector& PodiumLoc : PodiumLocs)
			{
				if (FVector::Dist2D(Loc, PodiumLoc) < AArenaBiomeScatterActor::PodiumExclusionRadiusCm - 1.0f)
				{
					++PodiumIntrusions;
					break;
				}
			}
		}
	}

	TestEqual(TEXT("Zero PCG HISM instances intrude into Cornucopia clearing + 5 m buffer"), ClearingIntrusions, 0);
	TestEqual(TEXT("Zero PCG HISM instances intrude into any podium >= 6 m safety radius"), PodiumIntrusions, 0);
	TestEqual(TEXT("Every HISM enforces non-zero EndCullDistance <= 450 m"), InvalidCullHISMs, 0);

	// 4. Re-run Seed 1001 -> must be bit-identical
	TestTrue(TEXT("Second Seed 1001 scatter run succeeded"),
	         ScatterActor->GenerateBiomeScatter(1001, EMatchMode::Standard24, PodiumLocs));
	const FBiomeScatterStats StatsB = ScatterActor->GetScatterStats();
	TestEqual(TEXT("Seed 1001 ScatterHash bit-identical across runs"), StatsB.ScatterHash, StatsA.ScatterHash);
	TestEqual(TEXT("Seed 1001 TotalInstances identical across runs"), StatsB.TotalInstances, StatsA.TotalInstances);

	// 5. Verify QuarterQuell48 spawns toxic flora HISM instances
	TestTrue(TEXT("QuarterQuell48 scatter succeeded"),
	         ScatterActor->GenerateBiomeScatter(1001, EMatchMode::QuarterQuell48, PodiumLocs));
	TestTrue(TEXT("QuarterQuell48 spawns QuarterQuellToxicInstances > 0"),
	         ScatterActor->GetScatterStats().QuarterQuellToxicInstances > 0);

	// 6. Verify all 5 DT_ArenaBiomes archetypes spawn distinct HISM instances across multi-seed sweep (1001..1006)
	int32 TotalByBiome[5] = {StatsA.PineForestInstances, StatsA.RiverGorgeInstances, StatsA.HighlandRuinsInstances,
	                         StatsA.ScorchedBasinInstances, StatsA.MistyMarshInstances};
	for (int32 Seed = 1002; Seed <= 1006; ++Seed)
	{
		ArenaGen->GenerateArena(Seed, EMatchMode::Standard24);
		for (int32 Step = 0; Step < 200 && !ArenaGen->IsArenaReadyForSpawns(); ++Step)
		{
			FApp::SetDeltaTime(0.02f);
			++GFrameCounter;
			Env.World->Tick(LEVELTICK_All, 0.02f);
		}
		if (ArenaGen->IsArenaReadyForSpawns() &&
		    ScatterActor->GenerateBiomeScatter(Seed, EMatchMode::Standard24, PodiumLocs))
		{
			const FBiomeScatterStats S = ScatterActor->GetScatterStats();
			TotalByBiome[0] += S.PineForestInstances;
			TotalByBiome[1] += S.RiverGorgeInstances;
			TotalByBiome[2] += S.HighlandRuinsInstances;
			TotalByBiome[3] += S.ScorchedBasinInstances;
			TotalByBiome[4] += S.MistyMarshInstances;
		}
	}
	TestTrue(TEXT("Pine Forest spawned distinct HISM instances across seeds 1001-1006"), TotalByBiome[0] > 0);
	TestTrue(TEXT("River Gorge spawned distinct HISM instances across seeds 1001-1006"), TotalByBiome[1] > 0);
	TestTrue(TEXT("Highland Ruins spawned distinct HISM instances across seeds 1001-1006"), TotalByBiome[2] > 0);
	TestTrue(TEXT("Scorched Basin spawned distinct HISM instances across seeds 1001-1006"), TotalByBiome[3] > 0);
	TestTrue(TEXT("Misty Marsh spawned distinct HISM instances across seeds 1001-1006"), TotalByBiome[4] > 0);

	return true;
}

// ============================================================================
// Test 4: [M4.03] UCornucopiaAudioSubsystem 32-Voice Cap, MetaSounds Suite, Tier-2 Muting & PineNeedleBrooch Bridge
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM4AudioConcurrencyAndMetaSoundsTest,
                                 "Cornucopia.M4.AudioConcurrency32VoiceAndMetaSoundsSuite", CornucopiaM4VisualTestFlags)

bool FCornucopiaM4AudioConcurrencyAndMetaSoundsTest::RunTest(const FString& /*Parameters*/)
{
	// 1. Verify all 8 cooked PCM USoundWaves, 5 MetaSoundSource assets, 4 USoundConcurrency & 1 USoundAttenuation load
	const TCHAR* SoundWavePaths[8] = {UCornucopiaAudioSubsystem::MatchStartCannonSoundWavePath,
	                                  UCornucopiaAudioSubsystem::CannonBoomSoundWavePath,
	                                  UCornucopiaAudioSubsystem::CountdownTickSoundWavePath,
	                                  UCornucopiaAudioSubsystem::SponsorChimeSoundWavePath,
	                                  UCornucopiaAudioSubsystem::WeaponImpactSoundWavePath,
	                                  UCornucopiaAudioSubsystem::BowReleaseSoundWavePath,
	                                  UCornucopiaAudioSubsystem::FootstepSoundWavePath,
	                                  UCornucopiaAudioSubsystem::BiomeAmbienceSoundWavePath};
	for (const TCHAR* Path : SoundWavePaths)
	{
		USoundWave* LoadedSW = LoadObject<USoundWave>(nullptr, Path);
		TestNotNull(FString::Printf(TEXT("Cooked USoundWave loads cleanly: %s"), Path), LoadedSW);
		if (LoadedSW)
		{
			TestTrue(
			    FString::Printf(TEXT("Cooked USoundWave has positive duration: %s (%.2fs)"), Path, LoadedSW->Duration),
			    LoadedSW->Duration > 0.1f);
		}
	}

	const TCHAR* MetaSoundPaths[5] = {
	    UCornucopiaAudioSubsystem::FootstepsMetaSoundPath, UCornucopiaAudioSubsystem::WeaponImpactMetaSoundPath,
	    UCornucopiaAudioSubsystem::CannonBoomMetaSoundPath, UCornucopiaAudioSubsystem::SponsorChimeMetaSoundPath,
	    UCornucopiaAudioSubsystem::BiomeAmbienceMetaSoundPath};
	for (const TCHAR* Path : MetaSoundPaths)
	{
		USoundBase* LoadedMS = LoadObject<USoundBase>(nullptr, Path);
		TestNotNull(FString::Printf(TEXT("MetaSound asset loads cleanly: %s"), Path), LoadedMS);
	}

	auto VerifyConcurrency = [this](const TCHAR* Path, int32 ExpectedMaxCount)
	{
		USoundConcurrency* SC = LoadObject<USoundConcurrency>(nullptr, Path);
		TestNotNull(FString::Printf(TEXT("SoundConcurrency loads cleanly: %s"), Path), SC);
		if (SC)
		{
			TestEqual(FString::Printf(TEXT("%s MaxCount == %d"), Path, ExpectedMaxCount), SC->Concurrency.MaxCount,
			          ExpectedMaxCount);
		}
	};
	VerifyConcurrency(UCornucopiaAudioSubsystem::SC_FootstepsPath, UCornucopiaAudioSubsystem::MaxFootstepVoices);
	VerifyConcurrency(UCornucopiaAudioSubsystem::SC_CombatFoleyPath, UCornucopiaAudioSubsystem::MaxCombatFoleyVoices);
	VerifyConcurrency(UCornucopiaAudioSubsystem::SC_AmbientHazardsPath,
	                  UCornucopiaAudioSubsystem::MaxAmbientHazardVoices);
	VerifyConcurrency(UCornucopiaAudioSubsystem::SC_GlobalPriorityPath,
	                  UCornucopiaAudioSubsystem::MaxGlobalPriorityVoices);

	USoundAttenuation* SpatialSA = LoadObject<USoundAttenuation>(nullptr, UCornucopiaAudioSubsystem::SA_SpatialPath);
	TestNotNull(TEXT("SA_CornucopiaSpatial attenuation loads cleanly"), SpatialSA);

	// 2. Verify 48-bot saturation never exceeds per-bucket caps or 32-voice global ceiling
	FScopedM4VisualTestWorld Env;
	UCornucopiaAudioSubsystem* AudioSub = Env.World ? Env.World->GetSubsystem<UCornucopiaAudioSubsystem>() : nullptr;
	TestNotNull(TEXT("UCornucopiaAudioSubsystem exists"), AudioSub);
	if (!AudioSub)
	{
		return false;
	}

	AudioSub->ResetAudioBudgetState();
	AudioSub->SetListenerLocationOverride(FVector::ZeroVector);

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ATributeCharacter* ActiveBot = Env.World->SpawnActor<ATributeCharacter>(
	    ATributeCharacter::StaticClass(), FVector(500.0f, 0.0f, 120.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Active Tier-0 tribute spawned"), ActiveBot);
	if (!ActiveBot)
	{
		return false;
	}
	ActiveBot->SetTributeId(1);
	ActiveBot->SetIsAISimulatedTribute(true);
	ActiveBot->SetAISignificanceTier(EAISignificanceTier::Tier0_Full60Hz);

	// Saturate Footsteps (24), CombatFoley (24), AmbientHazards (12) -> must clamp to <= 8 / <= 10 / <= 6 and <= 32
	for (int32 i = 0; i < 24; ++i)
	{
		ActiveBot->SetActorLocation(FVector(400.0f + i * 100.0f, 0.0f, 120.0f));
		AudioSub->EmitSurfaceFootstep(ActiveBot, ETributeGait::Sprint, 1.0f);
		AudioSub->PlayWeaponImpact(FVector(500.0f + i * 80.0f, 200.0f, 120.0f), ActiveBot,
		                           ECornucopiaWeaponArchetype::Spear, (i % 4 == 0));
	}
	for (int32 i = 0; i < 12; ++i)
	{
		AudioSub->PlayHazardAmbience(FVector(1000.0f + i * 250.0f, -500.0f, 120.0f), ActiveBot,
		                             FName(TEXT("GamemakerFirestorm")), 3500.0f);
	}

	const FCornucopiaAudioStats SaturatedStats = AudioSub->GetAudioStats();
	TestTrue(TEXT("Footsteps bucket clamped <= 8"),
	         SaturatedStats.ActiveFootstepVoices <= UCornucopiaAudioSubsystem::MaxFootstepVoices);
	TestTrue(TEXT("CombatFoley bucket clamped <= 10"),
	         SaturatedStats.ActiveCombatVoices <= UCornucopiaAudioSubsystem::MaxCombatFoleyVoices);
	TestTrue(TEXT("AmbientHazards bucket clamped <= 6"),
	         SaturatedStats.ActiveHazardVoices <= UCornucopiaAudioSubsystem::MaxAmbientHazardVoices);
	TestTrue(TEXT("Global active voices strictly <= 32 under 48-bot saturation"),
	         SaturatedStats.ActiveTotalVoices <= UCornucopiaAudioSubsystem::MaxGlobalActiveVoices &&
	             SaturatedStats.PeakTotalVoices <= UCornucopiaAudioSubsystem::MaxGlobalActiveVoices);

	// 3. Under saturation, Match Start Cannon, Cannon Boom & Sponsor Chime MUST remain 100% audible (GlobalPriority)
	TestNotNull(TEXT("Subsystem exposes loaded SW_MatchStartCannon"),
	            AudioSub->GetSoundWaveAsset(FName(TEXT("SW_MatchStartCannon"))));
	TestNotNull(TEXT("Subsystem exposes loaded SW_CannonBoom"),
	            AudioSub->GetSoundWaveAsset(FName(TEXT("SW_CannonBoom"))));
	TestTrue(TEXT("SW_MatchStartCannon plays 100% audibly under 48-bot saturation"), AudioSub->PlayMatchStartCannon());
	TestTrue(TEXT("SW_CountdownTick plays 100% audibly under 48-bot saturation"), AudioSub->PlayCountdownTick(3));
	TestTrue(TEXT("SW_CannonBoom plays 100% audibly under 48-bot saturation"),
	         AudioSub->PlayCannonBoom(FVector(4000.0f, 2000.0f, 100.0f), 17));
	TestTrue(TEXT("SW_SponsorChime plays 100% audibly under 48-bot saturation"),
	         AudioSub->PlaySponsorChime(FVector(-3000.0f, 1500.0f, 100.0f), ActiveBot));

	const FCornucopiaAudioStats PriorityStats = AudioSub->GetAudioStats();
	TestEqual(TEXT("MatchStartCannon recorded in stats"), PriorityStats.TotalMatchStartCannonsPlayed, 1);
	TestEqual(TEXT("CountdownTick recorded in stats"), PriorityStats.TotalCountdownTicksPlayed, 1);
	TestEqual(TEXT("CannonBoom recorded in stats"), PriorityStats.TotalCannonBoomsPlayed, 1);
	TestEqual(TEXT("SponsorChime recorded in stats"), PriorityStats.TotalSponsorChimesPlayed, 1);
	TestTrue(TEXT("GlobalPriority voices active (4) and total still <= 32"),
	         PriorityStats.ActiveGlobalPriorityVoices == 4 &&
	             PriorityStats.ActiveTotalVoices <= UCornucopiaAudioSubsystem::MaxGlobalActiveVoices);

	// 4. Verify Tier-2 offscreen bots emit ZERO audio assets
	ATributeCharacter* Tier2Bot = Env.World->SpawnActor<ATributeCharacter>(
	    ATributeCharacter::StaticClass(), FVector(22000.0f, 0.0f, 120.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Tier-2 offscreen bot spawned"), Tier2Bot);
	if (Tier2Bot)
	{
		Tier2Bot->SetTributeId(42);
		Tier2Bot->SetIsAISimulatedTribute(true);
		Tier2Bot->SetAISignificanceTier(EAISignificanceTier::Tier2_AbstractedOffscreen);

		const int32 MutedBefore = AudioSub->GetAudioStats().TotalTier2MutedRequests;
		const float Tier2StepRadius = AudioSub->EmitSurfaceFootstep(Tier2Bot, ETributeGait::Sprint, 1.0f);
		const bool bTier2Impact = AudioSub->PlayWeaponImpact(Tier2Bot->GetActorLocation(), Tier2Bot,
		                                                     ECornucopiaWeaponArchetype::CombatKnife, true);
		TestEqual(TEXT("Tier-2 bot footstep returns 0 hearing radius"), Tier2StepRadius, 0.0f);
		TestFalse(TEXT("Tier-2 bot weapon impact muted"), bTier2Impact);
		TestEqual(TEXT("Both Tier-2 audio requests recorded as muted"),
		          AudioSub->GetAudioStats().TotalTier2MutedRequests, MutedBefore + 2);
	}

	// 5. Verify TOK_PineNeedleBrooch (-15% CrouchNoiseRadius) bridges cleanly via EmitSurfaceFootstep
	ATributeCharacter* StealthTribute = Env.World->SpawnActor<ATributeCharacter>(
	    ATributeCharacter::StaticClass(), FVector(200.0f, 200.0f, 120.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Stealth tribute spawned"), StealthTribute);
	if (StealthTribute)
	{
		StealthTribute->SetTributeId(2);
		StealthTribute->bIsCrouched = true;
		const float BaseCrouchRadius = AudioSub->EmitSurfaceFootstep(StealthTribute, ETributeGait::Crouch, 1.0f);
		TestTrue(TEXT("Equip TOK_PineNeedleBrooch succeeded"),
		         StealthTribute->EquipTributeToken(FName(TEXT("TOK_PineNeedleBrooch"))));
		const float BroochCrouchRadius = AudioSub->EmitSurfaceFootstep(StealthTribute, ETributeGait::Crouch, 1.0f);
		TestTrue(TEXT("Base crouch footstep radius > 0"), BaseCrouchRadius > 100.0f);
		TestTrue(FString::Printf(TEXT("TOK_PineNeedleBrooch reduces crouch radius by 15%% (%.1f -> %.1f)"),
		                         BaseCrouchRadius, BroochCrouchRadius),
		         FMath::IsNearlyEqual(BroochCrouchRadius, BaseCrouchRadius * 0.85f, 1.0f));
	}

	return true;
}

// ============================================================================
// Test 5: [M4.04] Gate: 10-Seed (1001-1010) 5-Biome Uniqueness, HISM Culling & Dual Render Tier Toggle
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM4GateTenSeedAndRenderTierTest,
                                 "Cornucopia.M4.GateTenSeedFiveBiomesAndDualRenderTier", CornucopiaM4VisualTestFlags)

bool FCornucopiaM4GateTenSeedAndRenderTierTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM4VisualTestWorld Env;
	UArenaGeneratorSubsystem* ArenaGen = Env.World ? Env.World->GetSubsystem<UArenaGeneratorSubsystem>() : nullptr;
	TestNotNull(TEXT("UArenaGeneratorSubsystem exists"), ArenaGen);
	if (!ArenaGen)
	{
		return false;
	}

	TArray<FVector> PodiumLocs;
	PodiumLocs.Reserve(24);
	for (int32 i = 0; i < 24; ++i)
	{
		const float Ang = (static_cast<float>(i) / 24.0f) * UE_TWO_PI;
		PodiumLocs.Add(FVector(FMath::Cos(Ang) * 4500.0f, FMath::Sin(Ang) * 4500.0f, 0.0f));
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AArenaBiomeScatterActor* ScatterActor = Env.World->SpawnActor<AArenaBiomeScatterActor>(
	    AArenaBiomeScatterActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("AArenaBiomeScatterActor spawned"), ScatterActor);
	if (!ScatterActor)
	{
		return false;
	}

	// 1. Audit ALL 10 seeds (1001..1010): 10/10 unique layout hashes + all 5 biomes >= 200 instances + 0 clearing
	// intrusions
	TSet<FString> UniqueLayoutHashes;
	TSet<FString> UniqueScatterHashes;
	int32 SeedsWithAllFiveBiomes = 0;
	int32 TotalClearingIntrusions = 0;

	for (int32 Seed = 1001; Seed <= 1010; ++Seed)
	{
		const FString LayoutHash = ArenaGen->GenerateArena(Seed, EMatchMode::Standard24);
		UniqueLayoutHashes.Add(LayoutHash);

		for (int32 Step = 0; Step < 200 && !ArenaGen->IsArenaReadyForSpawns(); ++Step)
		{
			FApp::SetDeltaTime(0.02f);
			++GFrameCounter;
			Env.World->Tick(LEVELTICK_All, 0.02f);
		}
		if (!ArenaGen->IsArenaReadyForSpawns())
		{
			AddError(FString::Printf(TEXT("Seed %d did not complete 64/64 collision cook"), Seed));
			continue;
		}

		if (ScatterActor->GenerateBiomeScatter(Seed, EMatchMode::Standard24, PodiumLocs))
		{
			const FBiomeScatterStats S = ScatterActor->GetScatterStats();
			UniqueScatterHashes.Add(S.ScatterHash);
			if (S.TotalInstances >= 10000 && S.PineForestInstances >= 200 && S.RiverGorgeInstances >= 200 &&
			    S.HighlandRuinsInstances >= 200 && S.ScorchedBasinInstances >= 200 && S.MistyMarshInstances >= 200)
			{
				++SeedsWithAllFiveBiomes;
			}
			else
			{
				AddError(FString::Printf(
				    TEXT("Seed %d biome density shortfall: Total=%d (Pine=%d Alpine=%d Ruins=%d Badlands=%d Marsh=%d)"),
				    Seed, S.TotalInstances, S.PineForestInstances, S.RiverGorgeInstances, S.HighlandRuinsInstances,
				    S.ScorchedBasinInstances, S.MistyMarshInstances));
			}

			const float ClearingMinCm =
			    ArenaGen->GetClearingRadiusCm() + AArenaBiomeScatterActor::ClearingExclusionBufferCm;
			for (const TObjectPtr<UHierarchicalInstancedStaticMeshComponent>& HISM : ScatterActor->GetScatterHISMs())
			{
				if (!IsValid(HISM))
				{
					continue;
				}
				const int32 Count = HISM->GetInstanceCount();
				for (int32 idx = 0; idx < Count; ++idx)
				{
					FTransform Xform;
					if (HISM->GetInstanceTransform(idx, Xform, true) &&
					    Xform.GetLocation().Size2D() < ClearingMinCm - 1.0f)
					{
						++TotalClearingIntrusions;
					}
				}
			}
		}
	}

	TestEqual(TEXT("Seeds 1001-1010 yield 10/10 unique ArenaLayoutHash values"), UniqueLayoutHashes.Num(), 10);
	TestEqual(TEXT("Seeds 1001-1010 yield 10/10 unique ScatterHash values"), UniqueScatterHashes.Num(), 10);
	TestEqual(TEXT("All 10/10 seeds (1001-1010) spawn all 5 distinct biomes (>= 200 each, >= 10000 total)"),
	          SeedsWithAllFiveBiomes, 10);
	TestEqual(TEXT("Zero PCG HISM clearing intrusions across all 10 seeds"), TotalClearingIntrusions, 0);

	// 2. Verify runtime Cornucopia.RenderTier toggle between Tier_B_NonRT (1) and Tier_A_SoftwareLumen (0)
	ACornucopiaGameMode* DefaultGM = GetMutableDefault<ACornucopiaGameMode>();
	TestNotNull(TEXT("ACornucopiaGameMode CDO available"), DefaultGM);
	if (DefaultGM)
	{
		DefaultGM->ApplyRenderTierPreset(ERenderTierPreset::Tier_B_NonRT);
		if (IConsoleVariable* GI =
		        IConsoleManager::Get().FindConsoleVariable(TEXT("r.DynamicGlobalIlluminationMethod")))
		{
			TestEqual(TEXT("Tier_B_NonRT sets r.DynamicGlobalIlluminationMethod = 1 (Lumen)"), GI->GetInt(), 1);
		}
		if (IConsoleVariable* FG = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Lumen.FinalGatherMethod")))
		{
			TestEqual(TEXT("Tier_B_NonRT sets r.Lumen.FinalGatherMethod = 0 (IrradianceVolume)"), FG->GetInt(), 0);
		}
		if (IConsoleVariable* Reuse = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Shadow.CSMShadowDepthReuse")))
		{
			TestEqual(TEXT("Tier_B_NonRT sets r.Shadow.CSMShadowDepthReuse = 1"), Reuse->GetInt(), 1);
		}
		if (IConsoleVariable* VSM = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Shadow.Virtual.Enable")))
		{
			TestEqual(TEXT("Tier_B_NonRT sets r.Shadow.Virtual.Enable = 0 (CSM)"), VSM->GetInt(), 0);
		}
		if (IConsoleVariable* Pool = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Streaming.PoolSize")))
		{
			TestEqual(TEXT("Tier_B_NonRT sets r.Streaming.PoolSize = 2000 MB"), Pool->GetInt(), 2000);
		}

		DefaultGM->ApplyRenderTierPreset(ERenderTierPreset::Tier_A_SoftwareLumen);
		if (IConsoleVariable* GI =
		        IConsoleManager::Get().FindConsoleVariable(TEXT("r.DynamicGlobalIlluminationMethod")))
		{
			TestEqual(TEXT("Tier_A_SoftwareLumen sets r.DynamicGlobalIlluminationMethod = 1 (Lumen)"), GI->GetInt(), 1);
		}
		if (IConsoleVariable* FG = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Lumen.FinalGatherMethod")))
		{
			TestEqual(TEXT("Tier_A_SoftwareLumen sets r.Lumen.FinalGatherMethod = 1 (ScreenProbeGather)"), FG->GetInt(),
			          1);
		}
		if (IConsoleVariable* VSM = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Shadow.Virtual.Enable")))
		{
			TestEqual(TEXT("Tier_A_SoftwareLumen sets r.Shadow.Virtual.Enable = 1 (VSM)"), VSM->GetInt(), 1);
		}
		if (IConsoleVariable* Pool = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Streaming.PoolSize")))
		{
			TestEqual(TEXT("Tier_A_SoftwareLumen sets r.Streaming.PoolSize = 2500 MB"), Pool->GetInt(), 2500);
		}
	}

	return true;
}

// ============================================================================
// Test 7: Outer Biome Tree & Rock Solid Collision + Ground Cover Non-Blocking Audit
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM4BiomePropSolidCollisionTest, "Cornucopia.M4.BiomePropSolidCollisionAudit",
                                 CornucopiaM4VisualTestFlags)

bool FCornucopiaM4BiomePropSolidCollisionTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM4VisualTestWorld Env;
	UArenaGeneratorSubsystem* ArenaGen = Env.World ? Env.World->GetSubsystem<UArenaGeneratorSubsystem>() : nullptr;
	TestNotNull(TEXT("UArenaGeneratorSubsystem exists"), ArenaGen);
	if (!ArenaGen)
	{
		return false;
	}

	ArenaGen->GenerateArena(1001, EMatchMode::Standard24);
	for (int32 Step = 0; Step < 200 && !ArenaGen->IsArenaReadyForSpawns(); ++Step)
	{
		FApp::SetDeltaTime(0.02f);
		++GFrameCounter;
		Env.World->Tick(LEVELTICK_All, 0.02f);
	}
	TestTrue(TEXT("Arena 64/64 collision cook completed"), ArenaGen->IsArenaReadyForSpawns());

	TArray<FVector> PodiumLocs;
	PodiumLocs.Reserve(24);
	for (int32 i = 0; i < 24; ++i)
	{
		const float Ang = (static_cast<float>(i) / 24.0f) * UE_TWO_PI;
		PodiumLocs.Add(FVector(FMath::Cos(Ang) * 4500.0f, FMath::Sin(Ang) * 4500.0f, 0.0f));
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AArenaBiomeScatterActor* ScatterActor = Env.World->SpawnActor<AArenaBiomeScatterActor>(
	    AArenaBiomeScatterActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("AArenaBiomeScatterActor spawned"), ScatterActor);
	if (!ScatterActor)
	{
		return false;
	}

	TestTrue(TEXT("GenerateBiomeScatter succeeded"),
	         ScatterActor->GenerateBiomeScatter(1001, EMatchMode::Standard24, PodiumLocs));

	// Tick one physics step so newly added HISM instance bodies are synced into the Chaos scene.
	FApp::SetDeltaTime(0.02f);
	++GFrameCounter;
	Env.World->Tick(LEVELTICK_All, 0.02f);

	int32 SolidBucketCount = 0;
	int32 GroundCoverBucketCount = 0;
	int32 SolidSweepHitBuckets = 0;

	for (const TObjectPtr<UHierarchicalInstancedStaticMeshComponent>& HISM : ScatterActor->GetScatterHISMs())
	{
		if (!IsValid(HISM))
		{
			continue;
		}
		const FString CompName = HISM->GetName();
		const bool bIsGroundCover = CompName.Contains(TEXT("FernCluster")) || CompName.Contains(TEXT("BankReeds")) ||
		                            CompName.Contains(TEXT("ScreeRock")) || CompName.Contains(TEXT("AshBoulder")) ||
		                            CompName.Contains(TEXT("CattailTuft")) || CompName.Contains(TEXT("ToxicFlora"));

		if (bIsGroundCover)
		{
			++GroundCoverBucketCount;
			TestEqual(FString::Printf(TEXT("%s ground-cover HISM is NoCollision"), *CompName),
			          static_cast<uint8>(HISM->GetCollisionEnabled()),
			          static_cast<uint8>(ECollisionEnabled::NoCollision));
			continue;
		}

		++SolidBucketCount;
		TestEqual(FString::Printf(TEXT("%s solid HISM has QueryAndPhysics"), *CompName),
		          static_cast<uint8>(HISM->GetCollisionEnabled()),
		          static_cast<uint8>(ECollisionEnabled::QueryAndPhysics));
		TestEqual(FString::Printf(TEXT("%s solid HISM object type is ECC_WorldStatic"), *CompName),
		          static_cast<uint8>(HISM->GetCollisionObjectType()), static_cast<uint8>(ECC_WorldStatic));
		TestEqual(FString::Printf(TEXT("%s solid HISM blocks ECC_Pawn"), *CompName),
		          static_cast<uint8>(HISM->GetCollisionResponseToChannel(ECC_Pawn)), static_cast<uint8>(ECR_Block));
		TestFalse(FString::Printf(TEXT("%s solid HISM keeps bCanEverAffectNavigation=false"), *CompName),
		          HISM->CanEverAffectNavigation());

		UStaticMesh* Mesh = HISM->GetStaticMesh();
		TestNotNull(FString::Printf(TEXT("%s has StaticMesh"), *CompName), Mesh);
		if (Mesh)
		{
			const UBodySetup* BodySetup = Mesh->GetBodySetup();
			const int32 SimpleShapes = BodySetup ? BodySetup->AggGeom.GetElementCount() : 0;
			TestTrue(FString::Printf(TEXT("%s StaticMesh has non-empty BodySetup::AggGeom (count=%d)"), *CompName,
			                         SimpleShapes),
			         SimpleShapes > 0);
		}

		if (HISM->GetInstanceCount() > 0)
		{
			FTransform InstXf;
			HISM->GetInstanceTransform(0, InstXf, /*bWorldSpace=*/true);
			const FVector Center = InstXf.GetLocation();
			const float ProbeZ = (CompName.Contains(TEXT("Boulder")) || CompName.Contains(TEXT("FallenLog")))
			                         ? (Center.Z + 45.0f)
			                         : (Center.Z + 110.0f);
			const FVector Start(Center.X - 350.0f, Center.Y, ProbeZ);
			const FVector End(Center.X + 350.0f, Center.Y, ProbeZ);

			FCollisionQueryParams SweepParams(SCENE_QUERY_STAT(CornucopiaM4BiomeSolidSweep), /*bTraceComplex=*/false);
			TArray<FHitResult> Hits;
			Env.World->SweepMultiByChannel(Hits, Start, End, FQuat::Identity, ECC_WorldStatic,
			                               FCollisionShape::MakeSphere(38.0f), SweepParams);
			bool bHitThisHISM = false;
			for (const FHitResult& H : Hits)
			{
				if (H.GetComponent() == HISM.Get())
				{
					bHitThisHISM = true;
					break;
				}
			}
			TestTrue(FString::Printf(TEXT("%s instance[0] produces blocking ECC_WorldStatic sweep hit"), *CompName),
			         bHitThisHISM);
			if (bHitThisHISM)
			{
				++SolidSweepHitBuckets;
			}
		}
	}

	TestTrue(TEXT("Verified >= 10 solid tree/rock/ruin HISM buckets"), SolidBucketCount >= 10);
	TestTrue(TEXT("Verified >= 5 non-blocking ground-cover HISM buckets"), GroundCoverBucketCount >= 5);
	TestEqual(TEXT("All solid HISM buckets produced blocking ECC_WorldStatic sweep hits"), SolidSweepHitBuckets,
	          SolidBucketCount);
	return true;
}

// ============================================================================
// Test 8: Cooked Project Character Assets (/Game/Cornucopia/Character/*) & M_BloodDecal Audit
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM4CookedCharacterAndBloodDecalTest,
                                 "Cornucopia.M4.CookedCharacterMeshAnimAndBloodDecalAudit", CornucopiaM4VisualTestFlags)

bool FCornucopiaM4CookedCharacterAndBloodDecalTest::RunTest(const FString& /*Parameters*/)
{
	// 1. Verify all staged /Game/Cornucopia/Character/ assets load cleanly
	USkeletalMesh* CookedMesh =
	    LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Cornucopia/Character/TutorialTPP.TutorialTPP"));
	USkeleton* CookedSkel =
	    LoadObject<USkeleton>(nullptr, TEXT("/Game/Cornucopia/Character/TutorialTPP_Skeleton.TutorialTPP_Skeleton"));
	UPhysicsAsset* CookedPhys = LoadObject<UPhysicsAsset>(
	    nullptr, TEXT("/Game/Cornucopia/Character/TutorialTPP_PhysicsAsset.TutorialTPP_PhysicsAsset"));
	UAnimSequence* CookedIdle =
	    LoadObject<UAnimSequence>(nullptr, TEXT("/Game/Cornucopia/Character/Tutorial_Idle.Tutorial_Idle"));
	UAnimSequence* CookedWalk =
	    LoadObject<UAnimSequence>(nullptr, TEXT("/Game/Cornucopia/Character/Tutorial_Walk_Fwd.Tutorial_Walk_Fwd"));
	UMaterialInterface* CharMatIface = LoadObject<UMaterialInterface>(
	    nullptr, TEXT("/Game/Cornucopia/Character/M_TributeCharacter.M_TributeCharacter"));
	UMaterialInterface* GearMatIface =
	    LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Cornucopia/Character/M_TributeGear.M_TributeGear"));
	UMaterialInterface* BloodDecalIface =
	    LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Cornucopia/Materials/M_BloodDecal.M_BloodDecal"));

	TestNotNull(TEXT("Cooked TutorialTPP SkeletalMesh loads"), CookedMesh);
	TestNotNull(TEXT("Cooked TutorialTPP_Skeleton loads"), CookedSkel);
	TestNotNull(TEXT("Cooked TutorialTPP_PhysicsAsset loads"), CookedPhys);
	TestNotNull(TEXT("Cooked Tutorial_Idle AnimSequence loads"), CookedIdle);
	TestNotNull(TEXT("Cooked Tutorial_Walk_Fwd AnimSequence loads"), CookedWalk);
	TestNotNull(TEXT("Cooked M_TributeCharacter loads"), CharMatIface);
	TestNotNull(TEXT("Cooked M_TributeGear loads"), GearMatIface);
	TestNotNull(TEXT("Cooked M_BloodDecal loads"), BloodDecalIface);
	if (!CookedMesh || !CookedSkel || !CookedPhys || !CookedIdle || !CookedWalk || !CharMatIface || !GearMatIface ||
	    !BloodDecalIface)
	{
		return false;
	}

	TestEqual(TEXT("TutorialTPP bound to cooked TutorialTPP_Skeleton"), CookedMesh->GetSkeleton(), CookedSkel);
	TestEqual(TEXT("TutorialTPP bound to cooked TutorialTPP_PhysicsAsset"), CookedMesh->GetPhysicsAsset(), CookedPhys);
	TestEqual(TEXT("Tutorial_Idle bound to cooked TutorialTPP_Skeleton"), CookedIdle->GetSkeleton(), CookedSkel);
	TestEqual(TEXT("Tutorial_Walk_Fwd bound to cooked TutorialTPP_Skeleton"), CookedWalk->GetSkeleton(), CookedSkel);

	if (const UMaterial* CharMat = CharMatIface->GetMaterial())
	{
		TestTrue(TEXT("M_TributeCharacter has bUsedWithSkeletalMesh == true"),
		         CharMat->GetUsageByFlag(MATUSAGE_SkeletalMesh));
		FLinearColor BodyColorVal;
		FLinearColor SkinColorVal;
		FLinearColor HairColorVal;
		TestTrue(TEXT("M_TributeCharacter exposes BodyColor vector param for MID tinting"),
		         CharMatIface->GetVectorParameterValue(FName(TEXT("BodyColor")), BodyColorVal));
		TestTrue(TEXT("M_TributeCharacter exposes SkinColor vector param for per-tribute variation"),
		         CharMatIface->GetVectorParameterValue(FName(TEXT("SkinColor")), SkinColorVal));
		TestTrue(TEXT("M_TributeCharacter exposes HairColor vector param for per-tribute variation"),
		         CharMatIface->GetVectorParameterValue(FName(TEXT("HairColor")), HairColorVal));
	}

	const TCHAR* MultiSlotMatPaths[5] = {
	    TEXT("/Game/Cornucopia/Character/Mat_Skin.Mat_Skin"),
	    TEXT("/Game/Cornucopia/Character/Mat_Hair.Mat_Hair"),
	    TEXT("/Game/Cornucopia/Character/Mat_Shirt.Mat_Shirt"),
	    TEXT("/Game/Cornucopia/Character/Mat_PantsBoots.Mat_PantsBoots"),
	    TEXT("/Game/Cornucopia/Character/Mat_Trim.Mat_Trim"),
	};
	for (const TCHAR* SlotPath : MultiSlotMatPaths)
	{
		UMaterialInterface* SlotMatIface = LoadObject<UMaterialInterface>(nullptr, SlotPath);
		TestNotNull(FString::Printf(TEXT("Multi-slot skeletal PBR material loads: %s"), SlotPath), SlotMatIface);
		if (SlotMatIface && SlotMatIface->GetMaterial())
		{
			TestTrue(FString::Printf(TEXT("%s has bUsedWithSkeletalMesh == true"), SlotPath),
			         SlotMatIface->GetMaterial()->GetUsageByFlag(MATUSAGE_SkeletalMesh));
		}
	}

	if (const UMaterial* BloodMat = BloodDecalIface->GetMaterial())
	{
		TestEqual(TEXT("M_BloodDecal domain is MD_DeferredDecal"), BloodMat->MaterialDomain, MD_DeferredDecal);
		FLinearColor BloodColorVal;
		float OpacityVal = 0.0f;
		TestTrue(TEXT("M_BloodDecal exposes Color vector parameter"),
		         BloodDecalIface->GetVectorParameterValue(FName(TEXT("Color")), BloodColorVal));
		TestTrue(TEXT("M_BloodDecal exposes Opacity scalar parameter"),
		         BloodDecalIface->GetScalarParameterValue(FName(TEXT("Opacity")), OpacityVal));
	}

	// 2. Verify ZERO AssetRegistry dependencies back to /Engine/Tutorial or /Engine/Editor
	FAssetRegistryModule& AssetRegistryModule =
	    FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();
	const TCHAR* StagedPkgs[] = {
	    TEXT("/Game/Cornucopia/Character/TutorialTPP"),
	    TEXT("/Game/Cornucopia/Character/TutorialTPP_Skeleton"),
	    TEXT("/Game/Cornucopia/Character/TutorialTPP_PhysicsAsset"),
	    TEXT("/Game/Cornucopia/Character/Tutorial_Idle"),
	    TEXT("/Game/Cornucopia/Character/Tutorial_Walk_Fwd"),
	    TEXT("/Game/Cornucopia/Character/M_TributeCharacter"),
	    TEXT("/Game/Cornucopia/Character/M_TributeGear"),
	    TEXT("/Game/Cornucopia/Character/Mat_Skin"),
	    TEXT("/Game/Cornucopia/Character/Mat_Hair"),
	    TEXT("/Game/Cornucopia/Character/Mat_Shirt"),
	    TEXT("/Game/Cornucopia/Character/Mat_PantsBoots"),
	    TEXT("/Game/Cornucopia/Character/Mat_Trim"),
	    TEXT("/Game/Cornucopia/Materials/M_BloodDecal"),
	};
	int32 ForbiddenDeps = 0;
	for (const TCHAR* Pkg : StagedPkgs)
	{
		TArray<FName> Deps;
		AssetRegistry.GetDependencies(FName(Pkg), Deps);
		for (const FName& Dep : Deps)
		{
			const FString DepStr = Dep.ToString();
			if (DepStr.StartsWith(TEXT("/Engine/Tutorial")) || DepStr.StartsWith(TEXT("/Engine/Editor")))
			{
				AddError(FString::Printf(TEXT("Forbidden Editor/Tutorial dependency: %s -> %s"), Pkg, *DepStr));
				++ForbiddenDeps;
			}
		}
	}
	TestEqual(TEXT("Zero /Engine/Tutorial or /Engine/Editor dependencies in staged character/blood assets"),
	          ForbiddenDeps, 0);

	// 3. Spawn ATributeCharacter and verify skeletal mesh, hidden FallbackBodyMesh, UTributeAnimInstance, and sockets
	FScopedM4VisualTestWorld Env;
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ATributeCharacter* Tribute = Env.World->SpawnActor<ATributeCharacter>(
	    ATributeCharacter::StaticClass(), FVector(0.0f, 0.0f, 120.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("ATributeCharacter spawned"), Tribute);
	if (!Tribute)
	{
		return false;
	}

	USkeletalMeshComponent* SkelMeshComp = Tribute->GetMesh();
	TestNotNull(TEXT("ATributeCharacter has USkeletalMeshComponent"), SkelMeshComp);
	if (SkelMeshComp)
	{
		TestNotNull(TEXT("GetMesh()->GetSkeletalMeshAsset() != nullptr"), SkelMeshComp->GetSkeletalMeshAsset());
		if (SkelMeshComp->GetSkeletalMeshAsset())
		{
			TestTrue(
			    TEXT("Loaded skeletal mesh resides under /Game/Cornucopia/Character/ or /Game/External/"),
			    SkelMeshComp->GetSkeletalMeshAsset()->GetPathName().StartsWith(TEXT("/Game/Cornucopia/Character/")) ||
			        SkelMeshComp->GetSkeletalMeshAsset()->GetPathName().StartsWith(TEXT("/Game/External/")));
		}
		TestNotNull(TEXT("GetMesh()->GetPhysicsAsset() != nullptr (Chaos ragdoll ready)"),
		            SkelMeshComp->GetPhysicsAsset());
		TestTrue(TEXT("hand_r weapon bone/socket exists"), SkelMeshComp->DoesSocketExist(FName(TEXT("hand_r"))));
		TestTrue(TEXT("hand_l weapon bone/socket exists"), SkelMeshComp->DoesSocketExist(FName(TEXT("hand_l"))));

		UTributeAnimInstance* TributeAnim = Cast<UTributeAnimInstance>(SkelMeshComp->GetAnimInstance());
		TestNotNull(TEXT("UTributeAnimInstance is active on GetMesh()"), TributeAnim);
		if (TributeAnim)
		{
			TestTrue(TEXT("UTributeAnimInstance bound cooked Idle & Walk_Fwd fallback sequences"),
			         TributeAnim->HasFallbackAnimationSequences());
		}
	}

	TestNotNull(TEXT("FallbackBodyMesh component exists"), Tribute->GetFallbackBodyMesh());
	if (Tribute->GetFallbackBodyMesh())
	{
		TestFalse(TEXT("FallbackBodyMesh is hidden whenever skeletal mesh is loaded"),
		          Tribute->GetFallbackBodyMesh()->IsVisible());
	}

	// 4. Verify bone-attached uniform accessories (suppressed when custom Blender SKM_Tribute_* meshes load)
	const USkeletalMesh* LoadedTributeMesh = Tribute->GetMesh() ? Tribute->GetMesh()->GetSkeletalMeshAsset() : nullptr;
	const bool bUsingBlenderTributeMesh =
	    LoadedTributeMesh && LoadedTributeMesh->GetName().StartsWith(TEXT("SKM_Tribute_"));
	if (bUsingBlenderTributeMesh)
	{
		TestFalse(TEXT("Custom Blender tribute mesh suppresses procedural mannequin uniform accessories"),
		          Tribute->HasTributeUniformAccessories());
		TestEqual(TEXT("Custom Blender tribute mesh has 0 procedural uniform overlays"),
		          Tribute->GetUniformAccessoryCount(), 0);
	}
	else
	{
		TestTrue(TEXT("ATributeCharacter mounts all 5 bone-attached tactical uniform accessories"),
		         Tribute->HasTributeUniformAccessories());
		TestEqual(TEXT("Uniform accessory count == 5"), Tribute->GetUniformAccessoryCount(), 5);
	}

	// 5. Verify all 8 sculpted 3D tokens attach cleanly outside torso/wrist/belt surface with distinct geometry
	if (UTributeTokenComponent* TokenComp = Tribute->GetTokenComponent())
	{
		TSet<int32> DistinctTriCounts;
		const TArray<FNamedTributeTokenEntry> Tokens = UTributeTokenComponent::GetAvailableTokens();
		TestEqual(TEXT("All 8 tribute tokens available for visual attachment audit"), Tokens.Num(), 8);
		for (const FNamedTributeTokenEntry& Entry : Tokens)
		{
			TestTrue(FString::Printf(TEXT("EquipTributeToken(%s) succeeded"), *Entry.TokenId.ToString()),
			         Tribute->EquipTributeToken(Entry.TokenId));
			TestTrue(FString::Printf(TEXT("%s charm visual attached"), *Entry.TokenId.ToString()),
			         TokenComp->IsCharmVisualAttached());
			const int32 Tris = TokenComp->GetCharmTriangleCount();
			TestTrue(FString::Printf(TEXT("%s sculpted charm has >= 48 triangles (actual=%d)"),
			                         *Entry.TokenId.ToString(), Tris),
			         Tris >= 48);
			DistinctTriCounts.Add(Tris);

			const FName AttachBone = TokenComp->GetResolvedCharmAttachSocket();
			const FVector RelOffset = TokenComp->GetCharmRelativeOffset();
			if (AttachBone == FName(TEXT("spine_03")))
			{
				// Custom SKM_Tribute_D* meshes seat lapel charms flush on the contoured jacket (Y >= 9.5 cm) rather
				// than outside TutorialTPP's +15.6 cm tactical vest panel.
				const float MinChestY = bUsingBlenderTributeMesh
				                            ? 9.5f
				                            : ((Entry.TokenId == FName(TEXT("TOK_SilverLocket"))) ? 11.0f : 16.0f);
				TestTrue(FString::Printf(TEXT("%s chest/lapel charm sits outside torso/vest front (Y=%.2f >= %.1f cm)"),
				                         *Entry.TokenId.ToString(), RelOffset.Y, MinChestY),
				         RelOffset.Y >= MinChestY);
			}
			else if (AttachBone == FName(TEXT("lowerarm_l")))
			{
				TestTrue(FString::Printf(TEXT("%s left wrist charm sits at wrist (X=%.2f >= 23.0 cm)"),
				                         *Entry.TokenId.ToString(), RelOffset.X),
				         RelOffset.X >= 23.0f);
			}
			else if (AttachBone == FName(TEXT("lowerarm_r")))
			{
				TestTrue(FString::Printf(TEXT("%s right wrist charm sits at wrist (X=%.2f <= -23.0 cm)"),
				                         *Entry.TokenId.ToString(), RelOffset.X),
				         RelOffset.X <= -23.0f);
			}
			else if (AttachBone == FName(TEXT("pelvis")))
			{
				TestTrue(FString::Printf(TEXT("%s belt charm sits outside waist belt (|Z|=%.2f >= 19.0 cm)"),
				                         *Entry.TokenId.ToString(), FMath::Abs(RelOffset.Z)),
				         FMath::Abs(RelOffset.Z) >= 19.0f);
			}
		}
		TestTrue(FString::Printf(TEXT("Sculpted tokens exhibit distinct multi-shape geometries (>= 5 unique tri "
		                              "counts, actual=%d)"),
		                         DistinctTriCounts.Num()),
		         DistinctTriCounts.Num() >= 5);
	}

	return true;
}

// ============================================================================
// Test 9: District Jersey Plates (01-12 Back & Front), Tier-2 Culling, Skin/Hair Variation & Mesh Priority
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM4DistrictJerseyAndMeshPriorityTest,
                                 "Cornucopia.M4.DistrictJerseyMultiSlotAndMeshPriorityAudit",
                                 CornucopiaM4VisualTestFlags)

bool FCornucopiaM4DistrictJerseyAndMeshPriorityTest::RunTest(const FString& /*Parameters*/)
{
	// 1. Verify strict 4-tier Blender skeletal mesh resolution priority:
	//    (1) District+Variant SKM_Tribute_D03_Female_B -> (2) Per-tribute override -> (3) Gender/BodyVariant ->
	//    (4) TutorialTPP cooked fallback
	{
		const TArray<FSoftObjectPath> Candidates =
		    ATributeCharacter::GetCandidateCharacterMeshPaths(5, ETributeBodyVariant::Female_B, 3);
		TestEqual(TEXT("Exactly 4 candidate character mesh paths returned"), Candidates.Num(), 4);
		if (Candidates.Num() == 4)
		{
			TestEqual(TEXT("Priority 1 is District+variant SKM_Tribute_D03_Female_B"),
			          Candidates[0].GetLongPackageName(),
			          FString(TEXT("/Game/Cornucopia/Character/Tributes/SKM_Tribute_D03_Female_B")));
			TestEqual(TEXT("Priority 2 is per-tribute override SKM_Tribute_05"), Candidates[1].GetLongPackageName(),
			          FString(TEXT("/Game/Cornucopia/Character/Tributes/SKM_Tribute_05")));
			TestEqual(TEXT("Priority 3 is body-variant mesh SKM_Tribute_Female_B"), Candidates[2].GetLongPackageName(),
			          FString(TEXT("/Game/Cornucopia/Character/Tributes/SKM_Tribute_Female_B")));
			TestEqual(TEXT("Priority 4 is cooked TutorialTPP fallback"), Candidates[3].GetLongPackageName(),
			          FString(TEXT("/Game/Cornucopia/Character/TutorialTPP")));
		}

		// Every District / variant combination resolves its own unique mesh name (24 Standard + 48 Quarter Quell)
		TSet<FString> UniqueD;
		for (int32 District = 1; District <= CornucopiaRoster::NumDistricts; ++District)
		{
			for (ETributeBodyVariant V : {ETributeBodyVariant::Male_A, ETributeBodyVariant::Male_B,
			                              ETributeBodyVariant::Female_A, ETributeBodyVariant::Female_B})
			{
				UniqueD.Add(ATributeCharacter::GetCandidateCharacterMeshPaths(0, V, District)[0].GetLongPackageName());
			}
		}
		TestEqual(TEXT("48 unique D{01-12}_{Variant} mesh paths"), UniqueD.Num(), 48);

		const TSet<FString> AllPresent = {
		    TEXT("/Game/Cornucopia/Character/Tributes/SKM_Tribute_D03_Female_B"),
		    TEXT("/Game/Cornucopia/Character/Tributes/SKM_Tribute_05"),
		    TEXT("/Game/Cornucopia/Character/Tributes/SKM_Tribute_Female_B"),
		    TEXT("/Game/Cornucopia/Character/TutorialTPP"),
		};
		TestEqual(TEXT("District+variant mesh wins when present"),
		          ATributeCharacter::ResolvePreferredCharacterMeshPath(5, ETributeBodyVariant::Female_B, AllPresent, 3)
		              .GetLongPackageName(),
		          FString(TEXT("/Game/Cornucopia/Character/Tributes/SKM_Tribute_D03_Female_B")));

		const TSet<FString> NoDistrict = {
		    TEXT("/Game/Cornucopia/Character/Tributes/SKM_Tribute_05"),
		    TEXT("/Game/Cornucopia/Character/Tributes/SKM_Tribute_Female_B"),
		    TEXT("/Game/Cornucopia/Character/TutorialTPP"),
		};
		TestEqual(TEXT("Per-tribute override wins when District mesh absent"),
		          ATributeCharacter::ResolvePreferredCharacterMeshPath(5, ETributeBodyVariant::Female_B, NoDistrict, 3)
		              .GetLongPackageName(),
		          FString(TEXT("/Game/Cornucopia/Character/Tributes/SKM_Tribute_05")));

		const TSet<FString> VariantOnly = {
		    TEXT("/Game/Cornucopia/Character/Tributes/SKM_Tribute_Female_B"),
		    TEXT("/Game/Cornucopia/Character/TutorialTPP"),
		};
		TestEqual(TEXT("Body-variant mesh wins when District + per-tribute meshes absent"),
		          ATributeCharacter::ResolvePreferredCharacterMeshPath(5, ETributeBodyVariant::Female_B, VariantOnly, 3)
		              .GetLongPackageName(),
		          FString(TEXT("/Game/Cornucopia/Character/Tributes/SKM_Tribute_Female_B")));

		const TSet<FString> FallbackOnly = {
		    TEXT("/Game/Cornucopia/Character/TutorialTPP"),
		};
		TestEqual(
		    TEXT("TutorialTPP fallback selected when no custom Blender meshes present"),
		    ATributeCharacter::ResolvePreferredCharacterMeshPath(5, ETributeBodyVariant::Female_B, FallbackOnly, 3)
		        .GetLongPackageName(),
		    FString(TEXT("/Game/Cornucopia/Character/TutorialTPP")));
	}

	// 2. Verify deterministic per-tribute skin tone & hair color variation across tributes
	{
		TSet<FString> SkinHexes;
		TSet<FString> HairHexes;
		for (int32 Id = 0; Id < 24; ++Id)
		{
			const FLinearColor SkinA = ATributeCharacter::GetDeterministicSkinColor(Id);
			const FLinearColor SkinB = ATributeCharacter::GetDeterministicSkinColor(Id);
			TestTrue(TEXT("Skin tone deterministic per TributeId"), SkinA.Equals(SkinB, 1e-4f));
			const FLinearColor HairA = ATributeCharacter::GetDeterministicHairColor(Id);
			const FLinearColor HairB = ATributeCharacter::GetDeterministicHairColor(Id);
			TestTrue(TEXT("Hair color deterministic per TributeId"), HairA.Equals(HairB, 1e-4f));

			SkinHexes.Add(SkinA.ToFColor(true).ToHex());
			HairHexes.Add(HairA.ToFColor(true).ToHex());
		}
		TestTrue(FString::Printf(TEXT("Multiple distinct skin tones across 24 tributes (actual=%d)"), SkinHexes.Num()),
		         SkinHexes.Num() >= 4);
		TestTrue(FString::Printf(TEXT("Multiple distinct hair colors across 24 tributes (actual=%d)"), HairHexes.Num()),
		         HairHexes.Num() >= 4);
	}

	// 3. Spawn ATributeCharacter and verify spine_03 back & front District jersey attachment, bounds, NoCollision,
	//    0-tick, distance culling, and Tier-2 offscreen visibility culling
	FScopedM4VisualTestWorld Env;
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ATributeCharacter* Tribute = Env.World->SpawnActor<ATributeCharacter>(
	    ATributeCharacter::StaticClass(), FVector(0.0f, 0.0f, 120.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("ATributeCharacter spawned"), Tribute);
	if (!Tribute)
	{
		return false;
	}

	// Assign TributeId=23 -> District 12 (Female_B)
	Tribute->SetTributeId(23);
	TestEqual(TEXT("TributeId 23 resolves to District 12"), Tribute->GetDistrictNumber(), 12);
	TestEqual(TEXT("TributeId 23 resolves to Female_B"), static_cast<uint8>(Tribute->GetBodyVariant()),
	          static_cast<uint8>(ETributeBodyVariant::Female_B));
	TestTrue(TEXT("Both Back & Front District jersey plates are mounted"), Tribute->HasDistrictJerseyPlates());
	TestEqual(TEXT("Built jersey matches District 12"), Tribute->GetBuiltJerseyDistrictNumber(), 12);

	UDynamicMeshComponent* BackJersey = Tribute->GetDistrictJerseyBackMesh();
	UDynamicMeshComponent* FrontJersey = Tribute->GetDistrictJerseyFrontMesh();
	TestNotNull(TEXT("DistrictJerseyBackMesh present"), BackJersey);
	TestNotNull(TEXT("DistrictJerseyFrontMesh present"), FrontJersey);

	if (BackJersey && FrontJersey)
	{
		TestEqual(TEXT("Back jersey attached to spine_03"), BackJersey->GetAttachSocketName(), FName(TEXT("spine_03")));
		TestEqual(TEXT("Front jersey attached to spine_03"), FrontJersey->GetAttachSocketName(),
		          FName(TEXT("spine_03")));
		TestEqual(TEXT("Back jersey has NoCollision"), static_cast<uint8>(BackJersey->GetCollisionEnabled()),
		          static_cast<uint8>(ECollisionEnabled::NoCollision));
		TestEqual(TEXT("Front jersey has NoCollision"), static_cast<uint8>(FrontJersey->GetCollisionEnabled()),
		          static_cast<uint8>(ECollisionEnabled::NoCollision));
		TestFalse(TEXT("Back jersey Tick disabled"), BackJersey->PrimaryComponentTick.bCanEverTick);
		TestFalse(TEXT("Front jersey Tick disabled"), FrontJersey->PrimaryComponentTick.bCanEverTick);
		TestTrue(TEXT("Back jersey distance-culled (LDMaxDrawDistance > 0)"),
		         BackJersey->LDMaxDrawDistance > 0.0f && BackJersey->LDMaxDrawDistance <= 7000.0f);
		TestTrue(TEXT("Front jersey distance-culled (LDMaxDrawDistance > 0)"),
		         FrontJersey->LDMaxDrawDistance > 0.0f && FrontJersey->LDMaxDrawDistance <= 5000.0f);

		const bool bCustomTributeMesh =
		    Tribute->GetMesh() && Tribute->GetMesh()->GetSkeletalMeshAsset() &&
		    Tribute->GetMesh()->GetSkeletalMeshAsset()->GetPathName().Contains(TEXT("/Tributes/SKM_Tribute_"));
		const double MaxAllowedBackY = bCustomTributeMesh ? -10.0 : -14.0;
		const double MinAllowedFrontY = bCustomTributeMesh ? 10.8 : 14.5;
		const UE::Geometry::FAxisAlignedBox3d BackLocalBox = BackJersey->GetDynamicMesh()->GetMeshRef().GetBounds();
		const UE::Geometry::FAxisAlignedBox3d FrontLocalBox = FrontJersey->GetDynamicMesh()->GetMeshRef().GetBounds();
		TestTrue(FString::Printf(TEXT("Back jersey sits cleanly outside rear vest/torso (Max.Y=%.2f <= %.1f cm)"),
		                         BackLocalBox.Max.Y, MaxAllowedBackY),
		         BackLocalBox.Max.Y <= MaxAllowedBackY);
		TestTrue(FString::Printf(TEXT("Front jersey sits cleanly outside front vest/torso (Min.Y=%.2f >= %.1f cm)"),
		                         FrontLocalBox.Min.Y, MinAllowedFrontY),
		         FrontLocalBox.Min.Y >= MinAllowedFrontY);
		TestTrue(TEXT("Back jersey has raised numeral triangles (>= 48 tris)"),
		         BackJersey->GetDynamicMesh()->GetTriangleCount() >= 48);
		TestTrue(TEXT("Front jersey has raised numeral triangles (>= 48 tris)"),
		         FrontJersey->GetDynamicMesh()->GetTriangleCount() >= 48);

		// Tier-2 offscreen culling hides jersey plates; Tier-0 restores visibility
		Tribute->SetAISignificanceTier(EAISignificanceTier::Tier2_AbstractedOffscreen);
		TestFalse(TEXT("Back jersey hidden when Tier-2 offscreen"), BackJersey->IsVisible());
		TestFalse(TEXT("Front jersey hidden when Tier-2 offscreen"), FrontJersey->IsVisible());

		Tribute->SetAISignificanceTier(EAISignificanceTier::Tier0_Full60Hz);
		if (bCustomTributeMesh)
		{
			// Custom SKM_Tribute_D* meshes bake 01-12 district emblems directly onto the jacket, so procedural
			// DistrictJersey plates remain hidden even at Tier-0 to avoid duplicate chest clipping.
			TestFalse(TEXT("Back jersey stays hidden on custom SKM_Tribute_D* with baked emblem"),
			          BackJersey->IsVisible());
			TestFalse(TEXT("Front jersey stays hidden on custom SKM_Tribute_D* with baked emblem"),
			          FrontJersey->IsVisible());
		}
		else
		{
			TestTrue(TEXT("Back jersey visible when promoted back to Tier-0"), BackJersey->IsVisible());
			TestTrue(TEXT("Front jersey visible when promoted back to Tier-0"), FrontJersey->IsVisible());
		}
	}

	// Verify rebuilding across all 12 districts updates cleanly without leaking components
	for (int32 DistIdx = 0; DistIdx < 12; ++DistIdx)
	{
		Tribute->SetTributeId(DistIdx * 2);
		TestEqual(FString::Printf(TEXT("District %02d jersey rebuilt"), DistIdx + 1),
		          Tribute->GetBuiltJerseyDistrictNumber(), DistIdx + 1);
	}

	return true;
}

// ============================================================================
// Test 10: Cornucopia 5-Archetype Deck/Pedestal Loot Lock & Under-Overhang Drop Audit
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM4LootDeckPedestalAndOverhangAuditTest,
                                 "Cornucopia.M4.CornucopiaLootDeckPedestalAndOverhangAudit",
                                 CornucopiaM4VisualTestFlags)

bool FCornucopiaM4LootDeckPedestalAndOverhangAuditTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM4VisualTestWorld Env;
	UArenaGeneratorSubsystem* ArenaGen = Env.World ? Env.World->GetSubsystem<UArenaGeneratorSubsystem>() : nullptr;
	TestNotNull(TEXT("UArenaGeneratorSubsystem exists"), ArenaGen);
	if (!ArenaGen)
	{
		return false;
	}

	ArenaGen->GenerateArena(1001, EMatchMode::Standard24);
	for (int32 Step = 0; Step < 200 && !ArenaGen->IsArenaReadyForSpawns(); ++Step)
	{
		FApp::SetDeltaTime(0.02f);
		++GFrameCounter;
		Env.World->Tick(LEVELTICK_All, 0.02f);
	}
	TestTrue(TEXT("Arena 64/64 collision cook completed"), ArenaGen->IsArenaReadyForSpawns());

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACornucopiaGenerator* Gen = Env.World->SpawnActor<ACornucopiaGenerator>(
	    ACornucopiaGenerator::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("ACornucopiaGenerator spawned"), Gen);
	if (!Gen)
	{
		return false;
	}

	struct FArchetypeSpec
	{
		const TCHAR* Name;
		ECornucopiaArchetype Type;
		float FootprintM;
		int32 CoverModules;
		int32 CenterSlots;
		int32 MidSlots;
		int32 OuterSlots;
	};

	const FArchetypeSpec Archetypes[5] = {
	    {TEXT("CORN_ClassicHorn"), ECornucopiaArchetype::ClassicHorn, 22.0f, 14, 10, 16, 16},
	    {TEXT("CORN_RuinedAmphitheater"), ECornucopiaArchetype::RuinedAmphitheater, 28.0f, 20, 10, 16, 16},
	    {TEXT("CORN_SunkenVault"), ECornucopiaArchetype::SunkenVault, 24.0f, 16, 12, 15, 15},
	    {TEXT("CORN_MonolithicRing"), ECornucopiaArchetype::MonolithicRing, 30.0f, 18, 10, 16, 16},
	    {TEXT("CORN_SplitBridgeClearing"), ECornucopiaArchetype::SplitBridgeClearing, 26.0f, 16, 10, 16, 16},
	};
	const EMatchMode Modes[2] = {EMatchMode::Standard24, EMatchMode::QuarterQuell48};

	int32 TotalItemsAudited = 0;
	int32 TotalDeckItems = 0;
	int32 TotalPedestalItems = 0;
	int32 TotalViolations = 0;
	int32 TotalDroppedSlots = 0;

	for (const EMatchMode Mode : Modes)
	{
		const TCHAR* ModeLabel = (Mode == EMatchMode::QuarterQuell48) ? TEXT("QuarterQuell48") : TEXT("Standard24");
		for (const FArchetypeSpec& Spec : Archetypes)
		{
			FCornucopiaArchetypeRow Row;
			Row.DisplayName = Spec.Name;
			Row.Archetype = Spec.Type;
			Row.ClearingRadiusStandardM = 68.0f;
			Row.ClearingRadiusQuellM = 92.0f;
			Row.StructureFootprintM = Spec.FootprintM;
			Row.BaseCoverModules = Spec.CoverModules;
			Row.CenterLootSlotsStandard = Spec.CenterSlots;
			Row.MidLootSlotsStandard = Spec.MidSlots;
			Row.OuterLootSlotsStandard = Spec.OuterSlots;

			const bool bGenerated = Gen->GenerateStructure(Row, Mode);
			TestTrue(FString::Printf(TEXT("[%s | %s] GenerateStructure succeeded"), Spec.Name, ModeLabel), bGenerated);
			if (!bGenerated)
			{
				continue;
			}

			const int32 TargetCount = Gen->GetTargetLootSlotCount();
			const int32 SpawnedCount = Gen->GetSpawnedLootCount();
			const int32 DroppedCount = Gen->GetDroppedLootSlotCount();
			TotalDroppedSlots += DroppedCount;

			TestEqual(FString::Printf(TEXT("[%s | %s] 0 dropped loot slots"), Spec.Name, ModeLabel), DroppedCount, 0);
			TestEqual(FString::Printf(TEXT("[%s | %s] Spawned loot matches target count"), Spec.Name, ModeLabel),
			          SpawnedCount, TargetCount);
			TestTrue(FString::Printf(TEXT("[%s | %s] MaxGroundGap <= 5.0 cm (actual=%.2f)"), Spec.Name, ModeLabel,
			                         Gen->GetMaxVerifiedGroundGapCm()),
			         Gen->GetMaxVerifiedGroundGapCm() <= ACornucopiaGenerator::MaxAllowedGroundGapCm);
			TestTrue(FString::Printf(TEXT("[%s | %s] Recorded >= 4 interior pedestals (actual=%d)"), Spec.Name,
			                         ModeLabel, Gen->GetInteriorPedestals().Num()),
			         Gen->GetInteriorPedestals().Num() >= 4);
			TestTrue(FString::Printf(TEXT("[%s | %s] Recorded >= 5 spire/structure footprints (actual=%d)"), Spec.Name,
			                         ModeLabel, Gen->GetSpireFootprints().Num()),
			         Gen->GetSpireFootprints().Num() >= 5);

			const float DeckZ = Gen->GetPlinthDeckWorldZ();
			for (const FSpawnedLootRecord& Rec : Gen->GetSpawnedLootRecords())
			{
				++TotalItemsAudited;
				const FVector2D ItemXY(Rec.WorldLocation.X, Rec.WorldLocation.Y);
				const float SurfaceZ = static_cast<float>(Rec.WorldLocation.Z - Rec.HalfExtentCm.Z);
				const bool bOnWalkablePoly = Gen->IsLocationOnWalkablePlinth(Rec.WorldLocation);
				const bool bInSpire =
				    Gen->IsPointInsideAnySpireFootprint(ItemXY, ACornucopiaGenerator::SpireExclusionMarginCm * 0.5f);

				FInteriorPedestalInfo MatchedPed;
				const bool bOnRecordedPedestal =
				    Gen->FindInteriorPedestalAtXY(ItemXY, 0.0f, MatchedPed) &&
				    FMath::Abs(SurfaceZ - MatchedPed.TopWorldZ) <= ACornucopiaGenerator::PedestalSurfaceZToleranceCm;
				const bool bOnWalkableDeck =
				    FMath::Abs(SurfaceZ - DeckZ) <= ACornucopiaGenerator::DeckSurfaceZToleranceCm;

				if (!bOnWalkablePoly || bInSpire || (!bOnWalkableDeck && !bOnRecordedPedestal))
				{
					++TotalViolations;
					AddError(FString::Printf(
					    TEXT("[%s | %s] Loot slot %d (%s) violated deck/pedestal lock: XY=(%.1f, %.1f) SurfaceZ=%.1f "
					         "DeckZ=%.1f OnPoly=%d InSpire=%d OnDeck=%d OnPedestal=%d"),
					    Spec.Name, ModeLabel, Rec.SlotIndex, *Rec.ItemID.ToString(), ItemXY.X, ItemXY.Y, SurfaceZ,
					    DeckZ, bOnWalkablePoly ? 1 : 0, bInSpire ? 1 : 0, bOnWalkableDeck ? 1 : 0,
					    bOnRecordedPedestal ? 1 : 0));
				}
				else if (bOnRecordedPedestal)
				{
					++TotalPedestalItems;
				}
				else
				{
					++TotalDeckItems;
				}
			}
		}
	}

	TestEqual(TEXT("Zero dropped slots across all 5 archetypes x 2 match modes (10 builds)"), TotalDroppedSlots, 0);
	TestEqual(TEXT("Zero spire/arch/branch loot violations across all 590 spawned items"), TotalViolations, 0);
	TestTrue(FString::Printf(TEXT("Audited all 590 Cornucopia items (actual=%d, deck=%d, pedestal=%d)"),
	                         TotalItemsAudited, TotalDeckItems, TotalPedestalItems),
	         TotalItemsAudited == (42 * 5 + 76 * 5) && TotalDeckItems > 0 && TotalPedestalItems > 0);

	// Part 2: Verify DropItem & SpawnAftermathLootPack triggered directly underneath Cornucopia overhead geometry
	// (SplitBridgeClearing central overhead bridge at PlinthDeckZ + 402..440 cm) drop strictly onto the plinth deck
	// floor rather than snapping upward onto the overhead bridge/spire.
	const float BridgeDeckZ = Gen->GetPlinthDeckWorldZ();
	const FVector UnderBridgeOrigin(Gen->GetActorLocation().X, Gen->GetActorLocation().Y,
	                                BridgeDeckZ + ATributeCharacter::DefaultCapsuleHalfHeightCm);

	// Non-vacuous check: confirm overhead Cornucopia geometry truly exists directly above UnderBridgeOrigin
	FHitResult OverheadHit;
	FCollisionQueryParams OverheadParams(SCENE_QUERY_STAT(CornucopiaTestOverheadVerify), /*bTraceComplex=*/true);
	const bool bHasOverheadStructure = Env.World->LineTraceSingleByChannel(
	    OverheadHit, UnderBridgeOrigin + FVector(0.0f, 0.0f, 80.0f), UnderBridgeOrigin + FVector(0.0f, 0.0f, 1200.0f),
	    ECC_WorldStatic, OverheadParams);
	TestTrue(TEXT("Confirmed overhead Cornucopia bridge/spire geometry exists directly above test tribute"),
	         bHasOverheadStructure && OverheadHit.GetActor() == Gen &&
	             OverheadHit.ImpactPoint.Z > BridgeDeckZ + 250.0f);

	ATributeCharacter* UnderSpireTribute = Env.World->SpawnActor<ATributeCharacter>(
	    ATributeCharacter::StaticClass(), UnderBridgeOrigin, FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Test tribute spawned underneath Cornucopia overhang"), UnderSpireTribute);
	if (UnderSpireTribute)
	{
		UInventoryComponent* Inv = UnderSpireTribute->GetInventoryComponent();
		TestNotNull(TEXT("Test tribute has UInventoryComponent"), Inv);
		if (Inv)
		{
			Inv->AddItemSimple(FName(TEXT("WPN_RecurveBow")), 1, true);
			Inv->AddItemSimple(FName(TEXT("AMMO_Arrow")), 6, false);
			Inv->AddItemSimple(FName(TEXT("MED_Bandage")), 2, false);
			Inv->AddItemSimple(FName(TEXT("CONS_RationPack")), 2, false);

			TSet<ALootPickupActor*> ExistingPickups;
			for (TActorIterator<ALootPickupActor> It(Env.World); It; ++It)
			{
				ExistingPickups.Add(*It);
			}

			// 2a. DropItem under overhead bridge -> must rest on plinth floor, never on overhead bridge
			TestTrue(TEXT("DropItem succeeded beneath Cornucopia overhang"),
			         Inv->DropItem(FName(TEXT("MED_Bandage")), 1));
			int32 DroppedItemCount = 0;
			for (TActorIterator<ALootPickupActor> It(Env.World); It; ++It)
			{
				ALootPickupActor* Pickup = *It;
				if (!IsValid(Pickup) || ExistingPickups.Contains(Pickup))
				{
					continue;
				}
				ExistingPickups.Add(Pickup);
				++DroppedItemCount;
				const float BottomZ =
				    static_cast<float>(Pickup->GetActorLocation().Z - Pickup->GetItemHalfExtentCm().Z);
				TestTrue(
				    FString::Printf(TEXT("DropItem beneath overhang snapped to plinth deck (BottomZ=%.1f, DeckZ=%.1f)"),
				                    BottomZ, BridgeDeckZ),
				    FMath::Abs(BottomZ - BridgeDeckZ) <= ACornucopiaGenerator::DeckSurfaceZToleranceCm);
			}
			TestEqual(TEXT("DropItem spawned 1 world pickup"), DroppedItemCount, 1);

			// 2b. SpawnAftermathLootPack under overhead bridge -> all 3 drops must rest on plinth floor
			const int32 AftermathSpawned = Inv->SpawnAftermathLootPack(UnderBridgeOrigin, 3);
			TestEqual(TEXT("SpawnAftermathLootPack spawned 3 world pickups"), AftermathSpawned, 3);
			int32 VerifiedAftermathDrops = 0;
			for (TActorIterator<ALootPickupActor> It(Env.World); It; ++It)
			{
				ALootPickupActor* Pickup = *It;
				if (!IsValid(Pickup) || ExistingPickups.Contains(Pickup))
				{
					continue;
				}
				ExistingPickups.Add(Pickup);
				++VerifiedAftermathDrops;
				const float BottomZ =
				    static_cast<float>(Pickup->GetActorLocation().Z - Pickup->GetItemHalfExtentCm().Z);
				TestTrue(FString::Printf(
				             TEXT("Aftermath drop beneath overhang snapped to plinth deck (BottomZ=%.1f, DeckZ=%.1f)"),
				             BottomZ, BridgeDeckZ),
				         FMath::Abs(BottomZ - BridgeDeckZ) <= ACornucopiaGenerator::DeckSurfaceZToleranceCm);
			}
			TestEqual(TEXT("Verified all 3 aftermath loot drops landed on plinth deck"), VerifiedAftermathDrops, 3);
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

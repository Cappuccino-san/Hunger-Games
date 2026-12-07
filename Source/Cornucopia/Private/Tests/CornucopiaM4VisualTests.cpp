#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Arena/ArenaGeneratorSubsystem.h"
#include "Arena/ArenaHazardZoneActor.h"
#include "Arena/ArenaTerrainChunk.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/DynamicMeshComponent.h"
#include "Core/CornucopiaTypes.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "Gamemaker/HazardFirestormActor.h"
#include "Gamemaker/HazardToxicFogActor.h"
#include "Gamemaker/MuttationCharacter.h"
#include "Gamemaker/SponsorParachuteActor.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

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
			const int32 MaxCap = Tex->MaxTextureSize;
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

#endif // WITH_DEV_AUTOMATION_TESTS

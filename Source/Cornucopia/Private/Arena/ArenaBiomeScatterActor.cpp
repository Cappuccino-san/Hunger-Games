#include "Arena/ArenaBiomeScatterActor.h"
#include "Arena/ArenaGeneratorSubsystem.h"
#include "Components/BoxComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Core/CornucopiaModule.h"
#include "Core/CornucopiaRNGSubsystem.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "PCGComponent.h"
#include "PCGGraph.h"

namespace
{
int32 DeriveBiomeScatterSeed(int32 MatchSeed)
{
	const uint64 BaseSeed = static_cast<uint64>(
	    static_cast<uint32>(UCornucopiaRNGSubsystem::DeriveChannelSeed(MatchSeed, ECornucopiaRNGChannel::Terrain)));
	// Domain-separated SplitMix64 hash so PCG scatter never perturbs Terrain / Loot / AI RNG channels
	uint64 Z = BaseSeed ^ 0x42494F4D45504347ULL; // "BIOMEPCG"
	Z = (Z ^ (Z >> 30)) * 0xBF58476D1CE4E5B9ULL;
	Z = (Z ^ (Z >> 27)) * 0x94D049BB133111EBULL;
	Z = Z ^ (Z >> 31);
	return static_cast<int32>(Z & 0x7FFFFFFFU);
}

uint64 MixScatterHash(uint64 Hash, uint64 Value)
{
	Hash ^= Value + 0x9E3779B97F4A7C15ULL + (Hash << 6) + (Hash >> 2);
	return Hash;
}

UStaticMesh* TryLoadStaticMeshPath(const TCHAR* AssetPath)
{
	if (!AssetPath || FCString::Strlen(AssetPath) == 0)
	{
		return nullptr;
	}
	const FSoftObjectPath SoftPath(AssetPath);
	const FString PkgName = SoftPath.GetLongPackageName();
	if (!PkgName.IsEmpty() && FPackageName::DoesPackageExist(PkgName))
	{
		return Cast<UStaticMesh>(SoftPath.TryLoad());
	}
	return nullptr;
}
} // namespace

AArenaBiomeScatterActor::AArenaBiomeScatterActor()
{
	PrimaryActorTick.bCanEverTick = false;

	SceneRoot = CreateDefaultSubobject<UBoxComponent>(TEXT("ScatterBoundsRoot"));
	SetRootComponent(SceneRoot);
	SceneRoot->SetMobility(EComponentMobility::Static);
	SceneRoot->InitBoxExtent(
	    FVector(UArenaGeneratorSubsystem::ArenaHalfExtentCm, UArenaGeneratorSubsystem::ArenaHalfExtentCm, 10000.0f));
	SceneRoot->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SceneRoot->SetCanEverAffectNavigation(false);
	SceneRoot->SetHiddenInGame(true);

	PCGComponent = CreateDefaultSubobject<UPCGComponent>(TEXT("PCGComponent"));
	PCGComponent->bActivated = false; // Strictly gated behind OnArenaReady!
	PCGComponent->GenerationTrigger = EPCGComponentGenerationTrigger::GenerateOnDemand;

	BiomePCGGraphAsset = TSoftObjectPtr<UPCGGraphInterface>(
	    FSoftObjectPath(TEXT("/Game/Cornucopia/PCG/PCG_ArenaBiomeScatter.PCG_ArenaBiomeScatter")));
}

void AArenaBiomeScatterActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearBiomeScatter();
	Super::EndPlay(EndPlayReason);
}

void AArenaBiomeScatterActor::ClearBiomeScatter()
{
	for (TObjectPtr<UHierarchicalInstancedStaticMeshComponent>& HISM : ScatterHISMs)
	{
		if (IsValid(HISM))
		{
			HISM->ClearInstances();
			HISM->DestroyComponent();
		}
	}
	ScatterHISMs.Reset();
	Stats = FBiomeScatterStats{};
	bIsGenerated = false;
}

void AArenaBiomeScatterActor::BuildPropCatalog(TArray<FPropVariantSpec>& OutCatalog) const
{
	OutCatalog.Reset();
	OutCatalog.Reserve(16);

	auto Add = [&OutCatalog](const TCHAR* Key, EBiomeArchetype Biome, EBiomePropCullTier Tier, const TCHAR* MeshPath,
	                         const TCHAR* FallbackPath, const FLinearColor& Tint, const FVector& BaseScale,
	                         float MinScale, float MaxScale, float EmbedCm, float Chance, bool bCollision,
	                         bool bShallowWater = false, bool bQuellOnly = false)
	{
		FPropVariantSpec S;
		S.PropKey = FName(Key);
		S.Biome = Biome;
		S.CullTier = Tier;
		S.DefaultMeshPath = MeshPath;
		S.FallbackEngineMeshPath = FallbackPath;
		S.FallbackTint = Tint;
		S.BaseScale = BaseScale;
		S.MinScaleJitter = MinScale;
		S.MaxScaleJitter = MaxScale;
		S.EmbedDepthCm = EmbedCm;
		S.SpawnChance = Chance;
		S.bBlocksCollision = bCollision;
		S.bAllowShallowWater = bShallowWater;
		S.bQuarterQuellOnly = bQuellOnly;
		OutCatalog.Add(S);
	};

	// 1. Dense Pine Forest (max 3 variants): Tall pine trees, fallen logs, fern/brush clusters
	Add(TEXT("Pine_Tree"), EBiomeArchetype::DensePineForest, EBiomePropCullTier::CanopyOrRuin,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_PineTree.SM_Biome_PineTree"), TEXT("/Engine/BasicShapes/Cone.Cone"),
	    FLinearColor(0.08f, 0.24f, 0.11f, 1.0f), FVector(1.0f, 1.0f, 1.0f), 0.85f, 1.35f, 14.0f, 0.34f, true);
	Add(TEXT("Pine_FallenLog"), EBiomeArchetype::DensePineForest, EBiomePropCullTier::MediumProp,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_FallenLog.SM_Biome_FallenLog"),
	    TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), FLinearColor(0.24f, 0.16f, 0.10f, 1.0f), FVector(1.0f), 0.85f,
	    1.25f, 8.0f, 0.12f, true);
	Add(TEXT("Pine_FernCluster"), EBiomeArchetype::DensePineForest, EBiomePropCullTier::GroundCover,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_FernCluster.SM_Biome_FernCluster"),
	    TEXT("/Engine/BasicShapes/Sphere.Sphere"), FLinearColor(0.14f, 0.34f, 0.12f, 1.0f), FVector(1.0f), 0.80f, 1.30f,
	    4.0f, 0.28f, false);

	// 2. River Gorge (max 3 variants): Cliff rocks, smooth river boulders, bank reeds
	Add(TEXT("River_CliffRock"), EBiomeArchetype::RiverGorge, EBiomePropCullTier::CanopyOrRuin,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_CliffRock.SM_Biome_CliffRock"),
	    TEXT("/Engine/BasicShapes/Cube.Cube"), FLinearColor(0.32f, 0.34f, 0.36f, 1.0f), FVector(1.0f), 0.85f, 1.35f,
	    18.0f, 0.18f, true);
	Add(TEXT("River_Boulder"), EBiomeArchetype::RiverGorge, EBiomePropCullTier::MediumProp,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_RiverBoulder.SM_Biome_RiverBoulder"),
	    TEXT("/Engine/BasicShapes/Sphere.Sphere"), FLinearColor(0.38f, 0.40f, 0.41f, 1.0f), FVector(1.0f), 0.75f, 1.30f,
	    12.0f, 0.24f, true);
	Add(TEXT("River_BankReeds"), EBiomeArchetype::RiverGorge, EBiomePropCullTier::GroundCover,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_BankReeds.SM_Biome_BankReeds"),
	    TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), FLinearColor(0.26f, 0.38f, 0.18f, 1.0f), FVector(1.0f), 0.80f,
	    1.25f, 4.0f, 0.30f, false, /*bShallowWater=*/true);

	// 3. Rocky Highland Ruins (max 3 variants): Stone monoliths/pillars, ruined wall fragments, scree rocks
	Add(TEXT("Ruins_Monolith"), EBiomeArchetype::RockyHighlandRuins, EBiomePropCullTier::CanopyOrRuin,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_StoneMonolith.SM_Biome_StoneMonolith"),
	    TEXT("/Engine/BasicShapes/Cube.Cube"), FLinearColor(0.56f, 0.54f, 0.50f, 1.0f), FVector(1.0f), 0.85f, 1.30f,
	    16.0f, 0.15f, true);
	Add(TEXT("Ruins_WallFragment"), EBiomeArchetype::RockyHighlandRuins, EBiomePropCullTier::MediumProp,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_RuinedWall.SM_Biome_RuinedWall"),
	    TEXT("/Engine/BasicShapes/Cube.Cube"), FLinearColor(0.50f, 0.48f, 0.44f, 1.0f), FVector(1.0f), 0.85f, 1.20f,
	    14.0f, 0.14f, true);
	Add(TEXT("Ruins_ScreeRock"), EBiomeArchetype::RockyHighlandRuins, EBiomePropCullTier::GroundCover,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_ScreeRock.SM_Biome_ScreeRock"),
	    TEXT("/Engine/BasicShapes/Sphere.Sphere"), FLinearColor(0.46f, 0.45f, 0.43f, 1.0f), FVector(1.0f), 0.70f, 1.25f,
	    6.0f, 0.32f, false);

	// 4. Scorched Basin (max 3 variants): Charred dead tree trunks, volcanic rock outcrops, ash boulders
	Add(TEXT("Scorched_CharredTrunk"), EBiomeArchetype::ScorchedBasin, EBiomePropCullTier::CanopyOrRuin,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_CharredTrunk.SM_Biome_CharredTrunk"),
	    TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), FLinearColor(0.09f, 0.08f, 0.08f, 1.0f), FVector(1.0f), 0.85f,
	    1.30f, 14.0f, 0.16f, true);
	Add(TEXT("Scorched_VolcanicOutcrop"), EBiomeArchetype::ScorchedBasin, EBiomePropCullTier::CanopyOrRuin,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_VolcanicOutcrop.SM_Biome_VolcanicOutcrop"),
	    TEXT("/Engine/BasicShapes/Cone.Cone"), FLinearColor(0.14f, 0.12f, 0.11f, 1.0f), FVector(1.0f), 0.85f, 1.35f,
	    18.0f, 0.18f, true);
	Add(TEXT("Scorched_AshBoulder"), EBiomeArchetype::ScorchedBasin, EBiomePropCullTier::MediumProp,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_AshBoulder.SM_Biome_AshBoulder"),
	    TEXT("/Engine/BasicShapes/Sphere.Sphere"), FLinearColor(0.18f, 0.17f, 0.16f, 1.0f), FVector(1.0f), 0.75f, 1.25f,
	    10.0f, 0.24f, true);

	// 5. Misty Marsh (max 3 variants): Twisted cypress/marsh trunks, mossy boulders, cattail reed tufts
	Add(TEXT("Marsh_Cypress"), EBiomeArchetype::MistyMarsh, EBiomePropCullTier::CanopyOrRuin,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_MarshCypress.SM_Biome_MarshCypress"),
	    TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), FLinearColor(0.18f, 0.22f, 0.16f, 1.0f), FVector(1.0f), 0.85f,
	    1.30f, 14.0f, 0.22f, true, /*bShallowWater=*/true);
	Add(TEXT("Marsh_MossyBoulder"), EBiomeArchetype::MistyMarsh, EBiomePropCullTier::MediumProp,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_MossyBoulder.SM_Biome_MossyBoulder"),
	    TEXT("/Engine/BasicShapes/Sphere.Sphere"), FLinearColor(0.20f, 0.28f, 0.18f, 1.0f), FVector(1.0f), 0.75f, 1.25f,
	    10.0f, 0.18f, true, /*bShallowWater=*/true);
	Add(TEXT("Marsh_CattailTuft"), EBiomeArchetype::MistyMarsh, EBiomePropCullTier::GroundCover,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_CattailTuft.SM_Biome_CattailTuft"),
	    TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), FLinearColor(0.24f, 0.34f, 0.16f, 1.0f), FVector(1.0f), 0.80f,
	    1.30f, 4.0f, 0.34f, false, /*bShallowWater=*/true);

	// 6. Quarter Quell 48 Toxic Flora (bioluminescent thorn pods in marsh/scorched/gorge pockets)
	Add(TEXT("Quell_ToxicFlora"), EBiomeArchetype::MistyMarsh, EBiomePropCullTier::GroundCover,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_ToxicFlora.SM_Biome_ToxicFlora"),
	    TEXT("/Engine/BasicShapes/Sphere.Sphere"), FLinearColor(0.68f, 0.92f, 0.18f, 1.0f), FVector(1.0f), 0.85f, 1.35f,
	    4.0f, 0.22f, false, /*bShallowWater=*/true, /*bQuellOnly=*/true);
}

UStaticMesh* AArenaBiomeScatterActor::ResolveMeshForProp(const FPropVariantSpec& Spec) const
{
	// 1. Data-driven [M0.08] Megascans / designer override hook
	if (const TSoftObjectPtr<UStaticMesh>* OverridePtr = MeshOverrides.Find(Spec.PropKey))
	{
		if (UStaticMesh* LoadedOverride = OverridePtr->LoadSynchronous())
		{
			return LoadedOverride;
		}
	}

	// 2. Project-authored procedural biome mesh under /Game/Cornucopia/Environment/
	if (UStaticMesh* AuthoredMesh = TryLoadStaticMeshPath(Spec.DefaultMeshPath))
	{
		return AuthoredMesh;
	}

	// 3. Engine BasicShapes safety fallback
	return LoadObject<UStaticMesh>(nullptr, Spec.FallbackEngineMeshPath);
}

UMaterialInterface* AArenaBiomeScatterActor::ResolvePropMasterMaterial() const
{
	static const FSoftObjectPath MasterMatPath(
	    TEXT("/Game/Cornucopia/Environment/M_BiomePropMaster.M_BiomePropMaster"));
	if (FPackageName::DoesPackageExist(MasterMatPath.GetLongPackageName()))
	{
		if (UMaterialInterface* Loaded = Cast<UMaterialInterface>(MasterMatPath.TryLoad()))
		{
			return Loaded;
		}
	}
	return LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
}

UHierarchicalInstancedStaticMeshComponent* AArenaBiomeScatterActor::CreateConfiguredHISM(const FPropVariantSpec& Spec,
                                                                                         UStaticMesh* Mesh,
                                                                                         UMaterialInterface* BaseMat)
{
	const FName CompName(*FString::Printf(TEXT("HISM_%s"), *Spec.PropKey.ToString()));
	UHierarchicalInstancedStaticMeshComponent* HISM =
	    NewObject<UHierarchicalInstancedStaticMeshComponent>(this, CompName);
	if (!HISM)
	{
		return nullptr;
	}

	HISM->SetupAttachment(SceneRoot);
	HISM->SetMobility(EComponentMobility::Static);
	HISM->SetStaticMesh(Mesh);

	// Bind vertex-color-aware M_BiomePropMaster (or tinted fallback MID if using Engine BasicShape)
	if (BaseMat)
	{
		const bool bUsingEngineFallback = (Mesh && Mesh->GetPathName().StartsWith(TEXT("/Engine/BasicShapes/")));
		if (bUsingEngineFallback)
		{
			if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseMat, this))
			{
				MID->SetVectorParameterValue(FName(TEXT("Color")), Spec.FallbackTint);
				MID->SetVectorParameterValue(FName(TEXT("BaseColorTint")), Spec.FallbackTint);
				HISM->SetMaterial(0, MID);
			}
		}
		else
		{
			HISM->SetMaterial(0, BaseMat);
		}
	}

	// Enforce strict HISM distance culling per foliage/prop tier
	switch (Spec.CullTier)
	{
	case EBiomePropCullTier::GroundCover:
		HISM->SetCullDistances(GroundCoverStartCullCm, GroundCoverEndCullCm);
		HISM->SetCastShadow(false);
		break;
	case EBiomePropCullTier::MediumProp:
		HISM->SetCullDistances(MediumPropStartCullCm, MediumPropEndCullCm);
		HISM->SetCastShadow(true);
		break;
	case EBiomePropCullTier::CanopyOrRuin:
	default:
		HISM->SetCullDistances(CanopyStartCullCm, CanopyEndCullCm);
		HISM->SetCastShadow(true);
		break;
	}

	// Small ground cover: NoCollision & non-nav; large trunks/boulders/ruins: simple blocking collision
	if (Spec.bBlocksCollision)
	{
		HISM->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		HISM->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		HISM->SetCollisionObjectType(ECC_WorldStatic);
		HISM->SetCollisionResponseToAllChannels(ECR_Block);
		HISM->SetCanEverAffectNavigation(true);
	}
	else
	{
		HISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		HISM->SetCanEverAffectNavigation(false);
	}

	HISM->RegisterComponent();
	return HISM;
}

bool AArenaBiomeScatterActor::GenerateBiomeScatter(int32 MatchSeed, EMatchMode Mode,
                                                   const TArray<FVector>& PodiumLocations)
{
	const double StartSec = FPlatformTime::Seconds();
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>();
	if (!ArenaGen || ArenaGen->GetTerrainChunks().IsEmpty() || !ArenaGen->IsArenaReadyForSpawns())
	{
		UE_LOG(LogCornucopia, Warning,
		       TEXT("AArenaBiomeScatterActor::GenerateBiomeScatter blocked: UArenaGeneratorSubsystem not ready."));
		return false;
	}

	ClearBiomeScatter();

	// Bind PCG_ArenaBiomeScatter graph to UPCGComponent with deterministic MatchSeed
	if (PCGComponent)
	{
		if (UPCGGraphInterface* Graph = BiomePCGGraphAsset.LoadSynchronous())
		{
			PCGComponent->SetGraph(Graph);
		}
		PCGComponent->Seed = DeriveBiomeScatterSeed(MatchSeed);
	}

	TArray<FPropVariantSpec> Catalog;
	BuildPropCatalog(Catalog);
	UMaterialInterface* PropMasterMat = ResolvePropMasterMaterial();

	// Create HISM bucket per catalog variant (strictly <= 16 HISM components total << 350 ceiling)
	TArray<int32> VariantIndicesByBiome[5];
	int32 QuellToxicIndex = INDEX_NONE;

	ScatterHISMs.Reserve(Catalog.Num());
	for (int32 i = 0; i < Catalog.Num(); ++i)
	{
		const FPropVariantSpec& Spec = Catalog[i];
		if (Spec.bQuarterQuellOnly && Mode != EMatchMode::QuarterQuell48)
		{
			ScatterHISMs.Add(nullptr);
			continue;
		}

		UStaticMesh* Mesh = ResolveMeshForProp(Spec);
		UHierarchicalInstancedStaticMeshComponent* HISM =
		    Mesh ? CreateConfiguredHISM(Spec, Mesh, PropMasterMat) : nullptr;
		ScatterHISMs.Add(HISM);

		if (HISM)
		{
			++Stats.TotalHISMComponents;
			if (Spec.bQuarterQuellOnly)
			{
				QuellToxicIndex = i;
			}
			else
			{
				const int32 BIdx = FMath::Clamp(static_cast<int32>(Spec.Biome), 0, 4);
				VariantIndicesByBiome[BIdx].Add(i);
			}
		}
	}

	// Precompute strict exclusion radii
	const float ClearingExclCm = ArenaGen->GetClearingRadiusCm() + ClearingExclusionBufferCm;
	const float ClearingExclSq = ClearingExclCm * ClearingExclCm;
	const float PodiumExclSq = PodiumExclusionRadiusCm * PodiumExclusionRadiusCm;
	const float ArenaLimitCm = UArenaGeneratorSubsystem::ArenaHalfExtentCm - 1400.0f;

	FRandomStream ScatterRng(DeriveBiomeScatterSeed(MatchSeed));

	// Deterministic 11 m jittered grid across [-498 m, +498 m] (~8,100 cells -> ~2,600–3,800 richly varied instances)
	constexpr float CellSizeCm = 1100.0f;
	const int32 GridSteps = FMath::FloorToInt((ArenaLimitCm * 2.0f) / CellSizeCm);

	TArray<TArray<FTransform>> PendingTransforms;
	PendingTransforms.SetNum(Catalog.Num());

	FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(CornucopiaBiomeScatterSnap), /*bTraceComplex=*/true);
	TraceParams.AddIgnoredActor(this);

	uint64 RunningHash = 0xCBF29CE484222325ULL;
	RunningHash = MixScatterHash(RunningHash, static_cast<uint64>(static_cast<uint32>(MatchSeed)));
	RunningHash = MixScatterHash(RunningHash, static_cast<uint64>(static_cast<uint8>(Mode)));

	for (int32 gx = 0; gx < GridSteps; ++gx)
	{
		for (int32 gy = 0; gy < GridSteps; ++gy)
		{
			const float BaseX = -ArenaLimitCm + (static_cast<float>(gx) + 0.5f) * CellSizeCm;
			const float BaseY = -ArenaLimitCm + (static_cast<float>(gy) + 0.5f) * CellSizeCm;
			const float WorldX = BaseX + ScatterRng.FRandRange(-CellSizeCm * 0.42f, CellSizeCm * 0.42f);
			const float WorldY = BaseY + ScatterRng.FRandRange(-CellSizeCm * 0.42f, CellSizeCm * 0.42f);

			// 1. Strict Cornucopia clearing + 12 m buffer exclusion
			const float DistCenterSq = WorldX * WorldX + WorldY * WorldY;
			if (DistCenterSq < ClearingExclSq)
			{
				continue;
			}

			// 2. Strict Podium 10 m clearance exclusion across all 24/48 podiums
			bool bNearPodium = false;
			for (const FVector& PodiumLoc : PodiumLocations)
			{
				const float DX = WorldX - static_cast<float>(PodiumLoc.X);
				const float DY = WorldY - static_cast<float>(PodiumLoc.Y);
				if ((DX * DX + DY * DY) < PodiumExclSq)
				{
					bNearPodium = true;
					break;
				}
			}
			if (bNearPodium)
			{
				continue;
			}

			// 3. Strict radial trail exclusion
			if (ArenaGen->IsPointNearRadialTrail(WorldX, WorldY, MaxTrailExclusionMarginCm))
			{
				continue;
			}

			// 4. Slope & deep-water exclusions
			const float SlopeDeg = ArenaGen->SampleSlopeDegreesAtWorldXY(WorldX, WorldY);
			if (SlopeDeg > MaxScatterSlopeDeg)
			{
				continue;
			}
			const float WaterDepthCm = ArenaGen->SampleWaterDepthAtWorldXY(WorldX, WorldY);
			if (WaterDepthCm > 35.0f)
			{
				continue;
			}

			const EBiomeArchetype Biome = ArenaGen->SampleBiomeAtWorldXY(WorldX, WorldY);
			const int32 BIdx = FMath::Clamp(static_cast<int32>(Biome), 0, 4);
			const TArray<int32>& BiomeVariants = VariantIndicesByBiome[BIdx];
			if (BiomeVariants.IsEmpty())
			{
				continue;
			}

			// Choose 1 deterministic variant candidate for this cell (or Quarter Quell toxic flora)
			int32 ChosenIdx = INDEX_NONE;
			if (QuellToxicIndex != INDEX_NONE &&
			    (Biome == EBiomeArchetype::MistyMarsh || Biome == EBiomeArchetype::ScorchedBasin ||
			     Biome == EBiomeArchetype::RiverGorge) &&
			    ScatterRng.FRand() < 0.14f)
			{
				ChosenIdx = QuellToxicIndex;
			}
			else
			{
				const int32 CandidateIdx = BiomeVariants[ScatterRng.RandRange(0, BiomeVariants.Num() - 1)];
				if (ScatterRng.FRand() <= Catalog[CandidateIdx].SpawnChance)
				{
					ChosenIdx = CandidateIdx;
				}
			}

			if (!Catalog.IsValidIndex(ChosenIdx) || !IsValid(ScatterHISMs[ChosenIdx]))
			{
				continue;
			}

			const FPropVariantSpec& Spec = Catalog[ChosenIdx];
			if (!Spec.bAllowShallowWater && WaterDepthCm > 2.0f)
			{
				continue;
			}
			if (Spec.CullTier == EBiomePropCullTier::CanopyOrRuin && SlopeDeg > MaxCanopySlopeDeg)
			{
				continue;
			}

			// Ground-snap onto cooked terrain collision with slight embed so zero props float
			float GroundZ = ArenaGen->SampleHeightAtWorldXY(WorldX, WorldY);
			FHitResult Hit;
			if (World->LineTraceSingleByChannel(Hit, FVector(WorldX, WorldY, GroundZ + 600.0f),
			                                    FVector(WorldX, WorldY, GroundZ - 600.0f), ECC_WorldStatic,
			                                    TraceParams) &&
			    !Hit.bStartPenetrating)
			{
				GroundZ = static_cast<float>(Hit.ImpactPoint.Z);
			}

			const float YawDeg = ScatterRng.FRandRange(0.0f, 360.0f);
			const float PitchTilt = (Spec.CullTier == EBiomePropCullTier::CanopyOrRuin)
			                            ? ScatterRng.FRandRange(-3.5f, 3.5f)
			                            : ScatterRng.FRandRange(-8.0f, 8.0f);
			const float RollTilt = (Spec.CullTier == EBiomePropCullTier::CanopyOrRuin)
			                           ? ScatterRng.FRandRange(-3.5f, 3.5f)
			                           : ScatterRng.FRandRange(-8.0f, 8.0f);
			const float UniformScale = ScatterRng.FRandRange(Spec.MinScaleJitter, Spec.MaxScaleJitter);
			const FVector FinalScale = Spec.BaseScale * UniformScale;
			const FVector FinalLoc(WorldX, WorldY, GroundZ - Spec.EmbedDepthCm);
			const FTransform Xform(FRotator(PitchTilt, YawDeg, RollTilt), FinalLoc, FinalScale);

			PendingTransforms[ChosenIdx].Add(Xform);

			// Update deterministic hash & per-biome counters
			RunningHash = MixScatterHash(RunningHash, static_cast<uint64>(ChosenIdx));
			RunningHash = MixScatterHash(RunningHash, static_cast<uint64>(FMath::RoundToInt(WorldX * 0.1f)));
			RunningHash = MixScatterHash(RunningHash, static_cast<uint64>(FMath::RoundToInt(WorldY * 0.1f)));

			++Stats.TotalInstances;
			if (Spec.bQuarterQuellOnly)
			{
				++Stats.QuarterQuellToxicInstances;
			}
			else
			{
				switch (Biome)
				{
				case EBiomeArchetype::DensePineForest:
					++Stats.PineForestInstances;
					break;
				case EBiomeArchetype::RiverGorge:
					++Stats.RiverGorgeInstances;
					break;
				case EBiomeArchetype::RockyHighlandRuins:
					++Stats.HighlandRuinsInstances;
					break;
				case EBiomeArchetype::ScorchedBasin:
					++Stats.ScorchedBasinInstances;
					break;
				case EBiomeArchetype::MistyMarsh:
					++Stats.MistyMarshInstances;
					break;
				default:
					break;
				}
			}
		}
	}

	// Batch-upload transforms into each HISM (single cluster tree build per component)
	for (int32 i = 0; i < ScatterHISMs.Num(); ++i)
	{
		if (UHierarchicalInstancedStaticMeshComponent* HISM = ScatterHISMs[i])
		{
			if (!PendingTransforms[i].IsEmpty())
			{
				HISM->AddInstances(PendingTransforms[i], /*bShouldReturnIndices=*/false, /*bWorldSpace=*/true);
			}
		}
	}

	Stats.ScatterHash = FString::Printf(TEXT("%016llx"), RunningHash);
	Stats.GenerationTimeMs = static_cast<float>((FPlatformTime::Seconds() - StartSec) * 1000.0);
	bIsGenerated = true;

	UE_LOG(LogCornucopia, Log,
	       TEXT("AArenaBiomeScatterActor READY | Seed=%d Mode=%s | HISMs=%d (Budget<=%d) | Total=%d "
	            "(Pine=%d Gorge=%d Ruins=%d Scorched=%d Marsh=%d QuellToxic=%d) | Hash=%s | Time=%.2f ms"),
	       MatchSeed, Mode == EMatchMode::QuarterQuell48 ? TEXT("QuarterQuell48") : TEXT("Standard24"),
	       Stats.TotalHISMComponents, MaxHISMDrawCallBudget, Stats.TotalInstances, Stats.PineForestInstances,
	       Stats.RiverGorgeInstances, Stats.HighlandRuinsInstances, Stats.ScorchedBasinInstances,
	       Stats.MistyMarshInstances, Stats.QuarterQuellToxicInstances, *Stats.ScatterHash, Stats.GenerationTimeMs);

	return true;
}

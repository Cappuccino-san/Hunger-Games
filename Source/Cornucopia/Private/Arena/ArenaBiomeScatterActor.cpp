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
#include "ProfilingDebugging/CpuProfilerTrace.h"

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

	// 1. Dense Pine Forest (max 3 variants): Dense overlapping pine canopy, fallen logs, thick fern/brush understory
	Add(TEXT("Pine_Tree"), EBiomeArchetype::DensePineForest, EBiomePropCullTier::CanopyOrRuin,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_PineTree.SM_Biome_PineTree"), TEXT("/Engine/BasicShapes/Cone.Cone"),
	    FLinearColor(0.08f, 0.24f, 0.11f, 1.0f), FVector(1.0f, 1.0f, 1.0f), 1.10f, 2.20f, 22.0f, 0.72f, true);
	Add(TEXT("Pine_FallenLog"), EBiomeArchetype::DensePineForest, EBiomePropCullTier::MediumProp,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_FallenLog.SM_Biome_FallenLog"),
	    TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), FLinearColor(0.24f, 0.16f, 0.10f, 1.0f), FVector(1.0f), 0.95f,
	    1.55f, 10.0f, 0.36f, true);
	Add(TEXT("Pine_FernCluster"), EBiomeArchetype::DensePineForest, EBiomePropCullTier::GroundCover,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_FernCluster.SM_Biome_FernCluster"),
	    TEXT("/Engine/BasicShapes/Sphere.Sphere"), FLinearColor(0.14f, 0.34f, 0.12f, 1.0f), FVector(1.0f), 1.05f, 1.90f,
	    6.0f, 0.68f, false);

	// 2. River Gorge / Alpine Slopes (max 3 variants): Jagged cliff rocks, smooth scree/river boulders, dense reeds
	Add(TEXT("River_CliffRock"), EBiomeArchetype::RiverGorge, EBiomePropCullTier::CanopyOrRuin,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_CliffRock.SM_Biome_CliffRock"),
	    TEXT("/Engine/BasicShapes/Cube.Cube"), FLinearColor(0.32f, 0.34f, 0.36f, 1.0f), FVector(1.0f), 1.10f, 2.15f,
	    26.0f, 0.56f, true);
	Add(TEXT("River_Boulder"), EBiomeArchetype::RiverGorge, EBiomePropCullTier::MediumProp,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_RiverBoulder.SM_Biome_RiverBoulder"),
	    TEXT("/Engine/BasicShapes/Sphere.Sphere"), FLinearColor(0.38f, 0.40f, 0.41f, 1.0f), FVector(1.0f), 0.90f, 1.65f,
	    16.0f, 0.48f, true);
	Add(TEXT("River_BankReeds"), EBiomeArchetype::RiverGorge, EBiomePropCullTier::GroundCover,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_BankReeds.SM_Biome_BankReeds"),
	    TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), FLinearColor(0.26f, 0.38f, 0.18f, 1.0f), FVector(1.0f), 1.05f,
	    1.85f, 6.0f, 0.66f, false, /*bShallowWater=*/true);

	// 3. Rocky Highland Ruins (max 3 variants): Dense weathered monoliths, crumbling walls, rubble/scree mounds
	Add(TEXT("Ruins_Monolith"), EBiomeArchetype::RockyHighlandRuins, EBiomePropCullTier::CanopyOrRuin,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_StoneMonolith.SM_Biome_StoneMonolith"),
	    TEXT("/Engine/BasicShapes/Cube.Cube"), FLinearColor(0.56f, 0.54f, 0.50f, 1.0f), FVector(1.0f), 1.10f, 2.20f,
	    24.0f, 0.54f, true);
	Add(TEXT("Ruins_WallFragment"), EBiomeArchetype::RockyHighlandRuins, EBiomePropCullTier::MediumProp,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_RuinedWall.SM_Biome_RuinedWall"),
	    TEXT("/Engine/BasicShapes/Cube.Cube"), FLinearColor(0.50f, 0.48f, 0.44f, 1.0f), FVector(1.0f), 1.00f, 1.75f,
	    18.0f, 0.48f, true);
	Add(TEXT("Ruins_ScreeRock"), EBiomeArchetype::RockyHighlandRuins, EBiomePropCullTier::GroundCover,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_ScreeRock.SM_Biome_ScreeRock"),
	    TEXT("/Engine/BasicShapes/Sphere.Sphere"), FLinearColor(0.46f, 0.45f, 0.43f, 1.0f), FVector(1.0f), 1.00f, 1.85f,
	    8.0f, 0.68f, false);

	// 4. Scorched Basin / Badlands (max 3 variants): Charred gnarled trees, craggy spires, dry ash/scrub mounds
	Add(TEXT("Scorched_CharredTrunk"), EBiomeArchetype::ScorchedBasin, EBiomePropCullTier::CanopyOrRuin,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_CharredTrunk.SM_Biome_CharredTrunk"),
	    TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), FLinearColor(0.09f, 0.08f, 0.08f, 1.0f), FVector(1.0f), 1.10f,
	    2.15f, 20.0f, 0.52f, true);
	Add(TEXT("Scorched_VolcanicOutcrop"), EBiomeArchetype::ScorchedBasin, EBiomePropCullTier::CanopyOrRuin,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_VolcanicOutcrop.SM_Biome_VolcanicOutcrop"),
	    TEXT("/Engine/BasicShapes/Cone.Cone"), FLinearColor(0.14f, 0.12f, 0.11f, 1.0f), FVector(1.0f), 1.10f, 2.20f,
	    26.0f, 0.58f, true);
	Add(TEXT("Scorched_AshBoulder"), EBiomeArchetype::ScorchedBasin, EBiomePropCullTier::GroundCover,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_AshBoulder.SM_Biome_AshBoulder"),
	    TEXT("/Engine/BasicShapes/Sphere.Sphere"), FLinearColor(0.18f, 0.17f, 0.16f, 1.0f), FVector(1.0f), 0.95f, 1.80f,
	    10.0f, 0.64f, false);

	// 5. Misty Marsh (max 3 variants): Thick twisted cypress canopies, mossy boulders, dense cattail reed thickets
	Add(TEXT("Marsh_Cypress"), EBiomeArchetype::MistyMarsh, EBiomePropCullTier::CanopyOrRuin,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_MarshCypress.SM_Biome_MarshCypress"),
	    TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), FLinearColor(0.18f, 0.22f, 0.16f, 1.0f), FVector(1.0f), 1.10f,
	    2.20f, 22.0f, 0.64f, true, /*bShallowWater=*/true);
	Add(TEXT("Marsh_MossyBoulder"), EBiomeArchetype::MistyMarsh, EBiomePropCullTier::MediumProp,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_MossyBoulder.SM_Biome_MossyBoulder"),
	    TEXT("/Engine/BasicShapes/Sphere.Sphere"), FLinearColor(0.20f, 0.28f, 0.18f, 1.0f), FVector(1.0f), 0.95f, 1.65f,
	    14.0f, 0.44f, true, /*bShallowWater=*/true);
	Add(TEXT("Marsh_CattailTuft"), EBiomeArchetype::MistyMarsh, EBiomePropCullTier::GroundCover,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_CattailTuft.SM_Biome_CattailTuft"),
	    TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), FLinearColor(0.24f, 0.34f, 0.16f, 1.0f), FVector(1.0f), 1.05f,
	    1.90f, 6.0f, 0.72f, false, /*bShallowWater=*/true);

	// 6. Quarter Quell 48 Toxic Flora (bioluminescent thorn pods in marsh/scorched/gorge pockets)
	Add(TEXT("Quell_ToxicFlora"), EBiomeArchetype::MistyMarsh, EBiomePropCullTier::GroundCover,
	    TEXT("/Game/Cornucopia/Environment/SM_Biome_ToxicFlora.SM_Biome_ToxicFlora"),
	    TEXT("/Engine/BasicShapes/Sphere.Sphere"), FLinearColor(0.68f, 0.92f, 0.18f, 1.0f), FVector(1.0f), 0.95f, 1.65f,
	    6.0f, 0.30f, false, /*bShallowWater=*/true, /*bQuellOnly=*/true);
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

	// Enforce strict HISM distance culling per foliage/prop tier and strip unnecessary DF/contact shadow overhead
	HISM->SetGenerateOverlapEvents(false);
	HISM->bAffectDistanceFieldLighting = false;
	HISM->bCastFarShadow = false;
	HISM->bCastContactShadow = false;
	HISM->PrimaryComponentTick.bCanEverTick = false;
	HISM->PrimaryComponentTick.bStartWithTickEnabled = false;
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

	// Small ground cover: NoCollision & non-nav; large trunks/boulders/ruins: simple blocking collision.
	// Keep bCanEverAffectNavigation=false on dense HISM scatter so dynamic NavInvoker tile streaming stays
	// deterministic and hitch-free at 60 FPS (MinBlockerSpacingCm >= 3.2 m guarantees clean capsule/crowd clearance).
	if (Spec.bBlocksCollision)
	{
		HISM->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		HISM->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		HISM->SetCollisionObjectType(ECC_WorldStatic);
		HISM->SetCollisionResponseToAllChannels(ECR_Block);
		HISM->SetCanEverAffectNavigation(false);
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
	TRACE_CPUPROFILER_EVENT_SCOPE(Cornucopia_BiomeScatter_Generate);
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
	TArray<int32> BlockerVariantsByBiome[5];
	TArray<int32> GroundCoverVariantsByBiome[5];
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
				if (Spec.bBlocksCollision)
				{
					BlockerVariantsByBiome[BIdx].Add(i);
				}
				else
				{
					GroundCoverVariantsByBiome[BIdx].Add(i);
				}
			}
		}
	}

	// Precompute strict exclusion radii (ClearingRadius + 5 m, Podium >= 6.5 m)
	const float ClearingExclCm = ArenaGen->GetClearingRadiusCm() + ClearingExclusionBufferCm;
	const float ClearingExclSq = ClearingExclCm * ClearingExclCm;
	const float PodiumExclSq = PodiumExclusionRadiusCm * PodiumExclusionRadiusCm;
	const float ArenaLimitCm = UArenaGeneratorSubsystem::ArenaHalfExtentCm - 1000.0f;
	const float MinBlockerSpacingSq = MinBlockerSpacingCm * MinBlockerSpacingCm;

	FRandomStream ScatterRng(DeriveBiomeScatterSeed(MatchSeed));
	const float GroveNoiseOffsetX = ScatterRng.FRandRange(-1000.0f, 1000.0f);
	const float GroveNoiseOffsetY = ScatterRng.FRandRange(-1000.0f, 1000.0f);

	// Spatial hash for strict >= 3.2 m minimum spacing between ALL blocking props (AI anti-wedge)
	TMap<FIntPoint, TArray<FVector2D>> BlockerSpatialHash;
	BlockerSpatialHash.Reserve(8192);
	auto IsPointClearOfBlockers = [&BlockerSpatialHash, MinBlockerSpacingSq](float X, float Y) -> bool
	{
		const int32 CX = FMath::FloorToInt(X / MinBlockerSpacingCm);
		const int32 CY = FMath::FloorToInt(Y / MinBlockerSpacingCm);
		for (int32 dx = -1; dx <= 1; ++dx)
		{
			for (int32 dy = -1; dy <= 1; ++dy)
			{
				if (const TArray<FVector2D>* Bucket = BlockerSpatialHash.Find(FIntPoint(CX + dx, CY + dy)))
				{
					for (const FVector2D& Pt : *Bucket)
					{
						const float DX = X - static_cast<float>(Pt.X);
						const float DY = Y - static_cast<float>(Pt.Y);
						if ((DX * DX + DY * DY) < MinBlockerSpacingSq)
						{
							return false;
						}
					}
				}
			}
		}
		return true;
	};
	auto RegisterBlockerPoint = [&BlockerSpatialHash](float X, float Y)
	{
		const int32 CX = FMath::FloorToInt(X / MinBlockerSpacingCm);
		const int32 CY = FMath::FloorToInt(Y / MinBlockerSpacingCm);
		BlockerSpatialHash.FindOrAdd(FIntPoint(CX, CY)).Add(FVector2D(X, Y));
	};

	auto PassesSpatialExclusions = [ArenaGen, ClearingExclSq, PodiumExclSq, ArenaLimitCm,
	                                &PodiumLocations](float X, float Y) -> bool
	{
		if (FMath::Abs(X) > ArenaLimitCm || FMath::Abs(Y) > ArenaLimitCm)
		{
			return false;
		}
		if ((X * X + Y * Y) < ClearingExclSq)
		{
			return false;
		}
		for (const FVector& PodiumLoc : PodiumLocations)
		{
			const float DX = X - static_cast<float>(PodiumLoc.X);
			const float DY = Y - static_cast<float>(PodiumLoc.Y);
			if ((DX * DX + DY * DY) < PodiumExclSq)
			{
				return false;
			}
		}
		if (ArenaGen->IsPointNearRadialTrail(X, Y, MaxTrailExclusionMarginCm))
		{
			return false;
		}
		return true;
	};

	// Dense 6.4 m primary jittered grid across [-502 m, +502 m] (~24,336 cells -> 11,000-16,500+ rich instances)
	constexpr float CellSizeCm = 640.0f;
	const int32 GridSteps = FMath::FloorToInt((ArenaLimitCm * 2.0f) / CellSizeCm);

	TArray<TArray<FTransform>> PendingTransforms;
	PendingTransforms.SetNum(Catalog.Num());
	for (TArray<FTransform>& Bucket : PendingTransforms)
	{
		Bucket.Reserve(1600);
	}

	FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(CornucopiaBiomeScatterSnap), /*bTraceComplex=*/false);
	TraceParams.AddIgnoredActor(this);

	uint64 RunningHash = 0xCBF29CE484222325ULL;
	RunningHash = MixScatterHash(RunningHash, static_cast<uint64>(static_cast<uint32>(MatchSeed)));
	RunningHash = MixScatterHash(RunningHash, static_cast<uint64>(static_cast<uint8>(Mode)));

	auto EmitInstance = [&](int32 ChosenIdx, EBiomeArchetype Biome, float X, float Y, bool bLineTraceSnap)
	{
		const FPropVariantSpec& Spec = Catalog[ChosenIdx];
		float GroundZ = ArenaGen->SampleHeightAtWorldXY(X, Y);
		if (bLineTraceSnap)
		{
			FHitResult Hit;
			if (World->LineTraceSingleByChannel(Hit, FVector(X, Y, GroundZ + 450.0f), FVector(X, Y, GroundZ - 450.0f),
			                                    ECC_WorldStatic, TraceParams) &&
			    !Hit.bStartPenetrating)
			{
				GroundZ = static_cast<float>(Hit.ImpactPoint.Z);
			}
		}

		const float YawDeg = ScatterRng.FRandRange(0.0f, 360.0f);
		const float PitchTilt = (Spec.CullTier == EBiomePropCullTier::CanopyOrRuin)
		                            ? ScatterRng.FRandRange(-3.5f, 3.5f)
		                            : ScatterRng.FRandRange(-8.5f, 8.5f);
		const float RollTilt = (Spec.CullTier == EBiomePropCullTier::CanopyOrRuin) ? ScatterRng.FRandRange(-3.5f, 3.5f)
		                                                                           : ScatterRng.FRandRange(-8.5f, 8.5f);
		const float UniformScale = ScatterRng.FRandRange(Spec.MinScaleJitter, Spec.MaxScaleJitter);
		const FVector FinalScale = Spec.BaseScale * UniformScale;
		const FVector FinalLoc(X, Y, GroundZ - Spec.EmbedDepthCm);
		PendingTransforms[ChosenIdx].Emplace(FRotator(PitchTilt, YawDeg, RollTilt), FinalLoc, FinalScale);

		RunningHash = MixScatterHash(RunningHash, static_cast<uint64>(ChosenIdx));
		RunningHash = MixScatterHash(RunningHash, static_cast<uint64>(FMath::RoundToInt(X * 0.1f)));
		RunningHash = MixScatterHash(RunningHash, static_cast<uint64>(FMath::RoundToInt(Y * 0.1f)));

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
	};

	for (int32 gx = 0; gx < GridSteps; ++gx)
	{
		for (int32 gy = 0; gy < GridSteps; ++gy)
		{
			const float BaseX = -ArenaLimitCm + (static_cast<float>(gx) + 0.5f) * CellSizeCm;
			const float BaseY = -ArenaLimitCm + (static_cast<float>(gy) + 0.5f) * CellSizeCm;
			const float WorldX = BaseX + ScatterRng.FRandRange(-CellSizeCm * 0.44f, CellSizeCm * 0.44f);
			const float WorldY = BaseY + ScatterRng.FRandRange(-CellSizeCm * 0.44f, CellSizeCm * 0.44f);

			if (!PassesSpatialExclusions(WorldX, WorldY))
			{
				continue;
			}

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

			// Coherent 2D grove/formation noise so every biome forms rich dense pockets & sightline breaks
			const float GroveNoise = FMath::PerlinNoise2D(
			    FVector2D(WorldX * 0.00032f + GroveNoiseOffsetX, WorldY * 0.00032f + GroveNoiseOffsetY));
			const float GroveDensity = FMath::Clamp(0.75f + 0.50f * GroveNoise, 0.30f, 1.25f);

			// Pass A: Canopy / Landmark / Medium Blocker (strict >= 3.2 m spacing, slope <= 38 deg)
			bool bPlacedBlocker = false;
			const TArray<int32>& BlockerList = BlockerVariantsByBiome[BIdx];
			if (!BlockerList.IsEmpty() && SlopeDeg <= MaxCanopySlopeDeg && IsPointClearOfBlockers(WorldX, WorldY))
			{
				// Weight primary canopy/landmark variant (~72%) over secondary medium variant (~28%)
				const int32 PickSlot = (BlockerList.Num() >= 2 && ScatterRng.FRand() < 0.72f)
				                           ? 0
				                           : ScatterRng.RandRange(0, BlockerList.Num() - 1);
				const int32 CandidateIdx = BlockerList[PickSlot];
				const FPropVariantSpec& Spec = Catalog[CandidateIdx];

				if (IsValid(ScatterHISMs[CandidateIdx]) && (Spec.bAllowShallowWater || WaterDepthCm <= 2.0f) &&
				    ScatterRng.FRand() <= (Spec.SpawnChance * GroveDensity))
				{
					RegisterBlockerPoint(WorldX, WorldY);
					EmitInstance(CandidateIdx, Biome, WorldX, WorldY, /*bLineTraceSnap=*/true);
					bPlacedBlocker = true;
				}
			}

			// Pass B: Dense Understory / Ground Cover (NoCollision, 1-2 clustered tufts per valid cell)
			const TArray<int32>& GroundList = GroundCoverVariantsByBiome[BIdx];
			const int32 UnderstoryRolls = bPlacedBlocker ? 2 : 1;
			for (int32 r = 0; r < UnderstoryRolls; ++r)
			{
				int32 ChosenGC = INDEX_NONE;
				if (QuellToxicIndex != INDEX_NONE &&
				    (Biome == EBiomeArchetype::MistyMarsh || Biome == EBiomeArchetype::ScorchedBasin ||
				     Biome == EBiomeArchetype::RiverGorge) &&
				    ScatterRng.FRand() < 0.12f)
				{
					ChosenGC = QuellToxicIndex;
				}
				else if (!GroundList.IsEmpty())
				{
					const int32 CandGC = GroundList[ScatterRng.RandRange(0, GroundList.Num() - 1)];
					const float ChanceBoost = bPlacedBlocker ? 0.92f : 0.42f;
					if (ScatterRng.FRand() <= (Catalog[CandGC].SpawnChance * GroveDensity * ChanceBoost))
					{
						ChosenGC = CandGC;
					}
				}

				if (!Catalog.IsValidIndex(ChosenGC) || !IsValid(ScatterHISMs[ChosenGC]))
				{
					continue;
				}

				const float Angle = ScatterRng.FRandRange(0.0f, UE_TWO_PI);
				const float OffsetDist =
				    bPlacedBlocker ? ScatterRng.FRandRange(130.0f, 340.0f) : ScatterRng.FRandRange(0.0f, 220.0f);
				const float GCX = WorldX + FMath::Cos(Angle) * OffsetDist;
				const float GCY = WorldY + FMath::Sin(Angle) * OffsetDist;
				if (!PassesSpatialExclusions(GCX, GCY))
				{
					continue;
				}

				const float GCSlope = ArenaGen->SampleSlopeDegreesAtWorldXY(GCX, GCY);
				const float GCWater = ArenaGen->SampleWaterDepthAtWorldXY(GCX, GCY);
				const FPropVariantSpec& GCSpec = Catalog[ChosenGC];
				if (GCSlope > MaxScatterSlopeDeg || GCWater > 35.0f || (!GCSpec.bAllowShallowWater && GCWater > 2.0f))
				{
					continue;
				}

				EmitInstance(ChosenGC, Biome, GCX, GCY, /*bLineTraceSnap=*/false);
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

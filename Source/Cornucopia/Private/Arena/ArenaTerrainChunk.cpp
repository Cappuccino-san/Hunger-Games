#include "Arena/ArenaTerrainChunk.h"
#include "Core/CornucopiaModule.h"
#include "Components/DynamicMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/BodySetup.h"

AArenaTerrainChunk::AArenaTerrainChunk()
{
	PrimaryActorTick.bCanEverTick = false;

	DynamicMeshComponent = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("DynamicMeshComponent"));
	SetRootComponent(DynamicMeshComponent);

	// Configure packaged-runtime-safe Chaos complex-as-simple async collision cooking.
	DynamicMeshComponent->SetMobility(EComponentMobility::Static);
	DynamicMeshComponent->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	DynamicMeshComponent->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	DynamicMeshComponent->SetCollisionObjectType(ECC_WorldStatic);
	DynamicMeshComponent->SetCollisionResponseToAllChannels(ECR_Block);
	DynamicMeshComponent->SetCanEverAffectNavigation(true);
	DynamicMeshComponent->SetComplexAsSimpleCollisionEnabled(true, /*bImmediateUpdate=*/false);
	DynamicMeshComponent->CollisionType = ECollisionTraceFlag::CTF_UseComplexAsSimple;
	DynamicMeshComponent->bUseAsyncCooking = true;
	DynamicMeshComponent->bEnableComplexCollision = true;
	DynamicMeshComponent->bDeferCollisionUpdates = true;
	DynamicMeshComponent->SetGenerateOverlapEvents(false);
	DynamicMeshComponent->bReceivesDecals = true;
	DynamicMeshComponent->SetCastShadow(true);
	DynamicMeshComponent->bCastFarShadow = false;
	DynamicMeshComponent->bCastContactShadow = false;
	DynamicMeshComponent->PrimaryComponentTick.bCanEverTick = false;
	DynamicMeshComponent->PrimaryComponentTick.bStartWithTickEnabled = false;
}

void AArenaTerrainChunk::InitializeChunkMesh(const FIntPoint& InChunkCoord, UE::Geometry::FDynamicMesh3&& InMesh,
                                             UMaterialInterface* InTerrainMaterial)
{
	ChunkCoord = InChunkCoord;
	bCollisionCookRequested = true;
	bCollisionCooked = false;

	if (!DynamicMeshComponent)
	{
		UE_LOG(LogCornucopia, Error, TEXT("AArenaTerrainChunk (%d,%d) missing DynamicMeshComponent!"), ChunkCoord.X,
		       ChunkCoord.Y);
		return;
	}

	PreviousBodySetup = DynamicMeshComponent->GetBodySetup();

	DynamicMeshComponent->SetMesh(MoveTemp(InMesh));

	if (InTerrainMaterial)
	{
		DynamicMeshComponent->SetMaterial(0, InTerrainMaterial);
	}

	// Re-assert async complex-as-simple Chaos collision settings (ECC_WorldStatic, BlockAll, QueryAndPhysics)
	// and kick off async cook explicitly.
	DynamicMeshComponent->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	DynamicMeshComponent->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	DynamicMeshComponent->SetCollisionObjectType(ECC_WorldStatic);
	DynamicMeshComponent->SetCollisionResponseToAllChannels(ECR_Block);
	DynamicMeshComponent->SetComplexAsSimpleCollisionEnabled(true, /*bImmediateUpdate=*/false);
	DynamicMeshComponent->CollisionType = ECollisionTraceFlag::CTF_UseComplexAsSimple;
	DynamicMeshComponent->bUseAsyncCooking = true;
	DynamicMeshComponent->bEnableComplexCollision = true;
	DynamicMeshComponent->UpdateCollision(/*bOnlyIfPending=*/false);

	// Check if collision finished synchronously (e.g., if async cooking is disabled by platform/CVar).
	PollCollisionCookCompletion();
}

bool AArenaTerrainChunk::IsCollisionCooked() const
{
	if (bCollisionCooked)
	{
		return true;
	}

	if (!bCollisionCookRequested || !DynamicMeshComponent)
	{
		return false;
	}

	const UBodySetup* CurrentBodySetup = DynamicMeshComponent->GetBodySetup();
	if (!CurrentBodySetup || !CurrentBodySetup->bCreatedPhysicsMeshes ||
	    CurrentBodySetup->bFailedToCreatePhysicsMeshes || CurrentBodySetup->TriMeshGeometries.IsEmpty())
	{
		return false;
	}

	// When async cooking is active, UDynamicMeshComponent constructs a new UBodySetup
	// and swaps it into MeshBodySetup inside FinishPhysicsAsyncCook().
	if (DynamicMeshComponent->bUseAsyncCooking && PreviousBodySetup.IsValid() &&
	    CurrentBodySetup == PreviousBodySetup.Get())
	{
		return false;
	}

	return DynamicMeshComponent->IsPhysicsStateCreated() &&
	       DynamicMeshComponent->GetCollisionEnabled() == ECollisionEnabled::QueryAndPhysics;
}

bool AArenaTerrainChunk::PollCollisionCookCompletion()
{
	if (bCollisionCooked)
	{
		return false;
	}

	if (IsCollisionCooked())
	{
		bCollisionCooked = true;
		PreviousBodySetup.Reset();
		return true;
	}

	return false;
}

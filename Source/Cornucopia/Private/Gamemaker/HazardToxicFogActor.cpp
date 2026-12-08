#include "Gamemaker/HazardToxicFogActor.h"
#include "DrawDebugHelpers.h"
#include "Arena/ArenaGeneratorSubsystem.h"
#include "Character/TributeCharacter.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaModule.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

AHazardToxicFogActor::AHazardToxicFogActor()
{
	PrimaryActorTick.bCanEverTick = true;

	RootScene = CreateDefaultSubobject<USceneComponent>(TEXT("RootScene"));
	SetRootComponent(RootScene);

	FogCanopyMesh = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("FogCanopyMesh"));
	FogCanopyMesh->SetupAttachment(RootScene);
	FogCanopyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FogCanopyMesh->SetCanEverAffectNavigation(false);
	FogCanopyMesh->SetCastShadow(false);
	FogCanopyMesh->SetGenerateOverlapEvents(false);
}

void AHazardToxicFogActor::InitializeFogBank(float InDurationSeconds, float InMaxRadiusMeters, float InDamagePerSecond,
                                             const FVector& InCreepDirection2D)
{
	DurationSeconds = FMath::Max(1.0f, InDurationSeconds) + TelegraphDurationSeconds;
	MaxRadiusMeters = FMath::Max(8.0f, InMaxRadiusMeters);
	CurrentRadiusMeters = MaxRadiusMeters * InitialRadiusFraction;
	DamagePerSecond = FMath::Max(0.0f, InDamagePerSecond);
	CreepDirection2D = InCreepDirection2D.GetSafeNormal2D();
	if (CreepDirection2D.IsNearlyZero())
	{
		CreepDirection2D = FVector::RightVector;
	}
	ElapsedSeconds = 0.0f;
	PulseAccumulator = 0.0f;
	bInitialized = true;

	BuildProceduralFogMesh();
	if (FogCanopyMesh)
	{
		FogCanopyMesh->SetRelativeScale3D(FVector(CurrentRadiusMeters, CurrentRadiusMeters, 0.22f));
	}

	UE_LOG(LogCornucopia, Log,
	       TEXT("AHazardToxicFogActor telegraphing at %s (%.1f s warning) | StartR=%.1f m -> MaxR=%.1f m | DPS=%.1f"),
	       *GetActorLocation().ToCompactString(), TelegraphDurationSeconds, CurrentRadiusMeters, MaxRadiusMeters,
	       DamagePerSecond);
}

void AHazardToxicFogActor::BuildProceduralFogMesh()
{
	if (!FogCanopyMesh)
	{
		return;
	}

	// Layered translucent glowing acid-green fog domes/banks hugging the terrain (unit-radius 100 cm scaled by
	// CurrentRadiusMeters, 15 m tall dome so it reads clearly at distance over rolling terrain).
	UE::Geometry::FDynamicMesh3 FogMesh;
	FogMesh.EnableAttributes();
	FogMesh.Attributes()->EnablePrimaryColors();
	FogMesh.Attributes()->EnableMaterialID();

	UE::Geometry::FDynamicMeshNormalOverlay* Normals = FogMesh.Attributes()->PrimaryNormals();
	UE::Geometry::FDynamicMeshUVOverlay* UVs = FogMesh.Attributes()->PrimaryUV();
	UE::Geometry::FDynamicMeshColorOverlay* Colors = FogMesh.Attributes()->PrimaryColors();
	UE::Geometry::FDynamicMeshMaterialAttribute* MatAttr = FogMesh.Attributes()->GetMaterialID();

	auto AppendFogDomeLayer = [&](double LayerRadiusCm, double BotZ, double RimZ, double DomeZ, int32 NumSides,
	                              const FVector4f& Color, int32 MatID)
	{
		const int32 CenterTop = FogMesh.AppendVertex(FVector3d(0.0, 0.0, DomeZ));
		TArray<int32> Bot;
		TArray<int32> Top;
		Bot.Reserve(NumSides);
		Top.Reserve(NumSides);

		for (int32 i = 0; i < NumSides; ++i)
		{
			const double A = (static_cast<double>(i) / static_cast<double>(NumSides)) * UE_DOUBLE_TWO_PI;
			const double X = FMath::Cos(A) * LayerRadiusCm;
			const double Y = FMath::Sin(A) * LayerRadiusCm;
			Bot.Add(FogMesh.AppendVertex(FVector3d(X, Y, BotZ)));
			Top.Add(FogMesh.AppendVertex(FVector3d(X, Y, RimZ)));
		}

		auto EmitTri = [&](int32 A, int32 B, int32 C, const FVector3f& N)
		{
			const int32 Tri = FogMesh.AppendTriangle(A, B, C);
			if (Tri < 0)
			{
				return;
			}
			const int32 N0 = Normals->AppendElement(N);
			const int32 N1 = Normals->AppendElement(N);
			const int32 N2 = Normals->AppendElement(N);
			Normals->SetTriangle(Tri, UE::Geometry::FIndex3i(N0, N1, N2));
			const int32 U0 = UVs->AppendElement(FVector2f(0.0f, 0.0f));
			const int32 U1 = UVs->AppendElement(FVector2f(1.0f, 0.0f));
			const int32 U2 = UVs->AppendElement(FVector2f(0.5f, 1.0f));
			UVs->SetTriangle(Tri, UE::Geometry::FIndex3i(U0, U1, U2));
			const int32 C0 = Colors->AppendElement(Color);
			const int32 C1 = Colors->AppendElement(Color);
			const int32 C2 = Colors->AppendElement(Color);
			Colors->SetTriangle(Tri, UE::Geometry::FIndex3i(C0, C1, C2));
			if (MatAttr)
			{
				MatAttr->SetValue(Tri, MatID);
			}
		};

		for (int32 i = 0; i < NumSides; ++i)
		{
			const int32 Next = (i + 1) % NumSides;
			const double MidA = ((static_cast<double>(i) + 0.5) / static_cast<double>(NumSides)) * UE_DOUBLE_TWO_PI;
			const FVector3f OutN(static_cast<float>(FMath::Cos(MidA)), static_cast<float>(FMath::Sin(MidA)), 0.0f);
			EmitTri(Bot[i], Top[Next], Bot[Next], OutN);
			EmitTri(Bot[i], Top[i], Top[Next], OutN);
			EmitTri(Top[i], CenterTop, Top[Next], FVector3f(0.0f, 0.0f, 1.0f));
		}
	};

	const FVector4f OuterFogColor(0.32f, 0.96f, 0.16f, 1.0f);
	const FVector4f CoreFogColor(0.50f, 1.00f, 0.22f, 1.0f);

	// 1. Tall outer translucent acid-green fog dome (visible across the arena)
	AppendFogDomeLayer(100.0, -500.0, 950.0, 1500.0, 36, OuterFogColor, 0);
	// 2. Ground-hugging wispy skirt bank
	AppendFogDomeLayer(110.0, -500.0, 320.0, 480.0, 28, OuterFogColor, 0);
	// 3. Denser inner glowing acid core dome
	AppendFogDomeLayer(65.0, -500.0, 680.0, 1100.0, 24, CoreFogColor, 1);

	FogCanopyMesh->SetMesh(MoveTemp(FogMesh));

	UMaterialInterface* BaseMat =
	    LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Cornucopia/Materials/M_HazardEmissive.M_HazardEmissive"));
	if (!BaseMat)
	{
		BaseMat = LoadObject<UMaterialInterface>(
		    nullptr, TEXT("/Engine/EngineMaterials/Widget3DPassThrough_Translucent.Widget3DPassThrough_Translucent"));
	}
	if (BaseMat)
	{
		FogMaterial = UMaterialInstanceDynamic::Create(BaseMat, this);
		if (FogMaterial)
		{
			FogMaterial->SetVectorParameterValue(FName(TEXT("TintColor")), FLinearColor(0.30f, 0.96f, 0.14f, 1.0f));
			FogMaterial->SetScalarParameterValue(FName(TEXT("EmissiveStrength")), 3.8f);
			FogMaterial->SetScalarParameterValue(FName(TEXT("Opacity")), 0.40f);
			FogCanopyMesh->SetMaterial(0, FogMaterial);
		}

		FogCoreMaterial = UMaterialInstanceDynamic::Create(BaseMat, this);
		if (FogCoreMaterial)
		{
			FogCoreMaterial->SetVectorParameterValue(FName(TEXT("TintColor")), FLinearColor(0.48f, 1.00f, 0.20f, 1.0f));
			FogCoreMaterial->SetScalarParameterValue(FName(TEXT("EmissiveStrength")), 5.4f);
			FogCoreMaterial->SetScalarParameterValue(FName(TEXT("Opacity")), 0.52f);
			FogCanopyMesh->SetMaterial(1, FogCoreMaterial);
		}
	}
}

void AHazardToxicFogActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearAllOverlaps();
	Super::EndPlay(EndPlayReason);
}

void AHazardToxicFogActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bInitialized || DeltaSeconds <= 0.0f)
	{
		return;
	}

	ElapsedSeconds += DeltaSeconds;
	if (ElapsedSeconds >= DurationSeconds)
	{
		ClearAllOverlaps();
		Destroy();
		return;
	}

	// Stage 1: 8-second zero-damage preemptive telegraph phase with pulsing ground ring
	if (ElapsedSeconds < TelegraphDurationSeconds)
	{
		CurrentRadiusMeters = MaxRadiusMeters * InitialRadiusFraction;
		const float Pulse = 0.5f + 0.5f * FMath::Sin(ElapsedSeconds * 8.0f);
		if (FogCanopyMesh)
		{
			FogCanopyMesh->SetRelativeScale3D(
			    FVector(CurrentRadiusMeters, CurrentRadiusMeters, 0.18f + 0.12f * Pulse));
		}
#if !UE_BUILD_SHIPPING
		if (const UWorld* World = GetWorld())
		{
			const FVector RingCenter = GetActorLocation() + FVector(0.0f, 0.0f, 35.0f);
			DrawDebugCircle(World, RingCenter, MaxRadiusMeters * 100.0f, 48, FColor(175, 235, 55), false, -1.0f, 0,
			                6.0f + 4.0f * Pulse, FVector(1.0f, 0.0f, 0.0f), FVector(0.0f, 1.0f, 0.0f), false);
			DrawDebugCircle(World, RingCenter, CurrentRadiusMeters * 100.0f, 32, FColor(255, 220, 60), false, -1.0f, 0,
			                4.0f, FVector(1.0f, 0.0f, 0.0f), FVector(0.0f, 1.0f, 0.0f), false);
		}
#endif
		return;
	}

	// Stage 2: Smooth small-to-full expansion (15% -> 100% over 14 s) + creeping advance
	const float ActiveElapsed = ElapsedSeconds - TelegraphDurationSeconds;
	const float ExpandAlpha = FMath::SmoothStep(0.0f, 1.0f, FMath::Clamp(ActiveElapsed / ExpansionDurationSeconds, 0.0f, 1.0f));
	CurrentRadiusMeters = FMath::Lerp(MaxRadiusMeters * InitialRadiusFraction, MaxRadiusMeters, ExpandAlpha);

	FVector NewLoc = GetActorLocation() + CreepDirection2D * (CreepSpeedCmPerSec * DeltaSeconds);
	if (const UWorld* World = GetWorld())
	{
		if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
		{
			if (!ArenaGen->GetTerrainChunks().IsEmpty())
			{
				NewLoc.Z = ArenaGen->SampleHeightAtWorldXY(static_cast<float>(NewLoc.X), static_cast<float>(NewLoc.Y));
			}
		}
	}
	SetActorLocation(NewLoc);

	if (FogCanopyMesh)
	{
		const float HeightScale = FMath::Lerp(0.45f, 1.0f, ExpandAlpha);
		FogCanopyMesh->SetRelativeScale3D(FVector(CurrentRadiusMeters, CurrentRadiusMeters, HeightScale));
	}

	PulseAccumulator += DeltaSeconds;
	if (PulseAccumulator >= DamageTickIntervalSeconds)
	{
		const float PulseDt = PulseAccumulator;
		PulseAccumulator = 0.0f;
		ApplyFogPulse(PulseDt);
	}
}

int32 AHazardToxicFogActor::ApplyFogPulse(float DeltaSeconds)
{
	UWorld* World = GetWorld();
	if (!World || DeltaSeconds <= 0.0f)
	{
		return 0;
	}

	const FVector Center = GetActorLocation();
	const float RadiusSq = GetCurrentRadiusCm() * GetCurrentRadiusCm();
	int32 Affected = 0;

	for (TActorIterator<ATributeCharacter> It(World); It; ++It)
	{
		ATributeCharacter* Tribute = *It;
		if (!IsValid(Tribute) || Tribute->IsTrainingDummy())
		{
			continue;
		}
		UTributeAbilitySystemComponent* ASC = Tribute->GetTributeAbilitySystemComponent();
		if (!ASC)
		{
			continue;
		}
		if (Tribute->IsDead() || Tribute->IsPodiumLocked())
		{
			ASC->SetHazardSourceOverlap(this, false);
			continue;
		}

		const float DistSq = static_cast<float>(FVector::DistSquared2D(Tribute->GetActorLocation(), Center));
		if (DistSq <= RadiusSq)
		{
			ASC->SetHazardSourceOverlap(this, true);
			ASC->ApplyDamageViaGAS(DamagePerSecond * DeltaSeconds, CornucopiaTags::Damage_Hazard_ToxicFog, this, this,
			                       0.0f, 0.0f, ToxicityPerSecond * DeltaSeconds);
			++Affected;
		}
		else
		{
			ASC->SetHazardSourceOverlap(this, false);
		}
	}

	return Affected;
}

void AHazardToxicFogActor::ClearAllOverlaps()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	for (TActorIterator<ATributeCharacter> It(World); It; ++It)
	{
		if (ATributeCharacter* Tribute = *It)
		{
			if (UTributeAbilitySystemComponent* ASC = Tribute->GetTributeAbilitySystemComponent())
			{
				ASC->SetHazardSourceOverlap(this, false);
			}
		}
	}
}

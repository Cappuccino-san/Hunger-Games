#include "Gamemaker/HazardToxicFogActor.h"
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
	DurationSeconds = FMath::Max(1.0f, InDurationSeconds);
	MaxRadiusMeters = FMath::Max(8.0f, InMaxRadiusMeters);
	CurrentRadiusMeters = MaxRadiusMeters * 0.55f;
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
		FogCanopyMesh->SetRelativeScale3D(FVector(CurrentRadiusMeters, CurrentRadiusMeters, 1.0f));
	}

	UE_LOG(LogCornucopia, Log, TEXT("AHazardToxicFogActor spawned at %s | MaxR=%.1f m | DPS=%.1f | Duration=%.1f s"),
	       *GetActorLocation().ToCompactString(), MaxRadiusMeters, DamagePerSecond, DurationSeconds);
}

void AHazardToxicFogActor::BuildProceduralFogMesh()
{
	if (!FogCanopyMesh)
	{
		return;
	}

	// Low-lying unit-radius (100 cm) domed fog bank (height 750 cm = 7.5 m) scaled dynamically by CurrentRadiusMeters
	UE::Geometry::FDynamicMesh3 FogMesh;
	FogMesh.EnableAttributes();
	FogMesh.Attributes()->EnablePrimaryColors();
	FogMesh.Attributes()->EnableMaterialID();

	constexpr int32 NumSides = 36;
	constexpr double UnitR = 100.0;
	constexpr double BotZ = -350.0;
	constexpr double RimZ = 550.0;
	constexpr double DomeZ = 820.0;

	const int32 CenterTop = FogMesh.AppendVertex(FVector3d(0.0, 0.0, DomeZ));
	TArray<int32> Bot;
	TArray<int32> Top;
	Bot.Reserve(NumSides);
	Top.Reserve(NumSides);

	for (int32 i = 0; i < NumSides; ++i)
	{
		const double A = (static_cast<double>(i) / static_cast<double>(NumSides)) * UE_DOUBLE_TWO_PI;
		const double X = FMath::Cos(A) * UnitR;
		const double Y = FMath::Sin(A) * UnitR;
		Bot.Add(FogMesh.AppendVertex(FVector3d(X, Y, BotZ)));
		Top.Add(FogMesh.AppendVertex(FVector3d(X, Y, RimZ)));
	}

	UE::Geometry::FDynamicMeshNormalOverlay* Normals = FogMesh.Attributes()->PrimaryNormals();
	UE::Geometry::FDynamicMeshUVOverlay* UVs = FogMesh.Attributes()->PrimaryUV();
	UE::Geometry::FDynamicMeshColorOverlay* Colors = FogMesh.Attributes()->PrimaryColors();
	UE::Geometry::FDynamicMeshMaterialAttribute* MatAttr = FogMesh.Attributes()->GetMaterialID();
	const FVector4f FogColor(0.42f, 0.84f, 0.20f, 0.30f);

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
		const int32 C0 = Colors->AppendElement(FogColor);
		const int32 C1 = Colors->AppendElement(FogColor);
		const int32 C2 = Colors->AppendElement(FogColor);
		Colors->SetTriangle(Tri, UE::Geometry::FIndex3i(C0, C1, C2));
		if (MatAttr)
		{
			MatAttr->SetValue(Tri, 0);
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

	FogCanopyMesh->SetMesh(MoveTemp(FogMesh));

	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(
	    nullptr, TEXT("/Engine/EngineMaterials/Widget3DPassThrough_Translucent.Widget3DPassThrough_Translucent"));
	if (!BaseMat)
	{
		BaseMat = LoadObject<UMaterialInterface>(
		    nullptr, TEXT("/Engine/EngineMaterials/PhAT_JointLimitMaterial.PhAT_JointLimitMaterial"));
	}
	if (BaseMat)
	{
		FogMaterial = UMaterialInstanceDynamic::Create(BaseMat, this);
		if (FogMaterial)
		{
			const FLinearColor Tint(0.38f, 0.84f, 0.22f, 0.26f);
			FogMaterial->SetVectorParameterValue(FName(TEXT("TintColorAndOpacity")), Tint);
			FogMaterial->SetVectorParameterValue(FName(TEXT("Color")), Tint);
			FogCanopyMesh->SetMaterial(0, FogMaterial);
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

	const float ExpandAlpha = FMath::Clamp(ElapsedSeconds / 12.0f, 0.0f, 1.0f);
	CurrentRadiusMeters = FMath::Lerp(MaxRadiusMeters * 0.55f, MaxRadiusMeters, ExpandAlpha);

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
		FogCanopyMesh->SetRelativeScale3D(FVector(CurrentRadiusMeters, CurrentRadiusMeters, 1.0f));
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

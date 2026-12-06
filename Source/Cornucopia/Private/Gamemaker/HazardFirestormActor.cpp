#include "Gamemaker/HazardFirestormActor.h"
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
#include "Perception/AISense_Hearing.h"

namespace
{
void AppendCylindricalShell(UE::Geometry::FDynamicMesh3& Mesh, double RadiusCm, double BottomZ, double TopZ,
                            int32 NumSides, const FVector4f& Color)
{
	TArray<int32> Bot;
	TArray<int32> Top;
	Bot.Reserve(NumSides);
	Top.Reserve(NumSides);
	for (int32 i = 0; i < NumSides; ++i)
	{
		const double A = (static_cast<double>(i) / static_cast<double>(NumSides)) * UE_DOUBLE_TWO_PI;
		const double X = FMath::Cos(A) * RadiusCm;
		const double Y = FMath::Sin(A) * RadiusCm;
		Bot.Add(Mesh.AppendVertex(FVector3d(X, Y, BottomZ)));
		Top.Add(Mesh.AppendVertex(FVector3d(X, Y, TopZ)));
	}

	UE::Geometry::FDynamicMeshNormalOverlay* Normals = Mesh.Attributes()->PrimaryNormals();
	UE::Geometry::FDynamicMeshUVOverlay* UVs = Mesh.Attributes()->PrimaryUV();
	UE::Geometry::FDynamicMeshColorOverlay* Colors = Mesh.Attributes()->PrimaryColors();
	UE::Geometry::FDynamicMeshMaterialAttribute* MatAttr = Mesh.Attributes()->GetMaterialID();

	for (int32 i = 0; i < NumSides; ++i)
	{
		const int32 Next = (i + 1) % NumSides;
		const double MidA = ((static_cast<double>(i) + 0.5) / static_cast<double>(NumSides)) * UE_DOUBLE_TWO_PI;
		const FVector3f OutN(static_cast<float>(FMath::Cos(MidA)), static_cast<float>(FMath::Sin(MidA)), 0.0f);

		auto Emit = [&](int32 A, int32 B, int32 C)
		{
			const int32 Tri = Mesh.AppendTriangle(A, B, C);
			if (Tri < 0)
			{
				return;
			}
			const int32 N0 = Normals->AppendElement(OutN);
			const int32 N1 = Normals->AppendElement(OutN);
			const int32 N2 = Normals->AppendElement(OutN);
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
				MatAttr->SetValue(Tri, 0);
			}
		};

		Emit(Bot[i], Top[Next], Bot[Next]);
		Emit(Bot[i], Top[i], Top[Next]);
	}
}
} // namespace

AHazardFirestormActor::AHazardFirestormActor()
{
	PrimaryActorTick.bCanEverTick = true;

	RootScene = CreateDefaultSubobject<USceneComponent>(TEXT("RootScene"));
	SetRootComponent(RootScene);

	HazardVolumeMesh = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("HazardVolumeMesh"));
	HazardVolumeMesh->SetupAttachment(RootScene);
	HazardVolumeMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HazardVolumeMesh->SetCanEverAffectNavigation(false);
	HazardVolumeMesh->SetCastShadow(false);
	HazardVolumeMesh->SetGenerateOverlapEvents(false);
}

void AHazardFirestormActor::InitializeHazard(float InDurationSeconds, float InEffectRadiusMeters,
                                             float InDamagePerSecond, const FVector& InDriftDirection2D,
                                             bool bInIsAcidSquall)
{
	DurationSeconds = FMath::Max(1.0f, InDurationSeconds);
	EffectRadiusMeters = FMath::Max(5.0f, InEffectRadiusMeters);
	DamagePerSecond = FMath::Max(0.0f, InDamagePerSecond);
	DriftDirection2D = InDriftDirection2D.GetSafeNormal2D();
	if (DriftDirection2D.IsNearlyZero())
	{
		DriftDirection2D = FVector::ForwardVector;
	}
	bIsAcidSquall = bInIsAcidSquall;
	DriftSpeedCmPerSec = bIsAcidSquall ? 210.0f : 275.0f;
	ElapsedSeconds = 0.0f;
	PulseAccumulator = 0.0f;
	NoiseEmitAccumulator = 0.0f;
	bInitialized = true;

	BuildProceduralVisuals();

	UE_LOG(LogCornucopia, Log, TEXT("%s spawned at %s | Radius=%.1f m | DPS=%.1f | Duration=%.1f s"),
	       bIsAcidSquall ? TEXT("AHazardFirestormActor(AcidSquall)") : TEXT("AHazardFirestormActor(Firestorm)"),
	       *GetActorLocation().ToCompactString(), EffectRadiusMeters, DamagePerSecond, DurationSeconds);
}

void AHazardFirestormActor::BuildProceduralVisuals()
{
	if (!HazardVolumeMesh)
	{
		return;
	}

	UE::Geometry::FDynamicMesh3 DynMesh;
	DynMesh.EnableAttributes();
	DynMesh.Attributes()->EnablePrimaryColors();
	DynMesh.Attributes()->EnableMaterialID();

	const double RadiusCm = static_cast<double>(EffectRadiusMeters) * 100.0;
	const FVector4f Color =
	    bIsAcidSquall ? FVector4f(0.58f, 0.92f, 0.16f, 0.30f) : FVector4f(1.00f, 0.36f, 0.06f, 0.34f);

	// Outer boundary curtain + inner ember/squall ring for strong spatial depth in PIE
	AppendCylindricalShell(DynMesh, RadiusCm, -1200.0, bIsAcidSquall ? 4800.0 : 2800.0, 32, Color);
	AppendCylindricalShell(DynMesh, RadiusCm * 0.55, -800.0, bIsAcidSquall ? 3600.0 : 1800.0, 20, Color);

	HazardVolumeMesh->SetMesh(MoveTemp(DynMesh));

	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(
	    nullptr, TEXT("/Engine/EngineMaterials/Widget3DPassThrough_Translucent.Widget3DPassThrough_Translucent"));
	if (!BaseMat)
	{
		BaseMat = LoadObject<UMaterialInterface>(
		    nullptr, TEXT("/Engine/EngineMaterials/PhAT_JointLimitMaterial.PhAT_JointLimitMaterial"));
	}
	if (BaseMat)
	{
		HazardMaterial = UMaterialInstanceDynamic::Create(BaseMat, this);
		if (HazardMaterial)
		{
			const FLinearColor Tint =
			    bIsAcidSquall ? FLinearColor(0.58f, 0.92f, 0.16f, 0.24f) : FLinearColor(1.00f, 0.34f, 0.05f, 0.28f);
			HazardMaterial->SetVectorParameterValue(FName(TEXT("TintColorAndOpacity")), Tint);
			HazardMaterial->SetVectorParameterValue(FName(TEXT("Color")), Tint);
			HazardVolumeMesh->SetMaterial(0, HazardMaterial);
		}
	}
}

void AHazardFirestormActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearAllOverlaps();
	Super::EndPlay(EndPlayReason);
}

void AHazardFirestormActor::Tick(float DeltaSeconds)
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

	// Drift rolling firestorm/squall smoothly along ground contour
	FVector NewLoc = GetActorLocation() + DriftDirection2D * (DriftSpeedCmPerSec * DeltaSeconds);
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

	// Periodic ambient roaring noise so nearby AI react cleanly
	NoiseEmitAccumulator += DeltaSeconds;
	if (NoiseEmitAccumulator >= 2.0f)
	{
		NoiseEmitAccumulator = 0.0f;
		if (UWorld* World = GetWorld())
		{
			UAISense_Hearing::ReportNoiseEvent(World, NewLoc, 1.0f, this, GetEffectRadiusCm() * 1.4f,
			                                   bIsAcidSquall ? FName(TEXT("GamemakerAcidSquall"))
			                                                 : FName(TEXT("GamemakerFirestorm")));
		}
	}

	PulseAccumulator += DeltaSeconds;
	if (PulseAccumulator >= DamageTickIntervalSeconds)
	{
		const float PulseDt = PulseAccumulator;
		PulseAccumulator = 0.0f;
		ApplyHazardPulse(PulseDt);
	}
}

int32 AHazardFirestormActor::ApplyHazardPulse(float DeltaSeconds)
{
	UWorld* World = GetWorld();
	if (!World || DeltaSeconds <= 0.0f)
	{
		return 0;
	}

	const FVector Center = GetActorLocation();
	const float RadiusSq = GetEffectRadiusCm() * GetEffectRadiusCm();
	const FGameplayTag DamageTag =
	    bIsAcidSquall ? CornucopiaTags::Damage_Hazard_AcidSquall : CornucopiaTags::Damage_Hazard_Firestorm;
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
			if (!bIsAcidSquall)
			{
				ASC->SetThermalModifiers(ASC->GetClothingThermalModC(), 8.0f);
			}
			const float DamageAmt = DamagePerSecond * DeltaSeconds;
			const float ToxAmt = bIsAcidSquall ? (4.0f * DeltaSeconds) : 0.0f;
			ASC->ApplyDamageViaGAS(DamageAmt, DamageTag, this, this, 0.0f, 0.0f, ToxAmt);
			++Affected;
		}
		else
		{
			ASC->SetHazardSourceOverlap(this, false);
			if (!bIsAcidSquall && ASC->GetFireProximityThermalModC() > 0.0f)
			{
				ASC->SetThermalModifiers(ASC->GetClothingThermalModC(), 0.0f);
			}
		}
	}

	++TotalDamagePulsesApplied;
	return Affected;
}

void AHazardFirestormActor::ClearAllOverlaps()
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
				if (!bIsAcidSquall && ASC->GetFireProximityThermalModC() > 0.0f)
				{
					ASC->SetThermalModifiers(ASC->GetClothingThermalModC(), 0.0f);
				}
			}
		}
	}
}

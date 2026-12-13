#include "Gamemaker/HazardFirestormActor.h"
#include "DrawDebugHelpers.h"
#include "Arena/ArenaGeneratorSubsystem.h"
#include "Audio/CornucopiaAudioSubsystem.h"
#include "Character/TributeCharacter.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/PointLightComponent.h"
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
void AppendCylindricalShell(UE::Geometry::FDynamicMesh3& Mesh, double CenterX, double CenterY, double RadiusCm,
                            double BottomZ, double TopZ, int32 NumSides, const FVector4f& Color, int32 MatID)
{
	TArray<int32> Bot;
	TArray<int32> Top;
	Bot.Reserve(NumSides);
	Top.Reserve(NumSides);
	for (int32 i = 0; i < NumSides; ++i)
	{
		const double A = (static_cast<double>(i) / static_cast<double>(NumSides)) * UE_DOUBLE_TWO_PI;
		const double X = CenterX + FMath::Cos(A) * RadiusCm;
		const double Y = CenterY + FMath::Sin(A) * RadiusCm;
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
				MatAttr->SetValue(Tri, MatID);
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
	HazardVolumeMesh->bAffectDistanceFieldLighting = false;
	HazardVolumeMesh->PrimaryComponentTick.bCanEverTick = false;
	HazardVolumeMesh->PrimaryComponentTick.bStartWithTickEnabled = false;

	HazardPointLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("HazardPointLight"));
	HazardPointLight->SetupAttachment(RootScene);
	HazardPointLight->SetRelativeLocation(FVector(0.0f, 0.0f, 1400.0f));
	HazardPointLight->SetCastShadows(false);
	HazardPointLight->SetIntensityUnits(ELightUnits::Candelas);
	HazardPointLight->SetIntensity(85000.0f);
	HazardPointLight->SetAttenuationRadius(12000.0f);
	HazardPointLight->SetLightColor(FLinearColor(1.0f, 0.38f, 0.06f));
}

void AHazardFirestormActor::InitializeHazard(float InDurationSeconds, float InEffectRadiusMeters,
                                             float InDamagePerSecond, const FVector& InDriftDirection2D,
                                             bool bInIsAcidSquall)
{
	DurationSeconds = FMath::Max(1.0f, InDurationSeconds) + TelegraphDurationSeconds;
	EffectRadiusMeters = FMath::Max(5.0f, InEffectRadiusMeters);
	CurrentRadiusMeters = EffectRadiusMeters * InitialRadiusFraction;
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
	if (HazardVolumeMesh)
	{
		HazardVolumeMesh->SetRelativeScale3D(FVector(InitialRadiusFraction, InitialRadiusFraction, 0.14f));
	}

	UE_LOG(LogCornucopia, Log, TEXT("%s telegraphing at %s (%.1f s warning) | StartR=%.1f m -> MaxR=%.1f m | DPS=%.1f"),
	       bIsAcidSquall ? TEXT("AHazardFirestormActor(AcidSquall)") : TEXT("AHazardFirestormActor(Firestorm)"),
	       *GetActorLocation().ToCompactString(), TelegraphDurationSeconds, CurrentRadiusMeters, EffectRadiusMeters,
	       DamagePerSecond);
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
	const FVector4f WallColor =
	    bIsAcidSquall ? FVector4f(0.45f, 1.00f, 0.14f, 1.0f) : FVector4f(1.00f, 0.28f, 0.04f, 1.0f);
	const FVector4f CoreColor =
	    bIsAcidSquall ? FVector4f(0.70f, 1.00f, 0.26f, 1.0f) : FVector4f(1.00f, 0.64f, 0.08f, 1.0f);

	// Outer flame/squall boundary curtain + inner concentric core ring (MatID 0)
	AppendCylindricalShell(DynMesh, 0.0, 0.0, RadiusCm, -1200.0, bIsAcidSquall ? 6400.0 : 5200.0, 36, WallColor, 0);
	AppendCylindricalShell(DynMesh, 0.0, 0.0, RadiusCm * 0.62, -1000.0, bIsAcidSquall ? 5000.0 : 3800.0, 24, WallColor,
	                       0);

	// Procedural rising fire/ember columns (MatID 1) distributed inside the inferno so it reads from across the arena
	constexpr int32 NumColumns = 7;
	for (int32 c = 0; c < NumColumns; ++c)
	{
		const double Angle = (static_cast<double>(c) / static_cast<double>(NumColumns)) * UE_DOUBLE_TWO_PI + 0.35;
		const double RingDist = (c == 0) ? 0.0 : RadiusCm * (0.28 + 0.12 * static_cast<double>(c % 3));
		const double ColRadius = FMath::Max(160.0, RadiusCm * ((c == 0) ? 0.16 : 0.085));
		const double ColHeight = (bIsAcidSquall ? 7600.0 : 6800.0) + static_cast<double>((c * 900) % 2400);
		AppendCylindricalShell(DynMesh, FMath::Cos(Angle) * RingDist, FMath::Sin(Angle) * RingDist, ColRadius, -900.0,
		                       ColHeight, 12, CoreColor, 1);
	}

	HazardVolumeMesh->SetMesh(MoveTemp(DynMesh));

	if (HazardPointLight)
	{
		HazardPointLight->SetLightColor(bIsAcidSquall ? FLinearColor(0.45f, 1.0f, 0.16f)
		                                              : FLinearColor(1.0f, 0.38f, 0.06f));
		HazardPointLight->SetAttenuationRadius(FMath::Max(8000.0f, EffectRadiusMeters * 165.0f));
		HazardPointLight->SetIntensity(bIsAcidSquall ? 65000.0f : 95000.0f);
	}

	UMaterialInterface* BaseMat =
	    LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Cornucopia/Materials/M_HazardEmissive.M_HazardEmissive"));
	if (!BaseMat)
	{
		BaseMat = LoadObject<UMaterialInterface>(
		    nullptr, TEXT("/Engine/EngineMaterials/Widget3DPassThrough_Translucent.Widget3DPassThrough_Translucent"));
	}
	if (BaseMat)
	{
		HazardMaterial = UMaterialInstanceDynamic::Create(BaseMat, this);
		if (HazardMaterial)
		{
			const FLinearColor Tint =
			    bIsAcidSquall ? FLinearColor(0.42f, 1.00f, 0.14f, 1.0f) : FLinearColor(1.00f, 0.28f, 0.03f, 1.0f);
			HazardMaterial->SetVectorParameterValue(FName(TEXT("TintColor")), Tint);
			HazardMaterial->SetScalarParameterValue(FName(TEXT("EmissiveStrength")), bIsAcidSquall ? 6.0f : 7.5f);
			HazardMaterial->SetScalarParameterValue(FName(TEXT("Opacity")), bIsAcidSquall ? 0.44f : 0.50f);
			HazardVolumeMesh->SetMaterial(0, HazardMaterial);
		}

		EmberColumnMaterial = UMaterialInstanceDynamic::Create(BaseMat, this);
		if (EmberColumnMaterial)
		{
			const FLinearColor CoreTint =
			    bIsAcidSquall ? FLinearColor(0.68f, 1.00f, 0.28f, 1.0f) : FLinearColor(1.00f, 0.62f, 0.08f, 1.0f);
			EmberColumnMaterial->SetVectorParameterValue(FName(TEXT("TintColor")), CoreTint);
			EmberColumnMaterial->SetScalarParameterValue(FName(TEXT("EmissiveStrength")), bIsAcidSquall ? 8.5f : 11.0f);
			EmberColumnMaterial->SetScalarParameterValue(FName(TEXT("Opacity")), 0.68f);
			HazardVolumeMesh->SetMaterial(1, EmberColumnMaterial);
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

	// Stage 1: 8-second zero-damage preemptive telegraph phase with pulsing ground ring
	if (ElapsedSeconds < TelegraphDurationSeconds)
	{
		CurrentRadiusMeters = EffectRadiusMeters * InitialRadiusFraction;
		const float Pulse = 0.5f + 0.5f * FMath::Sin(ElapsedSeconds * 9.0f);
		if (HazardVolumeMesh)
		{
			HazardVolumeMesh->SetRelativeScale3D(
			    FVector(InitialRadiusFraction, InitialRadiusFraction, 0.10f + 0.08f * Pulse));
			HazardVolumeMesh->SetRelativeRotation(FRotator(0.0f, ElapsedSeconds * 24.0f, 0.0f));
		}
		if (HazardPointLight)
		{
			HazardPointLight->SetIntensity((bIsAcidSquall ? 24000.0f : 38000.0f) * (0.45f + 0.55f * Pulse));
		}
#if !UE_BUILD_SHIPPING
		if (const UWorld* World = GetWorld())
		{
			const FVector RingCenter = GetActorLocation() + FVector(0.0f, 0.0f, 35.0f);
			const FColor WarnCol = bIsAcidSquall ? FColor(175, 235, 55) : FColor(255, 115, 25);
			DrawDebugCircle(World, RingCenter, EffectRadiusMeters * 100.0f, 48, WarnCol, false, -1.0f, 0,
			                6.0f + 4.0f * Pulse, FVector(1.0f, 0.0f, 0.0f), FVector(0.0f, 1.0f, 0.0f), false);
			DrawDebugCircle(World, RingCenter, CurrentRadiusMeters * 100.0f, 32, FColor(255, 225, 70), false, -1.0f, 0,
			                4.0f, FVector(1.0f, 0.0f, 0.0f), FVector(0.0f, 1.0f, 0.0f), false);
		}
#endif
		return;
	}

	// Stage 2: Smooth small-to-full expansion (15% -> 100% over 14 s) + rolling drift
	const float ActiveElapsed = ElapsedSeconds - TelegraphDurationSeconds;
	const float ExpandAlpha =
	    FMath::SmoothStep(0.0f, 1.0f, FMath::Clamp(ActiveElapsed / ExpansionDurationSeconds, 0.0f, 1.0f));
	CurrentRadiusMeters = FMath::Lerp(EffectRadiusMeters * InitialRadiusFraction, EffectRadiusMeters, ExpandAlpha);
	const float RadiusScale = FMath::Clamp(CurrentRadiusMeters / FMath::Max(1.0f, EffectRadiusMeters), 0.10f, 1.0f);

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

	if (HazardVolumeMesh)
	{
		const float HeightScale = FMath::Lerp(0.45f, 1.0f, ExpandAlpha);
		HazardVolumeMesh->SetRelativeScale3D(FVector(RadiusScale, RadiusScale, HeightScale));
		HazardVolumeMesh->SetRelativeRotation(FRotator(0.0f, ElapsedSeconds * 16.0f, 0.0f));
	}
	if (HazardPointLight)
	{
		const float Flicker =
		    1.0f + 0.14f * FMath::Sin(ElapsedSeconds * 11.3f) + 0.08f * FMath::Cos(ElapsedSeconds * 19.7f);
		HazardPointLight->SetIntensity((bIsAcidSquall ? 65000.0f : 95000.0f) * FMath::Lerp(0.45f, 1.0f, ExpandAlpha) *
		                               Flicker);
	}

	NoiseEmitAccumulator += DeltaSeconds;
	if (NoiseEmitAccumulator >= 2.0f)
	{
		NoiseEmitAccumulator = 0.0f;
		if (UWorld* World = GetWorld())
		{
			const FName HazardTag =
			    bIsAcidSquall ? FName(TEXT("GamemakerAcidSquall")) : FName(TEXT("GamemakerFirestorm"));
			if (UCornucopiaAudioSubsystem* AudioSub = World->GetSubsystem<UCornucopiaAudioSubsystem>())
			{
				AudioSub->PlayHazardAmbience(NewLoc, this, HazardTag, GetEffectRadiusCm() * 1.4f);
			}
			else
			{
				UAISense_Hearing::ReportNoiseEvent(World, NewLoc, 1.0f, this, GetEffectRadiusCm() * 1.4f, HazardTag);
			}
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

#include "Arena/WireSnareTrapActor.h"
#include "AI/TributeTrustSubsystem.h"
#include "Audio/CornucopiaAudioSubsystem.h"
#include "Character/TributeCharacter.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaModule.h"
#include "Core/CornucopiaWeaponAssets.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Gamemaker/MuttationCharacter.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "TimerManager.h"

namespace
{
void AppendSnareTri(UE::Geometry::FDynamicMesh3& Mesh, int32 V0, int32 V1, int32 V2, const FVector3d& OutwardHint,
                    const FVector4f& Color, int32 MatID)
{
	const FVector3d P0 = Mesh.GetVertex(V0);
	const FVector3d P1 = Mesh.GetVertex(V1);
	const FVector3d P2 = Mesh.GetVertex(V2);

	FVector3d N = (P2 - P0).Cross(P1 - P0);
	if (N.SquaredLength() <= UE_DOUBLE_SMALL_NUMBER)
	{
		return;
	}

	int32 A = V0;
	int32 B = V1;
	int32 C = V2;
	if (N.Dot(OutwardHint) < 0.0)
	{
		Swap(B, C);
		N = -N;
	}
	N.Normalize();

	const int32 Tri = Mesh.AppendTriangle(A, B, C);
	if (Tri < 0)
	{
		return;
	}

	UE::Geometry::FDynamicMeshNormalOverlay* Normals = Mesh.Attributes()->PrimaryNormals();
	UE::Geometry::FDynamicMeshUVOverlay* UVs = Mesh.Attributes()->PrimaryUV();
	UE::Geometry::FDynamicMeshColorOverlay* Colors = Mesh.Attributes()->PrimaryColors();
	UE::Geometry::FDynamicMeshMaterialAttribute* MatAttr = Mesh.Attributes()->GetMaterialID();

	const FVector3f FaceN(static_cast<float>(N.X), static_cast<float>(N.Y), static_cast<float>(N.Z));
	const int32 N0 = Normals->AppendElement(FaceN);
	const int32 N1 = Normals->AppendElement(FaceN);
	const int32 N2 = Normals->AppendElement(FaceN);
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
}

void AppendSnareBox(UE::Geometry::FDynamicMesh3& Mesh, const FVector3d& Center, const FVector3d& HalfExtents,
                    const FVector4f& Color, int32 MatID)
{
	const double X0 = Center.X - HalfExtents.X;
	const double X1 = Center.X + HalfExtents.X;
	const double Y0 = Center.Y - HalfExtents.Y;
	const double Y1 = Center.Y + HalfExtents.Y;
	const double Z0 = Center.Z - HalfExtents.Z;
	const double Z1 = Center.Z + HalfExtents.Z;

	const int32 V[8] = {
	    Mesh.AppendVertex(FVector3d(X0, Y0, Z0)), Mesh.AppendVertex(FVector3d(X1, Y0, Z0)),
	    Mesh.AppendVertex(FVector3d(X1, Y1, Z0)), Mesh.AppendVertex(FVector3d(X0, Y1, Z0)),
	    Mesh.AppendVertex(FVector3d(X0, Y0, Z1)), Mesh.AppendVertex(FVector3d(X1, Y0, Z1)),
	    Mesh.AppendVertex(FVector3d(X1, Y1, Z1)), Mesh.AppendVertex(FVector3d(X0, Y1, Z1)),
	};

	auto Quad = [&](int32 A, int32 B, int32 C, int32 D, const FVector3d& Hint)
	{
		AppendSnareTri(Mesh, A, B, C, Hint, Color, MatID);
		AppendSnareTri(Mesh, A, C, D, Hint, Color, MatID);
	};

	Quad(V[4], V[5], V[6], V[7], FVector3d(0.0, 0.0, 1.0));
	Quad(V[0], V[3], V[2], V[1], FVector3d(0.0, 0.0, -1.0));
	Quad(V[1], V[2], V[6], V[5], FVector3d(1.0, 0.0, 0.0));
	Quad(V[0], V[4], V[7], V[3], FVector3d(-1.0, 0.0, 0.0));
	Quad(V[3], V[7], V[6], V[2], FVector3d(0.0, 1.0, 0.0));
	Quad(V[0], V[1], V[5], V[4], FVector3d(0.0, -1.0, 0.0));
}

void AppendSnareRingSegment(UE::Geometry::FDynamicMesh3& Mesh, const FVector3d& Start, const FVector3d& End,
                            double HalfWidth, double HalfHeight, const FVector4f& Color, int32 MatID)
{
	const FVector3d Axis = End - Start;
	const double Len = Axis.Length();
	if (Len <= 1e-3)
	{
		return;
	}
	const FVector3d Dir = Axis / Len;
	const FVector3d Up(0.0, 0.0, 1.0);
	FVector3d Side = Up.Cross(Dir);
	if (Side.SquaredLength() <= 1e-6)
	{
		Side = FVector3d(1.0, 0.0, 0.0);
	}
	else
	{
		Side.Normalize();
	}

	const int32 V[8] = {
	    Mesh.AppendVertex(Start - Side * HalfWidth - Up * HalfHeight),
	    Mesh.AppendVertex(Start + Side * HalfWidth - Up * HalfHeight),
	    Mesh.AppendVertex(Start + Side * HalfWidth + Up * HalfHeight),
	    Mesh.AppendVertex(Start - Side * HalfWidth + Up * HalfHeight),
	    Mesh.AppendVertex(End - Side * HalfWidth - Up * HalfHeight),
	    Mesh.AppendVertex(End + Side * HalfWidth - Up * HalfHeight),
	    Mesh.AppendVertex(End + Side * HalfWidth + Up * HalfHeight),
	    Mesh.AppendVertex(End - Side * HalfWidth + Up * HalfHeight),
	};

	auto Quad = [&](int32 A, int32 B, int32 C, int32 D, const FVector3d& Hint)
	{
		AppendSnareTri(Mesh, A, B, C, Hint, Color, MatID);
		AppendSnareTri(Mesh, A, C, D, Hint, Color, MatID);
	};

	Quad(V[2], V[3], V[7], V[6], Up);
	Quad(V[0], V[1], V[5], V[4], -Up);
	Quad(V[1], V[2], V[6], V[5], Side);
	Quad(V[3], V[0], V[4], V[7], -Side);
	Quad(V[3], V[2], V[1], V[0], -Dir);
	Quad(V[4], V[5], V[6], V[7], Dir);
}
} // namespace

AWireSnareTrapActor::AWireSnareTrapActor()
{
	PrimaryActorTick.bCanEverTick = false;
	PrimaryActorTick.bStartWithTickEnabled = false;

	TriggerSphere = CreateDefaultSubobject<USphereComponent>(TEXT("TriggerSphere"));
	SetRootComponent(TriggerSphere);
	TriggerSphere->InitSphereRadius(DefaultTriggerRadiusCm);
	TriggerSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TriggerSphere->SetCollisionObjectType(ECC_WorldDynamic);
	TriggerSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	TriggerSphere->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	TriggerSphere->SetGenerateOverlapEvents(true);
	TriggerSphere->SetCanEverAffectNavigation(false);
	TriggerSphere->PrimaryComponentTick.bCanEverTick = false;
	TriggerSphere->PrimaryComponentTick.bStartWithTickEnabled = false;

	SnareVisualMesh = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("SnareVisualMesh"));
	SnareVisualMesh->SetupAttachment(TriggerSphere);
	SnareVisualMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SnareVisualMesh->SetGenerateOverlapEvents(false);
	SnareVisualMesh->SetCanEverAffectNavigation(false);
	SnareVisualMesh->SetCastShadow(false);
	SnareVisualMesh->PrimaryComponentTick.bCanEverTick = false;
	SnareVisualMesh->PrimaryComponentTick.bStartWithTickEnabled = false;

	SnareCookedMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SnareCookedMesh"));
	SnareCookedMesh->SetupAttachment(TriggerSphere);
	SnareCookedMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SnareCookedMesh->SetGenerateOverlapEvents(false);
	SnareCookedMesh->SetCanEverAffectNavigation(false);
	SnareCookedMesh->SetCastShadow(false);
	SnareCookedMesh->PrimaryComponentTick.bCanEverTick = false;
	SnareCookedMesh->PrimaryComponentTick.bStartWithTickEnabled = false;
	SnareCookedMesh->SetVisibility(false);
}

bool AWireSnareTrapActor::IsUsingCookedMesh() const
{
	return SnareCookedMesh && SnareCookedMesh->GetStaticMesh() != nullptr;
}

bool AWireSnareTrapActor::TryApplyCookedSnareMesh(bool bSprungTight)
{
	if (!SnareCookedMesh)
	{
		return false;
	}
	UStaticMesh* CookedMesh = CornucopiaWeaponAssets::TryLoadCookedStaticMesh(FName(TEXT("TRAP_Snare")));
	if (!CookedMesh)
	{
		SnareCookedMesh->SetStaticMesh(nullptr);
		SnareCookedMesh->SetVisibility(false);
		if (SnareVisualMesh)
		{
			SnareVisualMesh->SetVisibility(true);
		}
		return false;
	}

	// Fit the loop against the cooked R=22 cm loop footprint; the sprung state cinches it to ~1/3.
	const FBoxSphereBounds Bounds = CookedMesh->GetBounds();
	const float LoopExtent = FMath::Max(1.0f, FMath::Max(Bounds.BoxExtent.X, Bounds.BoxExtent.Y));
	const float FitScale = FMath::Clamp(22.0f / LoopExtent, 0.5f, 3.0f);
	const float Scale = FitScale * (bSprungTight ? 0.34f : 1.0f);
	SnareCookedMesh->SetStaticMesh(CookedMesh);
	SnareCookedMesh->SetRelativeScale3D(FVector(Scale, Scale, bSprungTight ? FitScale : Scale));
	SnareCookedMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 1.6f));
	SnareCookedMesh->SetVisibility(true);
	if (SnareVisualMesh)
	{
		SnareVisualMesh->SetVisibility(false);
	}
	return true;
}

void AWireSnareTrapActor::BeginPlay()
{
	Super::BeginPlay();

	if (TriggerSphere)
	{
		TriggerSphere->OnComponentBeginOverlap.RemoveDynamic(this, &AWireSnareTrapActor::HandleTriggerBeginOverlap);
		TriggerSphere->OnComponentBeginOverlap.AddDynamic(this, &AWireSnareTrapActor::HandleTriggerBeginOverlap);
	}

	BuildSnareVisualMesh(/*bSprungTight=*/false);
}

void AWireSnareTrapActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ArmTimerHandle);
		World->GetTimerManager().ClearTimer(ArmedPollTimerHandle);
	}
	Super::EndPlay(EndPlayReason);
}

void AWireSnareTrapActor::InitializeTrap(ATributeCharacter* InPlacer, float InArmDelaySeconds, float InSnareDamage,
                                         float InBleedApply, float InRootDurationSeconds)
{
	Placer = InPlacer;
	PlacerTributeId = IsValid(InPlacer) ? InPlacer->GetTributeId() : INDEX_NONE;
	ArmDelaySeconds = FMath::Max(0.0f, InArmDelaySeconds);
	SnareDamage = FMath::Max(1.0f, InSnareDamage);
	BleedApplyRate = FMath::Max(0.0f, InBleedApply);
	SnareRootDurationSeconds = FMath::Max(0.25f, InRootDurationSeconds);
	bIsArmed = false;
	bHasSprung = false;
	bInitialized = true;

	if (TriggerSphere)
	{
		TriggerSphere->SetSphereRadius(TriggerRadiusCm, /*bUpdateOverlaps=*/true);
	}

	BuildSnareVisualMesh(/*bSprungTight=*/false);

	if (ArmDelaySeconds <= KINDA_SMALL_NUMBER)
	{
		OnTrapArmed();
	}
	else if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ArmTimerHandle);
		World->GetTimerManager().SetTimer(ArmTimerHandle, this, &AWireSnareTrapActor::OnTrapArmed, ArmDelaySeconds,
		                                  false);
	}
}

void AWireSnareTrapActor::BuildSnareVisualMesh(bool bSprungTight)
{
	if (!SnareVisualMesh)
	{
		return;
	}

	// Cooked SM_TRAP_Snare first; procedural UDynamicMeshComponent coil is the fallback.
	if (TryApplyCookedSnareMesh(bSprungTight))
	{
		return;
	}

	UE::Geometry::FDynamicMesh3 TrapMesh;
	TrapMesh.EnableAttributes();
	TrapMesh.Attributes()->EnablePrimaryColors();
	TrapMesh.Attributes()->EnableMaterialID();

	const FVector4f WireC(0.76f, 0.78f, 0.82f, 1.0f);
	const FVector4f StakeC(0.34f, 0.22f, 0.12f, 1.0f);
	const FVector4f AccentC(0.92f, 0.66f, 0.16f, 1.0f);

	// Outer coiled steel wire snare loop lying flush on terrain (tightens dramatically when sprung)
	const double OuterRadius = bSprungTight ? 14.0 : 42.0;
	const double InnerRadius = bSprungTight ? 9.0 : 28.0;
	constexpr int32 Segments = 18;
	for (int32 i = 0; i < Segments; ++i)
	{
		const double A0 = (static_cast<double>(i) / static_cast<double>(Segments)) * UE_DOUBLE_TWO_PI;
		const double A1 = (static_cast<double>(i + 1) / static_cast<double>(Segments)) * UE_DOUBLE_TWO_PI;
		const FVector3d P0(FMath::Cos(A0) * OuterRadius, FMath::Sin(A0) * OuterRadius, 2.2);
		const FVector3d P1(FMath::Cos(A1) * OuterRadius, FMath::Sin(A1) * OuterRadius, 2.2);
		AppendSnareRingSegment(TrapMesh, P0, P1, 1.15, 1.15, WireC, 0);

		// Secondary inner coil spiral
		const FVector3d Q0(FMath::Cos(A0) * InnerRadius, FMath::Sin(A0) * InnerRadius, 1.6);
		const FVector3d Q1(FMath::Cos(A1) * InnerRadius, FMath::Sin(A1) * InnerRadius, 1.6);
		AppendSnareRingSegment(TrapMesh, Q0, Q1, 0.85, 0.85, WireC, 0);
	}

	// 3 anchor ground stakes driven at 120-deg spacing around perimeter + brass trigger pin at center
	for (int32 s = 0; s < 3; ++s)
	{
		const double Ang = (static_cast<double>(s) / 3.0) * UE_DOUBLE_TWO_PI + 0.4;
		const double StakeR = OuterRadius + 4.5;
		const FVector3d StakePos(FMath::Cos(Ang) * StakeR, FMath::Sin(Ang) * StakeR, 6.5);
		AppendSnareBox(TrapMesh, StakePos, FVector3d(2.4, 2.4, 10.5), StakeC, 1);
		// Tension tether wire from stake to snare coil
		const FVector3d TetherEnd(FMath::Cos(Ang) * OuterRadius, FMath::Sin(Ang) * OuterRadius, 2.2);
		AppendSnareRingSegment(TrapMesh, FVector3d(StakePos.X, StakePos.Y, 9.5), TetherEnd, 0.75, 0.75, AccentC, 2);
	}

	// Central pressure latch / brass trigger plate
	AppendSnareBox(TrapMesh, FVector3d(0.0, 0.0, 2.0), FVector3d(5.5, 5.5, 1.8), AccentC, 2);

	SnareVisualMesh->SetMesh(MoveTemp(TrapMesh));

	if (SnareMaterials.Num() < 3)
	{
		SnareMaterials.Reset();
		UMaterialInterface* BaseMat =
		    LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		const FLinearColor Colors[3] = {
		    FLinearColor(0.76f, 0.78f, 0.82f, 1.0f), // 0: Steel wire coil
		    FLinearColor(0.34f, 0.22f, 0.12f, 1.0f), // 1: Hardwood stakes
		    FLinearColor(0.92f, 0.66f, 0.16f, 1.0f), // 2: Brass trigger / armed glint
		};
		for (int32 Slot = 0; Slot < 3; ++Slot)
		{
			UMaterialInstanceDynamic* MID = BaseMat ? UMaterialInstanceDynamic::Create(BaseMat, this) : nullptr;
			if (MID)
			{
				MID->SetVectorParameterValue(FName(TEXT("Color")), Colors[Slot]);
				SnareVisualMesh->SetMaterial(Slot, MID);
			}
			SnareMaterials.Add(MID);
		}
	}
	else
	{
		for (int32 Slot = 0; Slot < SnareMaterials.Num(); ++Slot)
		{
			if (SnareMaterials[Slot])
			{
				SnareVisualMesh->SetMaterial(Slot, SnareMaterials[Slot]);
			}
		}
	}
}

void AWireSnareTrapActor::OnTrapArmed()
{
	if (bHasSprung)
	{
		return;
	}

	bIsArmed = true;

	// Subtle armed brass-crimson latch glint so placer can visually read armed state
	if (SnareMaterials.IsValidIndex(2) && SnareMaterials[2])
	{
		SnareMaterials[2]->SetVectorParameterValue(FName(TEXT("Color")), FLinearColor(0.96f, 0.34f, 0.14f, 1.0f));
	}

	// Check immediately in case an enemy is already standing inside the 95 cm trigger radius when arming finishes
	if (TryTriggerOnNearbyVictims())
	{
		return;
	}

	// Lightweight 5 Hz proximity safety poll while armed (covers teleport/AI non-sweep steps with zero per-frame tick)
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(ArmedPollTimerHandle, this, &AWireSnareTrapActor::PollArmedOverlap, 0.20f,
		                                  true);
	}
}

void AWireSnareTrapActor::PollArmedOverlap()
{
	if (!bIsArmed || bHasSprung)
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(ArmedPollTimerHandle);
		}
		return;
	}
	TryTriggerOnNearbyVictims();
}

bool AWireSnareTrapActor::IsValidVictim(const AActor* Candidate) const
{
	if (!IsValid(Candidate) || Candidate == this)
	{
		return false;
	}

	if (const ATributeCharacter* VictimTribute = Cast<ATributeCharacter>(Candidate))
	{
		if (VictimTribute->IsDead() || VictimTribute->IsPodiumLocked())
		{
			return false;
		}
		if (VictimTribute == Placer.Get())
		{
			return false;
		}
		if (PlacerTributeId >= 0 && VictimTribute->GetTributeId() == PlacerTributeId)
		{
			return false;
		}
		// Ignore current allies of the placer
		if (PlacerTributeId >= 0 && VictimTribute->GetTributeId() >= 0)
		{
			if (const UWorld* World = GetWorld())
			{
				if (const UTributeTrustSubsystem* TrustSub = World->GetSubsystem<UTributeTrustSubsystem>())
				{
					if (TrustSub->IsMatrixInitialized() &&
					    TrustSub->AreTributesAllied(PlacerTributeId, VictimTribute->GetTributeId()))
					{
						return false;
					}
				}
			}
		}
		return true;
	}

	if (const AMuttationCharacter* Hound = Cast<AMuttationCharacter>(Candidate))
	{
		return !Hound->IsDead();
	}

	return false;
}

bool AWireSnareTrapActor::TryTriggerOnNearbyVictims()
{
	if (!bIsArmed || bHasSprung)
	{
		return false;
	}

	// 1. Fast path: check physics overlaps on TriggerSphere
	if (TriggerSphere)
	{
		TArray<AActor*> OverlappingActors;
		TriggerSphere->GetOverlappingActors(OverlappingActors);
		for (AActor* Candidate : OverlappingActors)
		{
			if (IsValidVictim(Candidate))
			{
				return SpringTrapOnVictim(Candidate);
			}
		}
	}

	// 2. Geometric radius fallback (covers non-sweep teleports / headless tests without physics sweep overlap)
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	const FVector TrapLoc = GetActorLocation();
	const float MaxDistSq = TriggerRadiusCm * TriggerRadiusCm;
	constexpr float MaxVerticalDeltaCm = 140.0f;

	for (TActorIterator<ATributeCharacter> It(const_cast<UWorld*>(World)); It; ++It)
	{
		ATributeCharacter* Tribute = *It;
		if (!IsValidVictim(Tribute))
		{
			continue;
		}
		const FVector Delta = Tribute->GetActorLocation() - TrapLoc;
		if (Delta.SizeSquared2D() <= MaxDistSq && FMath::Abs(Delta.Z) <= MaxVerticalDeltaCm)
		{
			return SpringTrapOnVictim(Tribute);
		}
	}

	for (TActorIterator<AMuttationCharacter> It(const_cast<UWorld*>(World)); It; ++It)
	{
		AMuttationCharacter* Hound = *It;
		if (!IsValidVictim(Hound))
		{
			continue;
		}
		const FVector Delta = Hound->GetActorLocation() - TrapLoc;
		if (Delta.SizeSquared2D() <= MaxDistSq && FMath::Abs(Delta.Z) <= MaxVerticalDeltaCm)
		{
			return SpringTrapOnVictim(Hound);
		}
	}

	return false;
}

void AWireSnareTrapActor::HandleTriggerBeginOverlap(UPrimitiveComponent* /*OverlappedComp*/, AActor* OtherActor,
                                                    UPrimitiveComponent* /*OtherComp*/, int32 /*OtherBodyIndex*/,
                                                    bool /*bFromSweep*/, const FHitResult& /*SweepResult*/)
{
	if (!bIsArmed || bHasSprung)
	{
		return;
	}

	if (IsValidVictim(OtherActor))
	{
		SpringTrapOnVictim(OtherActor);
	}
}

bool AWireSnareTrapActor::SpringTrapOnVictim(AActor* Victim)
{
	if (bHasSprung || !IsValidVictim(Victim))
	{
		return false;
	}

	bHasSprung = true;
	bIsArmed = false;
	LastSprungVictim = Victim;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ArmTimerHandle);
		World->GetTimerManager().ClearTimer(ArmedPollTimerHandle);
	}

	if (TriggerSphere)
	{
		TriggerSphere->SetGenerateOverlapEvents(false);
		TriggerSphere->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	BuildSnareVisualMesh(/*bSprungTight=*/true);

	ATributeCharacter* PlacerChar = Placer.Get();
	UTributeAbilitySystemComponent* VictimASC = nullptr;

	if (ATributeCharacter* VictimTribute = Cast<ATributeCharacter>(Victim))
	{
		VictimASC = VictimTribute->GetTributeAbilitySystemComponent();
		if (UCharacterMovementComponent* MoveComp = VictimTribute->GetCharacterMovement())
		{
			MoveComp->StopMovementImmediately();
		}
		if (VictimASC)
		{
			VictimASC->ApplyCombatDamageViaGAS(SnareDamage, CornucopiaTags::Damage_Trap_Snare, PlacerChar, this,
			                                   DefaultPoiseDamage, BleedApplyRate);
			if (!VictimTribute->IsDead())
			{
				VictimASC->TriggerSnaredState(SnareRootDurationSeconds);
			}
		}
		VictimTribute->SpawnBloodBurstAtGround();
		VictimTribute->SetLastCombatEventSummary(
		    FString::Printf(TEXT("WIRE SNARE SPRUNG — -%.0f HP | BLEED +%.1f/s | SNARED %.1fs"), SnareDamage,
		                    BleedApplyRate, SnareRootDurationSeconds));
	}
	else if (AMuttationCharacter* VictimHound = Cast<AMuttationCharacter>(Victim))
	{
		VictimASC = Cast<UTributeAbilitySystemComponent>(VictimHound->GetAbilitySystemComponent());
		if (UCharacterMovementComponent* MoveComp = VictimHound->GetCharacterMovement())
		{
			MoveComp->StopMovementImmediately();
		}
		if (VictimASC)
		{
			VictimASC->ApplyCombatDamageViaGAS(SnareDamage, CornucopiaTags::Damage_Trap_Snare, PlacerChar, this,
			                                   DefaultPoiseDamage, BleedApplyRate);
			if (!VictimHound->IsDead())
			{
				VictimASC->TriggerSnaredState(SnareRootDurationSeconds);
			}
		}
	}

	if (IsValid(PlacerChar) && !PlacerChar->IsDead())
	{
		PlacerChar->SetLastCombatEventSummary(TEXT("WIRE SNARE SPRUNG — ENEMY CAUGHT & BLEEDING!"));
	}

	if (UWorld* World = GetWorld())
	{
		if (UCornucopiaAudioSubsystem* AudioSub = World->GetSubsystem<UCornucopiaAudioSubsystem>())
		{
			AudioSub->PlayWeaponImpact(GetActorLocation(), this, ECornucopiaWeaponArchetype::CombatKnife,
			                           /*bHeavyImpact=*/true);
		}
	}

	UE_LOG(LogCornucopia, Log,
	       TEXT("AWireSnareTrapActor: WIRE SNARE SPRUNG on %s (Placer=%d, Dmg=%.1f, Bleed=+%.1f/s, Root=%.1fs)"),
	       *GetNameSafe(Victim), PlacerTributeId, SnareDamage, BleedApplyRate, SnareRootDurationSeconds);

	// Disarm immediately and destroy cleanly after brief tightened-coil visual linger
	SetLifeSpan(0.35f);
	return true;
}

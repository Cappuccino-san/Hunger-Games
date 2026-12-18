#include "Character/BallisticProjectile.h"
#include "AI/TributeTrustSubsystem.h"
#include "AbilitySystemInterface.h"
#include "Arena/LootPickupActor.h"
#include "Audio/CornucopiaAudioSubsystem.h"
#include "Character/InventoryComponent.h"
#include "Character/TributeCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaModule.h"
#include "Core/CornucopiaWeaponAssets.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Engine/World.h"
#include "GAS/Abilities/GA_MeleeAttack.h"
#include "GAS/Effects/ExecCalc_CombatDamage.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace
{
constexpr int32 ProjMat_Primary = 0;
constexpr int32 ProjMat_Accent = 1;
constexpr int32 ProjMat_Highlight = 2;
constexpr int32 NumProjMaterialSlots = 3;

void AppendProjTri(UE::Geometry::FDynamicMesh3& Mesh, int32 V0, int32 V1, int32 V2, const FVector3d& OutwardHint,
                   const FVector4f& Color, int32 MaterialID)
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
		MatAttr->SetValue(Tri, MaterialID);
	}
}

void AppendProjBox(UE::Geometry::FDynamicMesh3& Mesh, const FVector3d& Center, const FVector3d& HalfExtents,
                   const FVector4f& Color, int32 MaterialID)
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
		AppendProjTri(Mesh, A, B, C, Hint, Color, MaterialID);
		AppendProjTri(Mesh, A, C, D, Hint, Color, MaterialID);
	};

	Quad(V[4], V[5], V[6], V[7], FVector3d(0.0, 0.0, 1.0));
	Quad(V[3], V[2], V[1], V[0], FVector3d(0.0, 0.0, -1.0));
	Quad(V[1], V[2], V[6], V[5], FVector3d(1.0, 0.0, 0.0));
	Quad(V[3], V[0], V[4], V[7], FVector3d(-1.0, 0.0, 0.0));
	Quad(V[2], V[3], V[7], V[6], FVector3d(0.0, 1.0, 0.0));
	Quad(V[0], V[1], V[5], V[4], FVector3d(0.0, -1.0, 0.0));
}
} // namespace

ACornucopiaProjectile::ACornucopiaProjectile()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	RecoverySphere = CreateDefaultSubobject<USphereComponent>(TEXT("RecoverySphere"));
	SetRootComponent(RecoverySphere);
	RecoverySphere->InitSphereRadius(RecoveryOverlapRadiusCm);
	RecoverySphere->SetCollisionObjectType(ECC_WorldDynamic);
	RecoverySphere->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RecoverySphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	RecoverySphere->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	RecoverySphere->SetGenerateOverlapEvents(false);
	RecoverySphere->SetCanEverAffectNavigation(false);
	RecoverySphere->OnComponentBeginOverlap.AddDynamic(this, &ACornucopiaProjectile::HandleRecoveryOverlapBegin);

	ProjectileMesh = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("ProjectileMesh"));
	ProjectileMesh->SetupAttachment(RecoverySphere);
	ProjectileMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ProjectileMesh->SetCanEverAffectNavigation(false);
	ProjectileMesh->SetCastShadow(true);

	ProjectileStaticMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ProjectileStaticMesh"));
	ProjectileStaticMesh->SetupAttachment(RecoverySphere);
	ProjectileStaticMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ProjectileStaticMesh->SetCanEverAffectNavigation(false);
	ProjectileStaticMesh->SetCastShadow(true);
	ProjectileStaticMesh->SetVisibility(false);
}

bool ACornucopiaProjectile::IsUsingCookedMesh() const
{
	return ProjectileStaticMesh && ProjectileStaticMesh->GetStaticMesh() != nullptr;
}

void ACornucopiaProjectile::InitializeProjectile(const FCornucopiaProjectileLaunchParams& InParams)
{
	SourceItemId = InParams.SourceItemId;
	WeaponArchetype = InParams.WeaponArchetype;
	DamageTag = InParams.DamageTag.IsValid() ? InParams.DamageTag : CornucopiaTags::Damage_Ballistic_Thrown;
	CurrentVelocity = InParams.LaunchVelocity;
	GravityScale = FMath::Max(0.0f, InParams.GravityScale);
	BaseDamage = FMath::Max(0.0f, InParams.BaseDamage);
	PoiseDamage = FMath::Max(0.0f, InParams.PoiseDamage);
	BleedApplyRate = FMath::Max(0.0f, InParams.BleedApplyRate);
	ToxicityApply = FMath::Max(0.0f, InParams.ToxicityApply);
	bRecoverable = InParams.bRecoverable;
	ShooterActor = InParams.InstigatorActor;
	CauserActor = InParams.DamageCauserActor ? InParams.DamageCauserActor : this;

	FlightElapsedSeconds = 0.0f;
	bInitialized = true;
	bIsStuck = false;
	bWasRecovered = false;

	if (!CurrentVelocity.IsNearlyZero())
	{
		SetActorRotation(CurrentVelocity.Rotation());
	}

	BuildProceduralProjectileVisual();
	SetActorTickEnabled(true);
}

TArray<FVector> ACornucopiaProjectile::ComputeTrajectoryPreviewPoints(const FVector& StartLocation,
                                                                      const FVector& LaunchVelocity,
                                                                      float InGravityScale, float TimeStepSeconds,
                                                                      int32 NumSteps)
{
	TArray<FVector> Points;
	const int32 ClampedSteps = FMath::Clamp(NumSteps, 2, 64);
	Points.Reserve(ClampedSteps + 1);

	const FVector Gravity(0.0f, 0.0f, -StandardGravityCmPerSec2 * FMath::Max(0.0f, InGravityScale));
	for (int32 i = 0; i <= ClampedSteps; ++i)
	{
		const float T = static_cast<float>(i) * FMath::Max(0.01f, TimeStepSeconds);
		const FVector P = StartLocation + LaunchVelocity * T + 0.5f * Gravity * (T * T);
		Points.Add(P);
	}
	return Points;
}

void ACornucopiaProjectile::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bInitialized || bIsStuck || DeltaSeconds <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	FlightElapsedSeconds += DeltaSeconds;
	if (FlightElapsedSeconds >= DefaultMaxFlightSeconds)
	{
		Destroy();
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const FVector Gravity(0.0f, 0.0f, -StandardGravityCmPerSec2 * GravityScale);
	const float SubDt = DeltaSeconds / static_cast<float>(FlightSubStepsPerTick);

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CornucopiaBallisticTrace), /*bTraceComplex=*/false, this);
	if (AActor* Shooter = ShooterActor.Get())
	{
		QueryParams.AddIgnoredActor(Shooter);
	}
	QueryParams.bReturnPhysicalMaterial = false;

	// Query Pawn, PhysicsBody (skeletal mesh bodies), WorldDynamic, and WorldStatic so tributes/dummies and terrain
	// all register reliably (UE Pawn/CharacterMesh profiles ignore ECC_Visibility by default).
	FCollisionObjectQueryParams ObjectParams;
	ObjectParams.AddObjectTypesToQuery(ECC_Pawn);
	ObjectParams.AddObjectTypesToQuery(ECC_PhysicsBody);
	ObjectParams.AddObjectTypesToQuery(ECC_WorldDynamic);
	ObjectParams.AddObjectTypesToQuery(ECC_WorldStatic);

	const FCollisionShape SweepSphere = FCollisionShape::MakeSphere(FlightSweepRadiusCm);

	FVector Pos = GetActorLocation();
	FVector Vel = CurrentVelocity;

	for (int32 Step = 0; Step < FlightSubStepsPerTick; ++Step)
	{
		const FVector NextPos = Pos + Vel * SubDt + 0.5f * Gravity * (SubDt * SubDt);
		const FVector NextVel = Vel + Gravity * SubDt;

		TArray<FHitResult> StepHits;
		const bool bAnyHit = World->SweepMultiByObjectType(StepHits, Pos, NextPos, FQuat::Identity, ObjectParams,
		                                                   SweepSphere, QueryParams);
		if (bAnyHit)
		{
			StepHits.Sort([](const FHitResult& A, const FHitResult& B) { return A.Distance < B.Distance; });

			bool bFoundValidHit = false;
			FHitResult ChosenHit;
			for (const FHitResult& Candidate : StepHits)
			{
				AActor* HitActor = Candidate.GetActor();
				UPrimitiveComponent* HitComp = Candidate.GetComponent();
				if (!HitActor || HitActor == this || HitActor == ShooterActor.Get())
				{
					continue;
				}
				// Ignore non-solid pickups and other stuck/flying projectiles
				if (Cast<ALootPickupActor>(HitActor) != nullptr || Cast<ACornucopiaProjectile>(HitActor) != nullptr)
				{
					continue;
				}
				// Ignore non-Pawn overlap-only trigger volumes (keep Pawns & PhysicsBody tributes always hittable)
				if (HitComp && HitComp->GetCollisionObjectType() != ECC_Pawn &&
				    HitComp->GetCollisionObjectType() != ECC_PhysicsBody &&
				    HitComp->GetCollisionResponseToChannel(ECC_WorldDynamic) == ECR_Ignore &&
				    HitComp->GetCollisionResponseToChannel(ECC_Visibility) == ECR_Ignore)
				{
					continue;
				}

				if (const ATributeCharacter* VictimTribute = Cast<ATributeCharacter>(HitActor))
				{
					// [M3.03] Friendly-fire suppression for AI archers/throwers firing near allies
					if (const UTributeTrustSubsystem* TrustSub = World->GetSubsystem<UTributeTrustSubsystem>())
					{
						if (TrustSub->ShouldSuppressFriendlyFire(ShooterActor.Get(), VictimTribute))
						{
							QueryParams.AddIgnoredActor(HitActor);
							continue;
						}
					}

					if (VictimTribute->IsDodging())
					{
						QueryParams.AddIgnoredActor(HitActor);
						continue;
					}
					// If we hit a tribute's capsule first, check whether a bone hit on their SkeletalMesh also occurred
					ChosenHit = Candidate;
					if (Candidate.BoneName.IsNone())
					{
						for (const FHitResult& Other : StepHits)
						{
							if (Other.GetActor() == HitActor && !Other.BoneName.IsNone())
							{
								ChosenHit = Other;
								break;
							}
						}
						// Refine bone hit directly against the SkeletalMesh when available
						if (ChosenHit.BoneName.IsNone())
						{
							if (USkeletalMeshComponent* SkelMesh = VictimTribute->GetMesh())
							{
								if (SkelMesh->GetSkeletalMeshAsset() && SkelMesh->GetPhysicsAsset())
								{
									FHitResult BoneHit;
									if (SkelMesh->SweepComponent(BoneHit, Pos, NextPos, FQuat::Identity, SweepSphere,
									                             false) &&
									    !BoneHit.BoneName.IsNone())
									{
										ChosenHit = BoneHit;
									}
								}
							}
						}
					}
					bFoundValidHit = true;
					break;
				}

				ChosenHit = Candidate;
				bFoundValidHit = true;
				break;
			}

			if (bFoundValidHit)
			{
				CurrentVelocity = Vel;
				HandleHit(ChosenHit, Vel);
				return;
			}
		}

		Pos = NextPos;
		Vel = NextVel;
	}

	CurrentVelocity = Vel;
	SetActorLocationAndRotation(Pos, Vel.IsNearlyZero() ? GetActorRotation() : Vel.Rotation(), false, nullptr,
	                            ETeleportType::TeleportPhysics);
}

void ACornucopiaProjectile::HandleHit(const FHitResult& HitResult, const FVector& SegmentVelocity)
{
	AActor* HitActor = HitResult.GetActor();
	AActor* Shooter = ShooterActor.Get();
	const FName HitBone = UExecCalc_CombatDamage::ResolveHitBoneName(HitResult, HitActor);

	if (HitActor)
	{
		if (const IAbilitySystemInterface* TargetASI = Cast<IAbilitySystemInterface>(HitActor))
		{
			if (UTributeAbilitySystemComponent* TargetASC =
			        Cast<UTributeAbilitySystemComponent>(TargetASI->GetAbilitySystemComponent()))
			{
				const FCombatDamageResult Res = TargetASC->ApplyCombatDamageViaGAS(
				    BaseDamage, DamageTag, Shooter, this, PoiseDamage, BleedApplyRate, ToxicityApply, HitBone);

				if (Res.bWasLethal)
				{
					if (ATributeCharacter* ShooterChar = Cast<ATributeCharacter>(Shooter))
					{
						ShooterChar->TriggerCombatHitStop(UGA_MeleeAttack::KillHitStopSeconds);
					}
					// Avoid applying 0.08x time dilation onto a newly simulating ragdoll (prevents Chaos physics
					// velocity spikes on killed tributes/dummies).
				}

				const FString HitMsg = FString::Printf(
				    TEXT("BALLISTIC %s [%s] -> %s | Bone=%s (%.2fx) | HP=-%.1f | Tox=+%.1f | Speed=%.0f cm/s"),
				    Res.bWasLethal ? TEXT("KILL") : TEXT("HIT"), *SourceItemId.ToString(), *HitActor->GetName(),
				    *HitBone.ToString(), Res.BoneMultiplier, Res.FinalHealthDamage, ToxicityApply,
				    SegmentVelocity.Size());

				if (ATributeCharacter* ShooterChar = Cast<ATributeCharacter>(Shooter))
				{
					ShooterChar->SetLastCombatEventSummary(HitMsg);
				}
				UE_LOG(LogCornucopia, Log, TEXT("ACornucopiaProjectile: %s"), *HitMsg);
			}
		}
	}

	if (UWorld* World = GetWorld())
	{
		if (UCornucopiaAudioSubsystem* AudioSub = World->GetSubsystem<UCornucopiaAudioSubsystem>())
		{
			AudioSub->PlayWeaponImpact(HitResult.ImpactPoint, Shooter, ECornucopiaWeaponArchetype::RecurveBow,
			                           HitActor != nullptr);
		}
	}

	OnProjectileImpact.Broadcast(this, HitActor, HitBone);

	if (bRecoverable)
	{
		StickIntoHitTarget(HitResult, SegmentVelocity);
	}
	else
	{
		bIsStuck = true;
		SetActorTickEnabled(false);
		SetActorLocation(HitResult.ImpactPoint);
		SetLifeSpan(NonRecoverableImpactLifespanSeconds);
	}
}

void ACornucopiaProjectile::StickIntoHitTarget(const FHitResult& HitResult, const FVector& SegmentVelocity)
{
	bIsStuck = true;
	SetActorTickEnabled(false);

	if (const UWorld* World = GetWorld())
	{
		StuckWorldTime = World->GetTimeSeconds();
	}

	const FVector FlightDir =
	    SegmentVelocity.IsNearlyZero() ? GetActorForwardVector() : SegmentVelocity.GetSafeNormal();
	const FVector EmbedLoc = HitResult.ImpactPoint - FlightDir * 6.0f;
	SetActorLocationAndRotation(EmbedLoc, FlightDir.Rotation(), false, nullptr, ETeleportType::TeleportPhysics);

	// Attach to hit skeletal bone/actor so arrows & spears remain embedded in tributes/corpses for 100% recovery
	if (AActor* HitActor = HitResult.GetActor())
	{
		if (ATributeCharacter* VictimChar = Cast<ATributeCharacter>(HitActor))
		{
			if (USkeletalMeshComponent* SkelMesh = VictimChar->GetMesh())
			{
				const FName AttachSocket =
				    (!HitResult.BoneName.IsNone() && SkelMesh->GetBoneIndex(HitResult.BoneName) != INDEX_NONE)
				        ? HitResult.BoneName
				        : NAME_None;
				AttachToComponent(SkelMesh, FAttachmentTransformRules::KeepWorldTransform, AttachSocket);
			}
			else
			{
				AttachToActor(VictimChar, FAttachmentTransformRules::KeepWorldTransform);
			}
		}
	}

	if (RecoverySphere)
	{
		RecoverySphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		RecoverySphere->SetGenerateOverlapEvents(true);
	}

	SetLifeSpan(DefaultStuckLifespanSeconds);
}

void ACornucopiaProjectile::HandleRecoveryOverlapBegin(UPrimitiveComponent* /*OverlappedComp*/, AActor* OtherActor,
                                                       UPrimitiveComponent* /*OtherComp*/, int32 /*OtherBodyIndex*/,
                                                       bool /*bFromSweep*/, const FHitResult& /*SweepResult*/)
{
	if (!IsRecoverable())
	{
		return;
	}

	const UWorld* World = GetWorld();
	if (World && (World->GetTimeSeconds() - StuckWorldTime) < RecoveryArmDelaySeconds)
	{
		return;
	}

	ATributeCharacter* Collector = Cast<ATributeCharacter>(OtherActor);
	if (!Collector || Collector->IsDead())
	{
		return;
	}

	// Don't auto-recover an arrow/spear embedded in a still-living victim via their own capsule overlap
	if (GetAttachParentActor() == Collector && !Collector->IsDead())
	{
		return;
	}

	TryRecoverByTribute(Collector);
}

bool ACornucopiaProjectile::TryRecoverByTribute(ATributeCharacter* Collector)
{
	if (!Collector || Collector->IsDead() || !IsRecoverable())
	{
		return false;
	}

	bWasRecovered = true;

	if (SourceItemId == FName(TEXT("AMMO_Arrow")) || SourceItemId == FName(TEXT("AMMO_SlingStone")))
	{
		Collector->AddAmmo(SourceItemId, 1);
		Collector->SetLastCombatEventSummary(FString::Printf(TEXT("RECOVERED %s (Ammo=%d)"), *SourceItemId.ToString(),
		                                                     Collector->GetAmmoCount(SourceItemId)));
	}
	else if (!SourceItemId.IsNone())
	{
		// Recoverable thrown Spear or Combat Knife: return to InventoryComponent & auto-equip if unarmed
		if (UInventoryComponent* Inv = Collector->GetInventoryComponent())
		{
			int32 AddedQty = 0;
			Inv->AddItem(SourceItemId, 1, AddedQty, /*bAutoAssignQuickSlot=*/true, /*bAutoEquipIfUnarmed=*/true,
			             /*bIgnoreWeightLimit=*/true);
		}
		else if (Collector->GetEquippedWeaponArchetype() == ECornucopiaWeaponArchetype::Unarmed)
		{
			Collector->EquipWeaponById(SourceItemId, /*bGrantStarterAmmo=*/false);
		}
		Collector->SetLastCombatEventSummary(
		    FString::Printf(TEXT("RECOVERED THROWN WEAPON: %s"), *SourceItemId.ToString()));
	}

	UE_LOG(LogCornucopia, Log, TEXT("ACornucopiaProjectile recovered %s by %s"), *SourceItemId.ToString(),
	       *Collector->GetName());

	OnProjectileRecovered.Broadcast(this, Collector);
	Destroy();
	return true;
}

void ACornucopiaProjectile::BuildProceduralProjectileVisual()
{
	if (!ProjectileMesh)
	{
		return;
	}

	// Prefer the cooked Blender static mesh (/Game/Cornucopia/Weapons/SM_*); fall back to the procedural silhouette.
	// Ground arrow pickups use SM_AMMO_Arrow (quiver), while fired bow projectiles use SM_PROJ_Arrow (single arrow).
	FName CookedItemId = SourceItemId;
	if (CookedItemId == FName(TEXT("AMMO_Arrow")) ||
	    (CookedItemId.IsNone() && WeaponArchetype == ECornucopiaWeaponArchetype::RecurveBow))
	{
		CookedItemId = FName(TEXT("PROJ_Arrow"));
	}
	if (ProjectileStaticMesh)
	{
		if (UStaticMesh* CookedMesh = CornucopiaWeaponAssets::TryLoadCookedStaticMesh(CookedItemId))
		{
			ProjectileStaticMesh->SetStaticMesh(CookedMesh);
			ProjectileStaticMesh->SetVisibility(true);
			ProjectileMesh->SetVisibility(false);
			ProjectileMesh->SetHiddenInGame(true);
			return;
		}
		ProjectileStaticMesh->SetVisibility(false);
	}
	ProjectileMesh->SetVisibility(true);
	ProjectileMesh->SetHiddenInGame(false);

	UE::Geometry::FDynamicMesh3 Mesh;
	Mesh.EnableAttributes();
	Mesh.Attributes()->EnablePrimaryColors();
	Mesh.Attributes()->EnableMaterialID();

	FLinearColor PrimaryColor(0.84f, 0.86f, 0.90f, 1.0f);   // Steel tip/blade
	FLinearColor AccentColor(0.36f, 0.22f, 0.11f, 1.0f);    // Hardwood shaft/grip
	FLinearColor HighlightColor(0.92f, 0.24f, 0.16f, 1.0f); // Fletching / gold collar

	const FVector4f PrimaryC(PrimaryColor.R, PrimaryColor.G, PrimaryColor.B, 1.0f);
	const FVector4f AccentC(AccentColor.R, AccentColor.G, AccentColor.B, 1.0f);
	const FVector4f HighC(HighlightColor.R, HighlightColor.G, HighlightColor.B, 1.0f);

	if (WeaponArchetype == ECornucopiaWeaponArchetype::Spear)
	{
		HighlightColor = FLinearColor(0.92f, 0.72f, 0.18f, 1.0f);
		// Long 170 cm spear oriented along +X
		AppendProjBox(Mesh, FVector3d(-18.0, 0.0, 0.0), FVector3d(68.0, 2.2, 2.2), AccentC, ProjMat_Accent);
		AppendProjBox(Mesh, FVector3d(52.0, 0.0, 0.0), FVector3d(4.0, 3.2, 3.2), HighC, ProjMat_Highlight);
		AppendProjBox(Mesh, FVector3d(68.0, 0.0, 0.0), FVector3d(14.0, 4.8, 1.8), PrimaryC, ProjMat_Primary);
	}
	else if (WeaponArchetype == ECornucopiaWeaponArchetype::CombatKnife)
	{
		HighlightColor = FLinearColor(0.92f, 0.72f, 0.18f, 1.0f);
		// 36 cm tactical knife oriented along +X
		AppendProjBox(Mesh, FVector3d(-11.0, 0.0, 0.0), FVector3d(7.0, 1.8, 2.2), AccentC, ProjMat_Accent);
		AppendProjBox(Mesh, FVector3d(-3.0, 0.0, 0.0), FVector3d(1.4, 4.5, 2.6), HighC, ProjMat_Highlight);
		AppendProjBox(Mesh, FVector3d(9.0, 0.0, 0.0), FVector3d(11.0, 2.2, 1.0), PrimaryC, ProjMat_Primary);
	}
	else if (SourceItemId == FName(TEXT("AMMO_PoisonDart")))
	{
		PrimaryColor = FLinearColor(0.22f, 0.25f, 0.28f, 1.0f);
		AccentColor = FLinearColor(0.36f, 0.24f, 0.12f, 1.0f);
		HighlightColor = FLinearColor(0.18f, 0.96f, 0.18f, 1.0f);
		// 18 cm unmistakable bamboo poison dart with bright neon-green fletching and steel needle tip
		AppendProjBox(Mesh, FVector3d(-1.0, 0.0, 0.0), FVector3d(6.5, 0.55, 0.55), AccentC, ProjMat_Accent);
		AppendProjBox(Mesh, FVector3d(-7.5, 0.0, 0.0), FVector3d(2.6, 2.4, 0.35), HighC, ProjMat_Highlight);
		AppendProjBox(Mesh, FVector3d(-7.5, 0.0, 0.0), FVector3d(2.6, 0.35, 2.4), HighC, ProjMat_Highlight);
		AppendProjBox(Mesh, FVector3d(7.5, 0.0, 0.0), FVector3d(4.0, 0.35, 0.35), PrimaryC, ProjMat_Primary);
	}
	else if (WeaponArchetype == ECornucopiaWeaponArchetype::ImprovisedSling ||
	         SourceItemId == FName(TEXT("AMMO_SlingStone")))
	{
		PrimaryColor = FLinearColor(0.42f, 0.44f, 0.46f, 1.0f);
		AccentColor = FLinearColor(0.32f, 0.34f, 0.36f, 1.0f);
		HighlightColor = FLinearColor(0.54f, 0.54f, 0.52f, 1.0f);
		// Faceted river sling stone
		AppendProjBox(Mesh, FVector3d(0.0, 0.0, 0.0), FVector3d(4.8, 4.2, 3.8), PrimaryC, ProjMat_Primary);
	}
	else
	{
		// Broadhead arrow: 78 cm shaft + bright crimson fletching + steel broadhead tip
		AppendProjBox(Mesh, FVector3d(-6.0, 0.0, 0.0), FVector3d(34.0, 1.0, 1.0), AccentC, ProjMat_Accent);
		AppendProjBox(Mesh, FVector3d(-34.0, 0.0, 0.0), FVector3d(7.5, 4.0, 0.8), HighC, ProjMat_Highlight);
		AppendProjBox(Mesh, FVector3d(-34.0, 0.0, 0.0), FVector3d(7.5, 0.8, 4.0), HighC, ProjMat_Highlight);
		AppendProjBox(Mesh, FVector3d(33.0, 0.0, 0.0), FVector3d(6.5, 2.8, 1.0), PrimaryC, ProjMat_Primary);
	}

	ProjectileMesh->SetMesh(MoveTemp(Mesh));

	UMaterialInterface* BaseMat =
	    LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	ProceduralMaterials.Reset();
	const FLinearColor SlotColors[NumProjMaterialSlots] = {PrimaryColor, AccentColor, HighlightColor};
	for (int32 Slot = 0; Slot < NumProjMaterialSlots; ++Slot)
	{
		UMaterialInstanceDynamic* MID = BaseMat ? UMaterialInstanceDynamic::Create(BaseMat, this) : nullptr;
		if (MID)
		{
			MID->SetVectorParameterValue(FName(TEXT("Color")), SlotColors[Slot]);
			ProjectileMesh->SetMaterial(Slot, MID);
		}
		ProceduralMaterials.Add(MID);
	}
}

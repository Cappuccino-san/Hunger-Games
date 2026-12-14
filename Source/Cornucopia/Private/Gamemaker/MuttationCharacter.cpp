#include "Gamemaker/MuttationCharacter.h"
#include "AIController.h"
#include "Arena/ArenaGeneratorSubsystem.h"
#include "Character/TributeCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/DynamicMeshComponent.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaModule.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationSystem.h"
#include "Perception/AISense_Hearing.h"

namespace
{
void AppendHoundBox(UE::Geometry::FDynamicMesh3& Mesh, const FVector3d& Center, const FVector3d& HalfExtents,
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

	UE::Geometry::FDynamicMeshNormalOverlay* Normals = Mesh.Attributes()->PrimaryNormals();
	UE::Geometry::FDynamicMeshUVOverlay* UVs = Mesh.Attributes()->PrimaryUV();
	UE::Geometry::FDynamicMeshColorOverlay* Colors = Mesh.Attributes()->PrimaryColors();
	UE::Geometry::FDynamicMeshMaterialAttribute* MatAttr = Mesh.Attributes()->GetMaterialID();

	auto EmitTri = [&](int32 A, int32 B, int32 C, const FVector3d& Hint)
	{
		const FVector3d P0 = Mesh.GetVertex(A);
		const FVector3d P1 = Mesh.GetVertex(B);
		const FVector3d P2 = Mesh.GetVertex(C);
		FVector3d N = (P2 - P0).Cross(P1 - P0);
		if (N.SquaredLength() <= UE_DOUBLE_SMALL_NUMBER)
		{
			return;
		}
		if (N.Dot(Hint) < 0.0)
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
	};

	auto Quad = [&](int32 A, int32 B, int32 C, int32 D, const FVector3d& Hint)
	{
		EmitTri(A, B, C, Hint);
		EmitTri(A, C, D, Hint);
	};

	Quad(V[4], V[5], V[6], V[7], FVector3d(0.0, 0.0, 1.0));
	Quad(V[0], V[3], V[2], V[1], FVector3d(0.0, 0.0, -1.0));
	Quad(V[1], V[2], V[6], V[5], FVector3d(1.0, 0.0, 0.0));
	Quad(V[0], V[4], V[7], V[3], FVector3d(-1.0, 0.0, 0.0));
	Quad(V[3], V[7], V[6], V[2], FVector3d(0.0, 1.0, 0.0));
	Quad(V[0], V[1], V[5], V[4], FVector3d(0.0, -1.0, 0.0));
}
} // namespace

AMuttationCharacter::AMuttationCharacter()
{
	PrimaryActorTick.bCanEverTick = true;
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	AIControllerClass = AAIController::StaticClass();

	if (UCapsuleComponent* Capsule = GetCapsuleComponent())
	{
		Capsule->InitCapsuleSize(38.0f, 52.0f);
		Capsule->SetCollisionObjectType(ECC_Pawn);
		Capsule->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	}

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->bOrientRotationToMovement = true;
		MoveComp->RotationRate = FRotator(0.0f, 720.0f, 0.0f);
		MoveComp->MaxWalkSpeed = DefaultPursuitSpeedCmPerSec;
		MoveComp->MaxAcceleration = 2600.0f;
		MoveComp->MaxStepHeight = 52.0f;
		MoveComp->SetWalkableFloorAngle(52.0f);
		MoveComp->JumpZVelocity = 480.0f;
		MoveComp->AirControl = 0.65f;
		// Critical fallback: ensures AddMovementInput & gravity run even if spawned without a Controller in minimal
		// headless worlds or before possession completes.
		MoveComp->bRunPhysicsWithNoController = true;
	}

	AbilitySystemComponent = CreateDefaultSubobject<UTributeAbilitySystemComponent>(TEXT("AbilitySystemComponent"));
	AttributeSet = CreateDefaultSubobject<UTributeAttributeSet>(TEXT("AttributeSet"));

	HoundVisualMesh = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("HoundVisualMesh"));
	HoundVisualMesh->SetupAttachment(RootComponent);
	HoundVisualMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -52.0f));
	HoundVisualMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HoundVisualMesh->SetCanEverAffectNavigation(false);
	HoundVisualMesh->SetCastShadow(true);
}

UAbilitySystemComponent* AMuttationCharacter::GetAbilitySystemComponent() const
{
	return AbilitySystemComponent;
}

void AMuttationCharacter::BeginPlay()
{
	Super::BeginPlay();

	if (AbilitySystemComponent)
	{
		AbilitySystemComponent->InitAbilityActorInfo(this, this);
	}
	if (AttributeSet)
	{
		AttributeSet->SetMaxHealth(DefaultMaxHealth);
		AttributeSet->SetHealth(DefaultMaxHealth);
		OutOfHealthDelegateHandle =
		    AttributeSet->OnOutOfHealth.AddUObject(this, &AMuttationCharacter::HandleOutOfHealth);
	}

	BuildProceduralHoundMesh();
}

void AMuttationCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (AttributeSet && OutOfHealthDelegateHandle.IsValid())
	{
		AttributeSet->OnOutOfHealth.Remove(OutOfHealthDelegateHandle);
		OutOfHealthDelegateHandle.Reset();
	}
	Super::EndPlay(EndPlayReason);
}

void AMuttationCharacter::InitializeHound(int32 InPackIndex, float InDurationSeconds, float InPursuitRadiusMeters,
                                          float InBiteDamage, ATributeCharacter* InPreferredTarget)
{
	PackIndex = InPackIndex;
	LifetimeDurationSeconds = FMath::Max(5.0f, InDurationSeconds);
	PursuitRadiusMeters = FMath::Max(15.0f, InPursuitRadiusMeters);
	BiteDamage = FMath::Max(4.0f, InBiteDamage);
	ElapsedSeconds = 0.0f;
	BiteCooldownRemaining = 0.25f;
	TargetScanCooldownRemaining = 0.0f;
	NavRepathCooldownRemaining = 0.0f;
	LedgeJumpCooldownRemaining = 0.0f;
	StuckCheckElapsed = 0.0f;
	LastProgressCheckLocation = GetActorLocation();
	bProgressAnchorInitialized = true;
	LastNavMoveGoal = FVector::ZeroVector;
	LateralDodgeCounter = 0;
	bInitialized = true;

	if (!GetController() && HasAuthority())
	{
		SpawnDefaultController();
	}

	CurrentTarget = IsValidLivingTributeTarget(InPreferredTarget) ? InPreferredTarget : SelectBestLivingTarget();

	if (UWorld* World = GetWorld())
	{
		UAISense_Hearing::ReportNoiseEvent(World, GetActorLocation(), 1.2f, this, 4500.0f,
		                                   FName(TEXT("MuttationHowl")));
	}
}

void AMuttationCharacter::BuildProceduralHoundMesh()
{
	if (!HoundVisualMesh)
	{
		return;
	}

	UE::Geometry::FDynamicMesh3 HoundDynMesh;
	HoundDynMesh.EnableAttributes();
	HoundDynMesh.Attributes()->EnablePrimaryColors();
	HoundDynMesh.Attributes()->EnableMaterialID();

	const FVector4f HideC(0.04f, 0.04f, 0.05f, 1.0f);
	const FVector4f ArmorC(0.10f, 0.10f, 0.12f, 1.0f);
	const FVector4f EyeC(1.00f, 0.06f, 0.04f, 1.0f);

	// Muscular dark charcoal hound torso (+X forward)
	AppendHoundBox(HoundDynMesh, FVector3d(0.0, 0.0, 56.0), FVector3d(44.0, 17.0, 18.0), HideC, 0);
	// Armored shoulder crest
	AppendHoundBox(HoundDynMesh, FVector3d(20.0, 0.0, 72.0), FVector3d(22.0, 19.0, 8.0), ArmorC, 1);
	// Glowing crimson mane / dorsal spine accents for unmistakable silhouette contrast
	AppendHoundBox(HoundDynMesh, FVector3d(32.0, 0.0, 83.0), FVector3d(9.0, 5.5, 6.0), EyeC, 2);
	AppendHoundBox(HoundDynMesh, FVector3d(14.0, 0.0, 84.0), FVector3d(9.0, 5.0, 6.5), EyeC, 2);
	AppendHoundBox(HoundDynMesh, FVector3d(-6.0, 0.0, 80.0), FVector3d(8.0, 4.5, 5.5), EyeC, 2);
	// Head & predatory snout
	AppendHoundBox(HoundDynMesh, FVector3d(52.0, 0.0, 68.0), FVector3d(16.0, 13.0, 12.0), HideC, 0);
	AppendHoundBox(HoundDynMesh, FVector3d(72.0, 0.0, 62.0), FVector3d(12.0, 8.0, 7.0), ArmorC, 1);
	// Bright glowing crimson predator eyes
	AppendHoundBox(HoundDynMesh, FVector3d(63.0, -9.5, 73.0), FVector3d(4.0, 4.0, 3.2), EyeC, 2);
	AppendHoundBox(HoundDynMesh, FVector3d(63.0, +9.5, 73.0), FVector3d(4.0, 4.0, 3.2), EyeC, 2);
	// Four muscular legs
	AppendHoundBox(HoundDynMesh, FVector3d(28.0, -14.0, 24.0), FVector3d(7.0, 6.0, 24.0), HideC, 0);
	AppendHoundBox(HoundDynMesh, FVector3d(28.0, +14.0, 24.0), FVector3d(7.0, 6.0, 24.0), HideC, 0);
	AppendHoundBox(HoundDynMesh, FVector3d(-30.0, -14.0, 24.0), FVector3d(8.0, 6.0, 24.0), HideC, 0);
	AppendHoundBox(HoundDynMesh, FVector3d(-30.0, +14.0, 24.0), FVector3d(8.0, 6.0, 24.0), HideC, 0);
	// Tail
	AppendHoundBox(HoundDynMesh, FVector3d(-56.0, 0.0, 62.0), FVector3d(18.0, 4.0, 4.0), HideC, 0);

	HoundVisualMesh->SetMesh(MoveTemp(HoundDynMesh));

	if (HoundMaterials.Num() < 3)
	{
		HoundMaterials.Reset();
		UMaterialInterface* BaseMat =
		    LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		UMaterialInterface* EmissiveMat = LoadObject<UMaterialInterface>(
		    nullptr, TEXT("/Game/Cornucopia/Materials/M_HazardEmissive.M_HazardEmissive"));
		const FLinearColor Colors[3] = {
		    FLinearColor(0.04f, 0.04f, 0.05f, 1.0f),
		    FLinearColor(0.10f, 0.10f, 0.12f, 1.0f),
		    FLinearColor(1.00f, 0.06f, 0.04f, 1.0f),
		};
		for (int32 s = 0; s < 3; ++s)
		{
			UMaterialInterface* SlotMat = (s == 2 && EmissiveMat) ? EmissiveMat : BaseMat;
			UMaterialInstanceDynamic* MID = SlotMat ? UMaterialInstanceDynamic::Create(SlotMat, this) : nullptr;
			if (MID)
			{
				if (s == 2 && EmissiveMat)
				{
					MID->SetVectorParameterValue(FName(TEXT("TintColor")), Colors[s]);
					MID->SetScalarParameterValue(FName(TEXT("EmissiveStrength")), 10.0f);
					MID->SetScalarParameterValue(FName(TEXT("Opacity")), 1.0f);
				}
				else
				{
					MID->SetVectorParameterValue(FName(TEXT("Color")), Colors[s]);
				}
				HoundVisualMesh->SetMaterial(s, MID);
			}
			HoundMaterials.Add(MID);
		}
	}
}

bool AMuttationCharacter::IsValidLivingTributeTarget(const ATributeCharacter* Tribute)
{
	if (!IsValid(Tribute) || Tribute->IsDead() || Tribute->IsPodiumLocked() || Tribute->IsTrainingDummy())
	{
		return false;
	}
	if (const UTributeAbilitySystemComponent* VictimASC = Tribute->GetTributeAbilitySystemComponent())
	{
		if (VictimASC->HasMatchingGameplayTag(CornucopiaTags::State_Dead))
		{
			return false;
		}
	}
	return true;
}

ATributeCharacter* AMuttationCharacter::SelectBestLivingTarget() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	const FVector MyLoc = GetActorLocation();
	const float MaxDistSq = (PursuitRadiusMeters * 100.0f) * (PursuitRadiusMeters * 100.0f);

	ATributeCharacter* BestInRadius = nullptr;
	float BestInRadiusDistSq = MaxDistSq;

	ATributeCharacter* BestGlobal = nullptr;
	float BestGlobalDistSq = TNumericLimits<float>::Max();

	// Muttations are universally hostile to all living tributes (including the human player) — no allied checks.
	for (TActorIterator<ATributeCharacter> It(const_cast<UWorld*>(World)); It; ++It)
	{
		ATributeCharacter* Tribute = *It;
		if (!IsValidLivingTributeTarget(Tribute))
		{
			continue;
		}
		const float DistSq = static_cast<float>(FVector::DistSquared2D(MyLoc, Tribute->GetActorLocation()));
		if (DistSq < BestInRadiusDistSq ||
		    (FMath::IsNearlyEqual(DistSq, BestInRadiusDistSq, 1.0f) && IsValid(BestInRadius) &&
		     Tribute->GetTributeId() < BestInRadius->GetTributeId()))
		{
			BestInRadiusDistSq = DistSq;
			BestInRadius = Tribute;
		}
		if (DistSq < BestGlobalDistSq || (FMath::IsNearlyEqual(DistSq, BestGlobalDistSq, 1.0f) && IsValid(BestGlobal) &&
		                                  Tribute->GetTributeId() < BestGlobal->GetTributeId()))
		{
			BestGlobalDistSq = DistSq;
			BestGlobal = Tribute;
		}
	}
	return IsValid(BestInRadius) ? BestInRadius : BestGlobal;
}

void AMuttationCharacter::DrivePursuitMovement(ATributeCharacter* Target, float DeltaSeconds)
{
	if (!IsValid(Target) || DeltaSeconds <= 0.0f)
	{
		return;
	}

	const FVector MyLoc = GetActorLocation();
	const FVector TargetLoc = Target->GetActorLocation();
	const FVector ToTarget = TargetLoc - MyLoc;
	const FVector Dir2D = ToTarget.GetSafeNormal2D();
	if (Dir2D.IsNearlyZero())
	{
		return;
	}

	if (NavRepathCooldownRemaining > 0.0f)
	{
		NavRepathCooldownRemaining = FMath::Max(0.0f, NavRepathCooldownRemaining - DeltaSeconds);
	}
	if (LedgeJumpCooldownRemaining > 0.0f)
	{
		LedgeJumpCooldownRemaining = FMath::Max(0.0f, LedgeJumpCooldownRemaining - DeltaSeconds);
	}

	// 1. Prefer NavMesh pursuit via AAIController when both hound and target lie on active NavMesh tiles.
	bool bUsingNavMesh = false;
	if (UWorld* World = GetWorld())
	{
		if (AAIController* AICon = Cast<AAIController>(GetController()))
		{
			if (UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
			{
				FNavLocation ProjectedStart;
				FNavLocation ProjectedGoal;
				const FVector QueryExtent(260.0f, 260.0f, 360.0f);
				if (NavSys->GetDefaultNavDataInstance() != nullptr &&
				    NavSys->ProjectPointToNavigation(MyLoc, ProjectedStart, QueryExtent) &&
				    NavSys->ProjectPointToNavigation(TargetLoc, ProjectedGoal, QueryExtent))
				{
					const bool bGoalMoved = FVector::DistSquared2D(LastNavMoveGoal, ProjectedGoal.Location) > 22500.0f;
					const bool bNotMoving = (AICon->GetMoveStatus() != EPathFollowingStatus::Moving);
					if (bGoalMoved || bNotMoving || NavRepathCooldownRemaining <= 0.0f)
					{
						const EPathFollowingRequestResult::Type ReqResult =
						    AICon->MoveToLocation(ProjectedGoal.Location, BiteRangeCm * 0.65f, /*bStopOnOverlap=*/true,
						                          /*bUsePathfinding=*/true, /*bProjectDestinationToNavigation=*/true,
						                          /*bCanStrafe=*/false);
						if (ReqResult == EPathFollowingRequestResult::RequestSuccessful ||
						    ReqResult == EPathFollowingRequestResult::AlreadyAtGoal)
						{
							LastNavMoveGoal = ProjectedGoal.Location;
							NavRepathCooldownRemaining = 0.35f;
							bUsingNavMesh = true;
						}
					}
					else
					{
						bUsingNavMesh = true;
					}
				}
			}
		}
	}

	// 2. Direct steering / AddMovementInput fallback whenever outside NavMesh invoker radius or NavMesh pathing
	// stalls.
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!bUsingNavMesh)
	{
		if (AAIController* AICon = Cast<AAIController>(GetController()))
		{
			if (AICon->GetMoveStatus() == EPathFollowingStatus::Moving)
			{
				AICon->StopMovement();
			}
		}
		AddMovementInput(Dir2D, 1.0f);
		const FRotator DesiredRot(0.0f, Dir2D.Rotation().Yaw, 0.0f);
		SetActorRotation(FMath::RInterpTo(GetActorRotation(), DesiredRot, DeltaSeconds, 12.0f));
	}

	// 3. Ledge-jump & ground-snapped unstuck fallback: if blocked by a low step/rock or if CMC is not advancing in
	// minimal headless worlds, auto-jump over ledges and apply direct ground-snapped steering so hounds never stall.
	if (!bProgressAnchorInitialized)
	{
		LastProgressCheckLocation = MyLoc;
		bProgressAnchorInitialized = true;
		StuckCheckElapsed = 0.0f;
	}
	else
	{
		StuckCheckElapsed += DeltaSeconds;
		if (StuckCheckElapsed >= 0.35f)
		{
			const float Disp2D = static_cast<float>(FVector::Dist2D(MyLoc, LastProgressCheckLocation));
			if (Disp2D < 45.0f)
			{
				++LateralDodgeCounter;
				if (MoveComp && MoveComp->IsMovingOnGround() && LedgeJumpCooldownRemaining <= 0.0f)
				{
					Jump();
					LedgeJumpCooldownRemaining = 0.65f;
				}

				const float SideSign = ((LateralDodgeCounter + PackIndex) % 2 == 0) ? 1.0f : -1.0f;
				const FVector Right2D(-Dir2D.Y, Dir2D.X, 0.0f);
				const FVector DodgeDir = (Dir2D * 0.78f + Right2D * (0.62f * SideSign)).GetSafeNormal2D();
				AddMovementInput(DodgeDir, 1.0f);

				// Direct ground-snapped displacement fallback when CMC velocity is zero (e.g. headless minimal world)
				if (!MoveComp || MoveComp->Velocity.Size2D() < 25.0f)
				{
					const float StepCm = FMath::Min(static_cast<float>(ToTarget.Size2D()) - BiteRangeCm * 0.5f,
					                                DefaultPursuitSpeedCmPerSec * StuckCheckElapsed);
					if (StepCm > 1.0f)
					{
						FVector NextLoc = MyLoc + DodgeDir * StepCm;
						if (UWorld* World = GetWorld())
						{
							FCollisionQueryParams Params(SCENE_QUERY_STAT(MuttationGroundSnap), /*bTraceComplex=*/true);
							Params.AddIgnoredActor(this);
							FHitResult Hit;
							if (World->LineTraceSingleByChannel(Hit, FVector(NextLoc.X, NextLoc.Y, NextLoc.Z + 300.0f),
							                                    FVector(NextLoc.X, NextLoc.Y, NextLoc.Z - 400.0f),
							                                    ECC_WorldStatic, Params))
							{
								const float HalfH =
								    GetCapsuleComponent() ? GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 52.0f;
								NextLoc.Z = Hit.ImpactPoint.Z + HalfH + 2.0f;
							}
						}
						SetActorLocation(NextLoc, /*bSweep=*/true);
					}
				}
			}
			LastProgressCheckLocation = GetActorLocation();
			StuckCheckElapsed = 0.0f;
		}
	}
}

void AMuttationCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (bIsDead)
	{
		PostDeathDespawnTimer += DeltaSeconds;
		if (PostDeathDespawnTimer >= 3.0f)
		{
			Destroy();
		}
		return;
	}

	if (!bInitialized || DeltaSeconds <= 0.0f)
	{
		return;
	}

	ElapsedSeconds += DeltaSeconds;
	if (ElapsedSeconds >= LifetimeDurationSeconds)
	{
		Destroy();
		return;
	}

	if (BiteCooldownRemaining > 0.0f)
	{
		BiteCooldownRemaining = FMath::Max(0.0f, BiteCooldownRemaining - DeltaSeconds);
	}

	// Wire Snare trap root: visibly immobilize caught Muttation hound for the duration of State.Snared
	if (AbilitySystemComponent && AbilitySystemComponent->HasMatchingGameplayTag(CornucopiaTags::State_Snared))
	{
		if (AAIController* AICon = Cast<AAIController>(GetController()))
		{
			AICon->StopMovement();
		}
		if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
		{
			MoveComp->StopMovementImmediately();
			MoveComp->MaxWalkSpeed = 20.0f;
		}
		return;
	}
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		if (MoveComp->MaxWalkSpeed < DefaultPursuitSpeedCmPerSec - 1.0f)
		{
			MoveComp->MaxWalkSpeed = DefaultPursuitSpeedCmPerSec;
		}
	}

	TargetScanCooldownRemaining -= DeltaSeconds;
	ATributeCharacter* Target = CurrentTarget.Get();
	if (!IsValidLivingTributeTarget(Target))
	{
		if (AAIController* AICon = Cast<AAIController>(GetController()))
		{
			AICon->StopMovement();
		}
		CurrentTarget = SelectBestLivingTarget();
		Target = CurrentTarget.Get();
		TargetScanCooldownRemaining = 0.35f;
	}
	else if (TargetScanCooldownRemaining <= 0.0f)
	{
		TargetScanCooldownRemaining = 0.35f;
		ATributeCharacter* Nearest = SelectBestLivingTarget();
		if (IsValid(Nearest) && Nearest != Target)
		{
			const float CurrSq =
			    static_cast<float>(FVector::DistSquared2D(GetActorLocation(), Target->GetActorLocation()));
			const float NearSq =
			    static_cast<float>(FVector::DistSquared2D(GetActorLocation(), Nearest->GetActorLocation()));
			if (NearSq < CurrSq * 0.65f)
			{
				CurrentTarget = Nearest;
				Target = Nearest;
			}
		}
	}

	if (!IsValidLivingTributeTarget(Target))
	{
		return;
	}

	const FVector ToTarget = Target->GetActorLocation() - GetActorLocation();
	const float Dist2D = static_cast<float>(ToTarget.Size2D());
	const float VerticalDelta = FMath::Abs(static_cast<float>(ToTarget.Z));
	const FVector Dir2D = ToTarget.GetSafeNormal2D();

	if (Dist2D <= BiteRangeCm && VerticalDelta <= 180.0f)
	{
		if (AAIController* AICon = Cast<AAIController>(GetController()))
		{
			if (AICon->GetMoveStatus() == EPathFollowingStatus::Moving)
			{
				AICon->StopMovement();
			}
		}
		if (!Dir2D.IsNearlyZero())
		{
			SetActorRotation(FRotator(0.0f, Dir2D.Rotation().Yaw, 0.0f));
		}
		if (BiteCooldownRemaining <= 0.0f)
		{
			TryExecuteBite(Target);
			// Immediately re-acquire the next nearest living tribute if this bite was lethal
			if (!IsValidLivingTributeTarget(Target))
			{
				CurrentTarget = SelectBestLivingTarget();
				TargetScanCooldownRemaining = 0.35f;
			}
		}
	}
	else
	{
		DrivePursuitMovement(Target, DeltaSeconds);
	}
}

bool AMuttationCharacter::TryExecuteBite(ATributeCharacter* OverrideTarget)
{
	if (bIsDead)
	{
		return false;
	}

	ATributeCharacter* Victim = IsValid(OverrideTarget) ? OverrideTarget : CurrentTarget.Get();
	if (!IsValidLivingTributeTarget(Victim))
	{
		return false;
	}

	const float Dist2D = static_cast<float>(FVector::Dist2D(GetActorLocation(), Victim->GetActorLocation()));
	if (Dist2D > BiteRangeCm * 1.25f)
	{
		return false;
	}

	UTributeAbilitySystemComponent* VictimASC = Victim->GetTributeAbilitySystemComponent();
	if (!VictimASC)
	{
		return false;
	}

	const FCombatDamageResult Res = VictimASC->ApplyCombatDamageViaGAS(
	    BiteDamage, CornucopiaTags::Damage_Hazard_Muttation, this, this, /*PoiseDamage=*/16.0f, /*BleedApply=*/1.5f,
	    /*ToxicityApply=*/0.0f, FName(TEXT("spine_02")));

	BiteCooldownRemaining = BiteCooldownSeconds;
	if (Res.bApplied)
	{
		++TotalBitesLanded;
		Victim->SetLastCombatEventSummary(
		    FString::Printf(TEXT("MUTTATION HOUND BITE (-%.1f HP, BLEED)"), Res.FinalHealthDamage));
		return true;
	}
	return false;
}

void AMuttationCharacter::HandleOutOfHealth(AActor* /*InstigatorActor*/, AActor* /*CauserActor*/,
                                            const FGameplayTag& /*DamageSourceTag*/, float /*LethalDamage*/)
{
	if (bIsDead)
	{
		return;
	}
	bIsDead = true;
	PostDeathDespawnTimer = 0.0f;

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->StopMovementImmediately();
		MoveComp->DisableMovement();
	}
	if (UCapsuleComponent* Capsule = GetCapsuleComponent())
	{
		Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	if (HoundVisualMesh)
	{
		HoundVisualMesh->SetRelativeRotation(FRotator(0.0f, 0.0f, 90.0f));
	}
	UE_LOG(LogCornucopia, Log, TEXT("AMuttationCharacter[%d] slain."), PackIndex);
}

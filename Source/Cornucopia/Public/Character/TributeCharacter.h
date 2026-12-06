#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemInterface.h"
#include "GameFramework/Character.h"
#include "GameplayTagContainer.h"
#include "TributeCharacter.generated.h"

class APodiumActor;
class UAbilitySystemComponent;
class UCameraComponent;
class UDynamicMeshComponent;
class UMaterialInstanceDynamic;
class UNavigationInvokerComponent;
class USpringArmComponent;
class UTributeAbilitySystemComponent;
class UTributeAttributeSet;
class UTributeTokenComponent;
struct FWaterConsumptionResult;

UENUM(BlueprintType)
enum class ETributeCameraMode : uint8
{
	Explore UMETA(DisplayName = "Explore (240 cm / 82 deg)"),
	Combat UMETA(DisplayName = "Combat (210 cm / 78 deg)"),
	BowADS UMETA(DisplayName = "Bow ADS (115 cm / 60 deg)")
};

UENUM(BlueprintType)
enum class ETributeGait : uint8
{
	Idle,
	Walk,
	Jog,
	Sprint,
	Crouch,
	Slide,
	Mantle,
	Falling
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FTributeMantleTarget
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Traversal")
	bool bValid = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Traversal")
	FVector LedgeLocation = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Traversal")
	FVector LedgeNormal = FVector::UpVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Traversal")
	float LedgeHeightCm = 0.0f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnTributePodiumLockChanged, bool, bIsLocked);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnTributeCameraModeChanged, ETributeCameraMode, NewCameraMode);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnTributeEliminated, ATributeCharacter*, Tribute);

/**
 * Shared player & AI tribute character base (§1.1 / §2.1 / [M1.04]):
 *  - Strictly 3rd-Person Over-The-Shoulder (OTS) camera (Explore 240/82, Combat 210/78, BowADS 115/60,
 *    socket offset (0, 48, 62) cm)
 *  - Tuned UCharacterMovementComponent locomotion (Walk 220, Jog 430, Sprint 640, Crouch 210, Slide 720 for 0.65 s,
 *    Mantle 60-210 cm, Encumbrance scaling -15% at >75% / -35% & sprint-lock at 100%)
 *  - IAbilitySystemInterface ASC for native State.PodiumLocked / State.Dead tag handling (extended in M2)
 *  - UNavigationInvokerComponent (120 m generation / 180 m removal radius)
 *  - Seamless [M1.03] APodiumActor integration (GetTributeSpawnTransform, free-look lock, OnPodiumCountdownReleased,
 *    CheckStepOffViolation)
 *  - Optional runtime GASP Manny/Quinn hydration check with clean procedural silhouette fallback
 */
UCLASS()
class CORNUCOPIA_API ATributeCharacter : public ACharacter, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	// §2.1 Tuned CMC Locomotion Constants
	static constexpr float DefaultCapsuleRadiusCm = 34.0f;
	static constexpr float DefaultCapsuleHalfHeightCm = 92.0f;
	static constexpr float CrouchedCapsuleHalfHeightCm = 58.0f;

	static constexpr float WalkSpeedCmPerSec = 220.0f;
	static constexpr float JogSpeedCmPerSec = 430.0f;
	static constexpr float SprintSpeedCmPerSec = 640.0f;
	static constexpr float CrouchSpeedCmPerSec = 210.0f;
	static constexpr float SlideSpeedCmPerSec = 720.0f;
	static constexpr float SlideDurationSeconds = 0.65f;
	static constexpr float SlideStaminaCost = 18.0f;
	static constexpr float SlideCooldownSeconds = 0.45f;

	static constexpr float MantleMinHeightCm = 60.0f;
	static constexpr float MantleMaxHeightCm = 210.0f;
	static constexpr float MantleDurationSeconds = 0.42f;

	// §2.1 3P OTS Camera Constants
	static constexpr float ExploreArmLengthCm = 240.0f;
	static constexpr float CombatArmLengthCm = 210.0f;
	static constexpr float BowADSArmLengthCm = 115.0f;
	static constexpr float ExploreFOVDeg = 82.0f;
	static constexpr float CombatFOVDeg = 78.0f;
	static constexpr float BowADSFOVDeg = 60.0f;

	// §1.4 Stage 5 Dynamic NavMesh Invoker Radii
	static constexpr float NavInvokerGenerationRadiusCm = 12000.0f; // 120 m
	static constexpr float NavInvokerRemovalRadiusCm = 18000.0f;    // 180 m

	// §2.2 Bleed blood-decal spacing (every 1.8 m = 180 cm)
	static constexpr float BloodDecalSpacingCm = 180.0f;

	ATributeCharacter(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent,
	                         class AController* EventInstigator, AActor* DamageCauser) override;

	// IAbilitySystemInterface
	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|GAS")
	UTributeAbilitySystemComponent* GetTributeAbilitySystemComponent() const { return AbilitySystemComponent; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|GAS")
	UTributeAttributeSet* GetTributeAttributeSet() const { return AttributeSet; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Tokens")
	UTributeTokenComponent* GetTokenComponent() const { return TokenComponent; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Tokens")
	FName GetEquippedTokenId() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Tokens")
	FGameplayTag GetEquippedTokenTag() const;

	/** Equips or swaps this tribute's passive token (bounded 5%-15% GE + Token.* tag + diegetic charm) and updates
	 * telemetry. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Tokens")
	bool EquipTributeToken(FName TokenRowName);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Visuals")
	UDynamicMeshComponent* GetFallbackBodyMesh() const { return FallbackBodyMesh; }

	/** Drinks untreated water at the tribute's world position (biome-weighted Standard24 vs. QuarterQuell48 roll). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Survival")
	FWaterConsumptionResult ConsumeUntreatedWater();

	// --- Input Entry Points (invoked by ATributePlayerController) ---
	void HandleMoveInput(const FVector2D& MoveAxis);
	void HandleLookInput(const FVector2D& LookAxis);
	void HandleJumpPressed();
	void HandleJumpReleased();
	void HandleSprintStarted();
	void HandleSprintCompleted();
	void HandleWalkToggle();
	void HandleCrouchOrSlidePressed();
	void HandleAimStarted();
	void HandleAimCompleted();
	void HandleCycleCameraStance();

	// --- [M1.03] Podium & Match Lifecycle Integration ---
	/** Holds the tribute suspended while Stage 1-3 arena & podium generation completes on map boot. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Podium")
	void SetAwaitingArenaGeneration(bool bInAwaiting);

	/** Assigns this tribute to an APodiumActor, snaps via GetTributeSpawnTransform, and enables State.PodiumLocked. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Podium")
	void AssignToPodium(APodiumActor* InPodium, int32 InTributeId);

	/** Releases movement lock when countdown hits T = 0.0 s (OnPodiumCountdownReleased / OnPodiumLockReleased). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Podium")
	void ReleaseFromPodium();

	/** Debug/verification helper: displaces tribute 130 cm forward off armed podium to test CheckStepOffViolation(). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Podium")
	bool DebugTriggerPodiumStepOff();

	// --- Camera & Locomotion API ---
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Camera")
	void SetCameraMode(ETributeCameraMode NewMode);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Locomotion")
	void SetEncumbranceRatio(float InNormalizedRatio);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Locomotion")
	void SetEncumbranceKg(float InWeightKg);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Traversal")
	bool TryStartMantle();

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Traversal")
	bool ProbeMantleLedge(FTributeMantleTarget& OutTarget) const;

	// --- State Getters ---
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Podium")
	bool IsPodiumLocked() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|State")
	bool IsDead() const { return bIsDead; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|State")
	int32 GetTributeId() const { return TributeId; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Podium")
	APodiumActor* GetAssignedPodium() const { return AssignedPodium.Get(); }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Camera")
	ETributeCameraMode GetCameraMode() const { return CameraMode; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Locomotion")
	ETributeGait GetCurrentGait() const { return CurrentGait; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Locomotion")
	bool IsSprinting() const { return CurrentGait == ETributeGait::Sprint; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Locomotion")
	bool IsSliding() const { return bIsSliding; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Locomotion")
	bool IsMantling() const { return bIsMantling; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Locomotion")
	float GetLocomotionStamina() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Locomotion")
	float GetEncumbranceRatio() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Survival")
	int32 GetTotalBloodDecalsSpawned() const { return TotalBloodDecalsSpawned; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Locomotion")
	const FTributeMantleTarget& GetActiveMantleTarget() const { return ActiveMantleTarget; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Camera")
	USpringArmComponent* GetCameraBoom() const { return CameraBoom; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Camera")
	UCameraComponent* GetFollowCamera() const { return FollowCamera; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Navigation")
	UNavigationInvokerComponent* GetNavigationInvoker() const { return NavigationInvoker; }

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|Podium")
	FOnTributePodiumLockChanged OnPodiumLockChanged;

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|Camera")
	FOnTributeCameraModeChanged OnCameraModeChanged;

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|State")
	FOnTributeEliminated OnTributeEliminated;

protected:
	/** Optional GASP Manny/Quinn skeletal mesh soft path hydrated locally via Content/External/MANIFEST.json. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Visuals")
	FSoftObjectPath PreferredGASPSkeletalMeshPath;

	/** Optional GASP PoseSearch AnimBP class soft path hydrated locally. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Visuals")
	FSoftClassPath PreferredGASPAnimBlueprintClass;

	/** OTS spring-arm socket offset in cm (§2.1 default: (0, 48, 62)). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Camera")
	FVector CameraSocketOffsetCm = FVector(0.0f, 48.0f, 62.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Camera")
	float CameraInterpSpeed = 10.0f;

private:
	void TryHydrateCharacterMesh();
	void BuildFallbackSilhouetteMesh();
	void UpdateFallbackVisualPose(float DeltaSeconds);
	void UpdateCameraTargets(float DeltaSeconds);
	void UpdateLocomotionAndGait(float DeltaSeconds);
	void UpdateSlide(float DeltaSeconds);
	void UpdateMantle(float DeltaSeconds);
	void UpdateBloodTrailDecals(float DeltaSeconds);
	void SpawnBloodDecalAtGround();
	void StartSlide();
	void StopSlide();
	void RefreshMovementRotationPolicy();
	void ApplyPodiumLockState(bool bLocked);
	void OnPodiumLockedTagChanged(const FGameplayTag Tag, int32 NewCount);
	void HandleOutOfHealth(AActor* InstigatorActor, AActor* CauserActor, const FGameplayTag& DamageSourceTag,
	                       float LethalDamage);

	UFUNCTION()
	void HandleGameStateCountdownReleased();

	UFUNCTION()
	void HandleAssignedPodiumReleased(APodiumActor* Podium);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Camera", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Camera", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UCameraComponent> FollowCamera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|GAS", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UTributeAbilitySystemComponent> AbilitySystemComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|GAS", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UTributeAttributeSet> AttributeSet;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Tokens", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UTributeTokenComponent> TokenComponent;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BloodDecalMaterial;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Navigation",
	          meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UNavigationInvokerComponent> NavigationInvoker;

	/** Procedural fallback tribute silhouette visible only when GetMesh() has no SkeletalMesh assigned. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Visuals", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UDynamicMeshComponent> FallbackBodyMesh;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> FallbackMaterials;

	UPROPERTY(Transient)
	TWeakObjectPtr<APodiumActor> AssignedPodium;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|State", meta = (AllowPrivateAccess = "true"))
	int32 TributeId = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Camera", meta = (AllowPrivateAccess = "true"))
	ETributeCameraMode CameraMode = ETributeCameraMode::Explore;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Camera", meta = (AllowPrivateAccess = "true"))
	ETributeCameraMode NonADSCameraMode = ETributeCameraMode::Explore;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Locomotion",
	          meta = (AllowPrivateAccess = "true"))
	ETributeGait CurrentGait = ETributeGait::Idle;

	// Blood decal trail tracking (§2.2: every 1.8 m while BleedRate > 0)
	FVector LastBloodSampleLocation = FVector::ZeroVector;
	float DistanceSinceLastBloodDecalCm = 0.0f;
	int32 TotalBloodDecalsSpawned = 0;

	// Slide state
	bool bIsSliding = false;
	float SlideElapsedSeconds = 0.0f;
	float SlideCooldownRemaining = 0.0f;
	FVector SlideDirection = FVector::ForwardVector;

	// Mantle state
	bool bIsMantling = false;
	float MantleElapsedSeconds = 0.0f;
	FVector MantleStartLocation = FVector::ZeroVector;
	FVector MantleEndLocation = FVector::ZeroVector;
	FTributeMantleTarget ActiveMantleTarget;

	// Input intent flags
	bool bWantsToSprint = false;
	bool bWalkModeToggled = false;
	bool bIsAiming = false;

	// Lifecycle / lock flags
	bool bAwaitingArenaGeneration = false;
	bool bPodiumLocked = false;
	bool bIsDead = false;
	FDelegateHandle PodiumLockedTagDelegateHandle;
	FDelegateHandle OutOfHealthDelegateHandle;
};

#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemInterface.h"
#include "Character/InventoryComponent.h"
#include "Core/CornucopiaTypes.h"
#include "Data/CornucopiaDataRows.h"
#include "GameFramework/Character.h"
#include "GameplayTagContainer.h"
#include "TributeCharacter.generated.h"

class APodiumActor;
class AWireSnareTrapActor;
class UAbilitySystemComponent;
class UAnimMontage;
class UAnimSequence;
class UCameraComponent;
class UCraftingComponent;
class UDynamicMeshComponent;
class UGA_BlockParry;
class UGA_ConsumeItem;
class UGA_Dodge;
class UGA_FieldCraft;
class UGA_MeleeAttack;
class UGA_RangedBow;
class UInventoryComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UNavigationInvokerComponent;
class UPhysicsAsset;
class UStaticMeshComponent;
class USkeletalMesh;
class USkeleton;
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
struct CORNUCOPIA_API FCornucopiaBallisticPreview
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Ballistics")
	bool bActive = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Ballistics")
	bool bIsDrawing = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Ballistics")
	bool bIsFullDraw = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Ballistics")
	bool bHasImpactHit = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Ballistics")
	float DrawAlpha = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Ballistics")
	float VisualChargeAlpha = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Ballistics")
	FVector LaunchOrigin = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Ballistics")
	FVector LaunchVelocity = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Ballistics")
	FVector PredictedImpactPoint = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Ballistics")
	TArray<FVector> TrajectoryPoints;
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

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FTributeWeaponMontages
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Combat|Animation")
	TObjectPtr<UAnimMontage> LightAttackMontage = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Combat|Animation")
	TObjectPtr<UAnimMontage> HeavyAttackMontage = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Combat|Animation")
	TObjectPtr<UAnimMontage> DrawHoldMontage = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Combat|Animation")
	TObjectPtr<UAnimMontage> ReleaseMontage = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Combat|Animation")
	TObjectPtr<UAnimMontage> ThrowMontage = nullptr;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnTributePodiumLockChanged, bool, bIsLocked);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnTributeCameraModeChanged, ETributeCameraMode, NewCameraMode);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnTributeEliminated, ATributeCharacter*, Tribute);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnTributeWeaponChanged, FName, WeaponItemId, ECornucopiaWeaponArchetype,
                                             WeaponArchetype);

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
	static constexpr float PodiumShuffleSpeedCmPerSec = 165.0f;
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

	// [M2.03b] Advanced Movement Polish Constants
	static constexpr float DefaultGravityScale = 1.25f;
	static constexpr float DefaultJumpZVelocity = 520.0f;
	static constexpr float JumpBufferWindowSeconds = 0.14f;
	static constexpr float CoyoteTimeWindowSeconds = 0.12f;
	static constexpr float CrouchBufferWindowSeconds = 0.14f;
	static constexpr float SlideSteerRateDegPerSec = 32.0f;
	static constexpr float BowReleaseFollowThroughSeconds = 0.36f;
	static constexpr float TrapDeployDurationSeconds = 0.65f;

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

	// §2.1 Hit-stop local actor time dilation
	static constexpr float HitStopTimeDilation = 0.08f;

	ATributeCharacter(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void OnStartCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust) override;
	virtual void OnEndCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust) override;
	virtual void OnMovementModeChanged(EMovementMode PrevMovementMode, uint8 PreviousCustomMode = 0) override;
	virtual void Landed(const FHitResult& Hit) override;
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

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Inventory")
	UInventoryComponent* GetInventoryComponent() const { return InventoryComponent; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Crafting")
	UCraftingComponent* GetCraftingComponent() const { return CraftingComponent; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Inventory")
	const FFocusedInteractTarget& GetFocusedInteractTarget() const { return CachedFocusedInteractTarget; }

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

	/** Returns count of attached tactical uniform accessories (vest, belt, bracers, headgear). */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Visuals")
	int32 GetUniformAccessoryCount() const;

	/** Returns true when bone-attached tribute uniform accessories are mounted on the skeletal mesh. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Visuals")
	bool HasTributeUniformAccessories() const { return GetUniformAccessoryCount() >= 5; }

	/** Back upper-torso District jersey plate (01-12) attached to spine_03. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Visuals")
	UDynamicMeshComponent* GetDistrictJerseyBackMesh() const { return DistrictJerseyBackMesh; }

	/** Front chest District badge (01-12) attached to spine_03. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Visuals")
	UDynamicMeshComponent* GetDistrictJerseyFrontMesh() const { return DistrictJerseyFrontMesh; }

	/** Returns true when both back and front District jersey number plates are mounted on spine_03. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Visuals")
	bool HasDistrictJerseyPlates() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Visuals")
	int32 GetBuiltJerseyDistrictNumber() const { return BuiltJerseyDistrictNumber; }

	/** Returns the soft object path of the skeletal mesh currently hydrated onto GetMesh(). */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Visuals")
	FSoftObjectPath GetResolvedCharacterMeshPath() const { return ResolvedCharacterMeshPath; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Visuals")
	bool IsUsingCustomBlenderMesh() const { return bUsingCustomBlenderMesh; }

	/** Returns candidate skeletal mesh paths in exact priority order:
	 *  SKM_Tribute_D{District:02d}_{Variant} -> SKM_Tribute_{TributeId:02d} -> SKM_Tribute_{Variant} -> TutorialTPP.
	 *  InDistrictNumber <= 0 derives the District from the roster mapping of InTributeId. */
	static TArray<FSoftObjectPath> GetCandidateCharacterMeshPaths(int32 InTributeId, ETributeBodyVariant InBodyVariant,
	                                                              int32 InDistrictNumber = INDEX_NONE);

	/** Resolves the highest-priority character mesh path against an explicit set of available long package names. */
	static FSoftObjectPath ResolvePreferredCharacterMeshPath(int32 InTributeId, ETributeBodyVariant InBodyVariant,
	                                                         const TSet<FString>& AvailableLongPackageNames,
	                                                         int32 InDistrictNumber = INDEX_NONE);

	/** Deterministic per-tribute skin tone, hair color, and neutral player District shirt tone. */
	static FLinearColor GetDeterministicSkinColor(int32 InTributeId);
	static FLinearColor GetDeterministicHairColor(int32 InTributeId);
	static FLinearColor GetDeterministicPlayerDistrictShirtColor(int32 InDistrictNumber);

	/** Editor-only utility invoked by Scripts/ue_editor/stage_character_assets.py to rebind duplicated character
	 * assets. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Visuals")
	static bool EditorRetargetStagedCharacterAssets(USkeletalMesh* InMesh, USkeleton* InSkeleton,
	                                                UPhysicsAsset* InPhysicsAsset,
	                                                const TArray<UAnimSequence*>& InAnimations,
	                                                UMaterialInterface* InMaterial);

	/** Editor-only utility invoked by Scripts/ue_editor/import_blender_tributes.py to bind Blender FBX skeletal meshes
	 * to TutorialTPP_Skeleton, TutorialTPP_PhysicsAsset, and cooked multi-slot PBR materials. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Visuals")
	static bool EditorBindImportedTributeMesh(USkeletalMesh* InMesh, USkeleton* InSkeleton,
	                                          UPhysicsAsset* InPhysicsAsset,
	                                          const TMap<FName, UMaterialInterface*>& SlotMaterialMap,
	                                          UMaterialInterface* DefaultMaterial);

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

	// --- [M2.03] Combat Input & 5-Archetype GAS Arsenal API ---
	void HandlePrimaryAttackPressed();
	void HandlePrimaryAttackReleased();
	void HandleHeavyAttackPressed();
	void HandleParryPressed();
	void HandleThrowWeaponPressed();
	void HandleDodgePressed();
	void HandleEquipOrInteractPressed();
	void HandleCycleWeaponPressed(int32 Delta = 1);
	void HandleQuickSlotPressed(int32 SlotIndex);
	void HandleDropItemPressed();
	void HandleTruceTogglePressed();

	/** Resolves a DT_Items row (by canonical RowName or friendly alias) with CSV / verbatim C++ fallback. */
	static bool ResolveItemDataRow(FName QueryItemId, FName& OutCanonicalId, FItemDataRow& OutRow);

	/** Converts a DT_Items WeaponArchetype FName into ECornucopiaWeaponArchetype. */
	static ECornucopiaWeaponArchetype ResolveArchetypeFromName(FName ArchetypeName);

	/** Returns the required ammo DT_Items ID for ranged archetypes (AMMO_Arrow / AMMO_SlingStone / NAME_None). */
	static FName GetRequiredAmmoIdForArchetype(ECornucopiaWeaponArchetype Archetype);

	/** Row-aware ammo resolution (WeaponArchetype "Blowgun" -> AMMO_PoisonDart, otherwise archetype based). */
	static FName GetRequiredAmmoIdForRow(const FItemDataRow& WeaponRow);

	/** Required ammo for the currently equipped weapon (row-aware; NAME_None for melee / unarmed). */
	FName GetRequiredAmmoId() const { return GetRequiredAmmoIdForRow(EquippedWeaponRow); }

	/** Equips a weapon from DT_Items (or Unarmed if NAME_None/"Unarmed") and updates visual mesh & combat state. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Combat")
	bool EquipWeaponById(FName QueryItemId, bool bGrantStarterAmmo = false);

	/** Unequips the current weapon back to Unarmed. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Combat")
	void UnequipWeapon();

	/** Cycles through the 5-archetype arsenal for quick PIE verification and weapon swapping. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Combat")
	bool CycleEquippedWeapon(int32 Delta = 1);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	FName GetEquippedWeaponId() const { return EquippedWeaponId; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	const FItemDataRow& GetEquippedWeaponRow() const { return EquippedWeaponRow; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	ECornucopiaWeaponArchetype GetEquippedWeaponArchetype() const { return EquippedWeaponArchetype; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	bool IsRangedWeaponEquipped() const
	{
		return EquippedWeaponArchetype == ECornucopiaWeaponArchetype::RecurveBow ||
		       EquippedWeaponArchetype == ECornucopiaWeaponArchetype::ImprovisedSling;
	}

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	int32 GetAmmoCount(FName AmmoItemId) const;

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Combat")
	void AddAmmo(FName AmmoItemId, int32 Delta);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Combat")
	bool ConsumeAmmo(FName AmmoItemId, int32 Count = 1);

	/** Activates GA_MeleeAttack in Light (bHeavy=false) or Heavy (bHeavy=true) mode. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Combat")
	bool RequestMeleeAttack(bool bHeavy);

	/** Activates GA_BlockParry (hold-block + 180 ms parry window, or tap-only parry). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Combat")
	bool RequestBlockParry(bool bTapParryOnly);

	/** Releases an active hold-block cleanly. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Combat")
	void ReleaseBlockParry();

	/** Activates GA_ThrowWeapon for throwable spears/knives or sling stones. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Combat")
	bool RequestThrowWeapon();

	/** Activates GA_Dodge directional evade with 240 ms i-frames. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Combat")
	bool RequestDodge();

	/** Starts ballistic bow/sling draw via GA_RangedBow (AI & Blueprint entry point). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Combat")
	bool RequestBowDraw();

	/** Releases an active ballistic bow/sling draw cleanly (AI & Blueprint entry point). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Combat")
	void ReleaseBowDraw();

	/** AI locomotion gait helpers (respect encumbrance, stamina, and crouch capsule bounds). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI")
	void SetAIWantsToSprint(bool bShouldSprint);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI")
	void SetAIWantsToCrouch(bool bShouldCrouch);

	/** Activates GA_ConsumeItem to eat/drink/bandage an item held in UInventoryComponent. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Survival")
	bool RequestConsumeItem(FName ItemId);

	/** Deploys a ground-snapped AWireSnareTrapActor ~110 cm ahead and consumes 1 TRAP_Snare from inventory. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Survival")
	AWireSnareTrapActor* DeployWireSnareTrap(FName ItemId = FName(TEXT("TRAP_Snare")));

	/** Spawns a pooled dark-crimson ground blood burst beneath this tribute on combat/trap/bleed hits. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Survival")
	void SpawnBloodBurstAtGround();

	/** Activates non-pausing field crafting via UCraftingComponent / UGA_FieldCraft. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Crafting")
	bool RequestFieldCraft(FName RecipeId);

	/** Attempts to recover the nearest stuck ACornucopiaProjectile or pick up a nearby ALootPickupActor. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Combat")
	bool TryInteractOrRecoverNearby(float SearchRadiusCm = 260.0f);

	/** Applies local CustomTimeDilation hit-stop (30/45/65/80 ms at 0.08x) on this tribute only (§2.1). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Combat")
	void TriggerCombatHitStop(float DurationSeconds, float TimeDilation = 0.08f);

	/** Computes authoritative world-space weapon Base & Tip endpoints for 6-substep melee sweeps. */
	void GetWeaponWorldSegment(FVector& OutBase, FVector& OutTip) const;

	/** Plays an authored combat montage on GetMesh() if present (safe no-op on procedural fallback mesh). */
	float PlayCombatMontage(UAnimMontage* Montage, float PlayRate = 1.0f);
	void PlayWeaponAttackMontage(ECornucopiaWeaponArchetype Archetype, bool bHeavy);
	void PlayWeaponDrawMontage(ECornucopiaWeaponArchetype Archetype, bool bRelease);
	void PlayWeaponThrowMontage(ECornucopiaWeaponArchetype Archetype);
	void PlayBlockMontage();
	void PlayHitReactMontage();
	void PlayParryStaggerMontage();
	void PlayDodgeMontage();

	// Ability coordination hooks (non-replicated runtime pointers)
	bool ConsumePendingHeavyAttackFlag();
	bool ConsumePendingTapParryOnlyFlag();
	int32 AdvanceMeleeComboIndex();
	void SetActiveMeleeAbility(UGA_MeleeAttack* InAbility);
	void SetActiveBlockParryAbility(UGA_BlockParry* InAbility);
	void SetActiveBowAbility(UGA_RangedBow* InAbility);
	void SetActiveDodgeAbility(UGA_Dodge* InAbility);
	void SetActiveFieldCraftAbility(UGA_FieldCraft* InAbility);
	void SetActiveConsumeAbility(UGA_ConsumeItem* InAbility);
	FName PeekPendingConsumeItemId() const { return PendingConsumeItemId; }
	FName ConsumePendingConsumeItemId();
	void SetLastCombatEventSummary(const FString& InSummary);
	void NotifyBowShotReleased();
	void NotifyThrowWeaponStarted(float WindupSec, float RecoverySec);
	void NotifyTrapDeployStarted(float DurationSeconds = TrapDeployDurationSeconds);
	void NotifyCombatRecoil(float Intensity = 0.5f);
	void BeginMeleeAimAlignment(float DurationSeconds = 0.24f);
	void FinalizeMeleeAimAlignment();
	void RefreshMovementRotationPolicy();

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	float GetBowDrawAlpha() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	float GetBowDrawVisualProgress() const;

	/** Computes live shipping-safe ballistic arc + impact point whenever RecurveBow/ImprovisedSling is aimed or drawn.
	 */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	bool ComputeLiveBallisticPreview(FCornucopiaBallisticPreview& OutPreview) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	float GetBowReleaseAlpha() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	ECornucopiaAnimWeaponGroup ResolveAnimWeaponGroup() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	EMeleeAnimStyle ResolveMeleeAnimStyle() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	ERangedAnimState GetRangedAnimState() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	float GetRangedHoldTimeSeconds() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	FVector GetBowStringNockWorldLocation() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	FVector GetPolearmLeadHandWorldLocation() const;

	/** Phase 6: Wall-avoidance pullback alpha (0..1) and Component-Space ik_hand_gun retraction offset. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|IK")
	float GetWallPullbackAlpha() const { return WallPullbackAlpha; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|IK")
	FVector GetWallPullbackOffsetCS() const { return WallPullbackOffsetCS; }

	/** Phase 6: World-space off-hand Grip_Secondary and Aim_Ref targets from StaticMesh sockets / WeaponGripManifest.
	 */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|IK")
	FVector GetEquippedWeaponSecondaryGripWorldLocation() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|IK")
	FVector GetEquippedWeaponAimRefWorldLocation() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	float GetCombatRecoilAlpha() const { return CombatRecoilAlpha; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	bool IsDeployingTrap() const { return TrapDeployRemainingSeconds > 0.0f; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	float GetTrapDeployProgress() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	EMeleeAttackPhase GetMeleeAttackPhase() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	float GetMeleeAttackPhaseAlpha() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	float GetMeleeSwingProgress() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	bool IsHeavyMeleeAttack() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	EMeleeSwingDirection GetMeleeSwingDirection() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	float GetParryWindowAlpha() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	bool IsThrowingWeapon() const { return ThrowAnimRemainingSeconds > 0.0f; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	float GetThrowAnimationProgress() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Locomotion")
	bool IsStrafeOriented() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	bool IsBlocking() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	bool IsParryWindowActive() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	bool IsAttacking() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	bool IsBowDrawing() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	bool IsDodging() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	bool IsPoiseBroken() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	bool IsParryStaggered() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	bool IsSnared() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Crafting")
	bool IsCrafting() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Survival")
	bool IsConsuming() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Survival")
	float GetConsumeProgress() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Survival")
	FString GetActiveConsumeLabel() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	double GetLastCombatEventWorldTime() const { return LastCombatEventWorldTime; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	FString FormatCombatSummary() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	const FString& GetLastCombatEventSummary() const { return LastCombatEventSummary; }

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Combat")
	void SetIsTrainingDummy(bool bInDummy) { bIsTrainingDummy = bInDummy; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	bool IsTrainingDummy() const { return bIsTrainingDummy; }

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

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|State")
	void SetTributeId(int32 InTributeId);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|State")
	void SetTributeIdentity(int32 InTributeId, int32 InDistrictNumber, ETributeBodyVariant InBodyVariant);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|State")
	int32 GetTributeId() const { return TributeId; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|State")
	int32 GetDistrictNumber() const { return DistrictNumber; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|State")
	ETributeBodyVariant GetBodyVariant() const { return BodyVariant; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|State")
	FString GetDistrictLabel() const { return CornucopiaRoster::FormatDistrictLabel(DistrictNumber); }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|State")
	FString GetBodyVariantName() const { return FString(CornucopiaRoster::BodyVariantToString(BodyVariant)); }

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI")
	void SetIsAISimulatedTribute(bool bInAISimulated);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	bool IsAISimulatedTribute() const { return bIsAISimulatedTribute; }

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI")
	void SetAISignificanceTier(EAISignificanceTier NewTier);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	EAISignificanceTier GetAISignificanceTier() const { return CurrentAISignificanceTier; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Podium")
	APodiumActor* GetAssignedPodium() const { return AssignedPodium.Get(); }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Camera")
	ETributeCameraMode GetCameraMode() const { return CameraMode; }
	bool IsAiming() const { return bIsAiming; }
	void RestoreCameraAfterRangedDraw();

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

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|Combat")
	FOnTributeWeaponChanged OnWeaponChanged;

protected:
	/** Optional GASP Manny/Quinn skeletal mesh soft path hydrated locally via Content/External/MANIFEST.json. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Visuals")
	FSoftObjectPath PreferredGASPSkeletalMeshPath;

	/** Optional GASP PoseSearch AnimBP class soft path hydrated locally. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Visuals")
	FSoftClassPath PreferredGASPAnimBlueprintClass;

	/** Optional 5-archetype weapon AnimMontages authored on BP_TributeCharacter ([M2.03]). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Combat|Animation")
	TMap<ECornucopiaWeaponArchetype, FTributeWeaponMontages> WeaponMontages;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Combat|Animation")
	TObjectPtr<UAnimMontage> BlockMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Combat|Animation")
	TObjectPtr<UAnimMontage> HitReactMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Combat|Animation")
	TObjectPtr<UAnimMontage> ParryStaggerMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Combat|Animation")
	TObjectPtr<UAnimMontage> DodgeMontage;

	/** OTS spring-arm socket offset in cm (§2.1 default: (0, 48, 62)). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Camera")
	FVector CameraSocketOffsetCm = FVector(0.0f, 48.0f, 62.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Camera")
	float CameraInterpSpeed = 12.0f;

private:
	void ConfigureComponentsForControlMode(bool bIsAIControlled);
	void TryHydrateCharacterMesh();
	void InitializeCharacterAppearanceMaterials();
	void BuildTributeUniformAccessories();
	void DestroyTributeUniformAccessories();
	void BuildDistrictJerseyPlates();
	void DestroyDistrictJerseyPlates();
	void UpdateJerseyAndAccessoryTierVisibility();
	void BuildFallbackSilhouetteMesh();
	void UpdateFallbackVisualPose(float DeltaSeconds);
	void UpdateCameraTargets(float DeltaSeconds);
	void UpdateLocomotionAndGait(float DeltaSeconds);
	void UpdateSlide(float DeltaSeconds);
	void UpdateMantle(float DeltaSeconds);
	void UpdateBloodTrailDecals(float DeltaSeconds);
	void SpawnBloodDecalAtGround(bool bIsHitBurst = false);
	void TickCombat(float DeltaSeconds);
	void CreateOrUpdateEquippedWeaponVisual();
	void DestroyEquippedWeaponVisual();
	void UpdateBowStringAndArrowVisual(float DrawAlpha, bool bShowNockedArrow);
	void UpdateWeaponVisualPose(float DeltaSeconds);
	void UpdateMeleeAimAlignment(float DeltaSeconds);
	void ClearCombatHitStop();
	void StartSlide();
	void StopSlide();
	void ExecuteJumpOrCoyote(bool bAllowCoyote);
	void OnCombatStrafeTagChanged(const FGameplayTag Tag, int32 NewCount);
	void ApplyPodiumLockState(bool bLocked);
	void OnPodiumLockedTagChanged(const FGameplayTag Tag, int32 NewCount);
	void HandleOutOfHealth(AActor* InstigatorActor, AActor* CauserActor, const FGameplayTag& DamageSourceTag,
	                       float LethalDamage);
	void InitializeDeathRagdoll(AActor* ThreatSource);
	void UpdateDeadRagdollSettling(float DeltaSeconds);
	void FreezeSettledRagdoll();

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

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Inventory",
	          meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInventoryComponent> InventoryComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Crafting",
	          meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UCraftingComponent> CraftingComponent;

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

	// Lightweight bone-attached tactical arena uniform accessories (0 tick, NoCollision, no dynamic shadows)
	UPROPERTY(Transient)
	TObjectPtr<UDynamicMeshComponent> UniformVestMesh;

	UPROPERTY(Transient)
	TObjectPtr<UDynamicMeshComponent> UniformBeltMesh;

	UPROPERTY(Transient)
	TObjectPtr<UDynamicMeshComponent> UniformBracerLeftMesh;

	UPROPERTY(Transient)
	TObjectPtr<UDynamicMeshComponent> UniformBracerRightMesh;

	UPROPERTY(Transient)
	TObjectPtr<UDynamicMeshComponent> UniformHeadgearMesh;

	// High-contrast Back & Front District Number (01-12) jersey plates attached to spine_03 (NoCollision, 0 tick,
	// distance-culled & hidden for Tier-2 offscreen bots)
	UPROPERTY(Transient)
	TObjectPtr<UDynamicMeshComponent> DistrictJerseyBackMesh;

	UPROPERTY(Transient)
	TObjectPtr<UDynamicMeshComponent> DistrictJerseyFrontMesh;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> UniformBaseGearMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> UniformAccentGearMaterial;

	int32 BuiltUniformVariantId = INDEX_NONE;
	int32 BuiltJerseyDistrictNumber = INDEX_NONE;
	bool bBuiltJerseyForCustomMesh = false;
	FSoftObjectPath ResolvedCharacterMeshPath;
	bool bUsingCustomBlenderMesh = false;

	UPROPERTY(Transient)
	TWeakObjectPtr<APodiumActor> AssignedPodium;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|State", meta = (AllowPrivateAccess = "true"))
	int32 TributeId = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|State", meta = (AllowPrivateAccess = "true"))
	int32 DistrictNumber = 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|State", meta = (AllowPrivateAccess = "true"))
	ETributeBodyVariant BodyVariant = ETributeBodyVariant::Male_A;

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

	// Input intent & movement polish buffers ([M2.03b])
	bool bWantsToSprint = false;
	bool bWalkModeToggled = false;
	bool bIsAiming = false;
	bool bJumpHeldForMantle = false;
	bool bHasJumpedSinceGrounded = false;
	FVector2D LastMoveInput2D = FVector2D::ZeroVector;
	float MoveInputFreshTimer = 0.0f;
	float JumpBufferRemaining = 0.0f;
	float CoyoteTimeRemaining = 0.0f;
	float CrouchBufferRemaining = 0.0f;
	float CrouchCameraHeightOffsetZ = 0.0f;

	// Lifecycle / lock flags
	bool bAwaitingArenaGeneration = false;
	bool bPodiumLocked = false;
	bool bIsDead = false;
	bool bRagdollSettling = false;
	bool bRagdollFrozen = false;
	float RagdollElapsedSeconds = 0.0f;
	float RagdollCalmSeconds = 0.0f;
	float LastRagdollDampingRampTime = 0.0f;
	bool bIsTrainingDummy = false;
	bool bIsAISimulatedTribute = false;
	EAISignificanceTier CurrentAISignificanceTier = EAISignificanceTier::Tier0_Full60Hz;
	FDelegateHandle PodiumLockedTagDelegateHandle;
	FDelegateHandle BlockingTagDelegateHandle;
	FDelegateHandle BowDrawingTagDelegateHandle;
	FDelegateHandle OutOfHealthDelegateHandle;

	// [M2.03] Equipped weapon, ammo, visual mesh, hit-stop, and active combat abilities
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat", meta = (AllowPrivateAccess = "true"))
	FName EquippedWeaponId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat", meta = (AllowPrivateAccess = "true"))
	ECornucopiaWeaponArchetype EquippedWeaponArchetype = ECornucopiaWeaponArchetype::Unarmed;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat", meta = (AllowPrivateAccess = "true"))
	FItemDataRow EquippedWeaponRow;

	UPROPERTY(Transient)
	TObjectPtr<UDynamicMeshComponent> EquippedWeaponMesh;

	/** Cooked Blender /Game/Cornucopia/Weapons/SM_* mesh (child of EquippedWeaponMesh); procedural silhouette is the
	 * fallback. */
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> EquippedWeaponStaticMesh;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> EquippedWeaponSkeletalMesh;

	FVector EquippedWeaponStaticMeshBaseLoc = FVector::ZeroVector;
	FRotator EquippedWeaponStaticMeshBaseRot = FRotator::ZeroRotator;
	bool bUsingManifestWeaponSocket = false;

	void UpdateWeaponWallAvoidance(float DeltaSeconds);
	float WallPullbackAlpha = 0.0f;
	FVector WallPullbackOffsetCS = FVector::ZeroVector;

	UPROPERTY(Transient)
	TObjectPtr<UDynamicMeshComponent> BowStringMesh;

	UPROPERTY(Transient)
	TObjectPtr<UDynamicMeshComponent> DrawnArrowMesh;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> EquippedWeaponMaterials;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> DrawnArrowMaterials;

	float LastBowStringDrawAlpha = -1.0f;

	TMap<FName, int32> AmmoCounts;
	FString LastCombatEventSummary;

	TWeakObjectPtr<UGA_MeleeAttack> ActiveMeleeAbility;
	TWeakObjectPtr<UGA_BlockParry> ActiveBlockParryAbility;
	TWeakObjectPtr<UGA_RangedBow> ActiveBowAbility;
	TWeakObjectPtr<UGA_Dodge> ActiveDodgeAbility;
	TWeakObjectPtr<UGA_FieldCraft> ActiveFieldCraftAbility;
	TWeakObjectPtr<UGA_ConsumeItem> ActiveConsumeAbility;

	FFocusedInteractTarget CachedFocusedInteractTarget;
	float InteractScanCooldownRemaining = 0.0f;
	FName PendingConsumeItemId = NAME_None;
	double LastCombatEventWorldTime = -100.0;

	FTimerHandle HitStopTimerHandle;
	double HitStopEndWorldTime = -1.0;

	float BowReleaseFollowThroughRemaining = 0.0f;
	float ThrowAnimRemainingSeconds = 0.0f;
	float ThrowAnimTotalSeconds = 0.48f;
	float TrapDeployRemainingSeconds = 0.0f;
	float TrapDeployTotalSeconds = TrapDeployDurationSeconds;
	float CombatRecoilAlpha = 0.0f;
	float FootstepNoiseAccumulator = 0.0f;
	float TargetMeleeAimYaw = 0.0f;
	float MeleeAimAlignRemaining = 0.0f;
	bool bMeleeAimAlignActive = false;
	bool bPendingHeavyAttack = false;
	bool bPendingTapParryOnly = false;
	bool bRangedAimHoldStarted = false;
	int32 MeleeComboIndex = 0;
	void UpdateAllianceBodyTint(float DeltaSeconds);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> AllianceTintMaterials;

	TArray<FName> AllianceTintParamNames;
	float AllianceTintRefreshCooldown = 0.0f;
	int32 LastAllianceTintState = -1;
	bool bAllianceMaterialsInitialized = false;
	int32 WeaponCycleIndex = -1;
};

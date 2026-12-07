#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemInterface.h"
#include "GameFramework/Character.h"
#include "GameplayTagContainer.h"
#include "MuttationCharacter.generated.h"

class ATributeCharacter;
class UDynamicMeshComponent;
class UMaterialInstanceDynamic;
class UTributeAbilitySystemComponent;
class UTributeAttributeSet;

/**
 * Fast predatory Capitol Muttation Hound spawned in packs of 3 by UGamemakerDirectorSubsystem (GM_MuttationPack):
 *  - Hunts stalled/camped living tributes within PursuitRadiusMeters (default 110 m) at 710 cm/s.
 *  - Executes lethal bite lunges via GAS (Damage.Hazard.Muttation + Bleed) without ever corrupting AliveTributeCount.
 *  - Implements IAbilitySystemInterface (75 HP) so tributes can fight back and slay hounds with melee/bows/spears.
 */
UCLASS()
class CORNUCOPIA_API AMuttationCharacter : public ACharacter, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	static constexpr float DefaultMaxHealth = 75.0f;
	static constexpr float DefaultPursuitSpeedCmPerSec = 710.0f;
	static constexpr float BiteRangeCm = 185.0f;
	static constexpr float BiteCooldownSeconds = 0.90f;

	AMuttationCharacter();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Gamemaker")
	void InitializeHound(int32 InPackIndex, float InDurationSeconds, float InPursuitRadiusMeters, float InBiteDamage,
	                     ATributeCharacter* InPreferredTarget = nullptr);

	/** Executes one immediate bite if CurrentTarget (or OverrideTarget) is within BiteRangeCm. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Gamemaker")
	bool TryExecuteBite(ATributeCharacter* OverrideTarget = nullptr);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	bool IsDead() const { return bIsDead; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	ATributeCharacter* GetCurrentTargetTribute() const { return CurrentTarget.Get(); }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	int32 GetPackIndex() const { return PackIndex; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	int32 GetTotalBitesLanded() const { return TotalBitesLanded; }

private:
	void BuildProceduralHoundMesh();
	static bool IsValidLivingTributeTarget(const ATributeCharacter* Tribute);
	ATributeCharacter* SelectBestLivingTarget() const;
	void DrivePursuitMovement(ATributeCharacter* Target, float DeltaSeconds);
	void HandleOutOfHealth(AActor* InstigatorActor, AActor* CauserActor, const FGameplayTag& DamageSourceTag,
	                       float LethalDamage);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|GAS", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UTributeAbilitySystemComponent> AbilitySystemComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|GAS", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UTributeAttributeSet> AttributeSet;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Visuals", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UDynamicMeshComponent> HoundVisualMesh;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> HoundMaterials;

	UPROPERTY(Transient)
	TWeakObjectPtr<ATributeCharacter> CurrentTarget;

	FDelegateHandle OutOfHealthDelegateHandle;

	int32 PackIndex = 0;
	float LifetimeDurationSeconds = 90.0f;
	float ElapsedSeconds = 0.0f;
	float PursuitRadiusMeters = 110.0f;
	float BiteDamage = 18.0f;
	float BiteCooldownRemaining = 0.0f;
	float TargetScanCooldownRemaining = 0.0f;
	float NavRepathCooldownRemaining = 0.0f;
	float LedgeJumpCooldownRemaining = 0.0f;
	float StuckCheckElapsed = 0.0f;
	FVector LastProgressCheckLocation = FVector::ZeroVector;
	FVector LastNavMoveGoal = FVector::ZeroVector;
	int32 LateralDodgeCounter = 0;
	float PostDeathDespawnTimer = 0.0f;
	int32 TotalBitesLanded = 0;
	bool bIsDead = false;
	bool bInitialized = false;
	bool bProgressAnchorInitialized = false;
};

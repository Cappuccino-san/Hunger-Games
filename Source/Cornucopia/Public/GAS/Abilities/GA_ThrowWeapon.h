#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "Core/CornucopiaTypes.h"
#include "Data/CornucopiaDataRows.h"
#include "GA_ThrowWeapon.generated.h"

/**
 * Ballistic recoverable throw GAS ability for Spears, Combat Knives, and Sling Stones (§2.1 / [M2.03]):
 *  - Hunting / Improvised Spear: 3400 cm/s, 1.0x gravity, 100% recoverable world/corpse stick
 *  - Combat Knife: 4200 cm/s, 1.0x gravity, 100% recoverable world/corpse stick
 *  - Sling Stone / Rock: 3000 cm/s, 1.0x gravity, non-recoverable impact
 */
UCLASS()
class CORNUCOPIA_API UGA_ThrowWeapon : public UGameplayAbility
{
	GENERATED_BODY()

public:
	// §2.1 Exact Thrown Ballistic Speeds
	static constexpr float SpearThrowSpeedCmPerSec = 3400.0f;
	static constexpr float KnifeThrowSpeedCmPerSec = 4200.0f;
	static constexpr float RockThrowSpeedCmPerSec = 3000.0f;
	static constexpr float ThrowWindupSeconds = 0.18f;
	static constexpr float ThrowRecoverySeconds = 0.24f;
	static constexpr float ThrownSpearDamageMultiplier = 1.25f;
	static constexpr float ThrownKnifeDamageMultiplier = 1.10f;

	UGA_ThrowWeapon();

	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	                                const FGameplayTagContainer* SourceTags = nullptr,
	                                const FGameplayTagContainer* TargetTags = nullptr,
	                                FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	                             const FGameplayAbilityActivationInfo ActivationInfo,
	                             const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	                        const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility,
	                        bool bWasCancelled) override;

private:
	void ReleaseThrownProjectile();
	void FinishThrowRecovery();

	FTimerHandle ThrowTimerHandle;

	FItemDataRow ThrownItemRow;
	FName ThrownItemId = NAME_None;
	ECornucopiaWeaponArchetype ThrownArchetype = ECornucopiaWeaponArchetype::Unarmed;
	bool bThrowingAmmoStone = false;
	bool bProjectileSpawned = false;
};

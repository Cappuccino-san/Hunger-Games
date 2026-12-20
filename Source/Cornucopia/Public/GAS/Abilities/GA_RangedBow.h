#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "Core/CornucopiaTypes.h"
#include "Data/CornucopiaDataRows.h"
#include "GA_RangedBow.generated.h"

class ATributeCharacter;

/**
 * Ballistic Recurve Bow & Improvised Sling draw/release GAS ability (§2.1 / §2.2 / [M2.03]):
 *  - Recurve Bow: 0.25 s min draw / 1.15 s full draw (-20% draw speed when BodyTemp < 35 C Hypothermia),
 *    2800 -> 7400 cm/s arrow velocity, 1.0x gravity, 9.0/s draw stamina drain scaled by BowDrawStaminaCost [0.85, 1.15]
 *  - Improvised Sling: 0.25 s min / 0.85 s full spin-up, 1600 -> 3000 cm/s stone velocity, 1.0x gravity
 *  - Transitions ATributeCharacter to ETributeCameraMode::BowADS (115 cm arm / 60 deg FOV) during draw
 *  - Computes deterministic trajectory preview points and spawns ACornucopiaProjectile on release
 */
UCLASS()
class CORNUCOPIA_API UGA_RangedBow : public UGameplayAbility
{
	GENERATED_BODY()

public:
	// §2.1 Exact Bow & Sling Ballistic Constants
	static constexpr float MinDrawTimeSeconds = 0.25f;
	static constexpr float BowFullDrawTimeSeconds = 1.15f;
	static constexpr float SlingFullDrawTimeSeconds = 0.85f;
	static constexpr float HypothermiaDrawSpeedFactor = 0.80f;

	static constexpr float BowMinSpeedCmPerSec = 2800.0f;
	static constexpr float BowFullSpeedCmPerSec = 7400.0f;
	static constexpr float SlingMinSpeedCmPerSec = 1600.0f;
	static constexpr float SlingFullSpeedCmPerSec = 3000.0f;

	static constexpr float BowBaseStaminaDrainPerSec = 9.0f;
	static constexpr float SlingBaseStaminaDrainPerSec = 10.0f;
	static constexpr float MinDrawDamageScale = 0.45f;

	UGA_RangedBow();

	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	                                const FGameplayTagContainer* SourceTags = nullptr,
	                                const FGameplayTagContainer* TargetTags = nullptr,
	                                FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	                             const FGameplayAbilityActivationInfo ActivationInfo,
	                             const FGameplayEventData* TriggerEventData) override;

	virtual void InputReleased(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	                           const FGameplayAbilityActivationInfo ActivationInfo) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	                        const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility,
	                        bool bWasCancelled) override;

	/** Driven every frame while State.BowDrawing is active to advance draw tension, stamina drain, and preview arc. */
	void TickBowDraw(float DeltaSeconds);

	/** Releases the nocked arrow or slung stone (or cancels cleanly if below 0.25 s min draw). */
	void ReleaseShot();

	float GetCurrentDrawAlpha() const { return CurrentDrawAlpha; }
	float GetDrawVisualProgress() const
	{
		return FMath::Clamp(DrawElapsedSeconds / FMath::Max(0.05f, EffectiveFullDrawSeconds), 0.0f, 1.0f);
	}
	float GetDrawElapsedSeconds() const { return DrawElapsedSeconds; }
	float GetFullDrawHoldSeconds() const { return FullDrawHoldSeconds; }
	ERangedAnimState GetRangedAnimState() const;
	const TArray<FVector>& GetTrajectoryPreviewPoints() const { return CachedTrajectoryPreview; }

	/** Per-weapon ballistic tuning (draw time, launch speed, gravity, firing noise, recoverability). */
	struct FRangedWeaponProfile
	{
		float FullDrawSeconds = BowFullDrawTimeSeconds;
		float MinSpeedCmPerSec = BowMinSpeedCmPerSec;
		float FullSpeedCmPerSec = BowFullSpeedCmPerSec;
		float GravityScale = 1.0f;
		float NoiseRadiusCm = 1800.0f;
		float NoiseLoudness = 1.0f;
		bool bRecoverable = true;
		bool bPlayLoudReleaseAudio = true;
	};

	/** Resolves the ballistic profile for a weapon: RecurveBow, ImprovisedSling, WPN_Slingshot (faster/higher
	 * velocity), WPN_Blowgun (silent, flat, fast dart). */
	static FRangedWeaponProfile ResolveRangedProfile(FName WeaponId, ECornucopiaWeaponArchetype Archetype);

	/** Shipping-safe static launch solver shared by live projectile firing and HUD ballistic trajectory preview. */
	static FVector ComputeLaunchOriginAndVelocityForTribute(const ATributeCharacter* Tribute,
	                                                        ECornucopiaWeaponArchetype Archetype, float DrawAlpha,
	                                                        FVector& OutLaunchOrigin, FName WeaponId = NAME_None);

private:
	void FireBallisticProjectile(ATributeCharacter* Tribute);
	FVector ComputeLaunchOriginAndVelocity(const ATributeCharacter* Tribute, float DrawAlpha,
	                                       FVector& OutLaunchOrigin) const;

	FItemDataRow ActiveWeaponRow;
	FName ActiveWeaponId = NAME_None;
	FName RequiredAmmoId = NAME_None;
	ECornucopiaWeaponArchetype ActiveArchetype = ECornucopiaWeaponArchetype::RecurveBow;
	ECornucopiaAnimWeaponGroup ActiveAnimWeaponGroup = ECornucopiaAnimWeaponGroup::RecurveBow;

	float DrawElapsedSeconds = 0.0f;
	float FullDrawHoldSeconds = 0.0f;
	float CurrentDrawAlpha = 0.0f;
	float EffectiveFullDrawSeconds = BowFullDrawTimeSeconds;
	FRangedWeaponProfile ActiveProfile;
	float PendingStaminaDrainAccumulator = 0.0f;
	bool bShotReleased = false;

	TArray<FVector> CachedTrajectoryPreview;
};

#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemComponent.h"
#include "Core/CornucopiaTypes.h"
#include "GameplayTagContainer.h"
#include "TributeAbilitySystemComponent.generated.h"

class UDataTable;
class UGameplayEffect;
class UTributeAttributeSet;

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FBiomeEnvironmentSample
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Survival")
	EBiomeArchetype BiomeType = EBiomeArchetype::DensePineForest;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Survival")
	float AmbientTempC = 18.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Survival")
	float HydrationDrainMult = 1.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Survival")
	float StandardToxicWaterChance = 0.15f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Survival")
	float QuarterQuellToxicWaterChance = 0.75f;
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FWaterConsumptionResult
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Survival")
	bool bWasToxic = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Survival")
	EBiomeArchetype BiomeType = EBiomeArchetype::DensePineForest;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Survival")
	float ToxicityRollChance = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Survival")
	float AppliedHydrationDelta = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Survival")
	float AppliedToxicityDelta = 0.0f;
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FCombatDamageResult
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	bool bApplied = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	bool bWasDodged = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	bool bWasParried = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	bool bWasBlocked = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	bool bBrokeBlock = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	bool bCausedPoiseBreak = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	bool bWasLethal = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	float FinalHealthDamage = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	float BoneMultiplier = 1.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	FName HitBoneName = NAME_None;
};

/**
 * Custom GAS AbilitySystemComponent for Project Cornucopia (§1.1 / §1.5 #5 / §2.2 / [M2.01]):
 *  - Owns runtime periodic Vitals/Toxicity decay GameplayEffect (Period = 0.25 s, backed by UMMC_VitalsDecay)
 *  - Routes combat, hazard, and survival damage through UExecCalc_CombatDamage
 *  - Enforces Tribute Token tag-stacking guards (max 1 active Token.* effect per tribute)
 *  - Manages timed State.Exhausted (2.0 s) & State.PoiseBroken (1.4 s) states and Stamina/Poise regen delays
 *  - Performs biome-weighted Standard24 vs. QuarterQuell48 untreated-water toxicity rolls
 */
UCLASS()
class CORNUCOPIA_API UTributeAbilitySystemComponent : public UAbilitySystemComponent
{
	GENERATED_BODY()

public:
	static constexpr float VitalsTickPeriodSeconds = 0.25f;
	static constexpr int32 VitalsStaggerSlotCount = 48;
	static constexpr int32 VitalsStaggerFrameSpan = 15; // Spread 48 bots across 15 frames (~0.25 s @ 60 FPS)
	static constexpr float StaminaRegenDelaySeconds = 1.2f;
	static constexpr float PoiseRegenDelaySeconds = 2.5f;
	static constexpr float ExhaustedDurationSeconds = 2.0f;
	static constexpr float PoiseBrokenDurationSeconds = 1.4f;
	static constexpr float ParryStaggerDurationSeconds = 1.2f;
	static constexpr float SnaredDurationSeconds = 2.5f;
	static constexpr float ParryStaminaRestoreAmount = 22.0f;
	static constexpr float InCombatDurationSeconds = 6.0f;
	static constexpr float UntreatedWaterHydrationRestore = 30.0f;
	static constexpr float UntreatedWaterToxicitySpike = 35.0f;

	UTributeAbilitySystemComponent();

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
	                           FActorComponentTickFunction* ThisTickFunction) override;

	/** Grants all default [M2.03] combat GAS abilities once (Melee, Block/Parry, Bow/Sling, Throw, Dodge). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Combat")
	void GrantDefaultCombatAbilities();

	/** Starts the infinite periodic Vitals/Toxicity decay GameplayEffect (0.25 s period), staggered by TributeId.
	 * Idempotent. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|GAS")
	void StartVitalsDecayEffect();

	/** Deterministically phase-staggers the periodic 0.25 s Vitals Decay timer by TributeId to avoid 48-bot lockstep
	 * spikes (immune to long load/scatter frames via GFrameCounter). */
	void ApplyVitalsDecayStaggerForTributeId(int32 InTributeId);

	/** Advances frame-based staggered vitals start (safe to invoke from UAISignificanceSubsystem even on Tier-2 bots).
	 */
	void TickPendingVitalsDecayStart();

	bool IsPendingVitalsDecayStart() const { return bPendingStaggeredVitalsStart; }

	/** Computes the deterministic [0, VitalsTickPeriodSeconds) phase delay for a given TributeId (0.0 s for ID <= 0).
	 */
	static float ComputeVitalsStaggerDelaySeconds(int32 InTributeId);

	/** Stops the periodic Vitals/Toxicity decay GameplayEffect (e.g. on elimination). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|GAS")
	void StopVitalsDecayEffect();

	/**
	 * Applies combat, hazard, or survival damage through UExecCalc_CombatDamage with full bone-zone,
	 * poise-break vulnerability, block/parry, dodge i-frames, and token resistance evaluation.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|GAS")
	bool ApplyDamageViaGAS(float BaseDamage, FGameplayTag DamageTag, AActor* InstigatorActor = nullptr,
	                       AActor* CauserActor = nullptr, float PoiseDamage = 0.0f, float BleedApply = 0.0f,
	                       float ToxicityApply = 0.0f, FName HitBoneName = NAME_None);

	/** Extended combat damage routing returning parry/block/dodge/poise-break/lethal outcomes for hit-stop & feedback.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Combat")
	FCombatDamageResult ApplyCombatDamageViaGAS(float BaseDamage, FGameplayTag DamageTag,
	                                            AActor* InstigatorActor = nullptr, AActor* CauserActor = nullptr,
	                                            float PoiseDamage = 0.0f, float BleedApply = 0.0f,
	                                            float ToxicityApply = 0.0f, FName HitBoneName = NAME_None);

	/** Instant stamina spend helper (e.g. slide, heavy attack, bow draw) that also resets the 1.2 s regen delay. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|GAS")
	bool ConsumeStamina(float Amount);

	/** Restores or adjusts a survival vital cleanly through GAS. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|GAS")
	void ApplyInstantVitalDelta(float HealthDelta, float StaminaDelta, float HydrationDelta, float NutritionDelta,
	                            float BleedDelta, float ToxicityDelta);

	/**
	 * Drinks untreated water at WorldLocation: restores +30 Hydration and performs a biome-weighted
	 * Standard24 vs. QuarterQuell48 toxicity roll (adding +35 Toxicity on contaminated water per §2.2).
	 */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Survival")
	FWaterConsumptionResult ConsumeUntreatedWater(const FVector& WorldLocation);

	/** Queries biome ambient temperature, hydration drain multiplier, and water toxicity odds at WorldLocation. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Survival")
	FBiomeEnvironmentSample SampleBiomeEnvironmentAtLocation(const FVector& WorldLocation) const;

	// --- Token Stacking Guard (§1.5 Failure Mode #5; consumed by M2.02 UTributeTokenComponent) ---
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Tokens")
	int32 GetEquippedTokenTagCount() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Tokens")
	bool HasEquippedTokenTag() const { return GetEquippedTokenTagCount() > 0; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Tokens")
	FGameplayTag GetActiveTokenTag() const { return ActiveTokenTag; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Tokens")
	int32 GetActiveTokenStackCount() const;

	FActiveGameplayEffectHandle GetActiveTokenEffectHandle() const { return ActiveTokenEffectHandle; }

	bool RegisterActiveTokenEffect(FActiveGameplayEffectHandle Handle, FGameplayTag TokenTag);
	void ClearActiveTokenEffect();

	// --- Timed State & Regen Delay Hooks ---
	void NotifyStaminaSpent();
	void NotifyPoiseHit();
	void NotifyDamageTaken(float DamageAmount, const FGameplayTag& DamageTag);
	void NotifyBleedApplied();
	void TriggerExhaustedState();
	void TriggerPoiseBrokenState();
	void TriggerParryStaggerState(float DurationSeconds = ParryStaggerDurationSeconds);
	void TriggerSnaredState(float DurationSeconds = SnaredDurationSeconds);
	void HandleSuccessfulParryAgainst(AActor* ParriedAttacker);
	void BreakActiveBlock();
	void NotifyCombatEngagement();

	bool IsStaminaRegenDelayElapsed() const;
	bool IsPoiseRegenDelayElapsed() const;

	/** Tracks ref-counted hazard sources (storm edge, firestorm, toxic fog, acid squall) for State.InHazard. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Hazards")
	void SetHazardSourceOverlap(UObject* HazardSource, bool bIsOverlapping);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Hazards")
	bool IsInAnyHazard() const;

	/** Optional clothing (+deg C) and nearby fire warmth (+deg C) offsets read by UMMC_VitalsDecay. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Survival")
	void SetThermalModifiers(float InClothingModC, float InFireProximityC);

	float GetClothingThermalModC() const { return ClothingThermalModC; }
	float GetFireProximityThermalModC() const { return FireProximityThermalModC; }
	float GetLastDamageWorldTime() const { return LastDamageWorldTime; }
	float GetLastInterruptingDamageWorldTime() const { return LastInterruptingDamageWorldTime; }
	float GetLastBleedAppliedWorldTime() const { return LastBleedAppliedWorldTime; }

	// --- PIE Debug Helpers ---
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Debug")
	bool DebugSetVitalByName(FName VitalName, float NewValue);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Debug")
	FString FormatVitalsSummary() const;

private:
	void EnsureEffectTemplatesCreated();
	void ApplyVitalsDecayEffectNow();
	void ClearExhaustedState();
	void ClearPoiseBrokenState();
	void ClearParryStaggerState();
	void ClearSnaredState();
	void ClearInCombatState();
	const UTributeAttributeSet* GetTributeAttributes() const;

	UPROPERTY(Transient)
	TObjectPtr<UGameplayEffect> VitalsDecayEffectTemplate;

	UPROPERTY(Transient)
	TObjectPtr<UGameplayEffect> CombatDamageEffectTemplate;

	UPROPERTY(Transient)
	TObjectPtr<UDataTable> CachedBiomeTable;

	FBiomeEnvironmentSample CachedBiomeSamples[5];
	bool bBiomeSamplesCached = false;

	FActiveGameplayEffectHandle ActiveVitalsDecayHandle;
	FActiveGameplayEffectHandle ActiveTokenEffectHandle;
	FGameplayTag ActiveTokenTag;

	FTimerHandle VitalsStaggerTimerHandle;
	FTimerHandle ExhaustedTimerHandle;
	FTimerHandle PoiseBrokenTimerHandle;
	FTimerHandle ParryStaggerTimerHandle;
	FTimerHandle SnaredTimerHandle;
	FTimerHandle InCombatTimerHandle;

	int32 AppliedVitalsStaggerTributeId = INDEX_NONE;
	uint64 PendingVitalsStartFrame = 0;
	bool bPendingStaggeredVitalsStart = false;
	bool bVitalsDecayRequested = false;
	bool bDefaultCombatAbilitiesGranted = false;

	double LastStaminaSpendWorldTime = -100.0;
	double LastPoiseHitWorldTime = -100.0;
	double LastDamageWorldTime = -100.0;
	double LastInterruptingDamageWorldTime = -100.0;
	double LastBleedAppliedWorldTime = -100.0;

	float ClothingThermalModC = 0.0f;
	float FireProximityThermalModC = 0.0f;

	TSet<TWeakObjectPtr<UObject>> ActiveHazardSources;
};

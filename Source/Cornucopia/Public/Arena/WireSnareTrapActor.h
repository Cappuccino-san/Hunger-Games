#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WireSnareTrapActor.generated.h"

class ATributeCharacter;
class UDynamicMeshComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UPrimitiveComponent;
class USphereComponent;
struct FHitResult;

/**
 * Deployable Wire Snare Trap (TRAP_Snare):
 *  - Lightweight procedural UDynamicMeshComponent coiled wire loop + ground anchor stakes, ground-snapped via
 *    ECC_WorldStatic trace, Tick disabled, bCanEverAffectNavigation = false.
 *  - Arms after ArmDelaySeconds (0.75 s) and springs shut when any non-allied living ATributeCharacter or
 *    AMuttationCharacter enters TriggerRadiusCm (~95 cm), ignoring the placer and their current allies.
 *  - Deals ~18 HP initial snare damage (Damage.Trap.Snare), applies +3.0 BleedRate, roots/snares the victim
 *    for ~2.5 s (State.Snared), logs WIRE SNARE SPRUNG, and disarms/destroys itself cleanly.
 */
UCLASS()
class CORNUCOPIA_API AWireSnareTrapActor : public AActor
{
	GENERATED_BODY()

public:
	static constexpr float DefaultDeployForwardDistanceCm = 110.0f;
	static constexpr float DefaultTriggerRadiusCm = 95.0f;
	static constexpr float DefaultArmDelaySeconds = 0.75f;
	static constexpr float DefaultSnareDamage = 18.0f;
	static constexpr float DefaultPoiseDamage = 100.0f;
	static constexpr float DefaultBleedRateApply = 3.0f;
	static constexpr float DefaultSnareRootDurationSeconds = 2.5f;

	AWireSnareTrapActor();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Initializes trap ownership, damage/bleed/root tuning, and starts the 0.75 s arming timer. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Trap")
	void InitializeTrap(ATributeCharacter* InPlacer, float InArmDelaySeconds = 0.75f, float InSnareDamage = 18.0f,
	                    float InBleedApply = 3.0f, float InRootDurationSeconds = 2.5f);

	/** Evaluates any currently overlapping or in-radius valid victims; returns true if the snare sprang. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Trap")
	bool TryTriggerOnNearbyVictims();

	/** Returns true if Candidate is an eligible living enemy tribute or muttation hound (ignores placer & allies). */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Trap")
	bool IsValidVictim(const AActor* Candidate) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Trap")
	bool IsArmed() const { return bIsArmed; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Trap")
	bool HasSprung() const { return bHasSprung; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Trap")
	ATributeCharacter* GetPlacer() const { return Placer.Get(); }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Trap")
	int32 GetPlacerTributeId() const { return PlacerTributeId; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Trap")
	AActor* GetLastSprungVictim() const { return LastSprungVictim.Get(); }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Trap")
	float GetTriggerRadiusCm() const { return TriggerRadiusCm; }

private:
	void BuildSnareVisualMesh(bool bSprungTight);
	bool TryApplyCookedSnareMesh(bool bSprungTight);

public:
	/** True when SM_TRAP_Snare is displayed instead of the procedural wire coil. */
	bool IsUsingCookedMesh() const;

private:
	void OnTrapArmed();
	void PollArmedOverlap();
	bool SpringTrapOnVictim(AActor* Victim);

	UFUNCTION()
	void HandleTriggerBeginOverlap(UPrimitiveComponent* OverlappedComp, AActor* OtherActor,
	                               UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep,
	                               const FHitResult& SweepResult);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Trap", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USphereComponent> TriggerSphere;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Trap", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UDynamicMeshComponent> SnareVisualMesh;

	/** Cooked Blender /Game/Cornucopia/Weapons/SM_TRAP_Snare (preferred over the procedural coil when staged). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Trap", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UStaticMeshComponent> SnareCookedMesh;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> SnareMaterials;

	UPROPERTY(Transient)
	TWeakObjectPtr<ATributeCharacter> Placer;

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> LastSprungVictim;

	FTimerHandle ArmTimerHandle;
	FTimerHandle ArmedPollTimerHandle;

	int32 PlacerTributeId = INDEX_NONE;
	float TriggerRadiusCm = DefaultTriggerRadiusCm;
	float ArmDelaySeconds = DefaultArmDelaySeconds;
	float SnareDamage = DefaultSnareDamage;
	float BleedApplyRate = DefaultBleedRateApply;
	float SnareRootDurationSeconds = DefaultSnareRootDurationSeconds;

	bool bIsArmed = false;
	bool bHasSprung = false;
	bool bInitialized = false;
};

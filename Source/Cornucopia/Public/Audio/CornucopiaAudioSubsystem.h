#pragma once

#include "CoreMinimal.h"
#include "Core/CornucopiaTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "CornucopiaAudioSubsystem.generated.h"

class ATributeCharacter;
class UAudioComponent;
class USoundAttenuation;
class USoundBase;
class USoundConcurrency;
enum class ETributeGait : uint8;

UENUM(BlueprintType)
enum class ECornucopiaAudioBucket : uint8
{
	Footsteps UMETA(DisplayName = "Footsteps (SC_Footsteps, Max 8)"),
	CombatFoley UMETA(DisplayName = "Combat Foley (SC_CombatFoley, Max 10)"),
	AmbientHazards UMETA(DisplayName = "Ambient & Hazards (SC_AmbientHazards, Max 6)"),
	GlobalPriority UMETA(DisplayName = "Global Priority Un-stealable (SC_GlobalPriority, Max 4)"),
	VoiceBowCraft UMETA(DisplayName = "Voice / Bow / Craft (Max 4)")
};

UENUM(BlueprintType)
enum class ECornucopiaSurfaceType : uint8
{
	PineNeedles UMETA(DisplayName = "Pine Needles / Forest Floor"),
	WaterShallow UMETA(DisplayName = "Shallow Water / River"),
	StoneRuins UMETA(DisplayName = "Stone / Highland Ruins"),
	ScorchedAsh UMETA(DisplayName = "Scorched Ash / Gravel"),
	MarshMud UMETA(DisplayName = "Misty Marsh / Mud")
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FCornucopiaAudioStats
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Audio")
	int32 ActiveTotalVoices = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Audio")
	int32 PeakTotalVoices = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Audio")
	int32 ActiveFootstepVoices = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Audio")
	int32 ActiveCombatVoices = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Audio")
	int32 ActiveHazardVoices = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Audio")
	int32 ActiveGlobalPriorityVoices = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Audio")
	int32 ActiveVoiceBowCraftVoices = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Audio")
	int32 TotalPlayRequests = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Audio")
	int32 TotalTier2MutedRequests = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Audio")
	int32 TotalVoiceEvictions = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Audio")
	int32 TotalCannonBoomsPlayed = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Audio")
	int32 TotalMatchStartCannonsPlayed = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Audio")
	int32 TotalCountdownTicksPlayed = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Audio")
	int32 TotalSponsorChimesPlayed = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Audio")
	int32 TotalWeaponImpactsPlayed = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Audio")
	int32 TotalBowReleasesPlayed = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Audio")
	int32 TotalFootstepsPlayed = 0;
};

/**
 * Audio Budget & MetaSounds Orchestration Subsystem (§1.5 #6 / §2.4 / [M4.03]):
 *  - Enforces the hard 32-voice cap under 48-tribute Quarter Quell combat via 4 USoundConcurrency buckets
 *    (SC_Footsteps=8, SC_CombatFoley=10, SC_AmbientHazards=6, SC_GlobalPriority=4 un-stealable) plus 4
 *    Voice/Bow/Craft headroom slots (8 + 10 + 6 + 4 + 4 = 32).
 *  - Guarantees Elimination Cannon Boom (MS_CannonBoom) and Silver Parachute Chime (MS_SponsorChime) remain
 *    100% audible under 48-bot saturation by never allowing lower buckets to steal GlobalPriority slots and
 *    evicting farthest low-priority voices if the 32-voice global ceiling is reached.
 *  - Mutes all live audio assets for Tier-2 offscreen AI bots (EAISignificanceTier::Tier2_AbstractedOffscreen).
 *  - Bridges surface/action decibel radii (including TOK_PineNeedleBrooch -15% CrouchNoiseRadius) to
 *    UAISense_Hearing perception cleanly and deterministically without touching gameplay RNG streams.
 */
UCLASS()
class CORNUCOPIA_API UCornucopiaAudioSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// §1.5 #6 & §2.4 Hard Voice Concurrency Ceilings
	static constexpr int32 MaxGlobalActiveVoices = 32;
	static constexpr int32 MaxFootstepVoices = 8;
	static constexpr int32 MaxCombatFoleyVoices = 10;
	static constexpr int32 MaxAmbientHazardVoices = 6;
	static constexpr int32 MaxGlobalPriorityVoices = 4; // Un-stealable (Cannon Boom + Sponsor Chime)
	static constexpr int32 MaxVoiceBowCraftVoices = 4;

	// Standard Action Hearing Radii (cm)
	static constexpr float WeaponImpactNoiseRadiusCm = 2400.0f;  // 24 m
	static constexpr float HeavyImpactNoiseRadiusCm = 3400.0f;   // 34 m
	static constexpr float SponsorChimeNoiseRadiusCm = 14000.0f; // 140 m

	// Canonical Content/Cornucopia/Audio Asset Paths — Cooked PCM USoundWaves (Shipping-guaranteed primary)
	static constexpr const TCHAR* MatchStartCannonSoundWavePath =
	    TEXT("/Game/Cornucopia/Audio/SW_MatchStartCannon.SW_MatchStartCannon");
	static constexpr const TCHAR* CannonBoomSoundWavePath = TEXT("/Game/Cornucopia/Audio/SW_CannonBoom.SW_CannonBoom");
	static constexpr const TCHAR* CountdownTickSoundWavePath =
	    TEXT("/Game/Cornucopia/Audio/SW_CountdownTick.SW_CountdownTick");
	static constexpr const TCHAR* SponsorChimeSoundWavePath =
	    TEXT("/Game/Cornucopia/Audio/SW_SponsorChime.SW_SponsorChime");
	static constexpr const TCHAR* WeaponImpactSoundWavePath =
	    TEXT("/Game/Cornucopia/Audio/SW_WeaponImpact.SW_WeaponImpact");
	static constexpr const TCHAR* BowReleaseSoundWavePath = TEXT("/Game/Cornucopia/Audio/SW_BowRelease.SW_BowRelease");
	static constexpr const TCHAR* FootstepSoundWavePath = TEXT("/Game/Cornucopia/Audio/SW_Footstep.SW_Footstep");
	static constexpr const TCHAR* BiomeAmbienceSoundWavePath =
	    TEXT("/Game/Cornucopia/Audio/SW_BiomeAmbience.SW_BiomeAmbience");

	// Canonical Content/Cornucopia/Audio Asset Paths — MetaSounds (fallback & suite assets)
	static constexpr const TCHAR* FootstepsMetaSoundPath =
	    TEXT("/Game/Cornucopia/Audio/MS_Footsteps_Surface.MS_Footsteps_Surface");
	static constexpr const TCHAR* WeaponImpactMetaSoundPath =
	    TEXT("/Game/Cornucopia/Audio/MS_WeaponImpact.MS_WeaponImpact");
	static constexpr const TCHAR* CannonBoomMetaSoundPath = TEXT("/Game/Cornucopia/Audio/MS_CannonBoom.MS_CannonBoom");
	static constexpr const TCHAR* SponsorChimeMetaSoundPath =
	    TEXT("/Game/Cornucopia/Audio/MS_SponsorChime.MS_SponsorChime");
	static constexpr const TCHAR* BiomeAmbienceMetaSoundPath =
	    TEXT("/Game/Cornucopia/Audio/MS_BiomeAmbience.MS_BiomeAmbience");

	static constexpr const TCHAR* SC_FootstepsPath = TEXT("/Game/Cornucopia/Audio/SC_Footsteps.SC_Footsteps");
	static constexpr const TCHAR* SC_CombatFoleyPath = TEXT("/Game/Cornucopia/Audio/SC_CombatFoley.SC_CombatFoley");
	static constexpr const TCHAR* SC_AmbientHazardsPath =
	    TEXT("/Game/Cornucopia/Audio/SC_AmbientHazards.SC_AmbientHazards");
	static constexpr const TCHAR* SC_GlobalPriorityPath =
	    TEXT("/Game/Cornucopia/Audio/SC_GlobalPriority.SC_GlobalPriority");
	static constexpr const TCHAR* SA_SpatialPath =
	    TEXT("/Game/Cornucopia/Audio/SA_CornucopiaSpatial.SA_CornucopiaSpatial");

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override { return !ActiveVoices.IsEmpty(); }
	virtual bool IsTickableInEditor() const override { return false; }

	/** Returns the hard voice cap for the specified concurrency bucket. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Audio")
	static int32 GetBucketMaxVoices(ECornucopiaAudioBucket Bucket);

	/** Resolves ground surface type at a world XY using UArenaGeneratorSubsystem water depth & biome archetype. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Audio")
	ECornucopiaSurfaceType SampleSurfaceTypeAtLocation(const FVector& WorldLocation) const;

	/** Returns true when Emitter is a Tier-2 offscreen AI bot whose audio assets must be muted (§1.5 #6). */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Audio")
	static bool ShouldMuteActorAudio(const AActor* Emitter);

	/**
	 * Emits a surface-aware footstep MetaSound (SC_Footsteps, Max 8) AND bridges its decibel radius
	 * (including surface multipliers & TOK_PineNeedleBrooch -15% crouch noise) to UAISense_Hearing.
	 * Returns effective AI hearing radius in cm (0 if muted for Tier-2 bot).
	 */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Audio")
	float EmitSurfaceFootstep(ATributeCharacter* Emitter, ETributeGait Gait, float Loudness = 1.0f);

	/** Plays SW_WeaponImpact / MS_WeaponImpact in SC_CombatFoley (Max 10) and emits combat impact AI hearing stimulus.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Audio")
	bool PlayWeaponImpact(const FVector& Location, AActor* InstigatorActor, ECornucopiaWeaponArchetype Archetype,
	                      bool bHeavyOrLethal = false);

	/** Plays SW_BowRelease foley in VoiceBowCraft bucket when loosing an arrow or sling stone. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Audio")
	bool PlayBowRelease(const FVector& Location, AActor* ShooterActor, ECornucopiaWeaponArchetype Archetype);

	/** Plays un-stealable SW_MatchStartCannon (Arena Release Gong + Cannon) in SC_GlobalPriority at T = 0.0 s. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Audio")
	bool PlayMatchStartCannon();

	/** Plays crisp un-stealable SW_CountdownTick pulse during final 3-2-1 podium release seconds. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Audio")
	bool PlayCountdownTick(int32 SecondsRemaining);

	/** Plays un-stealable SW_CannonBoom / MS_CannonBoom in SC_GlobalPriority (Max 4, 100% audible in Shipping). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Audio")
	bool PlayCannonBoom(const FVector& DeathLocation, int32 VictimTributeId);

	/** Plays un-stealable MS_SponsorChime in SC_GlobalPriority (Max 4) and bridges hearing stimulus to AI. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Audio")
	bool PlaySponsorChime(const FVector& Location, AActor* DropActor);

	/** Plays ambient/hazard audio in SC_AmbientHazards (Max 6) and emits optional hazard hearing stimulus. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Audio")
	bool PlayHazardAmbience(const FVector& Location, AActor* HazardActor, FName HazardTag, float HearingRadiusCm);

	/** Updates viewer-centered biome ambience bed (MS_BiomeAmbience in SC_AmbientHazards). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Audio")
	void UpdateBiomeAmbienceForViewer(const FVector& ViewerLocation);

	/** Resets all tracked active voices & counters (used by match reset and headless tests). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Audio")
	void ResetAudioBudgetState();

	/** Optional viewer override for headless concurrency distance-eviction verification. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Audio")
	void SetListenerLocationOverride(const FVector& OverrideLocation);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Audio")
	void ClearListenerLocationOverride();

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Audio")
	const FCornucopiaAudioStats& GetAudioStats() const { return Stats; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Audio")
	int32 GetActiveVoiceCount() const { return ActiveVoices.Num(); }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Audio")
	int32 GetActiveVoiceCountInBucket(ECornucopiaAudioBucket Bucket) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Audio")
	USoundConcurrency* GetConcurrencyAsset(ECornucopiaAudioBucket Bucket) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Audio")
	USoundBase* GetMetaSoundAsset(FName CueKey) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Audio")
	USoundBase* GetSoundWaveAsset(FName CueKey) const;

private:
	struct FActiveVoiceEntry
	{
		uint64 VoiceId = 0;
		ECornucopiaAudioBucket Bucket = ECornucopiaAudioBucket::Footsteps;
		FVector Location = FVector::ZeroVector;
		double StartTimeSeconds = 0.0;
		double ExpireTimeSeconds = 0.0;
		bool bUnstealable = false;
		TWeakObjectPtr<UAudioComponent> AudioComponent;
	};

	void LoadAudioAssetsIfNeeded();
	void PruneExpiredVoices(double CurrentTimeSeconds);
	void RefreshStatsFromActiveVoices();
	FVector ResolveListenerLocation() const;
	bool TryAcquireVoiceSlot(ECornucopiaAudioBucket Bucket, const FVector& Location, float DurationSeconds,
	                         bool bUnstealable, int32& OutSlotIndex);
	int32 FindEvictionCandidateInBucket(ECornucopiaAudioBucket Bucket, const FVector& ListenerLoc,
	                                    bool bOldestOnly) const;
	void EvictVoiceAtIndex(int32 Index);
	bool DispatchSoundInternal(ECornucopiaAudioBucket Bucket, USoundBase* SoundAsset, const FVector& Location,
	                           bool bIs2D, float VolumeMultiplier, float PitchMultiplier, float EstimatedDurationSec,
	                           bool bUnstealable, FName SurfaceParamName = NAME_None, int32 SurfaceParamValue = 0);

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> SW_MatchStartCannon;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> SW_CannonBoom;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> SW_CountdownTick;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> SW_SponsorChime;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> SW_WeaponImpact;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> SW_BowRelease;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> SW_Footstep;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> SW_BiomeAmbience;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> MS_FootstepsSurface;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> MS_WeaponImpact;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> MS_CannonBoom;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> MS_SponsorChime;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> MS_BiomeAmbience;

	UPROPERTY(Transient)
	TObjectPtr<USoundConcurrency> SC_Footsteps;

	UPROPERTY(Transient)
	TObjectPtr<USoundConcurrency> SC_CombatFoley;

	UPROPERTY(Transient)
	TObjectPtr<USoundConcurrency> SC_AmbientHazards;

	UPROPERTY(Transient)
	TObjectPtr<USoundConcurrency> SC_GlobalPriority;

	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> SA_Spatial;

	TArray<FActiveVoiceEntry> ActiveVoices;
	FCornucopiaAudioStats Stats;
	uint64 NextVoiceId = 1;
	double LastAmbienceUpdateTime = -100.0;
	bool bAssetsLoaded = false;
	bool bHasListenerOverride = false;
	FVector ListenerLocationOverride = FVector::ZeroVector;
};

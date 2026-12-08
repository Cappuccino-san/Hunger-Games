#include "Audio/CornucopiaAudioSubsystem.h"
#include "AI/TributeAIController.h"
#include "Arena/ArenaGeneratorSubsystem.h"
#include "Character/TributeCharacter.h"
#include "Components/AudioComponent.h"
#include "Core/CornucopiaModule.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/PackageName.h"
#include "Perception/AISense_Hearing.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundConcurrency.h"

namespace
{
template <typename TAsset> TAsset* TryLoadAudioAssetSafe(const TCHAR* ObjectPath)
{
	if (!ObjectPath || FCString::Strlen(ObjectPath) == 0)
	{
		return nullptr;
	}
	const FSoftObjectPath SoftPath(ObjectPath);
	const FString PkgName = SoftPath.GetLongPackageName();
	if (!PkgName.IsEmpty() && FPackageName::DoesPackageExist(PkgName))
	{
		return Cast<TAsset>(SoftPath.TryLoad());
	}
	return nullptr;
}
} // namespace

void UCornucopiaAudioSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	ActiveVoices.Reserve(MaxGlobalActiveVoices);
	Stats = FCornucopiaAudioStats{};
	LoadAudioAssetsIfNeeded();
}

void UCornucopiaAudioSubsystem::Deinitialize()
{
	ResetAudioBudgetState();
	Super::Deinitialize();
}

void UCornucopiaAudioSubsystem::Tick(float /*DeltaTime*/)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(Cornucopia_AudioSubsystem_Tick);
	if (const UWorld* World = GetWorld())
	{
		PruneExpiredVoices(World->GetTimeSeconds());
	}
}

TStatId UCornucopiaAudioSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UCornucopiaAudioSubsystem, STATGROUP_Tickables);
}

int32 UCornucopiaAudioSubsystem::GetBucketMaxVoices(ECornucopiaAudioBucket Bucket)
{
	switch (Bucket)
	{
	case ECornucopiaAudioBucket::Footsteps:
		return MaxFootstepVoices;
	case ECornucopiaAudioBucket::CombatFoley:
		return MaxCombatFoleyVoices;
	case ECornucopiaAudioBucket::AmbientHazards:
		return MaxAmbientHazardVoices;
	case ECornucopiaAudioBucket::GlobalPriority:
		return MaxGlobalPriorityVoices;
	case ECornucopiaAudioBucket::VoiceBowCraft:
		return MaxVoiceBowCraftVoices;
	default:
		return 4;
	}
}

void UCornucopiaAudioSubsystem::LoadAudioAssetsIfNeeded()
{
	if (bAssetsLoaded)
	{
		return;
	}
	bAssetsLoaded = true;

	MS_FootstepsSurface = TryLoadAudioAssetSafe<USoundBase>(FootstepsMetaSoundPath);
	MS_WeaponImpact = TryLoadAudioAssetSafe<USoundBase>(WeaponImpactMetaSoundPath);
	MS_CannonBoom = TryLoadAudioAssetSafe<USoundBase>(CannonBoomMetaSoundPath);
	MS_SponsorChime = TryLoadAudioAssetSafe<USoundBase>(SponsorChimeMetaSoundPath);
	MS_BiomeAmbience = TryLoadAudioAssetSafe<USoundBase>(BiomeAmbienceMetaSoundPath);

	SC_Footsteps = TryLoadAudioAssetSafe<USoundConcurrency>(SC_FootstepsPath);
	SC_CombatFoley = TryLoadAudioAssetSafe<USoundConcurrency>(SC_CombatFoleyPath);
	SC_AmbientHazards = TryLoadAudioAssetSafe<USoundConcurrency>(SC_AmbientHazardsPath);
	SC_GlobalPriority = TryLoadAudioAssetSafe<USoundConcurrency>(SC_GlobalPriorityPath);
	SA_Spatial = TryLoadAudioAssetSafe<USoundAttenuation>(SA_SpatialPath);
}

bool UCornucopiaAudioSubsystem::ShouldMuteActorAudio(const AActor* Emitter)
{
	if (const ATributeCharacter* Tribute = Cast<ATributeCharacter>(Emitter))
	{
		if (Tribute->IsAISimulatedTribute() &&
		    Tribute->GetAISignificanceTier() == EAISignificanceTier::Tier2_AbstractedOffscreen)
		{
			return true;
		}
	}
	return false;
}

ECornucopiaSurfaceType UCornucopiaAudioSubsystem::SampleSurfaceTypeAtLocation(const FVector& WorldLocation) const
{
	const UWorld* World = GetWorld();
	const UArenaGeneratorSubsystem* ArenaGen = World ? World->GetSubsystem<UArenaGeneratorSubsystem>() : nullptr;
	if (!ArenaGen || ArenaGen->GetTerrainChunks().IsEmpty())
	{
		return ECornucopiaSurfaceType::PineNeedles;
	}

	const float X = static_cast<float>(WorldLocation.X);
	const float Y = static_cast<float>(WorldLocation.Y);
	if (ArenaGen->SampleWaterDepthAtWorldXY(X, Y) > 2.0f)
	{
		return ECornucopiaSurfaceType::WaterShallow;
	}

	switch (ArenaGen->SampleBiomeAtWorldXY(X, Y))
	{
	case EBiomeArchetype::RockyHighlandRuins:
		return ECornucopiaSurfaceType::StoneRuins;
	case EBiomeArchetype::ScorchedBasin:
		return ECornucopiaSurfaceType::ScorchedAsh;
	case EBiomeArchetype::MistyMarsh:
		return ECornucopiaSurfaceType::MarshMud;
	case EBiomeArchetype::RiverGorge:
		return ECornucopiaSurfaceType::StoneRuins;
	case EBiomeArchetype::DensePineForest:
	default:
		return ECornucopiaSurfaceType::PineNeedles;
	}
}

float UCornucopiaAudioSubsystem::EmitSurfaceFootstep(ATributeCharacter* Emitter, ETributeGait Gait, float Loudness)
{
	if (!IsValid(Emitter) || Emitter->IsDead() || Emitter->IsPodiumLocked())
	{
		return 0.0f;
	}

	// §1.5 #6: Tier-2 offscreen bots emit ZERO audio assets and zero local footstep spam
	if (ShouldMuteActorAudio(Emitter))
	{
		++Stats.TotalTier2MutedRequests;
		return 0.0f;
	}

	float BaseRadiusCm = ATributeAIController::JogFootstepNoiseRadiusCm;
	FName StepTag(TEXT("FootstepJog"));
	float VolumeMult = 0.72f;

	if (Emitter->bIsCrouched || Gait == ETributeGait::Crouch)
	{
		BaseRadiusCm = ATributeAIController::CrouchFootstepNoiseRadiusCm;
		StepTag = FName(TEXT("FootstepCrouch"));
		VolumeMult = 0.38f;
	}
	else if (Gait == ETributeGait::Sprint || Gait == ETributeGait::Slide)
	{
		BaseRadiusCm = ATributeAIController::SprintFootstepNoiseRadiusCm;
		StepTag = FName(TEXT("FootstepSprint"));
		VolumeMult = 0.95f;
	}
	else if (Gait == ETributeGait::Walk)
	{
		BaseRadiusCm = ATributeAIController::WalkFootstepNoiseRadiusCm;
		StepTag = FName(TEXT("FootstepWalk"));
		VolumeMult = 0.50f;
	}

	// Bridge surface + TOK_PineNeedleBrooch (-15% crouch noise) radius to AI Hearing perception
	const float EffectiveRadiusCm =
	    ATributeAIController::ReportTributeNoiseEvent(Emitter, StepTag, BaseRadiusCm, Loudness);

	const FVector StepLoc = Emitter->GetActorLocation();
	const ECornucopiaSurfaceType Surface = SampleSurfaceTypeAtLocation(StepLoc);
	const float PitchMult = 0.92f + 0.04f * static_cast<float>(NextVoiceId % 5);

	LoadAudioAssetsIfNeeded();
	if (DispatchSoundInternal(ECornucopiaAudioBucket::Footsteps, MS_FootstepsSurface, StepLoc, /*bIs2D=*/false,
	                          VolumeMult * FMath::Clamp(Loudness, 0.2f, 1.5f), PitchMult,
	                          /*EstimatedDurationSec=*/0.45f,
	                          /*bUnstealable=*/false, FName(TEXT("SurfaceIndex")), static_cast<int32>(Surface)))
	{
		++Stats.TotalFootstepsPlayed;
	}

	return EffectiveRadiusCm;
}

bool UCornucopiaAudioSubsystem::PlayWeaponImpact(const FVector& Location, AActor* InstigatorActor,
                                                 ECornucopiaWeaponArchetype Archetype, bool bHeavyOrLethal)
{
	if (ShouldMuteActorAudio(InstigatorActor))
	{
		++Stats.TotalTier2MutedRequests;
		return false;
	}

	if (UWorld* World = GetWorld())
	{
		const float NoiseRadius = bHeavyOrLethal ? HeavyImpactNoiseRadiusCm : WeaponImpactNoiseRadiusCm;
		UAISense_Hearing::ReportNoiseEvent(World, Location, bHeavyOrLethal ? 1.4f : 1.0f, InstigatorActor, NoiseRadius,
		                                   FName(TEXT("CombatImpact")));
	}

	LoadAudioAssetsIfNeeded();
	const float VolumeMult = bHeavyOrLethal ? 1.0f : 0.80f;
	const float PitchMult =
	    (Archetype == ECornucopiaWeaponArchetype::RecurveBow) ? 1.12f : (bHeavyOrLethal ? 0.88f : 1.0f);
	const bool bPlayed =
	    DispatchSoundInternal(ECornucopiaAudioBucket::CombatFoley, MS_WeaponImpact, Location, /*bIs2D=*/false,
	                          VolumeMult, PitchMult, /*EstimatedDurationSec=*/0.65f, /*bUnstealable=*/false,
	                          FName(TEXT("WeaponArchetype")), static_cast<int32>(Archetype));
	if (bPlayed)
	{
		++Stats.TotalWeaponImpactsPlayed;
	}
	return bPlayed;
}

bool UCornucopiaAudioSubsystem::PlayCannonBoom(const FVector& DeathLocation, int32 VictimTributeId)
{
	LoadAudioAssetsIfNeeded();
	// GlobalPriority: un-stealable 2D arena-wide elimination cannon boom (100% audible under 48-bot combat)
	const bool bPlayed =
	    DispatchSoundInternal(ECornucopiaAudioBucket::GlobalPriority, MS_CannonBoom, DeathLocation, /*bIs2D=*/true,
	                          /*VolumeMultiplier=*/1.0f, /*PitchMultiplier=*/1.0f, /*EstimatedDurationSec=*/3.5f,
	                          /*bUnstealable=*/true);
	if (bPlayed)
	{
		++Stats.TotalCannonBoomsPlayed;
	}
	UE_LOG(LogCornucopia, Log,
	       TEXT("UCornucopiaAudioSubsystem::PlayCannonBoom Victim=%d | Played=%s | ActiveVoices=%d/%d"),
	       VictimTributeId, bPlayed ? TEXT("true") : TEXT("false"), ActiveVoices.Num(), MaxGlobalActiveVoices);
	return bPlayed;
}

bool UCornucopiaAudioSubsystem::PlaySponsorChime(const FVector& Location, AActor* DropActor)
{
	if (UWorld* World = GetWorld())
	{
		UAISense_Hearing::ReportNoiseEvent(World, Location, 1.5f, DropActor, SponsorChimeNoiseRadiusCm,
		                                   FName(TEXT("SponsorParachuteChime")));
	}

	LoadAudioAssetsIfNeeded();
	// GlobalPriority: un-stealable Silver Parachute chime (100% audible under 48-bot combat)
	const bool bPlayed =
	    DispatchSoundInternal(ECornucopiaAudioBucket::GlobalPriority, MS_SponsorChime, Location, /*bIs2D=*/true,
	                          /*VolumeMultiplier=*/0.92f, /*PitchMultiplier=*/1.0f, /*EstimatedDurationSec=*/2.8f,
	                          /*bUnstealable=*/true);
	if (bPlayed)
	{
		++Stats.TotalSponsorChimesPlayed;
	}
	return bPlayed;
}

bool UCornucopiaAudioSubsystem::PlayHazardAmbience(const FVector& Location, AActor* HazardActor, FName HazardTag,
                                                   float HearingRadiusCm)
{
	if (UWorld* World = GetWorld(); World && HearingRadiusCm > 0.0f)
	{
		UAISense_Hearing::ReportNoiseEvent(World, Location, 1.0f, HazardActor, HearingRadiusCm, HazardTag);
	}

	LoadAudioAssetsIfNeeded();
	return DispatchSoundInternal(ECornucopiaAudioBucket::AmbientHazards, MS_BiomeAmbience, Location, /*bIs2D=*/false,
	                             /*VolumeMultiplier=*/0.70f, /*PitchMultiplier=*/0.90f, /*EstimatedDurationSec=*/2.2f,
	                             /*bUnstealable=*/false);
}

void UCornucopiaAudioSubsystem::UpdateBiomeAmbienceForViewer(const FVector& ViewerLocation)
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	if ((Now - LastAmbienceUpdateTime) < 4.5)
	{
		return;
	}
	LastAmbienceUpdateTime = Now;

	LoadAudioAssetsIfNeeded();
	const ECornucopiaSurfaceType Surface = SampleSurfaceTypeAtLocation(ViewerLocation);
	DispatchSoundInternal(ECornucopiaAudioBucket::AmbientHazards, MS_BiomeAmbience, ViewerLocation, /*bIs2D=*/true,
	                      /*VolumeMultiplier=*/0.28f, /*PitchMultiplier=*/1.0f, /*EstimatedDurationSec=*/5.0f,
	                      /*bUnstealable=*/false, FName(TEXT("BiomeIndex")), static_cast<int32>(Surface));
}

void UCornucopiaAudioSubsystem::ResetAudioBudgetState()
{
	for (FActiveVoiceEntry& Entry : ActiveVoices)
	{
		if (UAudioComponent* Comp = Entry.AudioComponent.Get())
		{
			Comp->Stop();
		}
	}
	ActiveVoices.Reset();
	Stats = FCornucopiaAudioStats{};
	LastAmbienceUpdateTime = -100.0;
}

void UCornucopiaAudioSubsystem::SetListenerLocationOverride(const FVector& OverrideLocation)
{
	bHasListenerOverride = true;
	ListenerLocationOverride = OverrideLocation;
}

void UCornucopiaAudioSubsystem::ClearListenerLocationOverride()
{
	bHasListenerOverride = false;
	ListenerLocationOverride = FVector::ZeroVector;
}

int32 UCornucopiaAudioSubsystem::GetActiveVoiceCountInBucket(ECornucopiaAudioBucket Bucket) const
{
	int32 Count = 0;
	for (const FActiveVoiceEntry& Entry : ActiveVoices)
	{
		if (Entry.Bucket == Bucket)
		{
			++Count;
		}
	}
	return Count;
}

USoundConcurrency* UCornucopiaAudioSubsystem::GetConcurrencyAsset(ECornucopiaAudioBucket Bucket) const
{
	const_cast<UCornucopiaAudioSubsystem*>(this)->LoadAudioAssetsIfNeeded();
	switch (Bucket)
	{
	case ECornucopiaAudioBucket::Footsteps:
		return SC_Footsteps;
	case ECornucopiaAudioBucket::CombatFoley:
		return SC_CombatFoley;
	case ECornucopiaAudioBucket::AmbientHazards:
		return SC_AmbientHazards;
	case ECornucopiaAudioBucket::GlobalPriority:
		return SC_GlobalPriority;
	case ECornucopiaAudioBucket::VoiceBowCraft:
	default:
		return SC_CombatFoley;
	}
}

USoundBase* UCornucopiaAudioSubsystem::GetMetaSoundAsset(FName CueKey) const
{
	const_cast<UCornucopiaAudioSubsystem*>(this)->LoadAudioAssetsIfNeeded();
	if (CueKey == FName(TEXT("MS_Footsteps_Surface")))
	{
		return MS_FootstepsSurface;
	}
	if (CueKey == FName(TEXT("MS_WeaponImpact")))
	{
		return MS_WeaponImpact;
	}
	if (CueKey == FName(TEXT("MS_CannonBoom")))
	{
		return MS_CannonBoom;
	}
	if (CueKey == FName(TEXT("MS_SponsorChime")))
	{
		return MS_SponsorChime;
	}
	if (CueKey == FName(TEXT("MS_BiomeAmbience")))
	{
		return MS_BiomeAmbience;
	}
	return nullptr;
}

FVector UCornucopiaAudioSubsystem::ResolveListenerLocation() const
{
	if (bHasListenerOverride)
	{
		return ListenerLocationOverride;
	}
	if (const UWorld* World = GetWorld())
	{
		if (const APlayerController* PC = World->GetFirstPlayerController())
		{
			if (const APawn* Pawn = PC->GetPawn())
			{
				return Pawn->GetActorLocation();
			}
			FVector ViewLoc = FVector::ZeroVector;
			FRotator ViewRot = FRotator::ZeroRotator;
			PC->GetPlayerViewPoint(ViewLoc, ViewRot);
			return ViewLoc;
		}
	}
	return FVector::ZeroVector;
}

void UCornucopiaAudioSubsystem::PruneExpiredVoices(double CurrentTimeSeconds)
{
	bool bRemovedAny = false;
	for (int32 i = ActiveVoices.Num() - 1; i >= 0; --i)
	{
		const FActiveVoiceEntry& Entry = ActiveVoices[i];
		const bool bCompDone = Entry.AudioComponent.IsValid() && !Entry.AudioComponent->IsPlaying();
		if (CurrentTimeSeconds >= Entry.ExpireTimeSeconds || bCompDone)
		{
			ActiveVoices.RemoveAtSwap(i, EAllowShrinking::No);
			bRemovedAny = true;
		}
	}
	if (bRemovedAny)
	{
		RefreshStatsFromActiveVoices();
	}
}

void UCornucopiaAudioSubsystem::RefreshStatsFromActiveVoices()
{
	Stats.ActiveTotalVoices = ActiveVoices.Num();
	Stats.PeakTotalVoices = FMath::Max(Stats.PeakTotalVoices, Stats.ActiveTotalVoices);
	Stats.ActiveFootstepVoices = 0;
	Stats.ActiveCombatVoices = 0;
	Stats.ActiveHazardVoices = 0;
	Stats.ActiveGlobalPriorityVoices = 0;
	Stats.ActiveVoiceBowCraftVoices = 0;

	for (const FActiveVoiceEntry& Entry : ActiveVoices)
	{
		switch (Entry.Bucket)
		{
		case ECornucopiaAudioBucket::Footsteps:
			++Stats.ActiveFootstepVoices;
			break;
		case ECornucopiaAudioBucket::CombatFoley:
			++Stats.ActiveCombatVoices;
			break;
		case ECornucopiaAudioBucket::AmbientHazards:
			++Stats.ActiveHazardVoices;
			break;
		case ECornucopiaAudioBucket::GlobalPriority:
			++Stats.ActiveGlobalPriorityVoices;
			break;
		case ECornucopiaAudioBucket::VoiceBowCraft:
			++Stats.ActiveVoiceBowCraftVoices;
			break;
		default:
			break;
		}
	}
}

int32 UCornucopiaAudioSubsystem::FindEvictionCandidateInBucket(ECornucopiaAudioBucket Bucket,
                                                               const FVector& ListenerLoc, bool bOldestOnly) const
{
	int32 BestIdx = INDEX_NONE;
	double BestDistSq = -1.0;
	double BestStartTime = TNumericLimits<double>::Max();

	for (int32 i = 0; i < ActiveVoices.Num(); ++i)
	{
		const FActiveVoiceEntry& Entry = ActiveVoices[i];
		if (Entry.Bucket != Bucket)
		{
			continue;
		}
		if (bOldestOnly)
		{
			if (Entry.StartTimeSeconds < BestStartTime)
			{
				BestStartTime = Entry.StartTimeSeconds;
				BestIdx = i;
			}
		}
		else
		{
			const double DistSq = FVector::DistSquared(Entry.Location, ListenerLoc);
			if (DistSq > BestDistSq + 1.0 ||
			    (FMath::IsNearlyEqual(DistSq, BestDistSq, 1.0) && Entry.StartTimeSeconds < BestStartTime))
			{
				BestDistSq = DistSq;
				BestStartTime = Entry.StartTimeSeconds;
				BestIdx = i;
			}
		}
	}
	return BestIdx;
}

void UCornucopiaAudioSubsystem::EvictVoiceAtIndex(int32 Index)
{
	if (!ActiveVoices.IsValidIndex(Index))
	{
		return;
	}
	if (UAudioComponent* Comp = ActiveVoices[Index].AudioComponent.Get())
	{
		Comp->Stop();
	}
	ActiveVoices.RemoveAtSwap(Index, EAllowShrinking::No);
	++Stats.TotalVoiceEvictions;
}

bool UCornucopiaAudioSubsystem::TryAcquireVoiceSlot(ECornucopiaAudioBucket Bucket, const FVector& Location,
                                                    float DurationSeconds, bool bUnstealable, int32& OutSlotIndex)
{
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	PruneExpiredVoices(Now);

	const FVector ListenerLoc = ResolveListenerLocation();
	const int32 BucketCap = GetBucketMaxVoices(Bucket);
	const int32 BucketCount = GetActiveVoiceCountInBucket(Bucket);

	// 1. Enforce per-bucket USoundConcurrency cap
	if (BucketCount >= BucketCap)
	{
		const bool bOldestOnly = (Bucket == ECornucopiaAudioBucket::GlobalPriority);
		const int32 EvictIdx = FindEvictionCandidateInBucket(Bucket, ListenerLoc, bOldestOnly);
		if (EvictIdx == INDEX_NONE)
		{
			return false;
		}
		// For spatial buckets (StopFarthestThenOldest), don't evict a closer sound for a farther one
		if (!bOldestOnly)
		{
			const double NewDistSq = FVector::DistSquared(Location, ListenerLoc);
			const double EvictDistSq = FVector::DistSquared(ActiveVoices[EvictIdx].Location, ListenerLoc);
			if (NewDistSq > EvictDistSq + 1.0)
			{
				return false;
			}
		}
		EvictVoiceAtIndex(EvictIdx);
	}

	// 2. Enforce hard global 32-voice ceiling (GlobalPriority is un-stealable and can evict lower buckets)
	if (ActiveVoices.Num() >= MaxGlobalActiveVoices)
	{
		static constexpr ECornucopiaAudioBucket EvictionOrder[4] = {
		    ECornucopiaAudioBucket::Footsteps, ECornucopiaAudioBucket::AmbientHazards,
		    ECornucopiaAudioBucket::CombatFoley, ECornucopiaAudioBucket::VoiceBowCraft};

		int32 GlobalEvictIdx = INDEX_NONE;
		for (const ECornucopiaAudioBucket VictimBucket : EvictionOrder)
		{
			if (!bUnstealable && VictimBucket == Bucket)
			{
				continue;
			}
			GlobalEvictIdx = FindEvictionCandidateInBucket(VictimBucket, ListenerLoc, /*bOldestOnly=*/false);
			if (GlobalEvictIdx != INDEX_NONE && !ActiveVoices[GlobalEvictIdx].bUnstealable)
			{
				break;
			}
			GlobalEvictIdx = INDEX_NONE;
		}

		if (GlobalEvictIdx == INDEX_NONE)
		{
			return false;
		}
		EvictVoiceAtIndex(GlobalEvictIdx);
	}

	FActiveVoiceEntry NewEntry;
	NewEntry.VoiceId = NextVoiceId++;
	NewEntry.Bucket = Bucket;
	NewEntry.Location = Location;
	NewEntry.StartTimeSeconds = Now;
	NewEntry.ExpireTimeSeconds = Now + FMath::Max(0.05, static_cast<double>(DurationSeconds));
	NewEntry.bUnstealable = bUnstealable;
	OutSlotIndex = ActiveVoices.Add(NewEntry);

	RefreshStatsFromActiveVoices();
	return true;
}

bool UCornucopiaAudioSubsystem::DispatchSoundInternal(ECornucopiaAudioBucket Bucket, USoundBase* SoundAsset,
                                                      const FVector& Location, bool bIs2D, float VolumeMultiplier,
                                                      float PitchMultiplier, float EstimatedDurationSec,
                                                      bool bUnstealable, FName SurfaceParamName,
                                                      int32 SurfaceParamValue)
{
	++Stats.TotalPlayRequests;

	int32 SlotIdx = INDEX_NONE;
	if (!TryAcquireVoiceSlot(Bucket, Location, EstimatedDurationSec, bUnstealable, SlotIdx))
	{
		return false;
	}

	UWorld* World = GetWorld();
	const bool bCanPlayLiveAudio =
	    World && SoundAsset && !IsRunningDedicatedServer() && !IsRunningCommandlet() && GEngine && GEngine->UseSound();

	if (bCanPlayLiveAudio)
	{
		USoundConcurrency* Concurrency = GetConcurrencyAsset(Bucket);
		UAudioComponent* SpawnedComp = nullptr;
		if (bIs2D)
		{
			SpawnedComp =
			    UGameplayStatics::SpawnSound2D(World, SoundAsset, VolumeMultiplier, PitchMultiplier,
			                                   /*StartTime=*/0.0f, Concurrency, /*bPersistAcrossLevelTransition=*/false,
			                                   /*bAutoDestroy=*/true);
		}
		else
		{
			SpawnedComp = UGameplayStatics::SpawnSoundAtLocation(
			    World, SoundAsset, Location, FRotator::ZeroRotator, VolumeMultiplier, PitchMultiplier,
			    /*StartTime=*/0.0f, SA_Spatial, Concurrency, /*bAutoDestroy=*/true);
		}

		if (SpawnedComp)
		{
			if (!SurfaceParamName.IsNone())
			{
				SpawnedComp->SetIntParameter(SurfaceParamName, SurfaceParamValue);
			}
			if (ActiveVoices.IsValidIndex(SlotIdx))
			{
				ActiveVoices[SlotIdx].AudioComponent = SpawnedComp;
			}
		}
	}

	return true;
}

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Core/CornucopiaTypes.h"
#include "CornucopiaRNGSubsystem.generated.h"

/**
 * Deterministic seeded RNG hub isolating FRandomStream instances per subsystem
 * via SplitMix64 child-seed derivation so runtime AI decisions never perturb
 * terrain, biome, Cornucopia, or loot generation.
 */
UCLASS()
class CORNUCOPIA_API UCornucopiaRNGSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|RNG")
	void InitializeMatchSeed(int32 InMatchSeed);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|RNG")
	int32 GetMatchSeed() const { return MasterSeed; }

	FRandomStream& GetStream(ECornucopiaRNGChannel Channel);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|RNG")
	int32 RandRangeInt(ECornucopiaRNGChannel Channel, int32 MinInclusive, int32 MaxInclusive);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|RNG")
	float RandRangeFloat(ECornucopiaRNGChannel Channel, float MinInclusive, float MaxInclusive);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|RNG")
	float RandUnitFloat(ECornucopiaRNGChannel Channel);

	static int32 DeriveChannelSeed(int32 InMasterSeed, ECornucopiaRNGChannel Channel);

private:
	int32 MasterSeed = 1001;
	TMap<ECornucopiaRNGChannel, FRandomStream> ChannelStreams;
};

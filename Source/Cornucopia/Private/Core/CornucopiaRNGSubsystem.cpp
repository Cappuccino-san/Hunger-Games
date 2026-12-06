#include "Core/CornucopiaRNGSubsystem.h"
#include "Core/CornucopiaModule.h"

namespace
{
uint64 SplitMix64(uint64 State)
{
	uint64 Z = (State + 0x9E3779B97F4A7C15ULL);
	Z = (Z ^ (Z >> 30)) * 0xBF58476D1CE4E5B9ULL;
	Z = (Z ^ (Z >> 27)) * 0x94D049BB133111EBULL;
	return Z ^ (Z >> 31);
}
} // namespace

void UCornucopiaRNGSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	InitializeMatchSeed(MasterSeed);
}

void UCornucopiaRNGSubsystem::InitializeMatchSeed(int32 InMatchSeed)
{
	MasterSeed = InMatchSeed;
	ChannelStreams.Empty();

	const ECornucopiaRNGChannel AllChannels[] = {ECornucopiaRNGChannel::Terrain,    ECornucopiaRNGChannel::Biomes,
	                                             ECornucopiaRNGChannel::Cornucopia, ECornucopiaRNGChannel::Loot,
	                                             ECornucopiaRNGChannel::Podiums,    ECornucopiaRNGChannel::Tokens,
	                                             ECornucopiaRNGChannel::AI,         ECornucopiaRNGChannel::Gamemaker};

	for (const ECornucopiaRNGChannel Channel : AllChannels)
	{
		const int32 DerivedSeed = DeriveChannelSeed(MasterSeed, Channel);
		ChannelStreams.Add(Channel, FRandomStream(DerivedSeed));
	}

	UE_LOG(LogCornucopia, Log,
	       TEXT("UCornucopiaRNGSubsystem initialized with MasterSeed=%d across %d isolated channels."), MasterSeed,
	       ChannelStreams.Num());
}

int32 UCornucopiaRNGSubsystem::DeriveChannelSeed(int32 InMasterSeed, ECornucopiaRNGChannel Channel)
{
	const uint64 Combined = (static_cast<uint64>(static_cast<uint32>(InMasterSeed)) << 16) ^
	                        (static_cast<uint64>(static_cast<uint8>(Channel)) + 1ULL) * 0x517CC1B727220A95ULL;
	const uint64 Mixed = SplitMix64(Combined);
	return static_cast<int32>(Mixed & 0x7FFFFFFFULL);
}

FRandomStream& UCornucopiaRNGSubsystem::GetStream(ECornucopiaRNGChannel Channel)
{
	FRandomStream* Found = ChannelStreams.Find(Channel);
	checkf(Found != nullptr, TEXT("RNG channel %d was not initialized!"), static_cast<int32>(Channel));
	return *Found;
}

int32 UCornucopiaRNGSubsystem::RandRangeInt(ECornucopiaRNGChannel Channel, int32 MinInclusive, int32 MaxInclusive)
{
	return GetStream(Channel).RandRange(MinInclusive, MaxInclusive);
}

float UCornucopiaRNGSubsystem::RandRangeFloat(ECornucopiaRNGChannel Channel, float MinInclusive, float MaxInclusive)
{
	return GetStream(Channel).FRandRange(MinInclusive, MaxInclusive);
}

float UCornucopiaRNGSubsystem::RandUnitFloat(ECornucopiaRNGChannel Channel)
{
	return GetStream(Channel).GetFraction();
}

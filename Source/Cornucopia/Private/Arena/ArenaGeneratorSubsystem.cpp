#include "Arena/ArenaGeneratorSubsystem.h"
#include "Arena/ArenaTerrainChunk.h"
#include "Arena/ArenaWaypointGraph.h"
#include "Core/CornucopiaModule.h"
#include "Core/CornucopiaRNGSubsystem.h"
#include "Async/ParallelFor.h"
#include "Components/DynamicMeshComponent.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Engine/DataTable.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInterface.h"
#include "Misc/Crc.h"

namespace
{
constexpr uint8 WalkFlag_Walkable = 1 << 0;
constexpr uint8 WalkFlag_Connected = 1 << 1;
constexpr uint8 WalkFlag_Bridge = 1 << 2;

FORCEINLINE float SmoothStep01(float T)
{
	const float C = FMath::Clamp(T, 0.0f, 1.0f);
	return C * C * (3.0f - 2.0f * C);
}

FORCEINLINE float SmoothStepRange(float Edge0, float Edge1, float X)
{
	if (FMath::IsNearlyEqual(Edge0, Edge1))
	{
		return X < Edge0 ? 0.0f : 1.0f;
	}
	return SmoothStep01((X - Edge0) / (Edge1 - Edge0));
}

// Deterministic 2D hash-based value noise (platform-independent, zero dependence on FMath::PerlinNoise2D version).
FORCEINLINE float Hash2D(int32 X, int32 Y, uint32 Seed)
{
	uint32 H = static_cast<uint32>(X) * 374761393u + static_cast<uint32>(Y) * 668265263u + Seed * 1442695041u;
	H = (H ^ (H >> 13)) * 1274126177u;
	H ^= (H >> 16);
	return static_cast<float>(H & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
}

float ValueNoise2D(float X, float Y, uint32 Seed)
{
	const int32 Xi = FMath::FloorToInt(X);
	const int32 Yi = FMath::FloorToInt(Y);
	const float Fx = SmoothStep01(X - static_cast<float>(Xi));
	const float Fy = SmoothStep01(Y - static_cast<float>(Yi));

	const float V00 = Hash2D(Xi, Yi, Seed);
	const float V10 = Hash2D(Xi + 1, Yi, Seed);
	const float V01 = Hash2D(Xi, Yi + 1, Seed);
	const float V11 = Hash2D(Xi + 1, Yi + 1, Seed);

	const float Top = FMath::Lerp(V00, V10, Fx);
	const float Bot = FMath::Lerp(V01, V11, Fx);
	return FMath::Lerp(Top, Bot, Fy) * 2.0f - 1.0f; // [-1, +1]
}

float Fbm2D(float X, float Y, uint32 Seed, int32 Octaves = 4)
{
	float Sum = 0.0f;
	float Amp = 0.5f;
	float Freq = 1.0f;
	float Norm = 0.0f;
	for (int32 Oct = 0; Oct < Octaves; ++Oct)
	{
		Sum += Amp * ValueNoise2D(X * Freq, Y * Freq, Seed + static_cast<uint32>(Oct) * 1013u);
		Norm += Amp;
		Amp *= 0.5f;
		Freq *= 2.03f;
	}
	return Norm > 0.0f ? (Sum / Norm) : 0.0f;
}

float PointToSegmentDistSq2D(const FVector2D& P, const FVector2D& A, const FVector2D& B)
{
	const FVector2D AB = B - A;
	const double LenSq = AB.SizeSquared();
	if (LenSq <= static_cast<double>(KINDA_SMALL_NUMBER))
	{
		return static_cast<float>(FVector2D::DistSquared(P, A));
	}
	const double T = FMath::Clamp(FVector2D::DotProduct(P - A, AB) / LenSq, 0.0, 1.0);
	const FVector2D Closest = A + AB * T;
	return static_cast<float>(FVector2D::DistSquared(P, Closest));
}

float PointToPolylineDist2D(const FVector2D& P, const TArray<FVector2D>& Polyline)
{
	if (Polyline.Num() < 2)
	{
		return TNumericLimits<float>::Max();
	}
	float MinDistSq = TNumericLimits<float>::Max();
	for (int32 i = 0; i < Polyline.Num() - 1; ++i)
	{
		MinDistSq = FMath::Min(MinDistSq, PointToSegmentDistSq2D(P, Polyline[i], Polyline[i + 1]));
	}
	return FMath::Sqrt(MinDistSq);
}

// Self-contained FIPS 180-4 SHA-256 implementation for deterministic ArenaLayoutHash.
class FCornucopiaSHA256
{
public:
	FCornucopiaSHA256() { Reset(); }

	void Reset()
	{
		State[0] = 0x6a09e667u;
		State[1] = 0xbb67ae85u;
		State[2] = 0x3c6ef372u;
		State[3] = 0xa54ff53au;
		State[4] = 0x510e527fu;
		State[5] = 0x9b05688cu;
		State[6] = 0x1f83d9abu;
		State[7] = 0x5be0cd19u;
		BitLen = 0;
		BufferLen = 0;
	}

	void Update(const void* InData, size_t Len)
	{
		const uint8* Bytes = static_cast<const uint8*>(InData);
		for (size_t i = 0; i < Len; ++i)
		{
			Buffer[BufferLen++] = Bytes[i];
			if (BufferLen == 64)
			{
				Transform(Buffer);
				BitLen += 512;
				BufferLen = 0;
			}
		}
	}

	FString FinalizeHex()
	{
		uint32 i = BufferLen;
		Buffer[i++] = 0x80u;
		if (BufferLen < 56)
		{
			while (i < 56)
			{
				Buffer[i++] = 0x00u;
			}
		}
		else
		{
			while (i < 64)
			{
				Buffer[i++] = 0x00u;
			}
			Transform(Buffer);
			FMemory::Memzero(Buffer, 56);
		}

		BitLen += static_cast<uint64>(BufferLen) * 8ULL;
		for (int32 b = 0; b < 8; ++b)
		{
			Buffer[63 - b] = static_cast<uint8>((BitLen >> (b * 8)) & 0xFFu);
		}
		Transform(Buffer);

		FString Hex;
		Hex.Reserve(64);
		for (int32 s = 0; s < 8; ++s)
		{
			Hex += FString::Printf(TEXT("%08x"), State[s]);
		}
		return Hex;
	}

private:
	static FORCEINLINE uint32 RotR(uint32 X, uint32 N) { return (X >> N) | (X << (32 - N)); }

	void Transform(const uint8 Block[64])
	{
		static constexpr uint32 K[64] = {
		    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
		    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
		    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
		    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
		    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
		    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
		    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
		    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffaU, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u};

		uint32 W[64];
		for (int32 t = 0; t < 16; ++t)
		{
			W[t] = (static_cast<uint32>(Block[t * 4]) << 24) | (static_cast<uint32>(Block[t * 4 + 1]) << 16) |
			       (static_cast<uint32>(Block[t * 4 + 2]) << 8) | static_cast<uint32>(Block[t * 4 + 3]);
		}
		for (int32 t = 16; t < 64; ++t)
		{
			const uint32 S0 = RotR(W[t - 15], 7) ^ RotR(W[t - 15], 18) ^ (W[t - 15] >> 3);
			const uint32 S1 = RotR(W[t - 2], 17) ^ RotR(W[t - 2], 19) ^ (W[t - 2] >> 10);
			W[t] = W[t - 16] + S0 + W[t - 7] + S1;
		}

		uint32 a = State[0], b = State[1], c = State[2], d = State[3];
		uint32 e = State[4], f = State[5], g = State[6], h = State[7];

		for (int32 t = 0; t < 64; ++t)
		{
			const uint32 S1 = RotR(e, 6) ^ RotR(e, 11) ^ RotR(e, 25);
			const uint32 Ch = (e & f) ^ ((~e) & g);
			const uint32 Temp1 = h + S1 + Ch + K[t] + W[t];
			const uint32 S0 = RotR(a, 2) ^ RotR(a, 13) ^ RotR(a, 22);
			const uint32 Maj = (a & b) ^ (a & c) ^ (b & c);
			const uint32 Temp2 = S0 + Maj;

			h = g;
			g = f;
			f = e;
			e = d + Temp1;
			d = c;
			c = b;
			b = a;
			a = Temp1 + Temp2;
		}

		State[0] += a;
		State[1] += b;
		State[2] += c;
		State[3] += d;
		State[4] += e;
		State[5] += f;
		State[6] += g;
		State[7] += h;
	}

	uint32 State[8];
	uint64 BitLen = 0;
	uint8 Buffer[64];
	uint32 BufferLen = 0;
};
} // namespace

void UArenaGeneratorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	WaypointGraph = NewObject<UArenaWaypointGraph>(this, TEXT("ArenaWaypointGraph"));

	if (!BiomeDataTable)
	{
		BiomeDataTable = LoadObject<UDataTable>(nullptr, TEXT("/Game/Cornucopia/Data/DT_ArenaBiomes.DT_ArenaBiomes"));
	}

	if (!TerrainMasterMaterial)
	{
		TerrainMasterMaterial = LoadObject<UMaterialInterface>(
		    nullptr, TEXT("/Game/Cornucopia/Materials/M_ArenaTerrainMaster.M_ArenaTerrainMaster"));
	}
}

void UArenaGeneratorSubsystem::Deinitialize()
{
	ClearArena();
	Super::Deinitialize();
}

TStatId UArenaGeneratorSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UArenaGeneratorSubsystem, STATGROUP_Tickables);
}

void UArenaGeneratorSubsystem::ClearArena()
{
	for (TObjectPtr<AArenaTerrainChunk>& Chunk : TerrainChunks)
	{
		if (IsValid(Chunk))
		{
			Chunk->Destroy();
		}
	}
	TerrainChunks.Reset();
	VoronoiSites.Reset();
	RiverPaths.Reset();
	TrailPaths.Reset();
	GlobalHeightCm513.Reset();
	GlobalNormals513.Reset();
	GlobalSplatRGBA513.Reset();
	BiomeGrid512.Reset();
	WaterDepthCm512.Reset();
	SlopeDeg512.Reset();
	WalkabilityGrid512.Reset();

	CookedChunkCount = 0;
	bWaitingForCollisionCook = false;
	bArenaReadyForSpawns = false;
	ArenaLayoutHash.Reset();
	HeightfieldQuantizedCRC32 = 0;
}

FString UArenaGeneratorSubsystem::GenerateArena(int32 MatchSeed, EMatchMode Mode)
{
	GenerationStartTimeSec = FPlatformTime::Seconds();
	ClearArena();

	ActiveMatchSeed = MatchSeed;
	ActiveMatchMode = Mode;
	ActiveClearingRadiusCm = (Mode == EMatchMode::QuarterQuell48) ? 9000.0f : 6500.0f;
	ActiveClearingApronCm = 3000.0f;

	// Obtain isolated deterministic RNG streams from UCornucopiaRNGSubsystem.
	FRandomStream LocalTerrainStream(
	    UCornucopiaRNGSubsystem::DeriveChannelSeed(MatchSeed, ECornucopiaRNGChannel::Terrain));
	FRandomStream LocalBiomeStream(
	    UCornucopiaRNGSubsystem::DeriveChannelSeed(MatchSeed, ECornucopiaRNGChannel::Biomes));
	FRandomStream* TerrainRng = &LocalTerrainStream;
	FRandomStream* BiomeRng = &LocalBiomeStream;

	if (UWorld* World = GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (UCornucopiaRNGSubsystem* RNG = GI->GetSubsystem<UCornucopiaRNGSubsystem>())
			{
				if (RNG->GetMatchSeed() != MatchSeed)
				{
					RNG->InitializeMatchSeed(MatchSeed);
				}
				TerrainRng = &RNG->GetStream(ECornucopiaRNGChannel::Terrain);
				BiomeRng = &RNG->GetStream(ECornucopiaRNGChannel::Biomes);
			}
		}
	}

	// Stage 1A: Load DT_ArenaBiomes and generate domain-warped Voronoi biome sites.
	TArray<FArenaBiomeRow> AvailableBiomes;
	LoadBiomeDefinitions(AvailableBiomes);
	GenerateVoronoiSites(AvailableBiomes, *BiomeRng);

	// Stage 1B: Generate seeded rivers/ravines and radial foot trails.
	GenerateRiversAndTrails(*TerrainRng);

	// Stage 1C: Evaluate 513 x 513 heightfield + 4-channel RGBA biome splat weights.
	EvaluateBaseHeightfieldAndBiomes(*TerrainRng);
	CarveRiversAndTrails();
	ApplyCentralClearingFlatten();

	// Stage 1D: 512 x 512 walkability BFS flood-fill + automatic spline land-bridge carving for any islands.
	RebuildWalkabilityAndWaterMetadata();
	const int32 BridgesCarved = RunWalkabilityFloodFillAndBridgeIslands();

	// Stage 1E: Compute seamless continuous global edge normals across the 513 x 513 grid.
	ComputeGlobalStitchedNormals();

	// Stage 1F: Compute deterministic SHA-256 ArenaLayoutHash.
	ArenaLayoutHash = ComputeArenaLayoutHash(MatchSeed, Mode);

	// Stage 1G: ParallelFor FDynamicMesh3 construction + 64 AArenaTerrainChunk actors + async Chaos collision cook.
	BuildAndSpawnAllChunks();

	const double MeshStageMs = (FPlatformTime::Seconds() - GenerationStartTimeSec) * 1000.0;
	UE_LOG(LogCornucopia, Log,
	       TEXT("UArenaGeneratorSubsystem::GenerateArena Seed=%d Mode=%d | Chunks=%d | VoronoiSites=%d | Rivers=%d | "
	            "BridgesCarved=%d | MeshStage=%.2f ms | Hash=%s"),
	       MatchSeed, static_cast<int32>(Mode), TerrainChunks.Num(), VoronoiSites.Num(), RiverPaths.Num(),
	       BridgesCarved, MeshStageMs, *ArenaLayoutHash);

	// Check if all chunks already completed collision synchronously; otherwise gate in Tick().
	CookedChunkCount = 0;
	for (AArenaTerrainChunk* Chunk : TerrainChunks)
	{
		if (IsValid(Chunk) && Chunk->IsCollisionCooked())
		{
			++CookedChunkCount;
		}
	}

	if (CookedChunkCount == TotalChunks)
	{
		FinalizePostCollisionCook();
	}
	else
	{
		bWaitingForCollisionCook = true;
		bArenaReadyForSpawns = false;
	}

	return ArenaLayoutHash;
}

void UArenaGeneratorSubsystem::Tick(float DeltaTime)
{
	if (!bWaitingForCollisionCook)
	{
		return;
	}

	int32 ReadyCount = 0;
	for (AArenaTerrainChunk* Chunk : TerrainChunks)
	{
		if (!IsValid(Chunk))
		{
			continue;
		}
		Chunk->PollCollisionCookCompletion();
		if (Chunk->IsCollisionCooked())
		{
			++ReadyCount;
		}
	}

	CookedChunkCount = ReadyCount;

	if (CookedChunkCount >= TotalChunks)
	{
		FinalizePostCollisionCook();
	}
}

void UArenaGeneratorSubsystem::FinalizePostCollisionCook()
{
	bWaitingForCollisionCook = false;

	if (!WaypointGraph)
	{
		WaypointGraph = NewObject<UArenaWaypointGraph>(this, TEXT("ArenaWaypointGraph"));
	}

	// Strictly gated behind 64/64 Chaos collision-cook completion.
	const bool bGraphValid = WaypointGraph->BuildAndValidatePostCollisionCook(
	    GetWorld(), GlobalHeightCm513, WaterDepthCm512, BiomeGrid512, MaxWalkableSlopeDeg, MaxWadableWaterDepthCm);

	bArenaReadyForSpawns = bGraphValid;

	const double TotalMs = (FPlatformTime::Seconds() - GenerationStartTimeSec) * 1000.0;
	if (!bGraphValid)
	{
		UE_LOG(LogCornucopia, Error,
		       TEXT("UArenaGeneratorSubsystem FAILED post-collision validation (%d/%d chunks cooked) in %.2f ms | "
		            "TraceHits=%d/%d | ReachableNodes=%d/%d | Hash=%s"),
		       CookedChunkCount, TotalChunks, TotalMs, WaypointGraph->GetPhysicsTraceHitCount(),
		       WaypointGraph->GetNodes().Num(), WaypointGraph->GetReachableNodeCount(),
		       WaypointGraph->GetTotalWalkableNodeCount(), *ArenaLayoutHash);
		return;
	}

	UE_LOG(LogCornucopia, Log,
	       TEXT("UArenaGeneratorSubsystem READY (all %d/%d chunks cooked) in %.2f ms | TraceHits=%d/%d | "
	            "ReachableNodes=%d/%d | Hash=%s"),
	       CookedChunkCount, TotalChunks, TotalMs, WaypointGraph->GetPhysicsTraceHitCount(),
	       WaypointGraph->GetNodes().Num(), WaypointGraph->GetReachableNodeCount(),
	       WaypointGraph->GetTotalWalkableNodeCount(), *ArenaLayoutHash);

	OnArenaReady.Broadcast(ArenaLayoutHash, WaypointGraph);
}

void UArenaGeneratorSubsystem::LoadBiomeDefinitions(TArray<FArenaBiomeRow>& OutBiomes) const
{
	OutBiomes.Reset();

	if (BiomeDataTable)
	{
		TArray<FArenaBiomeRow*> Rows;
		BiomeDataTable->GetAllRows<FArenaBiomeRow>(TEXT("UArenaGeneratorSubsystem::LoadBiomeDefinitions"), Rows);
		for (const FArenaBiomeRow* Row : Rows)
		{
			if (Row)
			{
				OutBiomes.Add(*Row);
			}
		}
	}

	if (OutBiomes.Num() >= 3)
	{
		return;
	}

	// Deterministic fallback mirroring Data/Tables/DT_ArenaBiomes.csv when DataTables are not yet imported.
	OutBiomes.Reset();

	auto AddBiome = [&OutBiomes](const TCHAR* Name, EBiomeArchetype Type, int32 Channel, float MinM, float MaxM,
	                             float Freq, float TempC, float HydMult)
	{
		FArenaBiomeRow Row;
		Row.DisplayName = Name;
		Row.BiomeType = Type;
		Row.VertexColorChannel = Channel;
		Row.ElevationMinMeters = MinM;
		Row.ElevationMaxMeters = MaxM;
		Row.NoiseFrequency = Freq;
		Row.AmbientTempC = TempC;
		Row.HydrationDrainMult = HydMult;
		OutBiomes.Add(Row);
	};

	AddBiome(TEXT("Dense Pine Forest"), EBiomeArchetype::DensePineForest, 0, 6.0f, 42.0f, 0.0038f, 14.5f, 0.95f);
	AddBiome(TEXT("River Gorge"), EBiomeArchetype::RiverGorge, 3, -12.0f, 28.0f, 0.0052f, 16.0f, 0.85f);
	AddBiome(TEXT("Rocky Highland Ruins"), EBiomeArchetype::RockyHighlandRuins, 1, 24.0f, 68.0f, 0.0046f, 11.0f, 1.05f);
	AddBiome(TEXT("Scorched Basin"), EBiomeArchetype::ScorchedBasin, 2, 2.0f, 26.0f, 0.0032f, 34.0f, 1.55f);
	AddBiome(TEXT("Misty Marsh"), EBiomeArchetype::MistyMarsh, 3, -4.0f, 10.0f, 0.0041f, 19.5f, 1.10f);
}

void UArenaGeneratorSubsystem::GenerateVoronoiSites(const TArray<FArenaBiomeRow>& AvailableBiomes,
                                                    FRandomStream& BiomeRng)
{
	VoronoiSites.Reset();
	if (AvailableBiomes.IsEmpty())
	{
		return;
	}

	// Deterministically shuffle ALL 5 DT_ArenaBiomes archetypes so EVERY seed prominently displays all 5 biomes
	// around the central Cornucopia clearing across 5 balanced radial sectors (+ secondary outer sites for organic
	// irregularity and 10/10 multi-seed uniqueness).
	TArray<int32> ShuffledIndices;
	ShuffledIndices.Reserve(AvailableBiomes.Num());
	for (int32 i = 0; i < AvailableBiomes.Num(); ++i)
	{
		ShuffledIndices.Add(i);
	}
	for (int32 i = ShuffledIndices.Num() - 1; i > 0; --i)
	{
		const int32 j = BiomeRng.RandRange(0, i);
		ShuffledIndices.Swap(i, j);
	}

	const int32 PrimaryCount = AvailableBiomes.Num(); // Guaranteed all 5 biomes on every seed
	const int32 SecondaryCount = BiomeRng.RandRange(5, 7);
	VoronoiSites.Reserve(PrimaryCount + SecondaryCount);

	const float BaseAngleOffset = BiomeRng.FRandRange(0.0f, UE_TWO_PI);
	const float InnerMinRadiusCm = ActiveClearingRadiusCm + 10500.0f;
	const float InnerMaxRadiusCm = ActiveClearingRadiusCm + 19500.0f;
	const float OuterMinRadiusCm = 27500.0f;
	const float OuterMaxRadiusCm = ArenaHalfExtentCm - 4500.0f;

	// 1. Primary 5-sector ring: 1 guaranteed site per biome archetype evenly framing the clearing
	for (int32 i = 0; i < PrimaryCount; ++i)
	{
		const FArenaBiomeRow& BiomeRow = AvailableBiomes[ShuffledIndices[i]];
		const float SectorAngle = BaseAngleOffset +
		                          (static_cast<float>(i) / static_cast<float>(PrimaryCount)) * UE_TWO_PI +
		                          BiomeRng.FRandRange(-0.20f, 0.20f);
		const float RadiusCm = BiomeRng.FRandRange(InnerMinRadiusCm, InnerMaxRadiusCm);

		FBiomeVoronoiSite Site;
		Site.PositionCm = FVector2D(FMath::Cos(SectorAngle) * RadiusCm, FMath::Sin(SectorAngle) * RadiusCm);
		Site.BiomeType = BiomeRow.BiomeType;
		Site.VertexColorChannel = FMath::Clamp(BiomeRow.VertexColorChannel, 0, 3);
		Site.ElevationMinCm = BiomeRow.ElevationMinMeters * 100.0f;
		Site.ElevationMaxCm = BiomeRow.ElevationMaxMeters * 100.0f;
		Site.NoiseFrequency = BiomeRow.NoiseFrequency;
		VoronoiSites.Add(Site);
	}

	// 2. Secondary outer-ring sites: organic border variation while keeping every biome balanced
	for (int32 i = 0; i < SecondaryCount; ++i)
	{
		const FArenaBiomeRow& BiomeRow = AvailableBiomes[ShuffledIndices[i % PrimaryCount]];
		const float SectorAngle = BaseAngleOffset +
		                          ((static_cast<float>(i) + 0.35f) / static_cast<float>(SecondaryCount)) * UE_TWO_PI +
		                          BiomeRng.FRandRange(-0.24f, 0.24f);
		const float RadiusCm = BiomeRng.FRandRange(OuterMinRadiusCm, OuterMaxRadiusCm);

		FBiomeVoronoiSite Site;
		Site.PositionCm = FVector2D(FMath::Cos(SectorAngle) * RadiusCm, FMath::Sin(SectorAngle) * RadiusCm);
		Site.BiomeType = BiomeRow.BiomeType;
		Site.VertexColorChannel = FMath::Clamp(BiomeRow.VertexColorChannel, 0, 3);
		Site.ElevationMinCm = BiomeRow.ElevationMinMeters * 100.0f;
		Site.ElevationMaxCm = BiomeRow.ElevationMaxMeters * 100.0f;
		Site.NoiseFrequency = BiomeRow.NoiseFrequency;
		VoronoiSites.Add(Site);
	}
}

void UArenaGeneratorSubsystem::GenerateRiversAndTrails(FRandomStream& TerrainRng)
{
	RiverPaths.Reset();
	TrailPaths.Reset();

	// 1 to 2 sinuous spline rivers/ravines curving smoothly around the Cornucopia clearing.
	const int32 RiverCount = TerrainRng.RandRange(1, 2);
	const float MinClearanceCm = ActiveClearingRadiusCm + ActiveClearingApronCm + 3500.0f;

	for (int32 r = 0; r < RiverCount; ++r)
	{
		FRiverSplinePath River;
		River.HalfWidthCm = TerrainRng.FRandRange(650.0f, 1050.0f);
		River.CarveDepthCm = TerrainRng.FRandRange(420.0f, 680.0f);

		const float EntryAngle = TerrainRng.FRandRange(0.0f, UE_TWO_PI);
		const float BendSign = (r % 2 == 0) ? 1.0f : -1.0f;
		const float ExitAngle = EntryAngle + PI + TerrainRng.FRandRange(-0.55f, 0.55f);

		const FVector2D StartPt(FMath::Cos(EntryAngle) * (ArenaHalfExtentCm + 2000.0f),
		                        FMath::Sin(EntryAngle) * (ArenaHalfExtentCm + 2000.0f));
		const FVector2D EndPt(FMath::Cos(ExitAngle) * (ArenaHalfExtentCm + 2000.0f),
		                      FMath::Sin(ExitAngle) * (ArenaHalfExtentCm + 2000.0f));

		const FVector2D Dir = (EndPt - StartPt).GetSafeNormal();
		const FVector2D Perp(-Dir.Y * BendSign, Dir.X * BendSign);
		const float MeanderFreq = TerrainRng.FRandRange(1.5f, 2.8f);
		const float MeanderAmp = TerrainRng.FRandRange(5500.0f, 11000.0f);
		const float Phase = TerrainRng.FRandRange(0.0f, UE_TWO_PI);

		constexpr int32 NumSamples = 48;
		River.PointsCm.Reserve(NumSamples);
		for (int32 s = 0; s < NumSamples; ++s)
		{
			const float T = static_cast<float>(s) / static_cast<float>(NumSamples - 1);
			FVector2D P = FMath::Lerp(StartPt, EndPt, static_cast<double>(T));

			// Add sinuous meander + guaranteed smooth deflection outside Cornucopia clearing.
			const float Envelope = FMath::Sin(T * PI);
			const float Offset = FMath::Sin(T * UE_TWO_PI * MeanderFreq + Phase) * MeanderAmp * Envelope +
			                     Envelope * (MinClearanceCm * 0.95f);
			P += Perp * static_cast<double>(Offset);

			const float DistFromCenter = static_cast<float>(P.Size());
			if (DistFromCenter < MinClearanceCm && DistFromCenter > KINDA_SMALL_NUMBER)
			{
				P = P.GetSafeNormal() * static_cast<double>(MinClearanceCm);
			}
			River.PointsCm.Add(P);
		}
		RiverPaths.Add(MoveTemp(River));
	}

	// 3 to 4 radial foot trails radiating from the clearing edge toward the arena perimeter.
	const int32 TrailCount = TerrainRng.RandRange(3, 4);
	const float TrailBaseAngle = TerrainRng.FRandRange(0.0f, UE_TWO_PI);

	for (int32 t = 0; t < TrailCount; ++t)
	{
		FTrailSplinePath Trail;
		Trail.HalfWidthCm = TerrainRng.FRandRange(220.0f, 320.0f);

		const float Angle = TrailBaseAngle + (static_cast<float>(t) / static_cast<float>(TrailCount)) * UE_TWO_PI +
		                    TerrainRng.FRandRange(-0.25f, 0.25f);
		const FVector2D RadDir(FMath::Cos(Angle), FMath::Sin(Angle));
		const FVector2D Perp(-RadDir.Y, RadDir.X);
		const float WigglePhase = TerrainRng.FRandRange(0.0f, UE_TWO_PI);
		const float WiggleAmp = TerrainRng.FRandRange(1800.0f, 4200.0f);

		constexpr int32 TrailSamples = 28;
		Trail.PointsCm.Reserve(TrailSamples);
		for (int32 s = 0; s < TrailSamples; ++s)
		{
			const float Alpha = static_cast<float>(s) / static_cast<float>(TrailSamples - 1);
			const float Dist = FMath::Lerp(ActiveClearingRadiusCm * 0.85f, ArenaHalfExtentCm - 1200.0f, Alpha);
			const FVector2D P =
			    RadDir * Dist + Perp * (FMath::Sin(Alpha * UE_TWO_PI * 1.75f + WigglePhase) * WiggleAmp * Alpha);
			Trail.PointsCm.Add(P);
		}
		TrailPaths.Add(MoveTemp(Trail));
	}
}

void UArenaGeneratorSubsystem::EvaluateBaseHeightfieldAndBiomes(FRandomStream& TerrainRng)
{
	const int32 NumVerts = GlobalGridDim * GlobalGridDim;
	GlobalHeightCm513.SetNumZeroed(NumVerts);
	GlobalSplatRGBA513.SetNumZeroed(NumVerts);

	const uint32 WarpSeedX = static_cast<uint32>(TerrainRng.GetUnsignedInt());
	const uint32 WarpSeedY = static_cast<uint32>(TerrainRng.GetUnsignedInt());
	const uint32 HeightSeed = static_cast<uint32>(TerrainRng.GetUnsignedInt());
	const uint32 DetailSeed = static_cast<uint32>(TerrainRng.GetUnsignedInt());

	// Parallel row evaluation across the 513 x 513 global heightfield.
	ParallelFor(
	    GlobalGridDim,
	    [&](int32 GY)
	    {
		    const float WorldY = -ArenaHalfExtentCm + static_cast<float>(GY) * VertexSpacingCm;
		    const float WorldYm = WorldY * 0.01f;

		    for (int32 GX = 0; GX < GlobalGridDim; ++GX)
		    {
			    const float WorldX = -ArenaHalfExtentCm + static_cast<float>(GX) * VertexSpacingCm;
			    const float WorldXm = WorldX * 0.01f;

			    // Domain-warped coordinates for organic Voronoi biome borders.
			    const float WarpX = Fbm2D(WorldXm * 0.0045f, WorldYm * 0.0045f, WarpSeedX, 3) * 5800.0f;
			    const float WarpY = Fbm2D(WorldXm * 0.0045f, WorldYm * 0.0045f, WarpSeedY, 3) * 5800.0f;
			    const FVector2D WarpedPos(WorldX + WarpX, WorldY + WarpY);

			    // Soft distance-weighted Voronoi blend across all biome sites.
			    float MinDist = TNumericLimits<float>::Max();
			    for (const FBiomeVoronoiSite& Site : VoronoiSites)
			    {
				    const float D = static_cast<float>(FVector2D::Distance(WarpedPos, Site.PositionCm));
				    MinDist = FMath::Min(MinDist, D);
			    }

			    constexpr float BlendInvScale = 1.0f / 5500.0f; // 55 m smooth biome transition width
			    float TotalWeight = 0.0f;
			    float BlendedMinCm = 0.0f;
			    float BlendedMaxCm = 0.0f;
			    float BlendedFreq = 0.0f;
			    FVector4f SplatWeights(0.0f, 0.0f, 0.0f, 0.0f);

			    for (const FBiomeVoronoiSite& Site : VoronoiSites)
			    {
				    const float D = static_cast<float>(FVector2D::Distance(WarpedPos, Site.PositionCm));
				    const float Delta = (D - MinDist) * BlendInvScale;
				    if (Delta > 8.0f)
				    {
					    continue;
				    }
				    const float W = FMath::Exp(-Delta * Delta);
				    TotalWeight += W;
				    BlendedMinCm += Site.ElevationMinCm * W;
				    BlendedMaxCm += Site.ElevationMaxCm * W;
				    BlendedFreq += Site.NoiseFrequency * W;

				    // Exact 5-biome RGBA encoding (0 extra draw calls):
				    //   R = DensePineForest (TemperateForest)
				    //   G = RockyHighlandRuins (RuinedUrban)
				    //   B = ScorchedBasin (AridBadlands)
				    //   A = RiverGorge (AlpineTundra)
				    //   1 - (R+G+B+A) = MistyMarsh (SwampMarsh)
				    switch (Site.BiomeType)
				    {
				    case EBiomeArchetype::DensePineForest:
					    SplatWeights.X += W;
					    break;
				    case EBiomeArchetype::RockyHighlandRuins:
					    SplatWeights.Y += W;
					    break;
				    case EBiomeArchetype::ScorchedBasin:
					    SplatWeights.Z += W;
					    break;
				    case EBiomeArchetype::RiverGorge:
					    SplatWeights.W += W;
					    break;
				    case EBiomeArchetype::MistyMarsh:
				    default:
					    // Implicit 5th channel: weight lives in (1 - (R+G+B+A))
					    break;
				    }
			    }

			    if (TotalWeight > KINDA_SMALL_NUMBER)
			    {
				    const float InvW = 1.0f / TotalWeight;
				    BlendedMinCm *= InvW;
				    BlendedMaxCm *= InvW;
				    BlendedFreq *= InvW;
				    SplatWeights *= InvW;
			    }
			    else
			    {
				    SplatWeights = FVector4f(1.0f, 0.0f, 0.0f, 0.0f);
				    BlendedMinCm = 400.0f;
				    BlendedMaxCm = 3200.0f;
				    BlendedFreq = 0.0038f;
			    }

			    // Multi-octave FBM height sample in meters -> cm, with subtle ridging for highlands.
			    const float BaseNoise =
			        Fbm2D(WorldXm * BlendedFreq, WorldYm * BlendedFreq, HeightSeed, 5) * 0.5f + 0.5f;
			    const float RidgeNoise =
			        1.0f - FMath::Abs(Fbm2D(WorldXm * BlendedFreq * 1.4f, WorldYm * BlendedFreq * 1.4f, DetailSeed, 3));
			    const float HighlandFactor = SplatWeights.Y;
			    const float CombinedNoise = FMath::Clamp(
			        FMath::Lerp(BaseNoise, BaseNoise * 0.65f + RidgeNoise * 0.35f, HighlandFactor), 0.0f, 1.0f);

			    float HeightCm = FMath::Lerp(BlendedMinCm, BlendedMaxCm, CombinedNoise);

			    // Gentle natural bowl rim rise near the 512 m arena boundary to frame the arena visually.
			    const float RadialDist = FMath::Sqrt(WorldX * WorldX + WorldY * WorldY);
			    const float RimAlpha = SmoothStepRange(ArenaHalfExtentCm - 5500.0f, ArenaHalfExtentCm, RadialDist);
			    HeightCm += RimAlpha * 1400.0f;

			    const int32 Idx = GY * GlobalGridDim + GX;
			    GlobalHeightCm513[Idx] = HeightCm;
			    GlobalSplatRGBA513[Idx] = SplatWeights;
		    }
	    });
}

void UArenaGeneratorSubsystem::CarveRiversAndTrails()
{
	ParallelFor(GlobalGridDim,
	            [&](int32 GY)
	            {
		            const float WorldY = -ArenaHalfExtentCm + static_cast<float>(GY) * VertexSpacingCm;
		            for (int32 GX = 0; GX < GlobalGridDim; ++GX)
		            {
			            const float WorldX = -ArenaHalfExtentCm + static_cast<float>(GX) * VertexSpacingCm;
			            const FVector2D WorldPos(WorldX, WorldY);
			            const int32 Idx = GY * GlobalGridDim + GX;

			            float HeightCm = GlobalHeightCm513[Idx];
			            FVector4f Splat = GlobalSplatRGBA513[Idx];

			            // 1. Carve sinuous rivers/ravines into heightfield and paint riverbed/bank splat weights.
			            for (const FRiverSplinePath& River : RiverPaths)
			            {
				            const float Dist = PointToPolylineDist2D(WorldPos, River.PointsCm);
				            const float BankOuter = River.HalfWidthCm * 2.4f;
				            if (Dist < BankOuter)
				            {
					            const float CarveAlpha =
					                1.0f - SmoothStepRange(River.HalfWidthCm * 0.45f, BankOuter, Dist);
					            const float TargetBedZ = WaterTableZCm - River.CarveDepthCm * 0.35f;
					            HeightCm =
					                FMath::Lerp(HeightCm, FMath::Min(HeightCm - River.CarveDepthCm * 0.55f, TargetBedZ),
					                            CarveAlpha);

					            // Paint Swamp/Riverbed (implicit 5th channel = 0,0,0,0) in channel and slight Blue
					            // (Mud) along banks.
					            const float BedPaint =
					                1.0f - SmoothStepRange(River.HalfWidthCm * 0.5f, River.HalfWidthCm * 1.45f, Dist);
					            const float BankMud = CarveAlpha * (1.0f - BedPaint) * 0.35f;
					            Splat = FMath::Lerp(Splat, FVector4f(0.0f, 0.0f, 0.12f, 0.0f), BedPaint);
					            Splat.Z += BankMud;
				            }
			            }

			            // 2. Carve subtle radial foot trails (smooth elevation + packed-earth splat accent).
			            for (const FTrailSplinePath& Trail : TrailPaths)
			            {
				            const float Dist = PointToPolylineDist2D(WorldPos, Trail.PointsCm);
				            if (Dist < Trail.HalfWidthCm * 1.8f)
				            {
					            const float TrailAlpha =
					                1.0f - SmoothStepRange(Trail.HalfWidthCm * 0.4f, Trail.HalfWidthCm * 1.8f, Dist);
					            // Only flatten dry trail segments slightly above water table so trails form natural
					            // fords.
					            if (HeightCm < WaterTableZCm + 30.0f)
					            {
						            HeightCm = FMath::Lerp(HeightCm, WaterTableZCm + 35.0f, TrailAlpha * 0.65f);
					            }
					            Splat = FMath::Lerp(Splat, FVector4f(0.25f, 0.15f, 0.60f, 0.0f), TrailAlpha * 0.5f);
				            }
			            }

			            const float SplatSum = Splat.X + Splat.Y + Splat.Z + Splat.W;
			            if (SplatSum > 1.0f)
			            {
				            Splat /= SplatSum;
			            }

			            GlobalHeightCm513[Idx] = HeightCm;
			            GlobalSplatRGBA513[Idx] = Splat;
		            }
	            });
}

void UArenaGeneratorSubsystem::ApplyCentralClearingFlatten()
{
	const float OuterRadiusCm = ActiveClearingRadiusCm + ActiveClearingApronCm;

	ParallelFor(GlobalGridDim,
	            [&](int32 GY)
	            {
		            const float WorldY = -ArenaHalfExtentCm + static_cast<float>(GY) * VertexSpacingCm;
		            for (int32 GX = 0; GX < GlobalGridDim; ++GX)
		            {
			            const float WorldX = -ArenaHalfExtentCm + static_cast<float>(GX) * VertexSpacingCm;
			            const float Dist = FMath::Sqrt(WorldX * WorldX + WorldY * WorldY);
			            if (Dist >= OuterRadiusCm)
			            {
				            continue;
			            }

			            const int32 Idx = GY * GlobalGridDim + GX;
			            // Smooth Hermite transition apron from flat Cornucopia clearing (Z = 0 cm) into surrounding
			            // biomes.
			            const float ApronAlpha = SmoothStepRange(ActiveClearingRadiusCm, OuterRadiusCm, Dist);
			            GlobalHeightCm513[Idx] = FMath::Lerp(0.0f, GlobalHeightCm513[Idx], ApronAlpha);

			            if (ApronAlpha < 0.5f)
			            {
				            // Clearing ground is dry forest/grass + packed dirt (never riverbed/marsh).
				            FVector4f Splat = GlobalSplatRGBA513[Idx];
				            Splat = FMath::Lerp(FVector4f(0.70f, 0.15f, 0.15f, 0.0f), Splat, ApronAlpha * 2.0f);
				            const float Sum = Splat.X + Splat.Y + Splat.Z + Splat.W;
				            GlobalSplatRGBA513[Idx] = (Sum > 1.0f) ? (Splat / Sum) : Splat;
			            }
		            }
	            });
}

void UArenaGeneratorSubsystem::RebuildWalkabilityAndWaterMetadata()
{
	const int32 NumCells = MetaGridDim * MetaGridDim;
	BiomeGrid512.SetNumZeroed(NumCells);
	WaterDepthCm512.SetNumZeroed(NumCells);
	SlopeDeg512.SetNumZeroed(NumCells);
	WalkabilityGrid512.SetNumZeroed(NumCells);

	ParallelFor(MetaGridDim,
	            [&](int32 CY)
	            {
		            for (int32 CX = 0; CX < MetaGridDim; ++CX)
		            {
			            const int32 V00 = CY * GlobalGridDim + CX;
			            const int32 V10 = V00 + 1;
			            const int32 V01 = (CY + 1) * GlobalGridDim + CX;
			            const int32 V11 = V01 + 1;

			            const float H00 = GlobalHeightCm513[V00];
			            const float H10 = GlobalHeightCm513[V10];
			            const float H01 = GlobalHeightCm513[V01];
			            const float H11 = GlobalHeightCm513[V11];

			            const float AvgH = 0.25f * (H00 + H10 + H01 + H11);
			            const float dZdX = 0.5f * ((H10 - H00) + (H11 - H01)) / VertexSpacingCm;
			            const float dZdY = 0.5f * ((H01 - H00) + (H11 - H10)) / VertexSpacingCm;
			            const FVector3f Normal = FVector3f(-dZdX, -dZdY, 1.0f).GetSafeNormal();
			            const float SlopeDeg =
			                FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Normal.Z, -1.0f, 1.0f)));
			            const float WaterDepth = FMath::Max(0.0f, WaterTableZCm - AvgH);

			            // Determine dominant biome from exact 5-channel RGBA splat weights (5th = 1 - (R+G+B+A) =
			            // MistyMarsh).
			            const FVector4f& S = GlobalSplatRGBA513[V00];
			            const float MarshW = FMath::Clamp(1.0f - (S.X + S.Y + S.Z + S.W), 0.0f, 1.0f);
			            EBiomeArchetype DominantBiome = EBiomeArchetype::DensePineForest;
			            float MaxW = S.X;
			            if (S.Y > MaxW)
			            {
				            MaxW = S.Y;
				            DominantBiome = EBiomeArchetype::RockyHighlandRuins;
			            }
			            if (S.Z > MaxW)
			            {
				            MaxW = S.Z;
				            DominantBiome = EBiomeArchetype::ScorchedBasin;
			            }
			            if (S.W > MaxW)
			            {
				            MaxW = S.W;
				            DominantBiome = EBiomeArchetype::RiverGorge;
			            }
			            if (MarshW > MaxW)
			            {
				            DominantBiome = EBiomeArchetype::MistyMarsh;
			            }

			            const int32 CellIdx = CY * MetaGridDim + CX;
			            BiomeGrid512[CellIdx] = static_cast<uint8>(DominantBiome);
			            WaterDepthCm512[CellIdx] = WaterDepth;
			            SlopeDeg512[CellIdx] = SlopeDeg;

			            const bool bWalkable =
			                (SlopeDeg <= MaxWalkableSlopeDeg) && (WaterDepth <= MaxWadableWaterDepthCm);
			            WalkabilityGrid512[CellIdx] = bWalkable ? WalkFlag_Walkable : 0;
		            }
	            });
}

int32 UArenaGeneratorSubsystem::RunWalkabilityFloodFillAndBridgeIslands()
{
	int32 TotalBridgesCarved = 0;
	constexpr int32 MaxRepairPasses = 6;
	constexpr int32 MinIslandCellsToBridge = 12;

	static constexpr int32 N4[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

	TArray<int32> Queue;
	Queue.Reserve(MetaGridDim * MetaGridDim);
	TArray<int32> ComponentId;
	ComponentId.SetNumUninitialized(MetaGridDim * MetaGridDim);

	for (int32 Pass = 0; Pass < MaxRepairPasses; ++Pass)
	{
		// Clear Connected bit & component IDs.
		for (int32 i = 0; i < WalkabilityGrid512.Num(); ++i)
		{
			WalkabilityGrid512[i] &= ~WalkFlag_Connected;
			ComponentId[i] = INDEX_NONE;
		}

		// Step 1: BFS flood-fill from Cornucopia center (256, 256).
		const int32 CenterIdx = (MetaGridDim / 2) * MetaGridDim + (MetaGridDim / 2);
		WalkabilityGrid512[CenterIdx] |= WalkFlag_Walkable | WalkFlag_Connected;
		ComponentId[CenterIdx] = 0;

		Queue.Reset();
		Queue.Add(CenterIdx);
		int32 Head = 0;

		while (Head < Queue.Num())
		{
			const int32 Cur = Queue[Head++];
			const int32 CX = Cur % MetaGridDim;
			const int32 CY = Cur / MetaGridDim;

			for (int32 d = 0; d < 4; ++d)
			{
				const int32 NX = CX + N4[d][0];
				const int32 NY = CY + N4[d][1];
				if (NX < 0 || NX >= MetaGridDim || NY < 0 || NY >= MetaGridDim)
				{
					continue;
				}
				const int32 NIdx = NY * MetaGridDim + NX;
				if ((WalkabilityGrid512[NIdx] & WalkFlag_Walkable) && !(WalkabilityGrid512[NIdx] & WalkFlag_Connected))
				{
					WalkabilityGrid512[NIdx] |= WalkFlag_Connected;
					ComponentId[NIdx] = 0;
					Queue.Add(NIdx);
				}
			}
		}

		// Step 2: Detect disconnected walkable islands.
		int32 NextCompId = 1;
		TArray<FIntPoint> IslandSeedCells;

		for (int32 Idx = 0; Idx < WalkabilityGrid512.Num(); ++Idx)
		{
			if (!(WalkabilityGrid512[Idx] & WalkFlag_Walkable) || ComponentId[Idx] != INDEX_NONE)
			{
				continue;
			}

			const int32 Comp = NextCompId++;
			TArray<int32> CompCells;
			CompCells.Add(Idx);
			ComponentId[Idx] = Comp;
			int32 CHead = 0;

			// Track cell closest to arena center (256, 256) as bridge anchor on this island.
			int32 BestIslandCellIdx = Idx;
			float BestCenterDistSq = TNumericLimits<float>::Max();

			while (CHead < CompCells.Num())
			{
				const int32 C = CompCells[CHead++];
				const int32 CX = C % MetaGridDim;
				const int32 CY = C / MetaGridDim;
				const float CenterDistSq = FMath::Square(static_cast<float>(CX - MetaGridDim / 2)) +
				                           FMath::Square(static_cast<float>(CY - MetaGridDim / 2));
				if (CenterDistSq < BestCenterDistSq)
				{
					BestCenterDistSq = CenterDistSq;
					BestIslandCellIdx = C;
				}

				for (int32 d = 0; d < 4; ++d)
				{
					const int32 NX = CX + N4[d][0];
					const int32 NY = CY + N4[d][1];
					if (NX < 0 || NX >= MetaGridDim || NY < 0 || NY >= MetaGridDim)
					{
						continue;
					}
					const int32 NIdx = NY * MetaGridDim + NX;
					if ((WalkabilityGrid512[NIdx] & WalkFlag_Walkable) && ComponentId[NIdx] == INDEX_NONE)
					{
						ComponentId[NIdx] = Comp;
						CompCells.Add(NIdx);
					}
				}
			}

			if (CompCells.Num() >= MinIslandCellsToBridge)
			{
				IslandSeedCells.Add(FIntPoint(BestIslandCellIdx % MetaGridDim, BestIslandCellIdx / MetaGridDim));
			}
		}

		if (IslandSeedCells.IsEmpty())
		{
			break;
		}

		// Step 3: For each disconnected island, find the nearest main-component cell and carve a smooth
		// land-bridge/ford.
		for (const FIntPoint& IslandCell : IslandSeedCells)
		{
			// Ray-step / spiral search toward center to find closest connected cell in component 0.
			FIntPoint BestTarget(MetaGridDim / 2, MetaGridDim / 2);
			int32 BestDistSq = TNumericLimits<int32>::Max();

			// Stride-4 coarse scan over main component for fast deterministic nearest connected cell.
			for (int32 Y = 0; Y < MetaGridDim; Y += 4)
			{
				for (int32 X = 0; X < MetaGridDim; X += 4)
				{
					if (ComponentId[Y * MetaGridDim + X] == 0)
					{
						const int32 DX = X - IslandCell.X;
						const int32 DY = Y - IslandCell.Y;
						const int32 DSq = DX * DX + DY * DY;
						if (DSq < BestDistSq)
						{
							BestDistSq = DSq;
							BestTarget = FIntPoint(X, Y);
						}
					}
				}
			}

			CarveLandBridgeSegment(IslandCell, BestTarget);
			++TotalBridgesCarved;
		}

		RebuildWalkabilityAndWaterMetadata();
	}

	return TotalBridgesCarved;
}

void UArenaGeneratorSubsystem::CarveLandBridgeSegment(const FIntPoint& StartCell, const FIntPoint& EndCell)
{
	const int32 StartVIdx = FMath::Clamp(StartCell.Y, 0, GlobalGridDim - 1) * GlobalGridDim +
	                        FMath::Clamp(StartCell.X, 0, GlobalGridDim - 1);
	const int32 EndVIdx =
	    FMath::Clamp(EndCell.Y, 0, GlobalGridDim - 1) * GlobalGridDim + FMath::Clamp(EndCell.X, 0, GlobalGridDim - 1);

	const float StartH = FMath::Max(GlobalHeightCm513[StartVIdx], WaterTableZCm + 30.0f);
	const float EndH = FMath::Max(GlobalHeightCm513[EndVIdx], WaterTableZCm + 30.0f);

	const FVector2D A(static_cast<double>(StartCell.X), static_cast<double>(StartCell.Y));
	const FVector2D B(static_cast<double>(EndCell.X), static_cast<double>(EndCell.Y));
	const float SegLenCells = static_cast<float>(FVector2D::Distance(A, B));
	if (SegLenCells < 1.0f)
	{
		return;
	}

	constexpr float BridgeHalfWidthCells = 4.5f; // ~9 m wide shallow ford / land-bridge
	const int32 MinX =
	    FMath::Clamp(FMath::FloorToInt(static_cast<float>(FMath::Min(A.X, B.X)) - BridgeHalfWidthCells - 2.0f), 0,
	                 GlobalGridDim - 1);
	const int32 MaxX = FMath::Clamp(
	    FMath::CeilToInt(static_cast<float>(FMath::Max(A.X, B.X)) + BridgeHalfWidthCells + 2.0f), 0, GlobalGridDim - 1);
	const int32 MinY =
	    FMath::Clamp(FMath::FloorToInt(static_cast<float>(FMath::Min(A.Y, B.Y)) - BridgeHalfWidthCells - 2.0f), 0,
	                 GlobalGridDim - 1);
	const int32 MaxY = FMath::Clamp(
	    FMath::CeilToInt(static_cast<float>(FMath::Max(A.Y, B.Y)) + BridgeHalfWidthCells + 2.0f), 0, GlobalGridDim - 1);

	const FVector2D AB = B - A;
	const double ABLenSq = AB.SizeSquared();

	for (int32 Y = MinY; Y <= MaxY; ++Y)
	{
		for (int32 X = MinX; X <= MaxX; ++X)
		{
			const FVector2D P(static_cast<double>(X), static_cast<double>(Y));
			const double T = FMath::Clamp(FVector2D::DotProduct(P - A, AB) / ABLenSq, 0.0, 1.0);
			const FVector2D Closest = A + AB * T;
			const float DistCells = static_cast<float>(FVector2D::Distance(P, Closest));

			if (DistCells > BridgeHalfWidthCells + 1.5f)
			{
				continue;
			}

			const float Alpha =
			    1.0f - SmoothStepRange(BridgeHalfWidthCells * 0.45f, BridgeHalfWidthCells + 1.5f, DistCells);
			const float TargetH =
			    FMath::Max(FMath::Lerp(StartH, EndH, SmoothStep01(static_cast<float>(T))), WaterTableZCm + 25.0f);

			const int32 VIdx = Y * GlobalGridDim + X;
			GlobalHeightCm513[VIdx] = FMath::Lerp(GlobalHeightCm513[VIdx], TargetH, Alpha);

			// Accent bridge/ford surface slightly toward packed earth/stone.
			FVector4f Splat = GlobalSplatRGBA513[VIdx];
			Splat = FMath::Lerp(Splat, FVector4f(0.15f, 0.45f, 0.40f, 0.0f), Alpha * 0.6f);
			const float Sum = Splat.X + Splat.Y + Splat.Z + Splat.W;
			GlobalSplatRGBA513[VIdx] = (Sum > KINDA_SMALL_NUMBER) ? (Splat / Sum) : FVector4f(0.0f, 1.0f, 0.0f, 0.0f);
		}
	}
}

void UArenaGeneratorSubsystem::ComputeGlobalStitchedNormals()
{
	GlobalNormals513.SetNumUninitialized(GlobalGridDim * GlobalGridDim);

	// Central-difference normals computed over the global 513 x 513 heightfield so every
	// shared vertex along chunk boundaries receives the exact bit-identical normal vector.
	ParallelFor(GlobalGridDim,
	            [&](int32 GY)
	            {
		            const int32 GyD = FMath::Max(0, GY - 1);
		            const int32 GyU = FMath::Min(GlobalGridDim - 1, GY + 1);
		            const float DeltaY = static_cast<float>(GyU - GyD) * VertexSpacingCm;

		            for (int32 GX = 0; GX < GlobalGridDim; ++GX)
		            {
			            const int32 GxL = FMath::Max(0, GX - 1);
			            const int32 GxR = FMath::Min(GlobalGridDim - 1, GX + 1);
			            const float DeltaX = static_cast<float>(GxR - GxL) * VertexSpacingCm;

			            const float dZdX = (GlobalHeightCm513[GY * GlobalGridDim + GxR] -
			                                GlobalHeightCm513[GY * GlobalGridDim + GxL]) /
			                               DeltaX;
			            const float dZdY = (GlobalHeightCm513[GyU * GlobalGridDim + GX] -
			                                GlobalHeightCm513[GyD * GlobalGridDim + GX]) /
			                               DeltaY;

			            GlobalNormals513[GY * GlobalGridDim + GX] = FVector3f(-dZdX, -dZdY, 1.0f).GetSafeNormal();
		            }
	            });
}

void UArenaGeneratorSubsystem::BuildAndSpawnAllChunks()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		UE_LOG(LogCornucopia, Error, TEXT("UArenaGeneratorSubsystem::BuildAndSpawnAllChunks called with null UWorld!"));
		return;
	}

	// Build all 64 FDynamicMesh3 chunk meshes concurrently on worker threads.
	TArray<UE::Geometry::FDynamicMesh3> ChunkMeshes;
	ChunkMeshes.SetNum(TotalChunks);

	constexpr float UVTileScale = 1.0f / 800.0f; // 8 m world-space seamless texture tile

	ParallelFor(
	    TotalChunks,
	    [&](int32 ChunkIdx)
	    {
		    const int32 ChunkX = ChunkIdx % ChunksPerAxis;
		    const int32 ChunkY = ChunkIdx / ChunksPerAxis;
		    const int32 BaseGX = ChunkX * QuadsPerChunkAxis;
		    const int32 BaseGY = ChunkY * QuadsPerChunkAxis;

		    UE::Geometry::FDynamicMesh3& Mesh = ChunkMeshes[ChunkIdx];
		    Mesh.EnableAttributes();
		    Mesh.Attributes()->EnablePrimaryColors();

		    UE::Geometry::FDynamicMeshNormalOverlay* NormalOverlay = Mesh.Attributes()->PrimaryNormals();
		    UE::Geometry::FDynamicMeshUVOverlay* UVOverlay = Mesh.Attributes()->PrimaryUV();
		    UE::Geometry::FDynamicMeshColorOverlay* ColorOverlay = Mesh.Attributes()->PrimaryColors();

		    constexpr int32 ChunkVertCount = VertsPerChunkAxis * VertsPerChunkAxis;
		    TArray<int32> VertIds;
		    TArray<int32> NormIds;
		    TArray<int32> UVIds;
		    TArray<int32> ColorIds;
		    VertIds.SetNumUninitialized(ChunkVertCount);
		    NormIds.SetNumUninitialized(ChunkVertCount);
		    UVIds.SetNumUninitialized(ChunkVertCount);
		    ColorIds.SetNumUninitialized(ChunkVertCount);

		    for (int32 LY = 0; LY < VertsPerChunkAxis; ++LY)
		    {
			    const int32 GY = BaseGY + LY;
			    const float LocalY = static_cast<float>(LY) * VertexSpacingCm;
			    const float WorldY = -ArenaHalfExtentCm + static_cast<float>(GY) * VertexSpacingCm;

			    for (int32 LX = 0; LX < VertsPerChunkAxis; ++LX)
			    {
				    const int32 GX = BaseGX + LX;
				    const float LocalX = static_cast<float>(LX) * VertexSpacingCm;
				    const float WorldX = -ArenaHalfExtentCm + static_cast<float>(GX) * VertexSpacingCm;

				    const int32 GlobalIdx = GY * GlobalGridDim + GX;
				    const int32 LocalIdx = LY * VertsPerChunkAxis + LX;

				    const float Z = GlobalHeightCm513[GlobalIdx];
				    const FVector3f& Normal = GlobalNormals513[GlobalIdx];
				    const FVector4f& Splat = GlobalSplatRGBA513[GlobalIdx];

				    VertIds[LocalIdx] = Mesh.AppendVertex(FVector3d(LocalX, LocalY, Z));
				    NormIds[LocalIdx] = NormalOverlay->AppendElement(Normal);
				    UVIds[LocalIdx] = UVOverlay->AppendElement(FVector2f(WorldX * UVTileScale, WorldY * UVTileScale));
				    ColorIds[LocalIdx] = ColorOverlay->AppendElement(Splat);
			    }
		    }

		    // Append 64 x 64 x 2 = 8192 triangles per chunk with UE left-handed outward (+Z) winding:
		    // GeometryCore VectorUtil::Normal(A, B, C) = Normalize((C - A) x (B - A)).
		    // For I00=(x,y), I10=(x+1,y), I01=(x,y+1), I11=(x+1,y+1):
		    //   T0=(I00, I11, I10) -> (+X,0,0) x (+X,+Y,0) = +Z
		    //   T1=(I00, I01, I11) -> (+X,+Y,0) x (0,+Y,0) = +Z
		    for (int32 QY = 0; QY < QuadsPerChunkAxis; ++QY)
		    {
			    for (int32 QX = 0; QX < QuadsPerChunkAxis; ++QX)
			    {
				    const int32 I00 = QY * VertsPerChunkAxis + QX;
				    const int32 I10 = I00 + 1;
				    const int32 I01 = (QY + 1) * VertsPerChunkAxis + QX;
				    const int32 I11 = I01 + 1;

				    const int32 T0 = Mesh.AppendTriangle(VertIds[I00], VertIds[I11], VertIds[I10]);
				    if (T0 >= 0)
				    {
					    NormalOverlay->SetTriangle(T0,
					                               UE::Geometry::FIndex3i(NormIds[I00], NormIds[I11], NormIds[I10]));
					    UVOverlay->SetTriangle(T0, UE::Geometry::FIndex3i(UVIds[I00], UVIds[I11], UVIds[I10]));
					    ColorOverlay->SetTriangle(T0,
					                              UE::Geometry::FIndex3i(ColorIds[I00], ColorIds[I11], ColorIds[I10]));
				    }

				    const int32 T1 = Mesh.AppendTriangle(VertIds[I00], VertIds[I01], VertIds[I11]);
				    if (T1 >= 0)
				    {
					    NormalOverlay->SetTriangle(T1,
					                               UE::Geometry::FIndex3i(NormIds[I00], NormIds[I01], NormIds[I11]));
					    UVOverlay->SetTriangle(T1, UE::Geometry::FIndex3i(UVIds[I00], UVIds[I01], UVIds[I11]));
					    ColorOverlay->SetTriangle(T1,
					                              UE::Geometry::FIndex3i(ColorIds[I00], ColorIds[I01], ColorIds[I11]));
				    }
			    }
		    }
	    });

	// Ensure M_ArenaTerrainMaster is loaded before spawning all 64 terrain chunks.
	if (!TerrainMasterMaterial)
	{
		TerrainMasterMaterial = LoadObject<UMaterialInterface>(
		    nullptr, TEXT("/Game/Cornucopia/Materials/M_ArenaTerrainMaster.M_ArenaTerrainMaster"));
	}

	// Spawn 64 AArenaTerrainChunk actors on the Game Thread and kick off async Chaos collision cooking.
	TerrainChunks.Reserve(TotalChunks);
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	for (int32 ChunkIdx = 0; ChunkIdx < TotalChunks; ++ChunkIdx)
	{
		const int32 ChunkX = ChunkIdx % ChunksPerAxis;
		const int32 ChunkY = ChunkIdx / ChunksPerAxis;
		const FVector ChunkOrigin(-ArenaHalfExtentCm + static_cast<float>(ChunkX) * ChunkSizeCm,
		                          -ArenaHalfExtentCm + static_cast<float>(ChunkY) * ChunkSizeCm, 0.0f);

		AArenaTerrainChunk* ChunkActor = World->SpawnActor<AArenaTerrainChunk>(
		    AArenaTerrainChunk::StaticClass(), FTransform(FRotator::ZeroRotator, ChunkOrigin), SpawnParams);

		if (ChunkActor)
		{
			ChunkActor->InitializeChunkMesh(FIntPoint(ChunkX, ChunkY), MoveTemp(ChunkMeshes[ChunkIdx]),
			                                TerrainMasterMaterial);
			TerrainChunks.Add(ChunkActor);
		}
	}
}

FString UArenaGeneratorSubsystem::ComputeArenaLayoutHash(int32 MatchSeed, EMatchMode Mode)
{
	// Quantize heightfield to integer millimeters for bit-identical cross-run CRC32.
	TArray<int32> QuantizedMm;
	QuantizedMm.SetNumUninitialized(GlobalHeightCm513.Num());
	for (int32 i = 0; i < GlobalHeightCm513.Num(); ++i)
	{
		QuantizedMm[i] = FMath::RoundToInt(GlobalHeightCm513[i] * 10.0f);
	}
	HeightfieldQuantizedCRC32 = FCrc::MemCrc32(QuantizedMm.GetData(), QuantizedMm.Num() * sizeof(int32));

	FCornucopiaSHA256 Sha;
	Sha.Update(&MatchSeed, sizeof(MatchSeed));
	const uint8 ModeByte = static_cast<uint8>(Mode);
	Sha.Update(&ModeByte, sizeof(ModeByte));
	const int32 ClearingMm = FMath::RoundToInt(ActiveClearingRadiusCm * 10.0f);
	Sha.Update(&ClearingMm, sizeof(ClearingMm));
	Sha.Update(&HeightfieldQuantizedCRC32, sizeof(HeightfieldQuantizedCRC32));

	for (const FBiomeVoronoiSite& Site : VoronoiSites)
	{
		const int32 XMm = FMath::RoundToInt(Site.PositionCm.X * 10.0f);
		const int32 YMm = FMath::RoundToInt(Site.PositionCm.Y * 10.0f);
		const uint8 BiomeByte = static_cast<uint8>(Site.BiomeType);
		Sha.Update(&XMm, sizeof(XMm));
		Sha.Update(&YMm, sizeof(YMm));
		Sha.Update(&BiomeByte, sizeof(BiomeByte));
	}

	return Sha.FinalizeHex();
}

bool UArenaGeneratorSubsystem::IsLocationValidForSpawn(const FVector& WorldLocation, float MaxSlopeDeg,
                                                       bool bAllowShallowWater) const
{
	// Strict gate: reject all spawn queries until 64/64 collision cooks AND WaypointGraph BFS complete.
	if (!bArenaReadyForSpawns || !WaypointGraph || !WaypointGraph->IsValidated())
	{
		return false;
	}

	if (!WaypointGraph->IsConnectedToCenter(WorldLocation))
	{
		return false;
	}

	const float SlopeDeg = SampleSlopeDegreesAtWorldXY(WorldLocation.X, WorldLocation.Y);
	if (SlopeDeg > MaxSlopeDeg)
	{
		return false;
	}

	const float WaterDepth = SampleWaterDepthAtWorldXY(WorldLocation.X, WorldLocation.Y);
	const float MaxAllowedWater = bAllowShallowWater ? MaxWadableWaterDepthCm : 0.0f;
	return WaterDepth <= MaxAllowedWater;
}

float UArenaGeneratorSubsystem::SampleHeightAtWorldXY(float WorldX, float WorldY) const
{
	if (GlobalHeightCm513.Num() != GlobalGridDim * GlobalGridDim)
	{
		return 0.0f;
	}

	const float U = FMath::Clamp((WorldX + ArenaHalfExtentCm) / ArenaSizeCm, 0.0f, 1.0f) * (GlobalGridDim - 1);
	const float V = FMath::Clamp((WorldY + ArenaHalfExtentCm) / ArenaSizeCm, 0.0f, 1.0f) * (GlobalGridDim - 1);
	const int32 X0 = FMath::Clamp(FMath::FloorToInt(U), 0, GlobalGridDim - 1);
	const int32 Y0 = FMath::Clamp(FMath::FloorToInt(V), 0, GlobalGridDim - 1);
	const int32 X1 = FMath::Min(X0 + 1, GlobalGridDim - 1);
	const int32 Y1 = FMath::Min(Y0 + 1, GlobalGridDim - 1);
	const float Fx = U - static_cast<float>(X0);
	const float Fy = V - static_cast<float>(Y0);

	const float H00 = GlobalHeightCm513[Y0 * GlobalGridDim + X0];
	const float H10 = GlobalHeightCm513[Y0 * GlobalGridDim + X1];
	const float H01 = GlobalHeightCm513[Y1 * GlobalGridDim + X0];
	const float H11 = GlobalHeightCm513[Y1 * GlobalGridDim + X1];
	return FMath::Lerp(FMath::Lerp(H00, H10, Fx), FMath::Lerp(H01, H11, Fx), Fy);
}

float UArenaGeneratorSubsystem::SampleSlopeDegreesAtWorldXY(float WorldX, float WorldY) const
{
	if (SlopeDeg512.Num() != MetaGridDim * MetaGridDim)
	{
		return 0.0f;
	}
	const int32 CX =
	    FMath::Clamp(FMath::FloorToInt((WorldX + ArenaHalfExtentCm) / VertexSpacingCm), 0, MetaGridDim - 1);
	const int32 CY =
	    FMath::Clamp(FMath::FloorToInt((WorldY + ArenaHalfExtentCm) / VertexSpacingCm), 0, MetaGridDim - 1);
	return SlopeDeg512[CY * MetaGridDim + CX];
}

float UArenaGeneratorSubsystem::SampleWaterDepthAtWorldXY(float WorldX, float WorldY) const
{
	if (WaterDepthCm512.Num() != MetaGridDim * MetaGridDim)
	{
		return 0.0f;
	}
	const int32 CX =
	    FMath::Clamp(FMath::FloorToInt((WorldX + ArenaHalfExtentCm) / VertexSpacingCm), 0, MetaGridDim - 1);
	const int32 CY =
	    FMath::Clamp(FMath::FloorToInt((WorldY + ArenaHalfExtentCm) / VertexSpacingCm), 0, MetaGridDim - 1);
	return WaterDepthCm512[CY * MetaGridDim + CX];
}

EBiomeArchetype UArenaGeneratorSubsystem::SampleBiomeAtWorldXY(float WorldX, float WorldY) const
{
	if (BiomeGrid512.Num() != MetaGridDim * MetaGridDim)
	{
		return EBiomeArchetype::DensePineForest;
	}
	const int32 CX =
	    FMath::Clamp(FMath::FloorToInt((WorldX + ArenaHalfExtentCm) / VertexSpacingCm), 0, MetaGridDim - 1);
	const int32 CY =
	    FMath::Clamp(FMath::FloorToInt((WorldY + ArenaHalfExtentCm) / VertexSpacingCm), 0, MetaGridDim - 1);
	return static_cast<EBiomeArchetype>(BiomeGrid512[CY * MetaGridDim + CX]);
}

bool UArenaGeneratorSubsystem::FlattenLocalTerrainPad(const FVector2D& CenterWorldXY, float PadRadiusCm)
{
	if (GlobalHeightCm513.Num() != GlobalGridDim * GlobalGridDim || TerrainChunks.Num() != TotalChunks)
	{
		return false;
	}

	const float OuterRadiusCm = PadRadiusCm + 250.0f;
	const float TargetZ = FMath::Max(SampleHeightAtWorldXY(CenterWorldXY.X, CenterWorldXY.Y), WaterTableZCm + 60.0f);

	const int32 MinGX =
	    FMath::Clamp(FMath::FloorToInt((CenterWorldXY.X - OuterRadiusCm + ArenaHalfExtentCm) / VertexSpacingCm), 0,
	                 GlobalGridDim - 1);
	const int32 MaxGX =
	    FMath::Clamp(FMath::CeilToInt((CenterWorldXY.X + OuterRadiusCm + ArenaHalfExtentCm) / VertexSpacingCm), 0,
	                 GlobalGridDim - 1);
	const int32 MinGY =
	    FMath::Clamp(FMath::FloorToInt((CenterWorldXY.Y - OuterRadiusCm + ArenaHalfExtentCm) / VertexSpacingCm), 0,
	                 GlobalGridDim - 1);
	const int32 MaxGY =
	    FMath::Clamp(FMath::CeilToInt((CenterWorldXY.Y + OuterRadiusCm + ArenaHalfExtentCm) / VertexSpacingCm), 0,
	                 GlobalGridDim - 1);

	TSet<int32> DirtyChunks;
	for (int32 GY = MinGY; GY <= MaxGY; ++GY)
	{
		const float WY = -ArenaHalfExtentCm + static_cast<float>(GY) * VertexSpacingCm;
		for (int32 GX = MinGX; GX <= MaxGX; ++GX)
		{
			const float WX = -ArenaHalfExtentCm + static_cast<float>(GX) * VertexSpacingCm;
			const float Dist = FMath::Sqrt(FMath::Square(WX - CenterWorldXY.X) + FMath::Square(WY - CenterWorldXY.Y));
			if (Dist > OuterRadiusCm)
			{
				continue;
			}

			const float Alpha = SmoothStepRange(PadRadiusCm, OuterRadiusCm, Dist);
			const int32 VIdx = GY * GlobalGridDim + GX;
			GlobalHeightCm513[VIdx] = FMath::Lerp(TargetZ, GlobalHeightCm513[VIdx], Alpha);

			const int32 CX0 = FMath::Clamp(GX / QuadsPerChunkAxis, 0, ChunksPerAxis - 1);
			const int32 CY0 = FMath::Clamp(GY / QuadsPerChunkAxis, 0, ChunksPerAxis - 1);
			DirtyChunks.Add(CY0 * ChunksPerAxis + CX0);
			if (GX > 0 && (GX % QuadsPerChunkAxis) == 0)
			{
				DirtyChunks.Add(CY0 * ChunksPerAxis + (CX0 - 1));
			}
			if (GY > 0 && (GY % QuadsPerChunkAxis) == 0)
			{
				DirtyChunks.Add((CY0 - 1) * ChunksPerAxis + CX0);
			}
		}
	}

	if (DirtyChunks.IsEmpty())
	{
		return false;
	}

	RebuildWalkabilityAndWaterMetadata();
	ComputeGlobalStitchedNormals();

	constexpr float UVTileScale = 1.0f / 800.0f;
	for (const int32 ChunkIdx : DirtyChunks)
	{
		AArenaTerrainChunk* ChunkActor = TerrainChunks.IsValidIndex(ChunkIdx) ? TerrainChunks[ChunkIdx] : nullptr;
		if (!IsValid(ChunkActor))
		{
			continue;
		}

		const int32 ChunkX = ChunkIdx % ChunksPerAxis;
		const int32 ChunkY = ChunkIdx / ChunksPerAxis;
		const int32 BaseGX = ChunkX * QuadsPerChunkAxis;
		const int32 BaseGY = ChunkY * QuadsPerChunkAxis;

		UE::Geometry::FDynamicMesh3 Mesh;
		Mesh.EnableAttributes();
		Mesh.Attributes()->EnablePrimaryColors();
		UE::Geometry::FDynamicMeshNormalOverlay* NormalOverlay = Mesh.Attributes()->PrimaryNormals();
		UE::Geometry::FDynamicMeshUVOverlay* UVOverlay = Mesh.Attributes()->PrimaryUV();
		UE::Geometry::FDynamicMeshColorOverlay* ColorOverlay = Mesh.Attributes()->PrimaryColors();

		constexpr int32 ChunkVertCount = VertsPerChunkAxis * VertsPerChunkAxis;
		TArray<int32> VertIds, NormIds, UVIds, ColorIds;
		VertIds.SetNumUninitialized(ChunkVertCount);
		NormIds.SetNumUninitialized(ChunkVertCount);
		UVIds.SetNumUninitialized(ChunkVertCount);
		ColorIds.SetNumUninitialized(ChunkVertCount);

		for (int32 LY = 0; LY < VertsPerChunkAxis; ++LY)
		{
			const int32 GY = BaseGY + LY;
			const float LocalY = static_cast<float>(LY) * VertexSpacingCm;
			const float WorldY = -ArenaHalfExtentCm + static_cast<float>(GY) * VertexSpacingCm;
			for (int32 LX = 0; LX < VertsPerChunkAxis; ++LX)
			{
				const int32 GX = BaseGX + LX;
				const float LocalX = static_cast<float>(LX) * VertexSpacingCm;
				const float WorldX = -ArenaHalfExtentCm + static_cast<float>(GX) * VertexSpacingCm;
				const int32 GlobalIdx = GY * GlobalGridDim + GX;
				const int32 LocalIdx = LY * VertsPerChunkAxis + LX;

				VertIds[LocalIdx] = Mesh.AppendVertex(FVector3d(LocalX, LocalY, GlobalHeightCm513[GlobalIdx]));
				NormIds[LocalIdx] = NormalOverlay->AppendElement(GlobalNormals513[GlobalIdx]);
				UVIds[LocalIdx] = UVOverlay->AppendElement(FVector2f(WorldX * UVTileScale, WorldY * UVTileScale));
				ColorIds[LocalIdx] = ColorOverlay->AppendElement(GlobalSplatRGBA513[GlobalIdx]);
			}
		}

		for (int32 QY = 0; QY < QuadsPerChunkAxis; ++QY)
		{
			for (int32 QX = 0; QX < QuadsPerChunkAxis; ++QX)
			{
				const int32 I00 = QY * VertsPerChunkAxis + QX;
				const int32 I10 = I00 + 1;
				const int32 I01 = (QY + 1) * VertsPerChunkAxis + QX;
				const int32 I11 = I01 + 1;

				const int32 T0 = Mesh.AppendTriangle(VertIds[I00], VertIds[I11], VertIds[I10]);
				if (T0 >= 0)
				{
					NormalOverlay->SetTriangle(T0, UE::Geometry::FIndex3i(NormIds[I00], NormIds[I11], NormIds[I10]));
					UVOverlay->SetTriangle(T0, UE::Geometry::FIndex3i(UVIds[I00], UVIds[I11], UVIds[I10]));
					ColorOverlay->SetTriangle(T0, UE::Geometry::FIndex3i(ColorIds[I00], ColorIds[I11], ColorIds[I10]));
				}

				const int32 T1 = Mesh.AppendTriangle(VertIds[I00], VertIds[I01], VertIds[I11]);
				if (T1 >= 0)
				{
					NormalOverlay->SetTriangle(T1, UE::Geometry::FIndex3i(NormIds[I00], NormIds[I01], NormIds[I11]));
					UVOverlay->SetTriangle(T1, UE::Geometry::FIndex3i(UVIds[I00], UVIds[I01], UVIds[I11]));
					ColorOverlay->SetTriangle(T1, UE::Geometry::FIndex3i(ColorIds[I00], ColorIds[I01], ColorIds[I11]));
				}
			}
		}

		// Re-cook synchronously on the locally flattened pad chunk so immediate podium raycasts see the flattened Z.
		if (UDynamicMeshComponent* DMC = ChunkActor->GetDynamicMeshComponent())
		{
			DMC->bUseAsyncCooking = false;
			DMC->SetMesh(MoveTemp(Mesh));
			if (TerrainMasterMaterial)
			{
				DMC->SetMaterial(0, TerrainMasterMaterial);
			}
			DMC->UpdateCollision(false);
		}
	}

	return true;
}

bool UArenaGeneratorSubsystem::IsPointNearRadialTrail(float WorldX, float WorldY, float ExtraMarginCm) const
{
	if (TrailPaths.IsEmpty())
	{
		return false;
	}
	const FVector2D WorldPos(WorldX, WorldY);
	const float Margin = FMath::Max(0.0f, ExtraMarginCm);
	for (const FTrailSplinePath& Trail : TrailPaths)
	{
		if (PointToPolylineDist2D(WorldPos, Trail.PointsCm) <= (Trail.HalfWidthCm + Margin))
		{
			return true;
		}
	}
	return false;
}

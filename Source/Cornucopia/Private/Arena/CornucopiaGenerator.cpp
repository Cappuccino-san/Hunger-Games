#include "Arena/CornucopiaGenerator.h"
#include "Arena/ArenaGeneratorSubsystem.h"
#include "Arena/LootPickupActor.h"
#include "Core/CornucopiaModule.h"
#include "Core/CornucopiaRNGSubsystem.h"
#include "Core/CornucopiaTelemetrySubsystem.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Engine/CollisionProfile.h"
#include "Engine/DataTable.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInterface.h"

namespace
{
// Self-contained FIPS 180-4 SHA-256 implementation for deterministic LootManifestHash.
class FCornucopiaLootSHA256
{
public:
	FCornucopiaLootSHA256() { Reset(); }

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

	void UpdateString(const FString& Str)
	{
		FTCHARToUTF8 Utf8(*Str);
		const int32 ByteLen = Utf8.Length();
		Update(&ByteLen, sizeof(ByteLen));
		if (ByteLen > 0)
		{
			Update(Utf8.Get(), static_cast<size_t>(ByteLen));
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
		    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u};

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

FString CanonicalRowNameForArchetype(ECornucopiaArchetype Archetype)
{
	switch (Archetype)
	{
	case ECornucopiaArchetype::ClassicHorn:
		return TEXT("CORN_ClassicHorn");
	case ECornucopiaArchetype::RuinedAmphitheater:
		return TEXT("CORN_RuinedAmphitheater");
	case ECornucopiaArchetype::SunkenVault:
		return TEXT("CORN_SunkenVault");
	case ECornucopiaArchetype::MonolithicRing:
		return TEXT("CORN_MonolithicRing");
	case ECornucopiaArchetype::SplitBridgeClearing:
		return TEXT("CORN_SplitBridgeClearing");
	default:
		return TEXT("CORN_ClassicHorn");
	}
}

void AppendQuadWithAttributes(UE::Geometry::FDynamicMesh3& Mesh, int32 A, int32 B, int32 C, int32 D,
                              const FVector3f& Normal, const FVector4f& Color, float UScale = 1.0f, float VScale = 1.0f)
{
	UE::Geometry::FDynamicMeshNormalOverlay* Normals = Mesh.Attributes()->PrimaryNormals();
	UE::Geometry::FDynamicMeshUVOverlay* UVs = Mesh.Attributes()->PrimaryUV();
	UE::Geometry::FDynamicMeshColorOverlay* Colors = Mesh.Attributes()->PrimaryColors();

	const int32 NA = Normals->AppendElement(Normal);
	const int32 NB = Normals->AppendElement(Normal);
	const int32 NC = Normals->AppendElement(Normal);
	const int32 ND = Normals->AppendElement(Normal);

	const int32 UA = UVs->AppendElement(FVector2f(0.0f, 0.0f));
	const int32 UB = UVs->AppendElement(FVector2f(UScale, 0.0f));
	const int32 UC = UVs->AppendElement(FVector2f(UScale, VScale));
	const int32 UD = UVs->AppendElement(FVector2f(0.0f, VScale));

	const int32 CA = Colors->AppendElement(Color);
	const int32 CB = Colors->AppendElement(Color);
	const int32 CC = Colors->AppendElement(Color);
	const int32 CD = Colors->AppendElement(Color);

	// UE left-handed outward winding: GeometryCore VectorUtil::Normal(v0, v1, v2) = (v2 - v0) x (v1 - v0).
	// Given quad corners (A, B, C, D) ordered so (B - A) x (C - A) == +Normal, emit (A, C, B) and (A, D, C).
	const int32 T0 = Mesh.AppendTriangle(A, C, B);
	if (T0 >= 0)
	{
		Normals->SetTriangle(T0, UE::Geometry::FIndex3i(NA, NC, NB));
		UVs->SetTriangle(T0, UE::Geometry::FIndex3i(UA, UC, UB));
		Colors->SetTriangle(T0, UE::Geometry::FIndex3i(CA, CC, CB));
	}

	const int32 T1 = Mesh.AppendTriangle(A, D, C);
	if (T1 >= 0)
	{
		Normals->SetTriangle(T1, UE::Geometry::FIndex3i(NA, ND, NC));
		UVs->SetTriangle(T1, UE::Geometry::FIndex3i(UA, UD, UC));
		Colors->SetTriangle(T1, UE::Geometry::FIndex3i(CA, CD, CC));
	}
}

void AppendOrientedBox(UE::Geometry::FDynamicMesh3& Mesh, const FVector& Center, const FVector& HalfExtent,
                       const FRotator& Rotation, const FVector4f& Color)
{
	const FQuat Quat = Rotation.Quaternion();
	const FVector LocalCorners[8] = {
	    FVector(-HalfExtent.X, -HalfExtent.Y, -HalfExtent.Z), FVector(+HalfExtent.X, -HalfExtent.Y, -HalfExtent.Z),
	    FVector(+HalfExtent.X, +HalfExtent.Y, -HalfExtent.Z), FVector(-HalfExtent.X, +HalfExtent.Y, -HalfExtent.Z),
	    FVector(-HalfExtent.X, -HalfExtent.Y, +HalfExtent.Z), FVector(+HalfExtent.X, -HalfExtent.Y, +HalfExtent.Z),
	    FVector(+HalfExtent.X, +HalfExtent.Y, +HalfExtent.Z), FVector(-HalfExtent.X, +HalfExtent.Y, +HalfExtent.Z),
	};

	int32 V[8];
	for (int32 i = 0; i < 8; ++i)
	{
		const FVector P = Center + Quat.RotateVector(LocalCorners[i]);
		V[i] = Mesh.AppendVertex(FVector3d(P.X, P.Y, P.Z));
	}

	auto RotNormal = [&Quat](const FVector& N) -> FVector3f
	{
		const FVector RN = Quat.RotateVector(N).GetSafeNormal();
		return FVector3f(static_cast<float>(RN.X), static_cast<float>(RN.Y), static_cast<float>(RN.Z));
	};

	const float UVX = FMath::Max(1.0f, static_cast<float>(HalfExtent.X) / 100.0f);
	const float UVY = FMath::Max(1.0f, static_cast<float>(HalfExtent.Y) / 100.0f);
	const float UVZ = FMath::Max(1.0f, static_cast<float>(HalfExtent.Z) / 100.0f);

	AppendQuadWithAttributes(Mesh, V[4], V[5], V[6], V[7], RotNormal(FVector::UpVector), Color, UVX, UVY);
	AppendQuadWithAttributes(Mesh, V[3], V[2], V[1], V[0], RotNormal(FVector::DownVector), Color, UVX, UVY);
	AppendQuadWithAttributes(Mesh, V[1], V[2], V[6], V[5], RotNormal(FVector::ForwardVector), Color, UVY, UVZ);
	AppendQuadWithAttributes(Mesh, V[3], V[0], V[4], V[7], RotNormal(FVector::BackwardVector), Color, UVY, UVZ);
	AppendQuadWithAttributes(Mesh, V[2], V[3], V[7], V[6], RotNormal(FVector::RightVector), Color, UVX, UVZ);
	AppendQuadWithAttributes(Mesh, V[0], V[1], V[5], V[4], RotNormal(FVector::LeftVector), Color, UVX, UVZ);
}

void AppendFrustum(UE::Geometry::FDynamicMesh3& Mesh, const FVector& BaseCenter, float BottomRadius, float TopRadius,
                   float Height, int32 Sides, float YawOffsetDeg, const FVector4f& Color)
{
	const int32 N = FMath::Max(4, Sides);
	const float YawOffsetRad = FMath::DegreesToRadians(YawOffsetDeg);

	UE::Geometry::FDynamicMeshNormalOverlay* Normals = Mesh.Attributes()->PrimaryNormals();
	UE::Geometry::FDynamicMeshUVOverlay* UVs = Mesh.Attributes()->PrimaryUV();
	UE::Geometry::FDynamicMeshColorOverlay* Colors = Mesh.Attributes()->PrimaryColors();

	TArray<int32> BotVerts;
	TArray<int32> TopVerts;
	BotVerts.SetNumUninitialized(N);
	TopVerts.SetNumUninitialized(N);

	for (int32 i = 0; i < N; ++i)
	{
		const float Angle = YawOffsetRad + (static_cast<float>(i) / static_cast<float>(N)) * UE_TWO_PI;
		const float CosA = FMath::Cos(Angle);
		const float SinA = FMath::Sin(Angle);
		BotVerts[i] = Mesh.AppendVertex(
		    FVector3d(BaseCenter.X + CosA * BottomRadius, BaseCenter.Y + SinA * BottomRadius, BaseCenter.Z));
		TopVerts[i] = Mesh.AppendVertex(
		    FVector3d(BaseCenter.X + CosA * TopRadius, BaseCenter.Y + SinA * TopRadius, BaseCenter.Z + Height));
	}

	const int32 BotCenterV = Mesh.AppendVertex(FVector3d(BaseCenter.X, BaseCenter.Y, BaseCenter.Z));
	const int32 TopCenterV = Mesh.AppendVertex(FVector3d(BaseCenter.X, BaseCenter.Y, BaseCenter.Z + Height));

	const float SlopeZ = (BottomRadius - TopRadius) / FMath::Max(1.0f, Height);
	for (int32 i = 0; i < N; ++i)
	{
		const int32 Next = (i + 1) % N;
		const float MidAngle = YawOffsetRad + ((static_cast<float>(i) + 0.5f) / static_cast<float>(N)) * UE_TWO_PI;
		const FVector3f SideNormal = FVector3f(FMath::Cos(MidAngle), FMath::Sin(MidAngle), SlopeZ).GetSafeNormal();

		AppendQuadWithAttributes(Mesh, BotVerts[i], BotVerts[Next], TopVerts[Next], TopVerts[i], SideNormal, Color,
		                         1.0f, FMath::Max(1.0f, Height / 200.0f));

		// Top cap (+Z outward normal via (V[i] - Center) x (V[Next] - Center) = +Z)
		const int32 TopTri = Mesh.AppendTriangle(TopCenterV, TopVerts[Next], TopVerts[i]);
		if (TopTri >= 0)
		{
			const int32 N0 = Normals->AppendElement(FVector3f(0.0f, 0.0f, 1.0f));
			const int32 N1 = Normals->AppendElement(FVector3f(0.0f, 0.0f, 1.0f));
			const int32 N2 = Normals->AppendElement(FVector3f(0.0f, 0.0f, 1.0f));
			const int32 U0 = UVs->AppendElement(FVector2f(0.5f, 0.5f));
			const int32 U1 = UVs->AppendElement(FVector2f(1.0f, 0.5f));
			const int32 U2 = UVs->AppendElement(FVector2f(0.5f, 1.0f));
			const int32 C0 = Colors->AppendElement(Color);
			const int32 C1 = Colors->AppendElement(Color);
			const int32 C2 = Colors->AppendElement(Color);
			Normals->SetTriangle(TopTri, UE::Geometry::FIndex3i(N0, N1, N2));
			UVs->SetTriangle(TopTri, UE::Geometry::FIndex3i(U0, U1, U2));
			Colors->SetTriangle(TopTri, UE::Geometry::FIndex3i(C0, C1, C2));
		}

		// Bottom cap (-Z outward normal via (V[Next] - Center) x (V[i] - Center) = -Z)
		const int32 BotTri = Mesh.AppendTriangle(BotCenterV, BotVerts[i], BotVerts[Next]);
		if (BotTri >= 0)
		{
			const int32 N0 = Normals->AppendElement(FVector3f(0.0f, 0.0f, -1.0f));
			const int32 N1 = Normals->AppendElement(FVector3f(0.0f, 0.0f, -1.0f));
			const int32 N2 = Normals->AppendElement(FVector3f(0.0f, 0.0f, -1.0f));
			const int32 U0 = UVs->AppendElement(FVector2f(0.5f, 0.5f));
			const int32 U1 = UVs->AppendElement(FVector2f(1.0f, 0.5f));
			const int32 U2 = UVs->AppendElement(FVector2f(0.5f, 1.0f));
			const int32 C0 = Colors->AppendElement(Color);
			const int32 C1 = Colors->AppendElement(Color);
			const int32 C2 = Colors->AppendElement(Color);
			Normals->SetTriangle(BotTri, UE::Geometry::FIndex3i(N0, N1, N2));
			UVs->SetTriangle(BotTri, UE::Geometry::FIndex3i(U0, U1, U2));
			Colors->SetTriangle(BotTri, UE::Geometry::FIndex3i(C0, C1, C2));
		}
	}
}

void ConfigureCornucopiaDynamicMeshCollision(UDynamicMeshComponent* MeshComp)
{
	if (!MeshComp)
	{
		return;
	}
	MeshComp->SetMobility(EComponentMobility::Movable);
	MeshComp->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	MeshComp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	MeshComp->SetCollisionObjectType(ECC_WorldStatic);
	MeshComp->SetCollisionResponseToAllChannels(ECR_Block);
	MeshComp->SetCanEverAffectNavigation(true);
	MeshComp->SetComplexAsSimpleCollisionEnabled(true, /*bImmediateUpdate=*/false);
	MeshComp->CollisionType = ECollisionTraceFlag::CTF_UseComplexAsSimple;
	// Synchronous cook for the compact Cornucopia shelter & pedestals so downward ECC_WorldStatic
	// ground-snap raycasts and overlap checks immediately hit pedestals and shelter walls on the same frame.
	MeshComp->bUseAsyncCooking = false;
	MeshComp->bEnableComplexCollision = true;
	MeshComp->bDeferCollisionUpdates = false;
	MeshComp->SetCastShadow(true);
}
} // namespace

ACornucopiaGenerator::ACornucopiaGenerator()
{
	PrimaryActorTick.bCanEverTick = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);
	SceneRoot->SetMobility(EComponentMobility::Movable);

	StructureMeshComponent = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("StructureMeshComponent"));
	StructureMeshComponent->SetupAttachment(SceneRoot);
	ConfigureCornucopiaDynamicMeshCollision(StructureMeshComponent);

	CoverAndPedestalsMeshComponent =
	    CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("CoverAndPedestalsMeshComponent"));
	CoverAndPedestalsMeshComponent->SetupAttachment(SceneRoot);
	ConfigureCornucopiaDynamicMeshCollision(CoverAndPedestalsMeshComponent);

	CoverISMComponent = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("CoverISMComponent"));
	CoverISMComponent->SetupAttachment(SceneRoot);
	CoverISMComponent->SetMobility(EComponentMobility::Movable);
	CoverISMComponent->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	CoverISMComponent->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	CoverISMComponent->SetCollisionObjectType(ECC_WorldStatic);
	CoverISMComponent->SetCollisionResponseToAllChannels(ECR_Block);
	CoverISMComponent->SetCanEverAffectNavigation(true);

	PedestalISMComponent = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("PedestalISMComponent"));
	PedestalISMComponent->SetupAttachment(SceneRoot);
	PedestalISMComponent->SetMobility(EComponentMobility::Movable);
	PedestalISMComponent->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	PedestalISMComponent->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	PedestalISMComponent->SetCollisionObjectType(ECC_WorldStatic);
	PedestalISMComponent->SetCollisionResponseToAllChannels(ECR_Block);
	PedestalISMComponent->SetCanEverAffectNavigation(true);
}

void ACornucopiaGenerator::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnbindFromArenaReady();
	ClearGeneratedCornucopia();
	Super::EndPlay(EndPlayReason);
}

void ACornucopiaGenerator::ComputeModeScaledRingCounts(const FCornucopiaArchetypeRow& ArchetypeRow, EMatchMode Mode,
                                                       int32& OutCenterCount, int32& OutMidCount, int32& OutOuterCount)
{
	const float Scale = (Mode == EMatchMode::QuarterQuell48) ? 1.8f : 1.0f;
	OutCenterCount = FMath::Max(1, FMath::RoundToInt(static_cast<float>(ArchetypeRow.CenterLootSlotsStandard) * Scale));
	OutMidCount = FMath::Max(1, FMath::RoundToInt(static_cast<float>(ArchetypeRow.MidLootSlotsStandard) * Scale));
	OutOuterCount = FMath::Max(1, FMath::RoundToInt(static_cast<float>(ArchetypeRow.OuterLootSlotsStandard) * Scale));
}

void ACornucopiaGenerator::ClearGeneratedCornucopia()
{
	for (TObjectPtr<ALootPickupActor>& Pickup : SpawnedLootActors)
	{
		if (IsValid(Pickup))
		{
			Pickup->Destroy();
		}
	}
	SpawnedLootActors.Reset();
	SpawnedLootRecords.Reset();
	LootReservationsBySlot.Reset();

	if (StructureMeshComponent)
	{
		StructureMeshComponent->SetMesh(UE::Geometry::FDynamicMesh3());
		StructureMeshComponent->UpdateCollision(false);
	}
	if (CoverAndPedestalsMeshComponent)
	{
		CoverAndPedestalsMeshComponent->SetMesh(UE::Geometry::FDynamicMesh3());
		CoverAndPedestalsMeshComponent->UpdateCollision(false);
	}
	if (CoverISMComponent)
	{
		CoverISMComponent->ClearInstances();
	}
	if (PedestalISMComponent)
	{
		PedestalISMComponent->ClearInstances();
	}

	LootManifestHash.Reset();
	TargetLootSlotCount = 0;
	DroppedLootSlotCount = 0;
	MaxVerifiedGroundGapCm = 0.0f;
	bIsGenerated = false;
}

bool ACornucopiaGenerator::IsTerrainCollisionReadyGateSatisfied() const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
	{
		// Strictly gate behind [M1.01] 64/64 Chaos collision-cook completion whenever arena chunks exist.
		if (!ArenaGen->GetTerrainChunks().IsEmpty() && !ArenaGen->IsArenaReadyForSpawns())
		{
			return false;
		}
	}

	return true;
}

float ACornucopiaGenerator::SampleTerrainHeightOrZero(float WorldX, float WorldY) const
{
	if (const UWorld* World = GetWorld())
	{
		if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
		{
			if (!ArenaGen->GetTerrainChunks().IsEmpty())
			{
				return ArenaGen->SampleHeightAtWorldXY(WorldX, WorldY);
			}
		}
	}
	return GetActorLocation().Z;
}

void ACornucopiaGenerator::UnbindFromArenaReady()
{
	if (UWorld* World = GetWorld())
	{
		if (UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
		{
			ArenaGen->OnArenaReady.RemoveDynamic(this, &ACornucopiaGenerator::HandleArenaReady);
		}
	}
	bPendingArenaReady = false;
}

void ACornucopiaGenerator::HandleArenaReady(const FString& /*ArenaLayoutHash*/, UArenaWaypointGraph* /*WaypointGraph*/)
{
	if (!bPendingArenaReady)
	{
		return;
	}

	const int32 SeedToRun = PendingMatchSeed;
	const EMatchMode ModeToRun = PendingMatchMode;
	UnbindFromArenaReady();

	GenerateForMatch(SeedToRun, ModeToRun);
}

void ACornucopiaGenerator::EnsureDataTablesLoaded()
{
	if (!ArchetypesDataTable)
	{
		ArchetypesDataTable = LoadObject<UDataTable>(
		    nullptr, TEXT("/Game/Cornucopia/Data/DT_CornucopiaArchetypes.DT_CornucopiaArchetypes"));
	}
	if (!ItemsDataTable)
	{
		ItemsDataTable = LoadObject<UDataTable>(nullptr, TEXT("/Game/Cornucopia/Data/DT_Items.DT_Items"));
	}
}

bool ACornucopiaGenerator::GenerateForMatch(int32 MatchSeed, EMatchMode Mode)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		UE_LOG(LogCornucopia, Error, TEXT("ACornucopiaGenerator::GenerateForMatch called with null UWorld!"));
		return false;
	}

	// Gate behind [M1.01] UArenaGeneratorSubsystem 64/64 terrain collision completion.
	if (!IsTerrainCollisionReadyGateSatisfied())
	{
		PendingMatchSeed = MatchSeed;
		PendingMatchMode = Mode;
		bPendingArenaReady = true;

		if (UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
		{
			ArenaGen->OnArenaReady.RemoveDynamic(this, &ACornucopiaGenerator::HandleArenaReady);
			ArenaGen->OnArenaReady.AddDynamic(this, &ACornucopiaGenerator::HandleArenaReady);
		}

		UE_LOG(LogCornucopia, Log,
		       TEXT("ACornucopiaGenerator::GenerateForMatch deferred until [M1.01] terrain collision completes "
		            "(Seed=%d Mode=%d)"),
		       MatchSeed, static_cast<int32>(Mode));
		return false;
	}

	UnbindFromArenaReady();
	EnsureDataTablesLoaded();

	ActiveMatchSeed = MatchSeed;
	ActiveMatchMode = Mode;

	// Synchronize UCornucopiaRNGSubsystem so Cornucopia and Loot channels are isolated and bit-identical across
	// re-runs.
	FRandomStream LocalCornucopiaRng(
	    UCornucopiaRNGSubsystem::DeriveChannelSeed(MatchSeed, ECornucopiaRNGChannel::Cornucopia));
	FRandomStream* CornucopiaRng = &LocalCornucopiaRng;

	if (UGameInstance* GI = World->GetGameInstance())
	{
		if (UCornucopiaRNGSubsystem* RNG = GI->GetSubsystem<UCornucopiaRNGSubsystem>())
		{
			if (RNG->GetMatchSeed() != MatchSeed)
			{
				RNG->InitializeMatchSeed(MatchSeed);
			}
			CornucopiaRng = &RNG->GetStream(ECornucopiaRNGChannel::Cornucopia);
			CornucopiaRng->Initialize(
			    UCornucopiaRNGSubsystem::DeriveChannelSeed(MatchSeed, ECornucopiaRNGChannel::Cornucopia));
			RNG->GetStream(ECornucopiaRNGChannel::Loot)
			    .Initialize(UCornucopiaRNGSubsystem::DeriveChannelSeed(MatchSeed, ECornucopiaRNGChannel::Loot));
		}
	}

	TArray<FNamedArchetypeEntry> Archetypes;
	LoadArchetypeEntries(Archetypes);
	const FNamedArchetypeEntry Selected = SelectArchetypeDeterministic(Archetypes, *CornucopiaRng);
	SelectedArchetypeRowName = Selected.RowName.ToString();
	bExplicitRowNameAssigned = true;

	const bool bResult = GenerateStructure(Selected.Row, Mode);
	bExplicitRowNameAssigned = false;
	return bResult;
}

bool ACornucopiaGenerator::GenerateStructure(const FCornucopiaArchetypeRow& ArchetypeRow, EMatchMode Mode)
{
	const double StartSec = FPlatformTime::Seconds();

	UWorld* World = GetWorld();
	if (!World)
	{
		UE_LOG(LogCornucopia, Error, TEXT("ACornucopiaGenerator::GenerateStructure called with null UWorld!"));
		return false;
	}

	if (!IsTerrainCollisionReadyGateSatisfied())
	{
		UE_LOG(LogCornucopia, Warning,
		       TEXT("ACornucopiaGenerator::GenerateStructure rejected: [M1.01] terrain collision cooking incomplete."));
		return false;
	}

	EnsureDataTablesLoaded();
	ClearGeneratedCornucopia();

	ActiveArchetypeRow = ArchetypeRow;
	ActiveMatchMode = Mode;
	if (!bExplicitRowNameAssigned || SelectedArchetypeRowName.IsEmpty())
	{
		SelectedArchetypeRowName = CanonicalRowNameForArchetype(ArchetypeRow.Archetype);
	}

	// Obtain isolated deterministic RNG streams (never sharing state between structure and loot).
	FRandomStream LocalCornucopiaRng(
	    UCornucopiaRNGSubsystem::DeriveChannelSeed(ActiveMatchSeed, ECornucopiaRNGChannel::Cornucopia));
	FRandomStream LocalLootRng(
	    UCornucopiaRNGSubsystem::DeriveChannelSeed(ActiveMatchSeed, ECornucopiaRNGChannel::Loot));
	FRandomStream* CornucopiaRng = &LocalCornucopiaRng;
	FRandomStream* LootRng = &LocalLootRng;

	if (UGameInstance* GI = World->GetGameInstance())
	{
		if (UCornucopiaRNGSubsystem* RNG = GI->GetSubsystem<UCornucopiaRNGSubsystem>())
		{
			ActiveMatchSeed = RNG->GetMatchSeed();
			CornucopiaRng = &RNG->GetStream(ECornucopiaRNGChannel::Cornucopia);
			LootRng = &RNG->GetStream(ECornucopiaRNGChannel::Loot);
			if (!bExplicitRowNameAssigned)
			{
				// Direct GenerateStructure invocation: re-seed channels cleanly for repeatable deterministic output.
				CornucopiaRng->Initialize(
				    UCornucopiaRNGSubsystem::DeriveChannelSeed(ActiveMatchSeed, ECornucopiaRNGChannel::Cornucopia));
				LootRng->Initialize(
				    UCornucopiaRNGSubsystem::DeriveChannelSeed(ActiveMatchSeed, ECornucopiaRNGChannel::Loot));
			}
		}
	}

	// Anchor generator flush on the clearing terrain surface (preferring cooked ECC_WorldStatic hit).
	const FVector CurrentLoc = GetActorLocation();
	float CenterGroundZ = SampleTerrainHeightOrZero(CurrentLoc.X, CurrentLoc.Y);
	{
		FCollisionQueryParams GroundTraceParams(SCENE_QUERY_STAT(CornucopiaCenterSnap), /*bTraceComplex=*/true);
		GroundTraceParams.AddIgnoredActor(this);
		FHitResult GroundHit;
		if (World->LineTraceSingleByChannel(GroundHit, FVector(CurrentLoc.X, CurrentLoc.Y, CenterGroundZ + 2000.0f),
		                                    FVector(CurrentLoc.X, CurrentLoc.Y, CenterGroundZ - 2000.0f),
		                                    ECC_WorldStatic, GroundTraceParams) &&
		    !GroundHit.bStartPenetrating)
		{
			CenterGroundZ = GroundHit.ImpactPoint.Z;
		}
	}
	SetActorLocationAndRotation(FVector(CurrentLoc.X, CurrentLoc.Y, CenterGroundZ), FRotator::ZeroRotator);

	// Stage 2A: Build procedural archetype shelter + cover modules & pedestals with immediate collision.
	ActiveStructureYawDeg = FMath::RoundToFloat(CornucopiaRng->FRandRange(0.0f, 360.0f) * 10.0f) * 0.1f;
	TArray<FVector2D> PedestalAnchorsWorldXY;
	BuildProceduralArchetypeGeometry(ArchetypeRow, Mode, ActiveStructureYawDeg, *CornucopiaRng, PedestalAnchorsWorldXY);

	// Stage 2B: Roll & ground-snap mode-scaled distance-tiered loot rings.
	PopulateLootRings(ArchetypeRow, Mode, PedestalAnchorsWorldXY, *LootRng);

	// Stage 2C: Compute deterministic SHA-256 LootManifestHash & log to telemetry.
	LootManifestHash = ComputeLootManifestHash();
	bIsGenerated = true;
	PushManifestToTelemetry();

	const double ElapsedMs = (FPlatformTime::Seconds() - StartSec) * 1000.0;
	UE_LOG(LogCornucopia, Log,
	       TEXT("ACornucopiaGenerator READY | Seed=%d Mode=%s Archetype=%s (%s) Yaw=%.1f | Loot=%d/%d (Dropped=%d) | "
	            "MaxGap=%.2f cm | Time=%.2f ms | LootManifestHash=%s"),
	       ActiveMatchSeed, Mode == EMatchMode::QuarterQuell48 ? TEXT("QuarterQuell48") : TEXT("Standard24"),
	       *SelectedArchetypeRowName, *ArchetypeRow.DisplayName, ActiveStructureYawDeg, SpawnedLootRecords.Num(),
	       TargetLootSlotCount, DroppedLootSlotCount, MaxVerifiedGroundGapCm, ElapsedMs, *LootManifestHash);

	OnCornucopiaGenerated.Broadcast(SelectedArchetypeRowName, LootManifestHash, SpawnedLootRecords.Num());
	return true;
}

void ACornucopiaGenerator::LoadArchetypeEntries(TArray<FNamedArchetypeEntry>& OutEntries) const
{
	OutEntries.Reset();

	if (ArchetypesDataTable)
	{
		TArray<FName> RowNames = ArchetypesDataTable->GetRowNames();
		RowNames.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
		for (const FName& RowName : RowNames)
		{
			if (const FCornucopiaArchetypeRow* Row =
			        ArchetypesDataTable->FindRow<FCornucopiaArchetypeRow>(RowName, TEXT("LoadArchetypeEntries")))
			{
				FNamedArchetypeEntry Entry;
				Entry.RowName = RowName;
				Entry.Row = *Row;
				OutEntries.Add(MoveTemp(Entry));
			}
		}
	}

	if (OutEntries.Num() >= 5)
	{
		return;
	}

	// Deterministic fallback mirroring Data/Tables/DT_CornucopiaArchetypes.csv verbatim.
	OutEntries.Reset();

	auto AddArchetype = [&OutEntries](const TCHAR* RowId, const TCHAR* Name, ECornucopiaArchetype Type, float ClearStd,
	                                  float ClearQuell, float FootprintM, int32 CoverModules, int32 CenterSlots,
	                                  int32 MidSlots, int32 OuterSlots, float Occlusion, float Weight)
	{
		FNamedArchetypeEntry Entry;
		Entry.RowName = FName(RowId);
		Entry.Row.DisplayName = Name;
		Entry.Row.Archetype = Type;
		Entry.Row.ClearingRadiusStandardM = ClearStd;
		Entry.Row.ClearingRadiusQuellM = ClearQuell;
		Entry.Row.StructureFootprintM = FootprintM;
		Entry.Row.BaseCoverModules = CoverModules;
		Entry.Row.CenterLootSlotsStandard = CenterSlots;
		Entry.Row.MidLootSlotsStandard = MidSlots;
		Entry.Row.OuterLootSlotsStandard = OuterSlots;
		Entry.Row.SightlineOcclusionScore = Occlusion;
		Entry.Row.SelectionWeight = Weight;
		OutEntries.Add(MoveTemp(Entry));
	};

	AddArchetype(TEXT("CORN_ClassicHorn"), TEXT("Classic Metallic Horn"), ECornucopiaArchetype::ClassicHorn, 65.0f,
	             90.0f, 22.0f, 14, 10, 16, 16, 0.42f, 1.20f);
	AddArchetype(TEXT("CORN_RuinedAmphitheater"), TEXT("Ruined Stone Amphitheater"),
	             ECornucopiaArchetype::RuinedAmphitheater, 68.0f, 92.0f, 28.0f, 20, 10, 16, 16, 0.65f, 1.00f);
	AddArchetype(TEXT("CORN_SunkenVault"), TEXT("Sunken Concrete Vault"), ECornucopiaArchetype::SunkenVault, 65.0f,
	             90.0f, 24.0f, 16, 12, 15, 15, 0.58f, 1.00f);
	AddArchetype(TEXT("CORN_MonolithicRing"), TEXT("Monolithic Obelisk Ring"), ECornucopiaArchetype::MonolithicRing,
	             70.0f, 94.0f, 30.0f, 18, 10, 16, 16, 0.50f, 0.95f);
	AddArchetype(TEXT("CORN_SplitBridgeClearing"), TEXT("Split-Bridge Gorge Clearing"),
	             ECornucopiaArchetype::SplitBridgeClearing, 72.0f, 96.0f, 26.0f, 16, 10, 16, 16, 0.52f, 0.95f);

	OutEntries.Sort([](const FNamedArchetypeEntry& A, const FNamedArchetypeEntry& B)
	                { return A.RowName.LexicalLess(B.RowName); });
}

void ACornucopiaGenerator::LoadItemEntries(TArray<FNamedItemEntry>& OutEntries) const
{
	OutEntries.Reset();

	if (ItemsDataTable)
	{
		TArray<FName> RowNames = ItemsDataTable->GetRowNames();
		RowNames.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
		for (const FName& RowName : RowNames)
		{
			if (const FItemDataRow* Row = ItemsDataTable->FindRow<FItemDataRow>(RowName, TEXT("LoadItemEntries")))
			{
				FNamedItemEntry Entry;
				Entry.ItemID = RowName;
				Entry.Row = *Row;
				OutEntries.Add(MoveTemp(Entry));
			}
		}
	}

	if (!OutEntries.IsEmpty())
	{
		return;
	}

	// Deterministic fallback mirroring Data/Tables/DT_Items.csv verbatim.
	auto AddItem = [&OutEntries](const TCHAR* Id, const TCHAR* Name, const TCHAR* Cat, const TCHAR* Wpn,
	                             const TCHAR* Tier, float WeightKg, float Dmg, float Poise, float Bleed, float Stam,
	                             float RangeM, bool bThrow, bool bRecov, float Heal, float Hyd, float Nutr, float Tox,
	                             int32 MaxStack, float SpawnWeight)
	{
		FNamedItemEntry Entry;
		Entry.ItemID = FName(Id);
		Entry.Row.DisplayName = Name;
		Entry.Row.Category = FName(Cat);
		Entry.Row.WeaponArchetype = FName(Wpn);
		Entry.Row.LootTier = FName(Tier);
		Entry.Row.WeightKg = WeightKg;
		Entry.Row.BaseDamage = Dmg;
		Entry.Row.PoiseDamage = Poise;
		Entry.Row.BleedApplyRate = Bleed;
		Entry.Row.StaminaCost = Stam;
		Entry.Row.RangeMeters = RangeM;
		Entry.Row.bThrowable = bThrow;
		Entry.Row.bRecoverable = bRecov;
		Entry.Row.RestoreHealth = Heal;
		Entry.Row.RestoreHydration = Hyd;
		Entry.Row.RestoreNutrition = Nutr;
		Entry.Row.ToxicityDelta = Tox;
		Entry.Row.MaxStack = MaxStack;
		Entry.Row.SpawnWeight = SpawnWeight;
		OutEntries.Add(MoveTemp(Entry));
	};

	AddItem(TEXT("WPN_CombatKnife"), TEXT("Combat Knife"), TEXT("Weapon"), TEXT("CombatKnife"), TEXT("Mid"), 0.45f,
	        22.0f, 18.0f, 2.5f, 11.0f, 1.7f, true, true, 0.0f, 0.0f, 0.0f, 0.0f, 1, 1.35f);
	AddItem(TEXT("WPN_HuntingSpear"), TEXT("Hunting Spear"), TEXT("Weapon"), TEXT("Spear"), TEXT("Center"), 2.10f,
	        36.0f, 34.0f, 3.2f, 18.0f, 2.7f, true, true, 0.0f, 0.0f, 0.0f, 0.0f, 1, 1.00f);
	AddItem(TEXT("WPN_ImprovisedSpear"), TEXT("Improvised Wooden Spear"), TEXT("Weapon"), TEXT("Spear"), TEXT("Outer"),
	        1.60f, 26.0f, 24.0f, 1.8f, 16.0f, 2.5f, true, true, 0.0f, 0.0f, 0.0f, 0.0f, 1, 0.50f);
	AddItem(TEXT("WPN_Hatchet"), TEXT("Camp Hatchet"), TEXT("Weapon"), TEXT("Hatchet"), TEXT("Center"), 1.45f, 32.0f,
	        42.0f, 2.8f, 17.0f, 1.9f, false, false, 0.0f, 0.0f, 0.0f, 0.0f, 1, 1.10f);
	AddItem(TEXT("WPN_Machete"), TEXT("Heavy Machete"), TEXT("Weapon"), TEXT("Hatchet"), TEXT("Center"), 1.70f, 38.0f,
	        40.0f, 3.8f, 19.0f, 2.1f, false, false, 0.0f, 0.0f, 0.0f, 0.0f, 1, 0.85f);
	AddItem(TEXT("WPN_RecurveBow"), TEXT("Recurve Hunting Bow"), TEXT("Weapon"), TEXT("RecurveBow"), TEXT("Center"),
	        1.30f, 44.0f, 22.0f, 2.2f, 9.0f, 75.0f, false, false, 0.0f, 0.0f, 0.0f, 0.0f, 1, 0.75f);
	AddItem(TEXT("WPN_ImprovisedSling"), TEXT("Leather Sling"), TEXT("Weapon"), TEXT("ImprovisedSling"), TEXT("Outer"),
	        0.30f, 18.0f, 28.0f, 0.0f, 10.0f, 40.0f, false, false, 0.0f, 0.0f, 0.0f, 0.0f, 1, 1.25f);
	AddItem(TEXT("AMMO_Arrow"), TEXT("Broadhead Arrow"), TEXT("Ammo"), TEXT("RecurveBow"), TEXT("Mid"), 0.06f, 0.0f,
	        0.0f, 0.0f, 0.0f, 0.0f, false, true, 0.0f, 0.0f, 0.0f, 0.0f, 12, 1.40f);
	AddItem(TEXT("AMMO_SlingStone"), TEXT("River Sling Stone"), TEXT("Ammo"), TEXT("ImprovisedSling"), TEXT("Outer"),
	        0.12f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, true, false, 0.0f, 0.0f, 0.0f, 0.0f, 16, 1.60f);
	AddItem(TEXT("CONS_WaterPurified"), TEXT("Purified Water Canteen"), TEXT("Consumable"), TEXT("None"), TEXT("Mid"),
	        0.90f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, false, 0.0f, 48.0f, 0.0f, -8.0f, 2, 1.10f);
	AddItem(TEXT("CONS_WaterUntreated"), TEXT("Untreated River Water"), TEXT("Consumable"), TEXT("None"), TEXT("Outer"),
	        0.90f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, false, 0.0f, 36.0f, 0.0f, 35.0f, 2, 0.00f);
	AddItem(TEXT("CONS_RationPack"), TEXT("Capitol Dried Rations"), TEXT("Consumable"), TEXT("None"), TEXT("Mid"),
	        0.55f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, false, 5.0f, 0.0f, 50.0f, 0.0f, 3, 1.20f);
	AddItem(TEXT("MED_Bandage"), TEXT("Cloth Bandage"), TEXT("Medical"), TEXT("None"), TEXT("Outer"), 0.15f, 0.0f, 0.0f,
	        0.0f, 0.0f, 0.0f, false, false, 22.0f, 0.0f, 0.0f, 0.0f, 4, 1.30f);
	AddItem(TEXT("MED_AntidoteVial"), TEXT("Sponsor Antidote Vial"), TEXT("Medical"), TEXT("None"), TEXT("Center"),
	        0.20f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, false, 15.0f, 10.0f, 0.0f, -100.0f, 2, 0.55f);
	AddItem(TEXT("TRAP_Snare"), TEXT("Wire Snare Trap"), TEXT("Trap"), TEXT("None"), TEXT("Outer"), 0.70f, 18.0f,
	        100.0f, 1.5f, 12.0f, 1.5f, false, true, 0.0f, 0.0f, 0.0f, 0.0f, 2, 0.80f);
	AddItem(TEXT("MAT_ClothScrap"), TEXT("Torn Cloth Scrap"), TEXT("Material"), TEXT("None"), TEXT("Outer"), 0.10f,
	        0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, false, 0.0f, 0.0f, 0.0f, 0.0f, 8, 1.50f);
	AddItem(TEXT("MAT_HardwoodBranch"), TEXT("Seasoned Hardwood Branch"), TEXT("Material"), TEXT("None"), TEXT("Outer"),
	        0.80f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, false, 0.0f, 0.0f, 0.0f, 0.0f, 6, 1.50f);
	AddItem(TEXT("MAT_Cordage"), TEXT("Braided Cordage"), TEXT("Material"), TEXT("None"), TEXT("Outer"), 0.15f, 0.0f,
	        0.0f, 0.0f, 0.0f, 0.0f, false, false, 0.0f, 0.0f, 0.0f, 0.0f, 8, 1.40f);
	AddItem(TEXT("MAT_MedicinalHerb"), TEXT("Bitterroot Herb"), TEXT("Material"), TEXT("None"), TEXT("Outer"), 0.08f,
	        0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, false, 0.0f, 0.0f, 0.0f, -15.0f, 6, 1.10f);
	AddItem(TEXT("MAT_FlintShard"), TEXT("Sharp Flint Shard"), TEXT("Material"), TEXT("None"), TEXT("Outer"), 0.12f,
	        0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, false, 0.0f, 0.0f, 0.0f, 0.0f, 8, 1.30f);
	AddItem(TEXT("GEAR_TacticalPack"), TEXT("Expedition Pack (+8 kg cap)"), TEXT("Gear"), TEXT("None"), TEXT("Mid"),
	        0.80f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, false, 0.0f, 0.0f, 0.0f, 0.0f, 1, 0.90f);

	OutEntries.Sort([](const FNamedItemEntry& A, const FNamedItemEntry& B) { return A.ItemID.LexicalLess(B.ItemID); });
}

ACornucopiaGenerator::FNamedArchetypeEntry ACornucopiaGenerator::SelectArchetypeDeterministic(
    const TArray<FNamedArchetypeEntry>& Entries, FRandomStream& CornucopiaRng) const
{
	if (Entries.IsEmpty())
	{
		FNamedArchetypeEntry DefaultEntry;
		DefaultEntry.RowName = FName(TEXT("CORN_ClassicHorn"));
		DefaultEntry.Row.DisplayName = TEXT("Classic Metallic Horn");
		DefaultEntry.Row.Archetype = ECornucopiaArchetype::ClassicHorn;
		return DefaultEntry;
	}

	float TotalWeight = 0.0f;
	for (const FNamedArchetypeEntry& Entry : Entries)
	{
		TotalWeight += FMath::Max(0.0f, Entry.Row.SelectionWeight);
	}

	if (TotalWeight <= KINDA_SMALL_NUMBER)
	{
		return Entries[CornucopiaRng.RandRange(0, Entries.Num() - 1)];
	}

	const float Roll = CornucopiaRng.FRandRange(0.0f, TotalWeight);
	float Accum = 0.0f;
	for (const FNamedArchetypeEntry& Entry : Entries)
	{
		Accum += FMath::Max(0.0f, Entry.Row.SelectionWeight);
		if (Roll <= Accum)
		{
			return Entry;
		}
	}

	return Entries.Last();
}

void ACornucopiaGenerator::BuildProceduralArchetypeGeometry(const FCornucopiaArchetypeRow& ArchetypeRow,
                                                            EMatchMode Mode, float StructureYawDeg,
                                                            FRandomStream& CornucopiaRng,
                                                            TArray<FVector2D>& OutPedestalAnchorsWorldXY)
{
	OutPedestalAnchorsWorldXY.Reset();

	UE::Geometry::FDynamicMesh3 StructureMesh;
	StructureMesh.EnableAttributes();
	StructureMesh.Attributes()->EnablePrimaryColors();

	UE::Geometry::FDynamicMesh3 CoverMesh;
	CoverMesh.EnableAttributes();
	CoverMesh.Attributes()->EnablePrimaryColors();

	const float FootprintRadiusCm = FMath::Clamp(ArchetypeRow.StructureFootprintM * 50.0f, 900.0f, 1800.0f);
	const float StructureYawRad = FMath::DegreesToRadians(StructureYawDeg);
	const FQuat StructureQuat(FVector::UpVector, StructureYawRad);
	const FVector ActorOrigin = GetActorLocation();

	auto LocalToWorldXY = [&](const FVector& LocalPos) -> FVector2D
	{
		const FVector WorldPos = ActorOrigin + StructureQuat.RotateVector(LocalPos);
		return FVector2D(WorldPos.X, WorldPos.Y);
	};

	auto AddLocalStructureBox =
	    [&](const FVector& LocalCenter, const FVector& HalfExtent, const FRotator& LocalRot, const FVector4f& Color)
	{
		const FVector RotatedCenter = StructureQuat.RotateVector(LocalCenter);
		const FRotator WorldRelRot = (StructureQuat * LocalRot.Quaternion()).Rotator();
		AppendOrientedBox(StructureMesh, RotatedCenter, HalfExtent, WorldRelRot, Color);
	};

	auto AddLocalStructureFrustum = [&](const FVector& LocalBase, float BottomR, float TopR, float Height, int32 Sides,
	                                    float LocalYawDeg, const FVector4f& Color)
	{
		const FVector RotatedBase = StructureQuat.RotateVector(LocalBase);
		AppendFrustum(StructureMesh, RotatedBase, BottomR, TopR, Height, Sides, StructureYawDeg + LocalYawDeg, Color);
	};

	TArray<FCoverBoxPlacement> CoverPlacements;

	// Build 1 of 5 distinct parameterized shelter structures in UDynamicMeshComponent.
	switch (ArchetypeRow.Archetype)
	{
	case ECornucopiaArchetype::ClassicHorn:
	{
		const FVector4f MetallicGold(0.76f, 0.62f, 0.30f, 1.0f);
		const FVector4f DarkBronze(0.42f, 0.35f, 0.22f, 1.0f);

		// Tapered vaulted horn pavilion: 7 stepped ribs narrowing from open mouth (+X) to closed tail (-X).
		constexpr int32 NumRibs = 7;
		const float HornLengthCm = FootprintRadiusCm * 1.45f;
		const float MouthX = FootprintRadiusCm * 0.42f;
		const float TailX = MouthX - HornLengthCm;

		// Low walkable interior supply deck inside the horn mouth (Z = +18 cm, grounded -25 cm into clearing).
		AddLocalStructureBox(FVector(MouthX - HornLengthCm * 0.34f, 0.0f, -4.0f),
		                     FVector(HornLengthCm * 0.36f, FootprintRadiusCm * 0.42f, 22.0f), FRotator::ZeroRotator,
		                     DarkBronze);

		for (int32 i = 0; i < NumRibs; ++i)
		{
			const float T = static_cast<float>(i) / static_cast<float>(NumRibs - 1);
			const float X = FMath::Lerp(MouthX, TailX, T);
			const float SpanHalfY = FMath::Lerp(FootprintRadiusCm * 0.48f, 140.0f, T);
			const float ArchHeight = FMath::Lerp(820.0f, 210.0f, T);
			const float RibDepth = (HornLengthCm / static_cast<float>(NumRibs)) * 0.56f;
			const float WallThick = FMath::Lerp(68.0f, 44.0f, T);

			// Left & right inward-canted metallic flank walls.
			AddLocalStructureBox(FVector(X, -SpanHalfY, ArchHeight * 0.42f),
			                     FVector(RibDepth, WallThick, ArchHeight * 0.48f), FRotator(0.0f, 0.0f, -14.0f),
			                     MetallicGold);
			AddLocalStructureBox(FVector(X, +SpanHalfY, ArchHeight * 0.42f),
			                     FVector(RibDepth, WallThick, ArchHeight * 0.48f), FRotator(0.0f, 0.0f, +14.0f),
			                     MetallicGold);

			// Angled vaulted roof canopy segments joining at the horn ridge.
			const float RoofY = SpanHalfY * 0.50f;
			AddLocalStructureBox(FVector(X, -RoofY, ArchHeight * 0.88f),
			                     FVector(RibDepth * 1.04f, SpanHalfY * 0.58f, 34.0f), FRotator(0.0f, 0.0f, +26.0f),
			                     MetallicGold);
			AddLocalStructureBox(FVector(X, +RoofY, ArchHeight * 0.88f),
			                     FVector(RibDepth * 1.04f, SpanHalfY * 0.58f, 34.0f), FRotator(0.0f, 0.0f, -26.0f),
			                     MetallicGold);
		}

		// Closed tapered metallic tail cap at rear (-X).
		AddLocalStructureBox(FVector(TailX - 90.0f, 0.0f, 110.0f), FVector(120.0f, 150.0f, 130.0f),
		                     FRotator(-12.0f, 0.0f, 0.0f), DarkBronze);
		break;
	}

	case ECornucopiaArchetype::RuinedAmphitheater:
	{
		const FVector4f Limestone(0.68f, 0.65f, 0.58f, 1.0f);
		const FVector4f WeatheredStone(0.48f, 0.46f, 0.42f, 1.0f);

		// Central stepped altar dais (Z = +36 cm).
		AddLocalStructureFrustum(FVector(0.0f, 0.0f, -24.0f), 360.0f, 330.0f, 60.0f, 12, 0.0f, Limestone);

		// 3 concentric semicircular stone tiers spanning 230 deg with 2 symmetrical entry breaches.
		constexpr int32 ArcSegments = 10;
		const float StartDeg = -115.0f;
		const float EndDeg = 115.0f;
		for (int32 Tier = 0; Tier < 3; ++Tier)
		{
			const float TierRadius = FootprintRadiusCm * (0.64f + 0.14f * static_cast<float>(Tier));
			const float TierHeight = 80.0f * static_cast<float>(Tier + 1);
			const float SegArcLen =
			    (FMath::DegreesToRadians(EndDeg - StartDeg) * TierRadius) / static_cast<float>(ArcSegments);

			for (int32 s = 0; s < ArcSegments; ++s)
			{
				// Leave 2 open radial breaches for fast bloodbath egress.
				if (s == 3 || s == 6)
				{
					continue;
				}
				const float Deg = FMath::Lerp(StartDeg, EndDeg, (static_cast<float>(s) + 0.5f) / ArcSegments);
				const float Rad = FMath::DegreesToRadians(Deg);
				const FVector Pos(FMath::Cos(Rad) * TierRadius, FMath::Sin(Rad) * TierRadius,
				                  TierHeight * 0.5f - 20.0f);
				AddLocalStructureBox(Pos, FVector(95.0f, SegArcLen * 0.48f, TierHeight * 0.5f + 20.0f),
				                     FRotator(0.0f, Deg, 0.0f), (Tier % 2 == 0) ? Limestone : WeatheredStone);
			}
		}

		// Broken colonnade pillars along the outer rim parameterized by SightlineOcclusionScore.
		const int32 PillarCount =
		    FMath::Clamp(FMath::RoundToInt(8.0f + ArchetypeRow.SightlineOcclusionScore * 6.0f), 8, 14);
		for (int32 p = 0; p < PillarCount; ++p)
		{
			const float Deg = FMath::Lerp(-110.0f, 110.0f, static_cast<float>(p) / static_cast<float>(PillarCount - 1));
			const float Rad = FMath::DegreesToRadians(Deg);
			const float PillarR = FootprintRadiusCm * 0.96f;
			const float PillarH = CornucopiaRng.FRandRange(240.0f, 560.0f);
			AddLocalStructureFrustum(FVector(FMath::Cos(Rad) * PillarR, FMath::Sin(Rad) * PillarR, -20.0f), 78.0f,
			                         66.0f, PillarH, 8, Deg, Limestone);
		}
		break;
	}

	case ECornucopiaArchetype::SunkenVault:
	{
		const FVector4f RawConcrete(0.46f, 0.47f, 0.48f, 1.0f);
		const FVector4f DarkSteel(0.28f, 0.30f, 0.32f, 1.0f);

		// Low reinforced central supply slab (Z = +20 cm).
		AddLocalStructureFrustum(FVector(0.0f, 0.0f, -20.0f), FootprintRadiusCm * 0.56f, FootprintRadiusCm * 0.54f,
		                         40.0f, 8, 22.5f, RawConcrete);

		// Octagonal bunker walls with 4 open cardinal entryways (every even face open, odd faces fortified walls).
		constexpr int32 OctSides = 8;
		const float WallRadius = FootprintRadiusCm * 0.86f;
		const float FaceHalfWidth = WallRadius * FMath::Tan(PI / static_cast<float>(OctSides)) * 0.86f;
		for (int32 i = 0; i < OctSides; ++i)
		{
			const float Deg = static_cast<float>(i) * 45.0f;
			const float Rad = FMath::DegreesToRadians(Deg);
			const FVector WallPos(FMath::Cos(Rad) * WallRadius, FMath::Sin(Rad) * WallRadius, 150.0f);

			if (i % 2 == 1)
			{
				// Fortified diagonal concrete wall + heavy outer buttress.
				AddLocalStructureBox(WallPos, FVector(75.0f, FaceHalfWidth, 180.0f), FRotator(0.0f, Deg, 0.0f),
				                     RawConcrete);
				AddLocalStructureBox(
				    FVector(FMath::Cos(Rad) * (WallRadius + 95.0f), FMath::Sin(Rad) * (WallRadius + 95.0f), 115.0f),
				    FVector(65.0f, 95.0f, 140.0f), FRotator(0.0f, Deg, 0.0f), DarkSteel);

				// Overhead cantilevered blast-rib spanning partially over the vault interior (Z = 340 cm).
				AddLocalStructureBox(
				    FVector(FMath::Cos(Rad) * (WallRadius * 0.62f), FMath::Sin(Rad) * (WallRadius * 0.62f), 340.0f),
				    FVector(WallRadius * 0.36f, 85.0f, 36.0f), FRotator(0.0f, Deg, 0.0f), DarkSteel);
			}
			else
			{
				// Low sloped entryway threshold curb on cardinal entrances (walkable, Z = +10 cm).
				AddLocalStructureBox(FVector(FMath::Cos(Rad) * WallRadius, FMath::Sin(Rad) * WallRadius, -8.0f),
				                     FVector(110.0f, FaceHalfWidth * 0.72f, 18.0f), FRotator(0.0f, Deg, 0.0f),
				                     DarkSteel);
			}
		}
		break;
	}

	case ECornucopiaArchetype::MonolithicRing:
	{
		const FVector4f DarkBasalt(0.24f, 0.25f, 0.27f, 1.0f);
		const FVector4f CarvedSlate(0.36f, 0.38f, 0.40f, 1.0f);

		// Tiered circular stone altar at center (Z = +44 cm).
		AddLocalStructureFrustum(FVector(0.0f, 0.0f, -20.0f), 430.0f, 400.0f, 42.0f, 12, 0.0f, CarvedSlate);
		AddLocalStructureFrustum(FVector(0.0f, 0.0f, 18.0f), 270.0f, 250.0f, 26.0f, 12, 15.0f, DarkBasalt);

		// Ring of 10 towering tapered monolithic obelisks + alternating overhead stone lintels.
		constexpr int32 ObeliskCount = 10;
		const float RingRadius = FootprintRadiusCm * 0.84f;
		TArray<FVector> ObeliskTops;
		ObeliskTops.Reserve(ObeliskCount);

		for (int32 i = 0; i < ObeliskCount; ++i)
		{
			const float Deg = (static_cast<float>(i) / static_cast<float>(ObeliskCount)) * 360.0f;
			const float Rad = FMath::DegreesToRadians(Deg);
			const float Height = 580.0f + CornucopiaRng.FRandRange(0.0f, 260.0f);
			const FVector BasePos(FMath::Cos(Rad) * RingRadius, FMath::Sin(Rad) * RingRadius, -25.0f);
			AddLocalStructureFrustum(BasePos, 115.0f, 68.0f, Height, 6, Deg, DarkBasalt);
			ObeliskTops.Add(FVector(BasePos.X, BasePos.Y, FMath::Min(Height - 40.0f, 560.0f)));
		}

		// Pairwise lintel slabs connecting alternating monolith pairs overhead.
		for (int32 i = 0; i < ObeliskCount; i += 2)
		{
			const FVector& A = ObeliskTops[i];
			const FVector& B = ObeliskTops[(i + 1) % ObeliskCount];
			const FVector Mid = 0.5f * (A + B);
			const FVector Delta = B - A;
			const float Span = FVector2D(Delta.X, Delta.Y).Size();
			const float LintelYaw = FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X));
			AddLocalStructureBox(FVector(Mid.X, Mid.Y, FMath::Min(A.Z, B.Z)), FVector(Span * 0.56f, 82.0f, 44.0f),
			                     FRotator(0.0f, LintelYaw, 0.0f), CarvedSlate);
		}
		break;
	}

	case ECornucopiaArchetype::SplitBridgeClearing:
	{
		const FVector4f BridgeStone(0.52f, 0.50f, 0.45f, 1.0f);
		const FVector4f HeavyTimber(0.38f, 0.28f, 0.19f, 1.0f);

		const float BastionOffsetY = FootprintRadiusCm * 0.68f;
		const float BridgeHalfWidthX = 250.0f;
		const float DeckZ = 340.0f;

		// Twin fortified flank bastions (+Y and -Y) with wide open underpass along X through the center.
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			const float S = static_cast<float>(Side);
			AddLocalStructureBox(FVector(0.0f, S * BastionOffsetY, DeckZ * 0.5f - 15.0f),
			                     FVector(BridgeHalfWidthX + 95.0f, 210.0f, DeckZ * 0.5f + 15.0f), FRotator::ZeroRotator,
			                     BridgeStone);

			// Walkable access ramp leading down outward from each bastion.
			AddLocalStructureBox(FVector(0.0f, S * (BastionOffsetY + 420.0f), DeckZ * 0.46f),
			                     FVector(BridgeHalfWidthX - 20.0f, 290.0f, 26.0f), FRotator(0.0f, 0.0f, -S * 28.0f),
			                     HeavyTimber);
		}

		// Elevated arched central bridge deck spanning between the twin bastions (Z = +340 cm).
		AddLocalStructureBox(FVector(0.0f, 0.0f, DeckZ), FVector(BridgeHalfWidthX, BastionOffsetY - 120.0f, 30.0f),
		                     FRotator::ZeroRotator, HeavyTimber);

		// Low parapet cover walls on both edges of the bridge span.
		AddLocalStructureBox(FVector(+BridgeHalfWidthX - 28.0f, 0.0f, DeckZ + 65.0f),
		                     FVector(28.0f, BastionOffsetY - 140.0f, 45.0f), FRotator::ZeroRotator, BridgeStone);
		AddLocalStructureBox(FVector(-BridgeHalfWidthX + 28.0f, 0.0f, DeckZ + 65.0f),
		                     FVector(28.0f, BastionOffsetY - 140.0f, 45.0f), FRotator::ZeroRotator, BridgeStone);

		// Flanking low courtyard stone platforms on +/- X outside the bridge piers (Z = +22 cm).
		AddLocalStructureBox(FVector(+FootprintRadiusCm * 0.55f, 0.0f, -4.0f), FVector(220.0f, 340.0f, 26.0f),
		                     FRotator::ZeroRotator, BridgeStone);
		AddLocalStructureBox(FVector(-FootprintRadiusCm * 0.55f, 0.0f, -4.0f), FVector(220.0f, 340.0f, 26.0f),
		                     FRotator::ZeroRotator, BridgeStone);
		break;
	}
	}

	// Generate deterministic supply pedestals (Center ring) + perimeter cover modules driven by BaseCoverModules.
	const float ModeCoverScale = (Mode == EMatchMode::QuarterQuell48) ? 1.25f : 1.0f;
	const int32 TotalModules =
	    FMath::Max(6, FMath::RoundToInt(static_cast<float>(ArchetypeRow.BaseCoverModules) * ModeCoverScale));
	const int32 PedestalCount = FMath::Clamp(TotalModules / 3, 4, 8);
	const int32 CoverCount = FMath::Max(4, TotalModules - PedestalCount);

	// 1. Supply pedestals (150 x 150 cm flat top so even a 116 cm hunting spear fits cleanly with 0 cm overhang).
	const float PedestalRingRadiusCm = FMath::Clamp(FootprintRadiusCm * 0.62f, 520.0f, 920.0f);
	for (int32 p = 0; p < PedestalCount; ++p)
	{
		const float Deg = (static_cast<float>(p) / static_cast<float>(PedestalCount)) * 360.0f +
		                  CornucopiaRng.FRandRange(-10.0f, 10.0f);
		const float Rad = FMath::DegreesToRadians(Deg);
		const float R = PedestalRingRadiusCm + CornucopiaRng.FRandRange(-90.0f, 110.0f);
		const FVector LocalXY(FMath::Cos(Rad) * R, FMath::Sin(Rad) * R, 0.0f);
		const FVector2D WorldXY = LocalToWorldXY(LocalXY);
		const float LocalGroundDeltaZ = SampleTerrainHeightOrZero(WorldXY.X, WorldXY.Y) - ActorOrigin.Z;
		const float PedestalHeight = CornucopiaRng.FRandRange(52.0f, 72.0f);

		FCoverBoxPlacement Ped;
		// Extend 30 cm below local ground so pedestals never float on slopes.
		Ped.HalfExtent = FVector(78.0f, 78.0f, (PedestalHeight + 30.0f) * 0.5f);
		Ped.CenterLocal = FVector(WorldXY.X - ActorOrigin.X, WorldXY.Y - ActorOrigin.Y,
		                          LocalGroundDeltaZ + PedestalHeight - Ped.HalfExtent.Z);
		Ped.YawDegrees = StructureYawDeg + Deg;
		Ped.Color = FVector4f(0.56f, 0.53f, 0.46f, 1.0f);
		Ped.bIsPedestal = true;
		CoverPlacements.Add(Ped);

		OutPedestalAnchorsWorldXY.Add(WorldXY);
	}

	// 2. Perimeter cover crates & barrier blocks around the Mid-ring perimeter.
	const float CoverRingMinCm = FootprintRadiusCm + 380.0f;
	const float CoverRingMaxCm = FMath::Min(2850.0f, FootprintRadiusCm + 1250.0f);
	for (int32 c = 0; c < CoverCount; ++c)
	{
		const float Deg =
		    (static_cast<float>(c) / static_cast<float>(CoverCount)) * 360.0f + CornucopiaRng.FRandRange(-14.0f, 14.0f);
		const float Rad = FMath::DegreesToRadians(Deg);
		const float R = CornucopiaRng.FRandRange(CoverRingMinCm, CoverRingMaxCm);
		const FVector LocalXY(FMath::Cos(Rad) * R, FMath::Sin(Rad) * R, 0.0f);
		const FVector2D WorldXY = LocalToWorldXY(LocalXY);
		const float LocalGroundDeltaZ = SampleTerrainHeightOrZero(WorldXY.X, WorldXY.Y) - ActorOrigin.Z;

		const float HalfW = CornucopiaRng.FRandRange(65.0f, 115.0f);
		const float HalfD = CornucopiaRng.FRandRange(45.0f, 75.0f);
		const float VisibleH = CornucopiaRng.FRandRange(95.0f, 155.0f);

		FCoverBoxPlacement Cover;
		Cover.HalfExtent = FVector(HalfD, HalfW, (VisibleH + 40.0f) * 0.5f);
		Cover.CenterLocal = FVector(WorldXY.X - ActorOrigin.X, WorldXY.Y - ActorOrigin.Y,
		                            LocalGroundDeltaZ + VisibleH - Cover.HalfExtent.Z);
		Cover.YawDegrees = StructureYawDeg + Deg + CornucopiaRng.FRandRange(-20.0f, 20.0f);
		Cover.Color = (c % 2 == 0) ? FVector4f(0.42f, 0.36f, 0.28f, 1.0f) : FVector4f(0.36f, 0.38f, 0.37f, 1.0f);
		Cover.bIsPedestal = false;
		CoverPlacements.Add(Cover);
	}

	// Commit main shelter geometry & cook collision synchronously.
	if (StructureMeshComponent)
	{
		if (StructureMaterial)
		{
			StructureMeshComponent->SetMaterial(0, StructureMaterial);
		}
		StructureMeshComponent->SetMesh(MoveTemp(StructureMesh));
		StructureMeshComponent->UpdateCollision(false);
	}

	// Populate cover/pedestal geometry either via ISM (when designer static meshes are set) or batched DynamicMesh.
	const bool bUsePedestalISM = (PedestalStaticMesh != nullptr && PedestalISMComponent != nullptr);
	const bool bUseCoverISM = (CoverStaticMesh != nullptr && CoverISMComponent != nullptr);

	if (bUsePedestalISM)
	{
		PedestalISMComponent->SetStaticMesh(PedestalStaticMesh);
		PedestalISMComponent->ClearInstances();
	}
	if (bUseCoverISM)
	{
		CoverISMComponent->SetStaticMesh(CoverStaticMesh);
		CoverISMComponent->ClearInstances();
	}

	bool bAddedProceduralCover = false;
	for (const FCoverBoxPlacement& P : CoverPlacements)
	{
		if (P.bIsPedestal && bUsePedestalISM)
		{
			const FTransform InstTransform(
			    FRotator(0.0f, P.YawDegrees, 0.0f), P.CenterLocal,
			    FVector(P.HalfExtent.X / 50.0f, P.HalfExtent.Y / 50.0f, P.HalfExtent.Z / 50.0f));
			PedestalISMComponent->AddInstance(InstTransform, /*bWorldSpace=*/false);
		}
		else if (!P.bIsPedestal && bUseCoverISM)
		{
			const FTransform InstTransform(
			    FRotator(0.0f, P.YawDegrees, 0.0f), P.CenterLocal,
			    FVector(P.HalfExtent.X / 50.0f, P.HalfExtent.Y / 50.0f, P.HalfExtent.Z / 50.0f));
			CoverISMComponent->AddInstance(InstTransform, /*bWorldSpace=*/false);
		}
		else
		{
			AppendOrientedBox(CoverMesh, P.CenterLocal, P.HalfExtent, FRotator(0.0f, P.YawDegrees, 0.0f), P.Color);
			bAddedProceduralCover = true;
		}
	}

	if (CoverAndPedestalsMeshComponent)
	{
		if (CoverMaterial)
		{
			CoverAndPedestalsMeshComponent->SetMaterial(0, CoverMaterial);
		}
		CoverAndPedestalsMeshComponent->SetMesh(bAddedProceduralCover ? MoveTemp(CoverMesh)
		                                                              : UE::Geometry::FDynamicMesh3());
		CoverAndPedestalsMeshComponent->UpdateCollision(false);
	}
}

void ACornucopiaGenerator::PopulateLootRings(const FCornucopiaArchetypeRow& ArchetypeRow, EMatchMode Mode,
                                             const TArray<FVector2D>& PedestalAnchorsWorldXY, FRandomStream& LootRng)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	TArray<FNamedItemEntry> AllItems;
	LoadItemEntries(AllItems);

	TArray<const FNamedItemEntry*> CenterPool;
	TArray<const FNamedItemEntry*> MidPool;
	TArray<const FNamedItemEntry*> OuterPool;

	for (const FNamedItemEntry& Entry : AllItems)
	{
		if (Entry.Row.SpawnWeight <= 0.0f)
		{
			continue; // Never roll non-spawnable items (e.g., CONS_WaterUntreated).
		}
		if (Entry.Row.LootTier == FName(TEXT("Center")))
		{
			CenterPool.Add(&Entry);
		}
		else if (Entry.Row.LootTier == FName(TEXT("Mid")))
		{
			MidPool.Add(&Entry);
		}
		else
		{
			OuterPool.Add(&Entry);
		}
	}

	int32 CenterSlots = 0;
	int32 MidSlots = 0;
	int32 OuterSlots = 0;
	ComputeModeScaledRingCounts(ArchetypeRow, Mode, CenterSlots, MidSlots, OuterSlots);
	TargetLootSlotCount = CenterSlots + MidSlots + OuterSlots;
	DroppedLootSlotCount = 0;
	MaxVerifiedGroundGapCm = 0.0f;

	const float OuterRingMaxCm = (Mode == EMatchMode::QuarterQuell48) ? OuterRingMaxQuellCm : OuterRingMaxStandardCm;

	struct FRingSpec
	{
		FName TierName;
		int32 SlotCount;
		float MinRadiusCm;
		float MaxRadiusCm;
		const TArray<const FNamedItemEntry*>* Pool;
		bool bPreferPedestals;
	};

	const FRingSpec Rings[3] = {
	    {FName(TEXT("Center")), CenterSlots, CenterRingMinCm, CenterRingMaxCm, &CenterPool, true},
	    {FName(TEXT("Mid")), MidSlots, MidRingMinCm, MidRingMaxCm, &MidPool, false},
	    {FName(TEXT("Outer")), OuterSlots, OuterRingMinCm, OuterRingMaxCm, &OuterPool, false},
	};

	const FVector Origin = GetActorLocation();
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	int32 GlobalSlotIndex = 0;

	for (const FRingSpec& Ring : Rings)
	{
		if (!Ring.Pool || Ring.Pool->IsEmpty())
		{
			UE_LOG(LogCornucopia, Warning, TEXT("ACornucopiaGenerator: Empty loot pool for tier '%s'"),
			       *Ring.TierName.ToString());
			DroppedLootSlotCount += Ring.SlotCount;
			GlobalSlotIndex += Ring.SlotCount;
			continue;
		}

		const float RingBaseAngle = LootRng.FRandRange(0.0f, UE_TWO_PI);

		for (int32 LocalSlot = 0; LocalSlot < Ring.SlotCount; ++LocalSlot)
		{
			const int32 SlotId = GlobalSlotIndex++;
			const FNamedItemEntry* RolledItem = RollWeightedItem(*Ring.Pool, LootRng);
			if (!RolledItem)
			{
				++DroppedLootSlotCount;
				continue;
			}

			const int32 Quantity = RollItemQuantity(RolledItem->Row, LootRng);
			const FVector HalfExtentCm = ALootPickupActor::ComputeHalfExtentForItem(RolledItem->Row);
			const float DesiredYawDeg = FMath::RoundToFloat(LootRng.FRandRange(0.0f, 360.0f) * 10.0f) * 0.1f;

			// Compute deterministic candidate XY: prioritize pedestal centers for initial Center-ring slots.
			FVector2D CandidateXY;
			if (Ring.bPreferPedestals && LocalSlot < PedestalAnchorsWorldXY.Num())
			{
				CandidateXY = PedestalAnchorsWorldXY[LocalSlot];
			}
			else
			{
				const int32 NonPedestalCount = Ring.bPreferPedestals
				                                   ? FMath::Max(1, Ring.SlotCount - PedestalAnchorsWorldXY.Num())
				                                   : FMath::Max(1, Ring.SlotCount);
				const int32 SectorIndex =
				    Ring.bPreferPedestals ? (LocalSlot - PedestalAnchorsWorldXY.Num()) : LocalSlot;
				const float SectorStep = UE_TWO_PI / static_cast<float>(NonPedestalCount);
				const float Angle = RingBaseAngle + (static_cast<float>(SectorIndex) + 0.5f) * SectorStep +
				                    LootRng.FRandRange(-SectorStep * 0.32f, SectorStep * 0.32f);

				// Area-uniform radial sampling inside [MinRadiusCm, MaxRadiusCm].
				const float U = LootRng.FRand();
				const float MinSq = Ring.MinRadiusCm * Ring.MinRadiusCm;
				const float MaxSq = Ring.MaxRadiusCm * Ring.MaxRadiusCm;
				const float RadiusCm = FMath::Sqrt(FMath::Lerp(MinSq, MaxSq, U));

				CandidateXY =
				    FVector2D(Origin.X + FMath::Cos(Angle) * RadiusCm, Origin.Y + FMath::Sin(Angle) * RadiusCm);
			}

			FVector SnappedLocation = FVector::ZeroVector;
			float VerifiedGapCm = 0.0f;
			if (!TryFindValidGroundSnappedTransform(CandidateXY, HalfExtentCm, DesiredYawDeg, SnappedLocation,
			                                        VerifiedGapCm))
			{
				++DroppedLootSlotCount;
				UE_LOG(LogCornucopia, Verbose,
				       TEXT("ACornucopiaGenerator: Dropped loot slot %d (%s, tier=%s) after %d spiral offsets near "
				            "(%.1f, %.1f)"),
				       SlotId, *RolledItem->ItemID.ToString(), *Ring.TierName.ToString(), MaxSpiralOffsets,
				       CandidateXY.X, CandidateXY.Y);
				continue;
			}

			const FTransform SpawnTransform(FRotator(0.0f, DesiredYawDeg, 0.0f), SnappedLocation);
			ALootPickupActor* Pickup =
			    World->SpawnActor<ALootPickupActor>(ALootPickupActor::StaticClass(), SpawnTransform, SpawnParams);
			if (!Pickup)
			{
				++DroppedLootSlotCount;
				continue;
			}

			Pickup->InitializeFromItemRow(RolledItem->ItemID, RolledItem->Row, Quantity, SlotId, HalfExtentCm,
			                              VerifiedGapCm, LootVisualMaterial);
			SpawnedLootActors.Add(Pickup);

			FSpawnedLootRecord Record;
			Record.SlotIndex = SlotId;
			Record.ItemID = RolledItem->ItemID;
			Record.LootTier = Ring.TierName;
			Record.Quantity = Quantity;
			Record.WorldLocation = SnappedLocation;
			Record.YawDegrees = DesiredYawDeg;
			Record.HalfExtentCm = HalfExtentCm;
			Record.GroundSnapGapCm = VerifiedGapCm;
			Record.PickupActor = Pickup;
			SpawnedLootRecords.Add(Record);

			MaxVerifiedGroundGapCm = FMath::Max(MaxVerifiedGroundGapCm, VerifiedGapCm);
		}
	}
}

const ACornucopiaGenerator::FNamedItemEntry* ACornucopiaGenerator::RollWeightedItem(
    const TArray<const FNamedItemEntry*>& Pool, FRandomStream& LootRng) const
{
	if (Pool.IsEmpty())
	{
		return nullptr;
	}

	float TotalWeight = 0.0f;
	for (const FNamedItemEntry* Entry : Pool)
	{
		TotalWeight += FMath::Max(0.0f, Entry->Row.SpawnWeight);
	}

	if (TotalWeight <= KINDA_SMALL_NUMBER)
	{
		return Pool[LootRng.RandRange(0, Pool.Num() - 1)];
	}

	const float Roll = LootRng.FRandRange(0.0f, TotalWeight);
	float Accum = 0.0f;
	for (const FNamedItemEntry* Entry : Pool)
	{
		Accum += FMath::Max(0.0f, Entry->Row.SpawnWeight);
		if (Roll <= Accum)
		{
			return Entry;
		}
	}

	return Pool.Last();
}

int32 ACornucopiaGenerator::RollItemQuantity(const FItemDataRow& ItemRow, FRandomStream& LootRng) const
{
	if (ItemRow.MaxStack <= 1)
	{
		return 1;
	}

	if (ItemRow.Category == FName(TEXT("Ammo")))
	{
		const int32 MinCount = FMath::Min(3, ItemRow.MaxStack);
		const int32 MaxCount = FMath::Min(8, ItemRow.MaxStack);
		return LootRng.RandRange(MinCount, MaxCount);
	}

	if (ItemRow.Category == FName(TEXT("Material")))
	{
		return LootRng.RandRange(1, FMath::Min(3, ItemRow.MaxStack));
	}

	return LootRng.RandRange(1, FMath::Min(2, ItemRow.MaxStack));
}

bool ACornucopiaGenerator::TryFindValidGroundSnappedTransform(const FVector2D& InitialCandidateXY,
                                                              const FVector& ItemHalfExtentCm, float DesiredYawDeg,
                                                              FVector& OutSnappedLocation,
                                                              float& OutGroundSnapGapCm) const
{
	// Attempt 0: exact initial candidate; Attempts 1..8: deterministic radial spiral (+45 cm step per §1.5 Failure #4).
	constexpr float GoldenAngleRad = 2.39996323f;

	for (int32 Attempt = 0; Attempt <= MaxSpiralOffsets; ++Attempt)
	{
		FVector2D CandidateXY = InitialCandidateXY;
		if (Attempt > 0)
		{
			const float SpiralRadiusCm = static_cast<float>(Attempt) * SpiralStepCm;
			const float SpiralAngle = static_cast<float>(Attempt) * GoldenAngleRad;
			CandidateXY.X += FMath::Cos(SpiralAngle) * SpiralRadiusCm;
			CandidateXY.Y += FMath::Sin(SpiralAngle) * SpiralRadiusCm;
		}

		if (EvaluateSingleGroundSnapCandidate(CandidateXY, ItemHalfExtentCm, DesiredYawDeg, OutSnappedLocation,
		                                      OutGroundSnapGapCm))
		{
			return true;
		}
	}

	return false;
}

bool ACornucopiaGenerator::EvaluateSingleGroundSnapCandidate(const FVector2D& CandidateXY,
                                                             const FVector& ItemHalfExtentCm, float DesiredYawDeg,
                                                             FVector& OutSnappedLocation,
                                                             float& OutGroundSnapGapCm) const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	const float TerrainBaseZ = SampleTerrainHeightOrZero(CandidateXY.X, CandidateXY.Y);
	constexpr float MaxReachableSurfaceAboveGroundCm = 175.0f;
	constexpr float MaxSurfaceSlopeDeg = 30.0f;
	const float MinNormalZ = FMath::Cos(FMath::DegreesToRadians(MaxSurfaceSlopeDeg));

	FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(CornucopiaLootSnap), /*bTraceComplex=*/true);
	TraceParams.bReturnPhysicalMaterial = false;

	// Phase 1: Downward ECC_WorldStatic line trace from Z + 1000 cm (§1.5 Failure Mode #4).
	FHitResult SurfaceHit;
	const FVector TraceStart(CandidateXY.X, CandidateXY.Y, TerrainBaseZ + 1000.0f);
	const FVector TraceEnd(CandidateXY.X, CandidateXY.Y, TerrainBaseZ - 1000.0f);

	if (!World->LineTraceSingleByChannel(SurfaceHit, TraceStart, TraceEnd, ECC_WorldStatic, TraceParams) ||
	    SurfaceHit.bStartPenetrating)
	{
		return false;
	}

	// If the Z+1000 cm ray struck an overhead shelter roof/arch/bridge deck (> 175 cm), re-trace from
	// standing tribute headroom (TerrainBaseZ + 175 cm) to snap cleanly onto interior floor/pedestal surfaces
	// while still rejecting solid pillars/walls (which trigger bStartPenetrating).
	if (SurfaceHit.ImpactPoint.Z > TerrainBaseZ + MaxReachableSurfaceAboveGroundCm)
	{
		const FVector InteriorStart(CandidateXY.X, CandidateXY.Y, TerrainBaseZ + MaxReachableSurfaceAboveGroundCm);
		if (!World->LineTraceSingleByChannel(SurfaceHit, InteriorStart, TraceEnd, ECC_WorldStatic, TraceParams) ||
		    SurfaceHit.bStartPenetrating)
		{
			return false;
		}
	}

	if (SurfaceHit.ImpactNormal.Z < MinNormalZ)
	{
		return false;
	}

	// Verify walkability / connectivity against [M1.01] UArenaGeneratorSubsystem when active.
	if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
	{
		if (!ArenaGen->GetTerrainChunks().IsEmpty() &&
		    !ArenaGen->IsLocationValidForSpawn(SurfaceHit.ImpactPoint, MaxSurfaceSlopeDeg,
		                                       /*bAllowShallowWater=*/false))
		{
			return false;
		}
	}

	const float SurfaceZ = SurfaceHit.ImpactPoint.Z;
	const FQuat YawQuat(FVector::UpVector, FMath::DegreesToRadians(DesiredYawDeg));

	// Verify all 4 rotated bounding-box corners rest within 4.5 cm of the supporting surface (guarantees 0 floating > 5
	// cm even near pedestal edges or stepped daises).
	const FVector2D CornerSigns[4] = {
	    FVector2D(-1.0f, -1.0f),
	    FVector2D(+1.0f, -1.0f),
	    FVector2D(+1.0f, +1.0f),
	    FVector2D(-1.0f, +1.0f),
	};

	float MaxCornerGapCm = 0.0f;
	for (const FVector2D& Sign : CornerSigns)
	{
		const FVector LocalCorner(Sign.X * ItemHalfExtentCm.X, Sign.Y * ItemHalfExtentCm.Y, 0.0f);
		const FVector RotCorner = YawQuat.RotateVector(LocalCorner);
		const FVector CornerStart(CandidateXY.X + RotCorner.X, CandidateXY.Y + RotCorner.Y, SurfaceZ + 28.0f);
		const FVector CornerEnd(CornerStart.X, CornerStart.Y, SurfaceZ - 160.0f);

		FHitResult CornerHit;
		if (!World->LineTraceSingleByChannel(CornerHit, CornerStart, CornerEnd, ECC_WorldStatic, TraceParams) ||
		    CornerHit.bStartPenetrating)
		{
			return false;
		}

		const float DeltaZ = FMath::Abs(SurfaceZ - CornerHit.ImpactPoint.Z);
		if (DeltaZ > CornerOverhangToleranceCm)
		{
			return false;
		}
		MaxCornerGapCm = FMath::Max(MaxCornerGapCm, DeltaZ);
	}

	// Exact ground-snapped center: bottom of PickupBounds sits flush on SurfaceZ (0.0 cm center gap).
	const FVector SnappedCenter(CandidateXY.X, CandidateXY.Y, SurfaceZ + ItemHalfExtentCm.Z);

	// Phase 2: OverlapBlockingTestByChannel with item bounding box + 8 cm horizontal margin against ECC_WorldStatic.
	// Lift slightly (+2.5 cm) and trim bottom Z slightly so resting contact on the supporting floor/pedestal does not
	// self-block while any adjacent wall, pillar, crate, or overhang triggers rejection.
	const float TestHalfZ = FMath::Max(2.0f, ItemHalfExtentCm.Z - 1.5f);
	const FVector OverlapExtent(ItemHalfExtentCm.X + LootClearanceMarginCm, ItemHalfExtentCm.Y + LootClearanceMarginCm,
	                            TestHalfZ);
	const FVector OverlapCenter(SnappedCenter.X, SnappedCenter.Y, SurfaceZ + TestHalfZ + 3.0f);

	if (World->OverlapBlockingTestByChannel(OverlapCenter, YawQuat, ECC_WorldStatic,
	                                        FCollisionShape::MakeBox(OverlapExtent), TraceParams))
	{
		return false;
	}

	// Secondary capsule clearance check above the pickup so loot is never wedged in an unreachable hollow.
	const FVector ReachCenter(CandidateXY.X, CandidateXY.Y, SurfaceZ + 62.0f);
	if (World->OverlapBlockingTestByChannel(ReachCenter, FQuat::Identity, ECC_WorldStatic,
	                                        FCollisionShape::MakeCapsule(32.0f, 48.0f), TraceParams))
	{
		return false;
	}

	// Pairwise non-intersection clearance check against all previously placed ALootPickupActor bounds (+8 cm margin).
	if (OverlapsExistingLoot(SnappedCenter, ItemHalfExtentCm))
	{
		return false;
	}

	OutSnappedLocation = SnappedCenter;
	OutGroundSnapGapCm = MaxCornerGapCm;
	return true;
}

bool ACornucopiaGenerator::OverlapsExistingLoot(const FVector& CandidateCenter,
                                                const FVector& CandidateHalfExtentCm) const
{
	const float CandRadius2D = FMath::Sqrt(CandidateHalfExtentCm.X * CandidateHalfExtentCm.X +
	                                       CandidateHalfExtentCm.Y * CandidateHalfExtentCm.Y);

	for (const FSpawnedLootRecord& Existing : SpawnedLootRecords)
	{
		const float VerticalAllowance = CandidateHalfExtentCm.Z + Existing.HalfExtentCm.Z + LootClearanceMarginCm;
		if (FMath::Abs(CandidateCenter.Z - Existing.WorldLocation.Z) >= VerticalAllowance)
		{
			continue;
		}

		const float ExistingRadius2D = FMath::Sqrt(Existing.HalfExtentCm.X * Existing.HalfExtentCm.X +
		                                           Existing.HalfExtentCm.Y * Existing.HalfExtentCm.Y);
		const float MinSeparation2D = CandRadius2D + ExistingRadius2D + LootClearanceMarginCm;

		const double DX = CandidateCenter.X - Existing.WorldLocation.X;
		const double DY = CandidateCenter.Y - Existing.WorldLocation.Y;
		if ((DX * DX + DY * DY) < static_cast<double>(MinSeparation2D) * static_cast<double>(MinSeparation2D))
		{
			return true;
		}
	}

	return false;
}

FString ACornucopiaGenerator::ComputeLootManifestHash() const
{
	FCornucopiaLootSHA256 Sha;
	Sha.Update(&ActiveMatchSeed, sizeof(ActiveMatchSeed));
	const uint8 ModeByte = static_cast<uint8>(ActiveMatchMode);
	Sha.Update(&ModeByte, sizeof(ModeByte));
	Sha.UpdateString(SelectedArchetypeRowName);
	const uint8 ArchetypeByte = static_cast<uint8>(ActiveArchetypeRow.Archetype);
	Sha.Update(&ArchetypeByte, sizeof(ArchetypeByte));
	const int32 YawDeciDeg = FMath::RoundToInt(ActiveStructureYawDeg * 10.0f);
	Sha.Update(&YawDeciDeg, sizeof(YawDeciDeg));

	const int32 RecordCount = SpawnedLootRecords.Num();
	Sha.Update(&RecordCount, sizeof(RecordCount));

	for (const FSpawnedLootRecord& Rec : SpawnedLootRecords)
	{
		Sha.Update(&Rec.SlotIndex, sizeof(Rec.SlotIndex));
		Sha.UpdateString(Rec.ItemID.ToString());
		Sha.UpdateString(Rec.LootTier.ToString());
		Sha.Update(&Rec.Quantity, sizeof(Rec.Quantity));

		// Quantize coordinates to integer millimeters and yaw to 0.1 deg for bit-identical determinism.
		const int32 XMm = FMath::RoundToInt(Rec.WorldLocation.X * 10.0f);
		const int32 YMm = FMath::RoundToInt(Rec.WorldLocation.Y * 10.0f);
		const int32 ZMm = FMath::RoundToInt(Rec.WorldLocation.Z * 10.0f);
		const int32 RecYawDeciDeg = FMath::RoundToInt(Rec.YawDegrees * 10.0f);
		Sha.Update(&XMm, sizeof(XMm));
		Sha.Update(&YMm, sizeof(YMm));
		Sha.Update(&ZMm, sizeof(ZMm));
		Sha.Update(&RecYawDeciDeg, sizeof(RecYawDeciDeg));
	}

	return Sha.FinalizeHex();
}

void ACornucopiaGenerator::PushManifestToTelemetry() const
{
	if (UWorld* World = GetWorld())
	{
		if (UCornucopiaTelemetrySubsystem* Telemetry = World->GetSubsystem<UCornucopiaTelemetrySubsystem>())
		{
			Telemetry->RecordCornucopiaManifest(SelectedArchetypeRowName, LootManifestHash, SpawnedLootRecords.Num(),
			                                    DroppedLootSlotCount, MaxVerifiedGroundGapCm);
		}
	}
}

bool ACornucopiaGenerator::TryReserveLootItem(int32 LootSlotIndex, int32 TributeId)
{
	if (LootSlotIndex < 0 || TributeId < 0)
	{
		return false;
	}

	TArray<int32>& Claimants = LootReservationsBySlot.FindOrAdd(LootSlotIndex);
	if (Claimants.Contains(TributeId))
	{
		return true;
	}
	if (Claimants.Num() >= MaxReservationsPerItem)
	{
		return false;
	}

	Claimants.Add(TributeId);
	return true;
}

void ACornucopiaGenerator::ReleaseLootReservation(int32 LootSlotIndex, int32 TributeId)
{
	if (TArray<int32>* Claimants = LootReservationsBySlot.Find(LootSlotIndex))
	{
		Claimants->Remove(TributeId);
		if (Claimants->IsEmpty())
		{
			LootReservationsBySlot.Remove(LootSlotIndex);
		}
	}
}

void ACornucopiaGenerator::ReleaseAllReservationsForTribute(int32 TributeId)
{
	for (auto It = LootReservationsBySlot.CreateIterator(); It; ++It)
	{
		It.Value().Remove(TributeId);
		if (It.Value().IsEmpty())
		{
			It.RemoveCurrent();
		}
	}
}

int32 ACornucopiaGenerator::GetReservationCount(int32 LootSlotIndex) const
{
	if (const TArray<int32>* Claimants = LootReservationsBySlot.Find(LootSlotIndex))
	{
		return Claimants->Num();
	}
	return 0;
}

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
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "NavigationSystem.h"

namespace
{
// Material slot IDs shared across procedural Cornucopia meshes (driven by BasicShapeMaterial MIDs):
constexpr int32 MatSlot_SilverExterior = 0; // Bright faceted silver/white metallic spire exterior
constexpr int32 MatSlot_PlumInterior = 1;   // Deep plum / dark gunmetal concave chamber interior
constexpr int32 MatSlot_CapitolGold = 2;    // Brushed gold plinth foundation skirt & bevel accents
constexpr int32 MatSlot_WhiteTrim = 3;      // Crisp white top trim band, stash deck & entry steps
constexpr int32 MatSlot_DarkStone = 4;      // Dark slate/basalt cover bases & structural plinths
constexpr int32 NumProceduralMaterialSlots = 5;

const FVector4f Color_SilverExterior(0.86f, 0.88f, 0.91f, 1.0f);
const FVector4f Color_PlumInterior(0.14f, 0.08f, 0.17f, 1.0f);
const FVector4f Color_CapitolGold(0.78f, 0.58f, 0.18f, 1.0f);
const FVector4f Color_WhiteTrim(0.92f, 0.91f, 0.88f, 1.0f);
const FVector4f Color_DarkStone(0.16f, 0.17f, 0.19f, 1.0f);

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

void InitializeMeshWithMaterialAttributes(UE::Geometry::FDynamicMesh3& Mesh)
{
	Mesh.EnableAttributes();
	Mesh.Attributes()->EnablePrimaryColors();
	Mesh.Attributes()->EnableMaterialID();
}

/**
 * Emits a single triangle guaranteed to face along OutwardHint in UE 5.6's left-handed FDynamicMesh3
 * convention where GeometryCore VectorUtil::Normal(V0, V1, V2) = Normalize((V2 - V0) x (V1 - V0)).
 * Automatically enforces outward winding so neither rendering nor Chaos complex collision can invert.
 */
void AppendTriangleOutward(UE::Geometry::FDynamicMesh3& Mesh, int32 V0, int32 V1, int32 V2,
                           const FVector3d& OutwardHint, const FVector4f& Color, int32 MaterialID,
                           const FVector2f& UV0 = FVector2f(0.0f, 0.0f), const FVector2f& UV1 = FVector2f(1.0f, 0.0f),
                           const FVector2f& UV2 = FVector2f(1.0f, 1.0f))
{
	const FVector3d P0 = Mesh.GetVertex(V0);
	const FVector3d P1 = Mesh.GetVertex(V1);
	const FVector3d P2 = Mesh.GetVertex(V2);

	FVector3d GeomNormal = (P2 - P0).Cross(P1 - P0);
	if (GeomNormal.SquaredLength() <= UE_DOUBLE_SMALL_NUMBER)
	{
		return;
	}

	int32 A = V0;
	int32 B = V1;
	int32 C = V2;
	FVector2f UA = UV0;
	FVector2f UB = UV1;
	FVector2f UC = UV2;

	if (GeomNormal.Dot(OutwardHint) < 0.0)
	{
		Swap(B, C);
		Swap(UB, UC);
		GeomNormal = -GeomNormal;
	}

	GeomNormal.Normalize();
	const FVector3f FaceN(static_cast<float>(GeomNormal.X), static_cast<float>(GeomNormal.Y),
	                      static_cast<float>(GeomNormal.Z));

	const int32 Tri = Mesh.AppendTriangle(A, B, C);
	if (Tri < 0)
	{
		return;
	}

	UE::Geometry::FDynamicMeshNormalOverlay* Normals = Mesh.Attributes()->PrimaryNormals();
	UE::Geometry::FDynamicMeshUVOverlay* UVs = Mesh.Attributes()->PrimaryUV();
	UE::Geometry::FDynamicMeshColorOverlay* Colors = Mesh.Attributes()->PrimaryColors();
	UE::Geometry::FDynamicMeshMaterialAttribute* MatAttr = Mesh.Attributes()->GetMaterialID();

	const int32 NA = Normals->AppendElement(FaceN);
	const int32 NB = Normals->AppendElement(FaceN);
	const int32 NC = Normals->AppendElement(FaceN);
	Normals->SetTriangle(Tri, UE::Geometry::FIndex3i(NA, NB, NC));

	const int32 U0Id = UVs->AppendElement(UA);
	const int32 U1Id = UVs->AppendElement(UB);
	const int32 U2Id = UVs->AppendElement(UC);
	UVs->SetTriangle(Tri, UE::Geometry::FIndex3i(U0Id, U1Id, U2Id));

	const int32 CA = Colors->AppendElement(Color);
	const int32 CB = Colors->AppendElement(Color);
	const int32 CC = Colors->AppendElement(Color);
	Colors->SetTriangle(Tri, UE::Geometry::FIndex3i(CA, CB, CC));

	if (MatAttr)
	{
		MatAttr->SetValue(Tri, MaterialID);
	}
}

void AppendQuadOutward(UE::Geometry::FDynamicMesh3& Mesh, int32 V0, int32 V1, int32 V2, int32 V3,
                       const FVector3d& OutwardHint, const FVector4f& Color, int32 MaterialID, float UScale = 1.0f,
                       float VScale = 1.0f)
{
	AppendTriangleOutward(Mesh, V0, V1, V2, OutwardHint, Color, MaterialID, FVector2f(0.0f, 0.0f),
	                      FVector2f(UScale, 0.0f), FVector2f(UScale, VScale));
	AppendTriangleOutward(Mesh, V0, V2, V3, OutwardHint, Color, MaterialID, FVector2f(0.0f, 0.0f),
	                      FVector2f(UScale, VScale), FVector2f(0.0f, VScale));
}

void AppendOrientedBox(UE::Geometry::FDynamicMesh3& Mesh, const FVector& Center, const FVector& HalfExtent,
                       const FRotator& Rotation, const FVector4f& Color, int32 MaterialID)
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

	auto RotNormal = [&Quat](const FVector& N) -> FVector3d
	{
		const FVector RN = Quat.RotateVector(N).GetSafeNormal();
		return FVector3d(RN.X, RN.Y, RN.Z);
	};

	const float UVX = FMath::Max(1.0f, static_cast<float>(HalfExtent.X) / 100.0f);
	const float UVY = FMath::Max(1.0f, static_cast<float>(HalfExtent.Y) / 100.0f);
	const float UVZ = FMath::Max(1.0f, static_cast<float>(HalfExtent.Z) / 100.0f);

	AppendQuadOutward(Mesh, V[4], V[5], V[6], V[7], RotNormal(FVector::UpVector), Color, MaterialID, UVX, UVY);
	AppendQuadOutward(Mesh, V[3], V[2], V[1], V[0], RotNormal(FVector::DownVector), Color, MaterialID, UVX, UVY);
	AppendQuadOutward(Mesh, V[1], V[2], V[6], V[5], RotNormal(FVector::ForwardVector), Color, MaterialID, UVY, UVZ);
	AppendQuadOutward(Mesh, V[3], V[0], V[4], V[7], RotNormal(FVector::BackwardVector), Color, MaterialID, UVY, UVZ);
	AppendQuadOutward(Mesh, V[2], V[3], V[7], V[6], RotNormal(FVector::RightVector), Color, MaterialID, UVX, UVZ);
	AppendQuadOutward(Mesh, V[0], V[1], V[5], V[4], RotNormal(FVector::LeftVector), Color, MaterialID, UVX, UVZ);
}

/**
 * Extrudes an arbitrary 2D star/polygonal ring into a solid closed prism with guaranteed outward winding.
 */
void AppendExtrudedPolygon(UE::Geometry::FDynamicMesh3& Mesh, const TArray<FVector2D>& RingLocalXY, float BottomZ,
                           float TopZ, const FQuat& StructureQuat, const FVector4f& SideColor, int32 SideMatID,
                           const FVector4f& TopColor, int32 TopMatID)
{
	const int32 N = RingLocalXY.Num();
	if (N < 3 || TopZ <= BottomZ + KINDA_SMALL_NUMBER)
	{
		return;
	}

	TArray<int32> BotV;
	TArray<int32> TopV;
	BotV.SetNumUninitialized(N);
	TopV.SetNumUninitialized(N);

	FVector2D Centroid(0.0, 0.0);
	for (int32 i = 0; i < N; ++i)
	{
		Centroid += RingLocalXY[i];
		const FVector PB = StructureQuat.RotateVector(FVector(RingLocalXY[i].X, RingLocalXY[i].Y, BottomZ));
		const FVector PT = StructureQuat.RotateVector(FVector(RingLocalXY[i].X, RingLocalXY[i].Y, TopZ));
		BotV[i] = Mesh.AppendVertex(FVector3d(PB.X, PB.Y, PB.Z));
		TopV[i] = Mesh.AppendVertex(FVector3d(PT.X, PT.Y, PT.Z));
	}
	Centroid /= static_cast<double>(N);

	const FVector TopCenterPos = StructureQuat.RotateVector(FVector(Centroid.X, Centroid.Y, TopZ));
	const FVector BotCenterPos = StructureQuat.RotateVector(FVector(Centroid.X, Centroid.Y, BottomZ));
	const int32 TopCenterV = Mesh.AppendVertex(FVector3d(TopCenterPos.X, TopCenterPos.Y, TopCenterPos.Z));
	const int32 BotCenterV = Mesh.AppendVertex(FVector3d(BotCenterPos.X, BotCenterPos.Y, BotCenterPos.Z));

	const float HeightUV = FMath::Max(1.0f, (TopZ - BottomZ) / 150.0f);

	for (int32 i = 0; i < N; ++i)
	{
		const int32 Next = (i + 1) % N;
		const FVector2D Edge = RingLocalXY[Next] - RingLocalXY[i];
		// Outward horizontal normal for CCW-ordered 2D polygon: (Edge.Y, -Edge.X)
		FVector2D Out2D(Edge.Y, -Edge.X);
		if (Out2D.Normalize())
		{
			const FVector MidLocal = FVector(0.5 * (RingLocalXY[i].X + RingLocalXY[Next].X),
			                                 0.5 * (RingLocalXY[i].Y + RingLocalXY[Next].Y), 0.0);
			if (FVector2D::DotProduct(Out2D, FVector2D(MidLocal.X - Centroid.X, MidLocal.Y - Centroid.Y)) < 0.0)
			{
				Out2D = -Out2D;
			}
		}
		else
		{
			Out2D = FVector2D(1.0, 0.0);
		}
		const FVector WorldOut = StructureQuat.RotateVector(FVector(Out2D.X, Out2D.Y, 0.0)).GetSafeNormal();
		const float EdgeUV = FMath::Max(1.0f, static_cast<float>(Edge.Size()) / 200.0f);

		AppendQuadOutward(Mesh, BotV[i], BotV[Next], TopV[Next], TopV[i], FVector3d(WorldOut.X, WorldOut.Y, WorldOut.Z),
		                  SideColor, SideMatID, EdgeUV, HeightUV);

		AppendTriangleOutward(Mesh, TopCenterV, TopV[i], TopV[Next], FVector3d(0.0, 0.0, 1.0), TopColor, TopMatID);
		AppendTriangleOutward(Mesh, BotCenterV, BotV[i], BotV[Next], FVector3d(0.0, 0.0, -1.0), SideColor, SideMatID);
	}
}

/**
 * Builds the iconic multi-pointed Star Plinth with:
 *   - Buried brushed-gold foundation skirt extending to SkirtBottomZ (<= MinTerrainZ - 200 cm)
 *   - Overhanging crisp architectural white top trim band & walkable stash deck at PlinthDeckZ
 *   - Recessed deep-plum metallic inlay pad at the center of the hollow chamber
 */
void AppendStarPlinth(UE::Geometry::FDynamicMesh3& Mesh, int32 NumStarPoints, float OuterPointRadiusCm,
                      float InnerValleyRadiusCm, float PlinthDeckZ, float SkirtBottomZ, float BaseAngleOffsetRad,
                      const FQuat& StructureQuat)
{
	const int32 TotalVerts = FMath::Max(6, NumStarPoints * 2);
	TArray<FVector2D> SkirtPoly;
	TArray<FVector2D> TrimPoly;
	TArray<FVector2D> InlayPoly;
	SkirtPoly.Reserve(TotalVerts);
	TrimPoly.Reserve(TotalVerts);
	InlayPoly.Reserve(NumStarPoints);

	for (int32 i = 0; i < TotalVerts; ++i)
	{
		const float Angle = BaseAngleOffsetRad + (static_cast<float>(i) / static_cast<float>(TotalVerts)) * UE_TWO_PI;
		const bool bIsOuterPoint = (i % 2 == 0);
		const float BaseR = bIsOuterPoint ? OuterPointRadiusCm : InnerValleyRadiusCm;
		const float TrimR = BaseR + (bIsOuterPoint ? 18.0f : 12.0f); // Crisp architectural white overhang reveal

		const float C = FMath::Cos(Angle);
		const float S = FMath::Sin(Angle);
		SkirtPoly.Add(FVector2D(C * BaseR, S * BaseR));
		TrimPoly.Add(FVector2D(C * TrimR, S * TrimR));

		if (bIsOuterPoint)
		{
			const float InlayR = InnerValleyRadiusCm * 0.56f;
			InlayPoly.Add(FVector2D(C * InlayR, S * InlayR));
		}
	}

	const float TrimBandThickness = FMath::Clamp(PlinthDeckZ * 0.34f, 16.0f, 28.0f);
	const float TrimBottomZ = PlinthDeckZ - TrimBandThickness;

	// 1. Gold foundation skirt sunk deep below lowest terrain height (zero floating gaps under any slope).
	AppendExtrudedPolygon(Mesh, SkirtPoly, SkirtBottomZ, TrimBottomZ + 2.0f, StructureQuat, Color_CapitolGold,
	                      MatSlot_CapitolGold, Color_CapitolGold, MatSlot_CapitolGold);

	// 2. Crisp white upper trim band & flat walkable stash deck.
	AppendExtrudedPolygon(Mesh, TrimPoly, TrimBottomZ, PlinthDeckZ, StructureQuat, Color_WhiteTrim, MatSlot_WhiteTrim,
	                      Color_WhiteTrim, MatSlot_WhiteTrim);

	// 3. Subtle dark-plum flush central chamber inlay (+2 cm above deck so loot stays within 2 cm flatness).
	AppendExtrudedPolygon(Mesh, InlayPoly, PlinthDeckZ - 4.0f, PlinthDeckZ + 2.0f, StructureQuat, Color_PlumInterior,
	                      MatSlot_PlumInterior, Color_PlumInterior, MatSlot_PlumInterior);
}

/**
 * Builds a tall, sweeping, concave triangular metallic spire/petal rising from one star point:
 *   - Faceted bright silver/white exterior faces with crisp central ridge crest
 *   - Concave dark metallic / deep plum interior walls facing the hollow central chamber
 *   - Crisp white beveled side edges framing the vertical entryways between spires
 *   - Deeply rooted base extending -65 cm into the star plinth
 */
void AppendSweepingConcaveSpire(UE::Geometry::FDynamicMesh3& Mesh, float AngleRad, float OuterBaseR, float InnerBaseR,
                                float TipR, float BaseZ, float TipZ, float BaseHalfWidthCm, float TruncationAlpha,
                                float TangentialLeanCm, const FQuat& StructureQuat)
{
	constexpr int32 NumRings = 7;
	const float MaxT = FMath::Clamp(TruncationAlpha, 0.35f, 1.0f);
	const FVector RadialLocal(FMath::Cos(AngleRad), FMath::Sin(AngleRad), 0.0f);
	const FVector TangentLocal(-FMath::Sin(AngleRad), FMath::Cos(AngleRad), 0.0f);

	// 5 cross-section vertices per ring: [0]=OuterRidge, [1]=OuterRight, [2]=InnerRight, [3]=InnerLeft, [4]=OuterLeft
	int32 RingV[NumRings][5];

	for (int32 r = 0; r < NumRings; ++r)
	{
		const float Alpha = static_cast<float>(r) / static_cast<float>(NumRings - 1);
		const float T = Alpha * MaxT;
		const float OneMinusT = FMath::Clamp(1.0f - T, 0.0f, 1.0f);

		// Concave sweeping exterior flare + vaulted interior curve.
		const float ConcaveOuter = FMath::Pow(OneMinusT, 1.85f);
		const float ConcaveInner = FMath::Pow(OneMinusT, 1.35f);
		const float WidthScale = FMath::Pow(OneMinusT, 1.12f);

		const float ROuterShoulder = FMath::Lerp(TipR + 12.0f, OuterBaseR, ConcaveOuter);
		const float RidgeProtrusion = FMath::Lerp(14.0f, 75.0f, ConcaveOuter);
		const float ROuterRidge = ROuterShoulder + RidgeProtrusion;
		const float RInner = FMath::Lerp(TipR - 22.0f, InnerBaseR, ConcaveInner);

		const float HalfWOuter = FMath::Max(10.0f, BaseHalfWidthCm * WidthScale);
		const float HalfWInner = FMath::Max(8.0f, BaseHalfWidthCm * 0.78f * WidthScale);

		// Ring 0 roots -65 cm down into the star plinth; upper rings sweep smoothly to TipZ.
		const float Z = (r == 0) ? (BaseZ - 65.0f) : FMath::Lerp(BaseZ, TipZ, T);
		const float LeanOffset = TangentialLeanCm * T * T;

		const FVector LocalPts[5] = {
		    RadialLocal * ROuterRidge + TangentLocal * LeanOffset + FVector(0.0f, 0.0f, Z),
		    RadialLocal * ROuterShoulder + TangentLocal * (HalfWOuter + LeanOffset) + FVector(0.0f, 0.0f, Z),
		    RadialLocal * RInner + TangentLocal * (HalfWInner + LeanOffset) + FVector(0.0f, 0.0f, Z),
		    RadialLocal * RInner + TangentLocal * (-HalfWInner + LeanOffset) + FVector(0.0f, 0.0f, Z),
		    RadialLocal * ROuterShoulder + TangentLocal * (-HalfWOuter + LeanOffset) + FVector(0.0f, 0.0f, Z),
		};

		for (int32 k = 0; k < 5; ++k)
		{
			const FVector W = StructureQuat.RotateVector(LocalPts[k]);
			RingV[r][k] = Mesh.AppendVertex(FVector3d(W.X, W.Y, W.Z));
		}
	}

	const FVector WorldRad = StructureQuat.RotateVector(RadialLocal).GetSafeNormal();
	const FVector WorldTan = StructureQuat.RotateVector(TangentLocal).GetSafeNormal();

	const FVector3d OutRightHint = FVector3d(WorldRad.X + 0.45 * WorldTan.X, WorldRad.Y + 0.45 * WorldTan.Y, 0.35);
	const FVector3d OutLeftHint = FVector3d(WorldRad.X - 0.45 * WorldTan.X, WorldRad.Y - 0.45 * WorldTan.Y, 0.35);
	const FVector3d SideRightHint = FVector3d(WorldTan.X, WorldTan.Y, 0.05);
	const FVector3d SideLeftHint = FVector3d(-WorldTan.X, -WorldTan.Y, 0.05);
	const FVector3d InnerChamberHint = FVector3d(-WorldRad.X, -WorldRad.Y, -0.15);

	for (int32 r = 0; r < NumRings - 1; ++r)
	{
		// Faceted bright silver/white exterior left & right planes meeting at crisp central crest.
		AppendQuadOutward(Mesh, RingV[r][0], RingV[r][1], RingV[r + 1][1], RingV[r + 1][0], OutRightHint,
		                  Color_SilverExterior, MatSlot_SilverExterior, 1.5f, 1.5f);
		AppendQuadOutward(Mesh, RingV[r][4], RingV[r][0], RingV[r + 1][0], RingV[r + 1][4], OutLeftHint,
		                  Color_SilverExterior, MatSlot_SilverExterior, 1.5f, 1.5f);

		// Crisp white beveled side edges flanking the vertical entryways.
		AppendQuadOutward(Mesh, RingV[r][1], RingV[r][2], RingV[r + 1][2], RingV[r + 1][1], SideRightHint,
		                  Color_WhiteTrim, MatSlot_WhiteTrim, 0.6f, 1.5f);
		AppendQuadOutward(Mesh, RingV[r][3], RingV[r][4], RingV[r + 1][4], RingV[r + 1][3], SideLeftHint,
		                  Color_WhiteTrim, MatSlot_WhiteTrim, 0.6f, 1.5f);

		// Concave deep plum / dark metallic interior wall facing the hollow stash chamber.
		AppendQuadOutward(Mesh, RingV[r][2], RingV[r][3], RingV[r + 1][3], RingV[r + 1][2], InnerChamberHint,
		                  Color_PlumInterior, MatSlot_PlumInterior, 1.5f, 1.5f);
	}

	// Close top apex / fractured cap cleanly (+Z outward).
	const int32 TopR = NumRings - 1;
	AppendTriangleOutward(Mesh, RingV[TopR][0], RingV[TopR][1], RingV[TopR][2], FVector3d(0.0, 0.0, 1.0),
	                      Color_SilverExterior, MatSlot_SilverExterior);
	AppendTriangleOutward(Mesh, RingV[TopR][0], RingV[TopR][2], RingV[TopR][3], FVector3d(0.0, 0.0, 1.0),
	                      Color_SilverExterior, MatSlot_SilverExterior);
	AppendTriangleOutward(Mesh, RingV[TopR][0], RingV[TopR][3], RingV[TopR][4], FVector3d(0.0, 0.0, 1.0),
	                      Color_SilverExterior, MatSlot_SilverExterior);

	// Close buried bottom cap (-Z outward).
	AppendTriangleOutward(Mesh, RingV[0][0], RingV[0][2], RingV[0][1], FVector3d(0.0, 0.0, -1.0), Color_CapitolGold,
	                      MatSlot_CapitolGold);
	AppendTriangleOutward(Mesh, RingV[0][0], RingV[0][3], RingV[0][2], FVector3d(0.0, 0.0, -1.0), Color_CapitolGold,
	                      MatSlot_CapitolGold);
	AppendTriangleOutward(Mesh, RingV[0][0], RingV[0][4], RingV[0][3], FVector3d(0.0, 0.0, -1.0), Color_CapitolGold,
	                      MatSlot_CapitolGold);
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

	StairRampCollisionComponent = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("StairRampCollisionComponent"));
	StairRampCollisionComponent->SetupAttachment(SceneRoot);
	ConfigureCornucopiaDynamicMeshCollision(StairRampCollisionComponent);
	StairRampCollisionComponent->SetHiddenInGame(true);
	StairRampCollisionComponent->SetVisibility(false, /*bPropagateToChildren=*/false);
	StairRampCollisionComponent->SetCastShadow(false);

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
	StairEntryways.Reset();
	InteriorPedestals.Reset();
	SpireFootprints.Reset();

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
	if (StairRampCollisionComponent)
	{
		StairRampCollisionComponent->SetMesh(UE::Geometry::FDynamicMesh3());
		StairRampCollisionComponent->UpdateCollision(false);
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

bool ACornucopiaGenerator::TraceTerrainGroundZ(float WorldX, float WorldY, float FallbackZ, float& OutGroundZ) const
{
	OutGroundZ = FallbackZ;
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(CornucopiaGroundSnap), /*bTraceComplex=*/true);
	Params.AddIgnoredActor(this);
	FHitResult Hit;
	if (World->LineTraceSingleByChannel(Hit, FVector(WorldX, WorldY, FallbackZ + 3500.0f),
	                                    FVector(WorldX, WorldY, FallbackZ - 3500.0f), ECC_WorldStatic, Params) &&
	    !Hit.bStartPenetrating)
	{
		OutGroundZ = Hit.ImpactPoint.Z;
		return true;
	}
	return false;
}

float ACornucopiaGenerator::SampleMinGroundZOverFootprint(const FVector2D& CenterWorldXY, float HalfExtentX,
                                                          float HalfExtentY, float YawDeg, float FallbackZ) const
{
	float MinZ = FallbackZ;
	float CenterZ = FallbackZ;
	if (TraceTerrainGroundZ(CenterWorldXY.X, CenterWorldXY.Y, FallbackZ, CenterZ))
	{
		MinZ = FMath::Min(MinZ, CenterZ);
	}
	else
	{
		MinZ = FMath::Min(MinZ, SampleTerrainHeightOrZero(CenterWorldXY.X, CenterWorldXY.Y));
	}

	const float Rad = FMath::DegreesToRadians(YawDeg);
	const float CosY = FMath::Cos(Rad);
	const float SinY = FMath::Sin(Rad);

	const FVector2D Offsets[4] = {
	    FVector2D(-HalfExtentX, -HalfExtentY),
	    FVector2D(+HalfExtentX, -HalfExtentY),
	    FVector2D(+HalfExtentX, +HalfExtentY),
	    FVector2D(-HalfExtentX, +HalfExtentY),
	};

	for (const FVector2D& Off : Offsets)
	{
		const float WX = CenterWorldXY.X + Off.X * CosY - Off.Y * SinY;
		const float WY = CenterWorldXY.Y + Off.X * SinY + Off.Y * CosY;
		const float AnalyticZ = SampleTerrainHeightOrZero(WX, WY);
		float TracedZ = AnalyticZ;
		TraceTerrainGroundZ(WX, WY, AnalyticZ, TracedZ);
		MinZ = FMath::Min(MinZ, FMath::Min(TracedZ, AnalyticZ));
	}

	return MinZ;
}

void ACornucopiaGenerator::ApplyProceduralMaterialsToMesh(UDynamicMeshComponent* MeshComp,
                                                          UMaterialInterface* OverrideMaterial)
{
	if (!MeshComp)
	{
		return;
	}

	if (OverrideMaterial)
	{
		for (int32 Slot = 0; Slot < NumProceduralMaterialSlots; ++Slot)
		{
			MeshComp->SetMaterial(Slot, OverrideMaterial);
		}
		return;
	}

	if (ProceduralMaterials.Num() < NumProceduralMaterialSlots)
	{
		ProceduralMaterials.Reset();
		UMaterialInterface* BaseMat =
		    LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

		struct FPaletteSpec
		{
			FLinearColor Color;
			float Roughness;
		};

		const FPaletteSpec Palette[NumProceduralMaterialSlots] = {
		    {FLinearColor(0.86f, 0.88f, 0.91f, 1.0f), 0.24f}, // 0: Faceted Silver/White Metallic Exterior
		    {FLinearColor(0.12f, 0.06f, 0.16f, 1.0f), 0.34f}, // 1: Deep Plum / Dark Gunmetal Interior
		    {FLinearColor(0.76f, 0.56f, 0.16f, 1.0f), 0.28f}, // 2: Brushed Capitol Gold Skirt & Trim
		    {FLinearColor(0.92f, 0.91f, 0.88f, 1.0f), 0.42f}, // 3: Crisp Architectural White Deck & Steps
		    {FLinearColor(0.14f, 0.15f, 0.17f, 1.0f), 0.64f}, // 4: Dark Stone / Slate Bases & Cover
		};

		for (int32 Slot = 0; Slot < NumProceduralMaterialSlots; ++Slot)
		{
			UMaterialInstanceDynamic* MID = BaseMat ? UMaterialInstanceDynamic::Create(BaseMat, this) : nullptr;
			if (MID)
			{
				MID->SetVectorParameterValue(FName(TEXT("Color")), Palette[Slot].Color);
				MID->SetScalarParameterValue(FName(TEXT("Roughness")), Palette[Slot].Roughness);
			}
			ProceduralMaterials.Add(MID);
		}
	}

	for (int32 Slot = 0; Slot < ProceduralMaterials.Num(); ++Slot)
	{
		if (ProceduralMaterials[Slot])
		{
			MeshComp->SetMaterial(Slot, ProceduralMaterials[Slot]);
		}
	}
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
	const float AnalyticCenterZ = SampleTerrainHeightOrZero(CurrentLoc.X, CurrentLoc.Y);
	float CenterGroundZ = AnalyticCenterZ;
	TraceTerrainGroundZ(CurrentLoc.X, CurrentLoc.Y, AnalyticCenterZ, CenterGroundZ);
	SetActorLocationAndRotation(FVector(CurrentLoc.X, CurrentLoc.Y, CenterGroundZ), FRotator::ZeroRotator);

	// Stage 2A: Build procedural Star-Spire shelter + grounded cover modules & pedestals with immediate collision.
	ActiveStructureYawDeg = FMath::RoundToFloat(CornucopiaRng->FRandRange(0.0f, 360.0f) * 10.0f) * 0.1f;
	TArray<FVector2D> PedestalAnchorsWorldXY;
	BuildProceduralArchetypeGeometry(ArchetypeRow, Mode, ActiveStructureYawDeg, *CornucopiaRng, PedestalAnchorsWorldXY);

	// Stage 2B: Roll & ground-snap mode-scaled distance-tiered loot rings.
	PopulateLootRings(ArchetypeRow, Mode, PedestalAnchorsWorldXY, *LootRng);

	// Stage 2C: Compute deterministic SHA-256 LootManifestHash & log to telemetry.
	LootManifestHash = ComputeLootManifestHash();
	bIsGenerated = true;
	PushManifestToTelemetry();

	int32 SpawnedCenter = 0;
	int32 SpawnedMid = 0;
	int32 SpawnedOuter = 0;
	for (const FSpawnedLootRecord& Rec : SpawnedLootRecords)
	{
		if (Rec.LootTier == FName(TEXT("Center")))
		{
			++SpawnedCenter;
		}
		else if (Rec.LootTier == FName(TEXT("Mid")))
		{
			++SpawnedMid;
		}
		else
		{
			++SpawnedOuter;
		}
	}

	const double ElapsedMs = (FPlatformTime::Seconds() - StartSec) * 1000.0;
	UE_LOG(LogCornucopia, Log,
	       TEXT("ACornucopiaGenerator READY | Seed=%d Mode=%s Archetype=%s (%s) Yaw=%.1f | Loot=%d/%d "
	            "(Center=%d Mid=%d Outer=%d Dropped=%d) | PlinthOnly=100%% | MaxGap=%.2f cm | Time=%.2f ms | "
	            "LootManifestHash=%s"),
	       ActiveMatchSeed, Mode == EMatchMode::QuarterQuell48 ? TEXT("QuarterQuell48") : TEXT("Standard24"),
	       *SelectedArchetypeRowName, *ArchetypeRow.DisplayName, ActiveStructureYawDeg, SpawnedLootRecords.Num(),
	       TargetLootSlotCount, SpawnedCenter, SpawnedMid, SpawnedOuter, DroppedLootSlotCount, MaxVerifiedGroundGapCm,
	       ElapsedMs, *LootManifestHash);

	ForceNavMeshConnectivityRebuild();
	OnCornucopiaGenerated.Broadcast(SelectedArchetypeRowName, LootManifestHash, SpawnedLootRecords.Num());
	return true;
}

void ACornucopiaGenerator::ForceNavMeshConnectivityRebuild()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	UPrimitiveComponent* NavComps[5] = {StructureMeshComponent, StairRampCollisionComponent,
	                                    CoverAndPedestalsMeshComponent, CoverISMComponent, PedestalISMComponent};
	FBox Bounds(ForceInit);
	for (UPrimitiveComponent* Comp : NavComps)
	{
		if (Comp && Comp->IsRegistered())
		{
			Comp->SetCanEverAffectNavigation(true);
			Comp->UpdateBounds();
			Bounds += Comp->Bounds.GetBox();
		}
	}
	if (!Bounds.IsValid)
	{
		Bounds = FBox(GetActorLocation() - FVector(3500.0f, 3500.0f, 600.0f),
		              GetActorLocation() + FVector(3500.0f, 3500.0f, 1400.0f));
	}
	Bounds = Bounds.ExpandBy(FVector(1500.0f, 1500.0f, 400.0f));

	if (UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
	{
		for (UPrimitiveComponent* Comp : NavComps)
		{
			if (Comp && Comp->IsRegistered())
			{
				NavSys->UpdateComponentInNavOctree(*Comp);
			}
		}
		NavSys->AddDirtyArea(Bounds, ENavigationDirtyFlag::All, TEXT("CornucopiaGenerated"));
	}
}

FVector ACornucopiaGenerator::ProjectToWalkablePlinthDeck(const FVector& WorldLocation) const
{
	FVector Result = WorldLocation;
	Result.Z = ActivePlinthBounds.PlinthDeckWorldZ;
	const TArray<FVector2D>& Poly = ActivePlinthBounds.WalkablePolyWorldXY;
	if (Poly.Num() < 3 || IsPointInsideWalkablePlinth(FVector2D(WorldLocation.X, WorldLocation.Y)))
	{
		return Result;
	}

	const FVector2D P(WorldLocation.X, WorldLocation.Y);
	FVector2D Best = Poly[0];
	double BestDistSq = TNumericLimits<double>::Max();
	for (int32 i = 0; i < Poly.Num(); ++i)
	{
		const FVector2D A = Poly[i];
		const FVector2D B = Poly[(i + 1) % Poly.Num()];
		const FVector2D AB = B - A;
		const double LenSq = AB.SizeSquared();
		const double T =
		    (LenSq > UE_DOUBLE_SMALL_NUMBER) ? FMath::Clamp(FVector2D::DotProduct(P - A, AB) / LenSq, 0.0, 1.0) : 0.0;
		const FVector2D C = A + AB * T;
		const double D = FVector2D::DistSquared(P, C);
		if (D < BestDistSq)
		{
			BestDistSq = D;
			Best = C;
		}
	}
	Result.X = Best.X;
	Result.Y = Best.Y;
	return Result;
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
	AddItem(TEXT("WPN_ArenaSword"), TEXT("Capitol Arena Sword"), TEXT("Weapon"), TEXT("Hatchet"), TEXT("Center"), 1.20f,
	        34.00f, 34.00f, 3.00f, 15.00f, 2.00f, false, false, 0.00f, 0.00f, 0.00f, 0.00f, 1, 0.70f);
	AddItem(TEXT("WPN_Sickle"), TEXT("Reaping Sickle"), TEXT("Weapon"), TEXT("CombatKnife"), TEXT("Mid"), 0.80f, 24.00f,
	        16.00f, 5.50f, 10.00f, 1.80f, false, false, 0.00f, 0.00f, 0.00f, 0.00f, 1, 0.90f);
	AddItem(TEXT("WPN_BattleAxe"), TEXT("Capitol Battle Axe"), TEXT("Weapon"), TEXT("Hatchet"), TEXT("Center"), 3.20f,
	        46.00f, 62.00f, 2.40f, 24.00f, 2.20f, false, false, 0.00f, 0.00f, 0.00f, 0.00f, 1, 0.45f);
	AddItem(TEXT("WPN_SpikedMace"), TEXT("Spiked War Mace"), TEXT("Weapon"), TEXT("Hatchet"), TEXT("Center"), 3.00f,
	        40.00f, 80.00f, 0.60f, 26.00f, 2.00f, false, false, 0.00f, 0.00f, 0.00f, 0.00f, 1, 0.45f);
	AddItem(TEXT("WPN_Trident"), TEXT("Trident"), TEXT("Weapon"), TEXT("Spear"), TEXT("Center"), 2.40f, 38.00f, 40.00f,
	        4.20f, 19.00f, 2.90f, true, true, 0.00f, 0.00f, 0.00f, 0.00f, 1, 0.50f);
	AddItem(TEXT("WPN_Slingshot"), TEXT("Hardwood Slingshot"), TEXT("Weapon"), TEXT("ImprovisedSling"), TEXT("Mid"),
	        0.35f, 20.00f, 30.00f, 0.00f, 8.00f, 48.00f, false, false, 0.00f, 0.00f, 0.00f, 0.00f, 1, 1.10f);
	AddItem(TEXT("WPN_Blowgun"), TEXT("Bamboo Blowgun"), TEXT("Weapon"), TEXT("Blowgun"), TEXT("Outer"), 0.40f, 88.00f,
	        10.00f, 0.00f, 5.00f, 30.00f, false, false, 0.00f, 0.00f, 0.00f, 0.00f, 1, 0.80f);
	AddItem(TEXT("AMMO_PoisonDart"), TEXT("Bamboo Poison Dart"), TEXT("Ammo"), TEXT("Blowgun"), TEXT("Mid"), 0.02f,
	        0.00f, 0.00f, 0.00f, 0.00f, 0.00f, false, false, 0.00f, 0.00f, 0.00f, 65.00f, 10, 1.00f);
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
	InitializeMeshWithMaterialAttributes(StructureMesh);

	UE::Geometry::FDynamicMesh3 CoverMesh;
	InitializeMeshWithMaterialAttributes(CoverMesh);

	UE::Geometry::FDynamicMesh3 StairRampMesh;
	InitializeMeshWithMaterialAttributes(StairRampMesh);
	StairEntryways.Reset();
	InteriorPedestals.Reset();
	SpireFootprints.Reset();

	// Scale Star Plinth cleanly for QuarterQuell48 (76 items) vs Standard24 (42 items) so all 3 loot tiers
	// fit comfortably inside the Cornucopia pavilion with zero outer-terrain spillover.
	const float ModePlinthScale = (Mode == EMatchMode::QuarterQuell48) ? 1.26f : 1.06f;
	const float FootprintRadiusCm =
	    FMath::Clamp(ArchetypeRow.StructureFootprintM * 50.0f, 950.0f, 1650.0f) * ModePlinthScale;
	const float StructureYawRad = FMath::DegreesToRadians(StructureYawDeg);
	const FQuat StructureQuat(FVector::UpVector, StructureYawRad);
	const FVector ActorOrigin = GetActorLocation();

	ActivePlinthBounds = FWalkablePlinthBounds();

	auto LocalToWorldXY = [&](const FVector& LocalPos) -> FVector2D
	{
		const FVector WorldPos = ActorOrigin + StructureQuat.RotateVector(LocalPos);
		return FVector2D(WorldPos.X, WorldPos.Y);
	};

	auto RecordStarPlinthBounds =
	    [&](int32 NumStarPoints, float OuterPointR, float InnerValleyR, float PlinthDeckZ, float BaseAngleOffsetRad)
	{
		ActivePlinthBounds.WalkablePolyWorldXY.Reset();
		const int32 TotalVerts = FMath::Max(6, NumStarPoints * 2);
		ActivePlinthBounds.WalkablePolyWorldXY.Reserve(TotalVerts);

		for (int32 i = 0; i < TotalVerts; ++i)
		{
			const float Angle =
			    BaseAngleOffsetRad + (static_cast<float>(i) / static_cast<float>(TotalVerts)) * UE_TWO_PI;
			const bool bIsOuterPoint = (i % 2 == 0);
			// White trim band overhangs by +18/+12 cm; inset by PlinthEdgeSafetyInsetCm for safe walkable loot bounds.
			const float SafeR = FMath::Max(120.0f, (bIsOuterPoint ? (OuterPointR + 18.0f) : (InnerValleyR + 12.0f)) -
			                                           PlinthEdgeSafetyInsetCm);
			ActivePlinthBounds.WalkablePolyWorldXY.Add(
			    LocalToWorldXY(FVector(FMath::Cos(Angle) * SafeR, FMath::Sin(Angle) * SafeR, 0.0f)));
		}

		ActivePlinthBounds.ValleyRadiusCm = FMath::Max(200.0f, InnerValleyR - PlinthEdgeSafetyInsetCm);
		ActivePlinthBounds.OuterPointRadiusCm = FMath::Max(300.0f, OuterPointR - PlinthEdgeSafetyInsetCm);
		ActivePlinthBounds.PlinthDeckWorldZ = ActorOrigin.Z + PlinthDeckZ;
		// Strictly confine deck loot to PlinthDeckWorldZ +/- DeckSurfaceZToleranceCm (12 cm);
		// interior supply pedestals extend MaxAllowedLootWorldZ only over their recorded top footprints.
		ActivePlinthBounds.MinAllowedLootWorldZ = ActivePlinthBounds.PlinthDeckWorldZ - DeckSurfaceZToleranceCm;
		ActivePlinthBounds.MaxAllowedLootWorldZ = ActivePlinthBounds.PlinthDeckWorldZ + DeckSurfaceZToleranceCm;
	};

	float ActivePlinthDeckLocalZ = 72.0f;

	auto RecordLocalBoxFootprintIfBlockingHeadroom =
	    [&](const FVector& LocalCenter, const FVector& HalfExtent, const FRotator& LocalRot)
	{
		const float BoxMinZ = static_cast<float>(LocalCenter.Z - HalfExtent.Z);
		const float BoxMaxZ = static_cast<float>(LocalCenter.Z + HalfExtent.Z);
		if (BoxMaxZ < ActivePlinthDeckLocalZ - 20.0f || BoxMinZ > ActivePlinthDeckLocalZ + 190.0f)
		{
			return;
		}
		const FQuat WorldBoxQuat = StructureQuat * LocalRot.Quaternion();
		const FVector WorldCenter = ActorOrigin + StructureQuat.RotateVector(LocalCenter);
		const FVector AxisX = WorldBoxQuat.GetAxisX().GetSafeNormal2D();
		const FVector AxisY(-AxisX.Y, AxisX.X, 0.0f);

		FSpireFootprintInfo Footprint;
		Footprint.OriginWorldXY = FVector2D(WorldCenter.X, WorldCenter.Y);
		Footprint.RadialDir2D = AxisX.IsNearlyZero() ? FVector2D(1.0f, 0.0f) : FVector2D(AxisX.X, AxisX.Y);
		Footprint.TangentDir2D = AxisX.IsNearlyZero() ? FVector2D(0.0f, 1.0f) : FVector2D(AxisY.X, AxisY.Y);
		Footprint.MinRadialCm = -static_cast<float>(HalfExtent.X);
		Footprint.MaxRadialCm = +static_cast<float>(HalfExtent.X);
		Footprint.MinTangentCm = -static_cast<float>(HalfExtent.Y);
		Footprint.MaxTangentCm = +static_cast<float>(HalfExtent.Y);
		SpireFootprints.Add(Footprint);
	};

	auto AddLocalStructureBox = [&](const FVector& LocalCenter, const FVector& HalfExtent, const FRotator& LocalRot,
	                                const FVector4f& Color, int32 MatID)
	{
		const FVector RotatedCenter = StructureQuat.RotateVector(LocalCenter);
		const FRotator WorldRelRot = (StructureQuat * LocalRot.Quaternion()).Rotator();
		AppendOrientedBox(StructureMesh, RotatedCenter, HalfExtent, WorldRelRot, Color, MatID);
		RecordLocalBoxFootprintIfBlockingHeadroom(LocalCenter, HalfExtent, LocalRot);
	};

	auto AddSweepingSpireWithFootprint = [&](float AngleRad, float OuterBaseR, float InnerBaseR, float TipR,
	                                         float BaseZ, float TipZ, float BaseHalfWidthCm, float TruncationAlpha,
	                                         float TangentialLeanCm)
	{
		AppendSweepingConcaveSpire(StructureMesh, AngleRad, OuterBaseR, InnerBaseR, TipR, BaseZ, TipZ, BaseHalfWidthCm,
		                           TruncationAlpha, TangentialLeanCm, StructureQuat);

		// Compute the exact radial & tangential horizontal footprint occupied by this sweeping spire from
		// plinth deck level up through player headroom (BaseZ + 190 cm) using the identical ring profile math.
		constexpr int32 NumRings = 7;
		const float MaxT = FMath::Clamp(TruncationAlpha, 0.35f, 1.0f);
		const float HeadroomMaxZ = BaseZ + 190.0f;

		struct FSpireRingSample
		{
			float Z;
			float RInner;
			float ROuterRidge;
			float MinTan;
			float MaxTan;
		};
		FSpireRingSample Samples[NumRings];
		for (int32 r = 0; r < NumRings; ++r)
		{
			const float Alpha = static_cast<float>(r) / static_cast<float>(NumRings - 1);
			const float T = Alpha * MaxT;
			const float OneMinusT = FMath::Clamp(1.0f - T, 0.0f, 1.0f);
			const float ConcaveOuter = FMath::Pow(OneMinusT, 1.85f);
			const float ConcaveInner = FMath::Pow(OneMinusT, 1.35f);
			const float WidthScale = FMath::Pow(OneMinusT, 1.12f);

			const float ROuterShoulder = FMath::Lerp(TipR + 12.0f, OuterBaseR, ConcaveOuter);
			const float RidgeProtrusion = FMath::Lerp(14.0f, 75.0f, ConcaveOuter);
			const float ROuterRidge = ROuterShoulder + RidgeProtrusion;
			const float RInner = FMath::Lerp(TipR - 22.0f, InnerBaseR, ConcaveInner);
			const float HalfWOuter = FMath::Max(10.0f, BaseHalfWidthCm * WidthScale);
			const float Z = (r == 0) ? (BaseZ - 65.0f) : FMath::Lerp(BaseZ, TipZ, T);
			const float LeanOffset = TangentialLeanCm * T * T;

			Samples[r] = {Z, RInner, ROuterRidge, -HalfWOuter + LeanOffset, +HalfWOuter + LeanOffset};
		}

		float MinR = TNumericLimits<float>::Max();
		float MaxR = -TNumericLimits<float>::Max();
		float MinTan = TNumericLimits<float>::Max();
		float MaxTan = -TNumericLimits<float>::Max();

		auto AccumulateSample = [&](float RIn, float ROut, float TanMin, float TanMax)
		{
			MinR = FMath::Min(MinR, RIn);
			MaxR = FMath::Max(MaxR, ROut);
			MinTan = FMath::Min(MinTan, TanMin);
			MaxTan = FMath::Max(MaxTan, TanMax);
		};

		for (int32 r = 0; r < NumRings; ++r)
		{
			if (Samples[r].Z <= HeadroomMaxZ)
			{
				AccumulateSample(Samples[r].RInner, Samples[r].ROuterRidge, Samples[r].MinTan, Samples[r].MaxTan);
			}
			if (r + 1 < NumRings && Samples[r].Z < HeadroomMaxZ && Samples[r + 1].Z > HeadroomMaxZ)
			{
				const float Frac =
				    FMath::Clamp((HeadroomMaxZ - Samples[r].Z) / (Samples[r + 1].Z - Samples[r].Z), 0.0f, 1.0f);
				AccumulateSample(FMath::Lerp(Samples[r].RInner, Samples[r + 1].RInner, Frac),
				                 FMath::Lerp(Samples[r].ROuterRidge, Samples[r + 1].ROuterRidge, Frac),
				                 FMath::Lerp(Samples[r].MinTan, Samples[r + 1].MinTan, Frac),
				                 FMath::Lerp(Samples[r].MaxTan, Samples[r + 1].MaxTan, Frac));
			}
		}

		const FVector LocalRad(FMath::Cos(AngleRad), FMath::Sin(AngleRad), 0.0f);
		const FVector LocalTan(-FMath::Sin(AngleRad), FMath::Cos(AngleRad), 0.0f);
		const FVector WorldRad = StructureQuat.RotateVector(LocalRad).GetSafeNormal2D();
		const FVector WorldTan = StructureQuat.RotateVector(LocalTan).GetSafeNormal2D();

		FSpireFootprintInfo Footprint;
		Footprint.OriginWorldXY = FVector2D(ActorOrigin.X, ActorOrigin.Y);
		Footprint.RadialDir2D = FVector2D(WorldRad.X, WorldRad.Y);
		Footprint.TangentDir2D = FVector2D(WorldTan.X, WorldTan.Y);
		Footprint.MinRadialCm = MinR;
		Footprint.MaxRadialCm = MaxR;
		Footprint.MinTangentCm = MinTan;
		Footprint.MaxTangentCm = MaxTan;
		SpireFootprints.Add(Footprint);
	};

	// Sample lowest clearing terrain Z across the entire central Star Plinth footprint so the buried
	// foundation skirt extends >= -220 cm beneath the lowest terrain point (eliminating all hover gaps).
	float MinPlinthFootprintWorldZ = ActorOrigin.Z;
	for (int32 Ring = 1; Ring <= 3; ++Ring)
	{
		const float SampleR = FootprintRadiusCm * (0.45f * static_cast<float>(Ring));
		constexpr int32 AngularSamples = 16;
		for (int32 a = 0; a < AngularSamples; ++a)
		{
			const float Ang = (static_cast<float>(a) / static_cast<float>(AngularSamples)) * UE_TWO_PI;
			const float WX = ActorOrigin.X + FMath::Cos(Ang) * SampleR;
			const float WY = ActorOrigin.Y + FMath::Sin(Ang) * SampleR;
			const float AnalyticZ = SampleTerrainHeightOrZero(WX, WY);
			float TracedZ = AnalyticZ;
			TraceTerrainGroundZ(WX, WY, AnalyticZ, TracedZ);
			MinPlinthFootprintWorldZ = FMath::Min(MinPlinthFootprintWorldZ, FMath::Min(TracedZ, AnalyticZ));
		}
	}
	const float PlinthSkirtBottomLocalZ = (MinPlinthFootprintWorldZ - ActorOrigin.Z) - 240.0f;

	// Helper to place a recessed stepped entry staircase in a star valley, individually ground-traced and skirted,
	// paired with a flush invisible walkable collision ramp (<= 32 deg) and zero snagging side-lip edges.
	auto AddGroundedValleyStaircase = [&](float ValleyAngleRad, float StartRadiusCm, float PlinthDeckZ, float WidthCm)
	{
		constexpr int32 NumSteps = 4;
		constexpr float StepRunCm = 52.0f;
		// Divide across (NumSteps + 1) risers so the lowest step sits +StepRiseCm above Z=0 (zero terrain Z-fighting).
		const float StepRiseCm = PlinthDeckZ / static_cast<float>(NumSteps + 1);
		const float ValleyDeg = FMath::RadiansToDegrees(ValleyAngleRad);
		const FVector RadDir(FMath::Cos(ValleyAngleRad), FMath::Sin(ValleyAngleRad), 0.0f);
		const FVector TanDir(-FMath::Sin(ValleyAngleRad), FMath::Cos(ValleyAngleRad), 0.0f);

		const FVector2D StairCenterW = LocalToWorldXY(RadDir * (StartRadiusCm + StepRunCm * 2.0f));
		const float StairMinWorldZ = SampleMinGroundZOverFootprint(StairCenterW, StepRunCm * 2.4f, WidthCm * 0.55f,
		                                                           StructureYawDeg + ValleyDeg, ActorOrigin.Z);
		const float StairSkirtBottomZ = (StairMinWorldZ - ActorOrigin.Z) - 120.0f;

		for (int32 s = 0; s < NumSteps; ++s)
		{
			const float StepTopZ = PlinthDeckZ - StepRiseCm * static_cast<float>(s + 1);
			const float StepR = StartRadiusCm + StepRunCm * (static_cast<float>(s) + 0.5f);
			const float FullHeight = FMath::Max(24.0f, StepTopZ - StairSkirtBottomZ);
			const float CenterZ = StairSkirtBottomZ + FullHeight * 0.5f;

			AddLocalStructureBox(RadDir * StepR + FVector(0.0f, 0.0f, CenterZ),
			                     FVector(StepRunCm * 0.56f, WidthCm * 0.5f, FullHeight * 0.5f),
			                     FRotator(0.0f, ValleyDeg, 0.0f), Color_WhiteTrim, MatSlot_WhiteTrim);
		}

		// Flush brushed-gold cheek trims kept below the plinth deck (no protruding +8 cm side-lip snagging edges).
		const float CheekLen = StepRunCm * static_cast<float>(NumSteps) * 0.50f;
		const float CheekTopZ = FMath::Max(StairSkirtBottomZ + 24.0f, PlinthDeckZ - 6.0f);
		const float CheekH = FMath::Max(24.0f, CheekTopZ - StairSkirtBottomZ);
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			const FVector CheekCenter = RadDir * (StartRadiusCm + CheekLen) +
			                            TanDir * (static_cast<float>(Side) * (WidthCm * 0.5f + 26.0f)) +
			                            FVector(0.0f, 0.0f, StairSkirtBottomZ + CheekH * 0.5f);
			AddLocalStructureBox(CheekCenter, FVector(CheekLen, 18.0f, CheekH * 0.5f), FRotator(0.0f, ValleyDeg, 0.0f),
			                     Color_CapitolGold, MatSlot_CapitolGold);
		}

		// Smooth invisible collision ramp slope (<= 26 deg <= 28 deg) bridging traced outer clearing ground flush onto
		// PlinthDeckZ BEFORE the +12 cm white trim overhang (RampTopR = StartRadiusCm + 24 cm) so Recast NavMesh &
		// UCharacterMovementComponent never hit a vertical lip at the top of the stairs across all 5 archetypes.
		const float OuterGuessR = StartRadiusCm + 360.0f;
		const FVector2D OuterGuessXY = LocalToWorldXY(RadDir * OuterGuessR);
		float OuterGroundWorldZ = SampleTerrainHeightOrZero(OuterGuessXY.X, OuterGuessXY.Y);
		TraceTerrainGroundZ(OuterGuessXY.X, OuterGuessXY.Y, OuterGroundWorldZ, OuterGroundWorldZ);
		const float BottomLocalZ = FMath::Min(StairMinWorldZ, OuterGroundWorldZ) - ActorOrigin.Z - 1.5f;
		const float RampRiseCm = FMath::Max(24.0f, (PlinthDeckZ + 1.0f) - BottomLocalZ);
		const float MinRunFor26Deg = RampRiseCm / FMath::Tan(FMath::DegreesToRadians(26.0f));
		const float RampTopR = StartRadiusCm + 24.0f;
		const float RampBottomR =
		    RampTopR + FMath::Max(StepRunCm * static_cast<float>(NumSteps) + 34.0f, MinRunFor26Deg);
		const float RampHalfW = WidthCm * 0.5f + 10.0f;
		const float RampFloorZ = StairSkirtBottomZ;

		const FVector LocalRampPts[6] = {
		    RadDir * RampTopR - TanDir * RampHalfW + FVector(0.0f, 0.0f, PlinthDeckZ + 1.0f), // 0: Top-Left
		    RadDir * RampTopR + TanDir * RampHalfW + FVector(0.0f, 0.0f, PlinthDeckZ + 1.0f), // 1: Top-Right
		    RadDir * RampBottomR + TanDir * RampHalfW + FVector(0.0f, 0.0f, BottomLocalZ),    // 2: Bot-Right
		    RadDir * RampBottomR - TanDir * RampHalfW + FVector(0.0f, 0.0f, BottomLocalZ),    // 3: Bot-Left
		    RadDir * RampTopR - TanDir * RampHalfW + FVector(0.0f, 0.0f, RampFloorZ),         // 4: BaseTop-Left
		    RadDir * RampTopR + TanDir * RampHalfW + FVector(0.0f, 0.0f, RampFloorZ),         // 5: BaseTop-Right
		};
		int32 RV[6];
		for (int32 k = 0; k < 6; ++k)
		{
			const FVector W = StructureQuat.RotateVector(LocalRampPts[k]);
			RV[k] = StairRampMesh.AppendVertex(FVector3d(W.X, W.Y, W.Z));
		}
		const FVector WorldRad = StructureQuat.RotateVector(RadDir).GetSafeNormal();
		const FVector WorldTan = StructureQuat.RotateVector(TanDir).GetSafeNormal();
		const FVector3d SlopeUpHint(WorldRad.X * 0.35, WorldRad.Y * 0.35, 1.0);
		// Walkable top sloped surface
		AppendQuadOutward(StairRampMesh, RV[0], RV[1], RV[2], RV[3], SlopeUpHint, Color_WhiteTrim, MatSlot_WhiteTrim);
		// Side & back faces to form a solid collision wedge
		AppendTriangleOutward(StairRampMesh, RV[0], RV[3], RV[4], FVector3d(-WorldTan.X, -WorldTan.Y, 0.0),
		                      Color_WhiteTrim, MatSlot_WhiteTrim);
		AppendTriangleOutward(StairRampMesh, RV[1], RV[5], RV[2], FVector3d(WorldTan.X, WorldTan.Y, 0.0),
		                      Color_WhiteTrim, MatSlot_WhiteTrim);
		AppendQuadOutward(StairRampMesh, RV[0], RV[4], RV[5], RV[1], FVector3d(-WorldRad.X, -WorldRad.Y, 0.0),
		                  Color_WhiteTrim, MatSlot_WhiteTrim);
		AppendQuadOutward(StairRampMesh, RV[4], RV[3], RV[2], RV[5], FVector3d(0.0, 0.0, -1.0), Color_WhiteTrim,
		                  MatSlot_WhiteTrim);

		// Record world-space stair entryway anchors: BottomEntry (clearing) & TopLanding (flush on plinth deck).
		FStairEntrywayInfo EntryInfo;
		const FVector OuterLocal = RadDir * (RampBottomR + 90.0f);
		const FVector TopLocal = RadDir * FMath::Max(80.0f, StartRadiusCm - 90.0f);
		const FVector2D OuterXY = LocalToWorldXY(OuterLocal);
		const FVector2D TopXY = LocalToWorldXY(TopLocal);
		float OuterGroundZ = SampleTerrainHeightOrZero(OuterXY.X, OuterXY.Y);
		TraceTerrainGroundZ(OuterXY.X, OuterXY.Y, OuterGroundZ, OuterGroundZ);
		EntryInfo.BottomEntryLocation = FVector(OuterXY.X, OuterXY.Y, OuterGroundZ);
		EntryInfo.TopLandingLocation = FVector(TopXY.X, TopXY.Y, ActorOrigin.Z + PlinthDeckZ);
		EntryInfo.InwardDir2D = (-WorldRad).GetSafeNormal2D();
		EntryInfo.StairWidthCm = WidthCm;
		StairEntryways.Add(EntryInfo);
	};

	// Build 1 of 5 distinct Star-Spire Pavilion archetypes in UDynamicMeshComponent.
	// Spires anchor cleanly near the star points so the hollow plum sanctuary, Mid chamber/alcoves,
	// and Outer star-plinth perimeter deck provide generous flat walkable loot area inside the Cornucopia.
	int32 ActiveStarPoints = 5;
	float ActiveStarAngleOffsetRad = 0.0f;

	switch (ArchetypeRow.Archetype)
	{
	case ECornucopiaArchetype::ClassicHorn:
	{
		// Iconic 5-spire sweeping Capitol Star Pavilion: asymmetric rising primary spire crest on -X,
		// open grand entry plaza on +X, raised 5-pointed gold-skirted star plinth with white top trim.
		constexpr int32 NumPoints = 5;
		const float PlinthDeckZ = 74.0f;
		const float OuterR = FootprintRadiusCm * 1.10f;
		const float ValleyR = FootprintRadiusCm * 0.78f;
		const float BaseOffset = PI; // Point 0 faces -X (tall horn crest), opening faces +X

		ActivePlinthDeckLocalZ = PlinthDeckZ;
		ActiveStarPoints = NumPoints;
		ActiveStarAngleOffsetRad = BaseOffset;

		AppendStarPlinth(StructureMesh, NumPoints, OuterR, ValleyR, PlinthDeckZ, PlinthSkirtBottomLocalZ, BaseOffset,
		                 StructureQuat);
		RecordStarPlinthBounds(NumPoints, OuterR, ValleyR, PlinthDeckZ, BaseOffset);

		for (int32 i = 0; i < NumPoints; ++i)
		{
			const float SpireAngle = BaseOffset + (static_cast<float>(i) / static_cast<float>(NumPoints)) * UE_TWO_PI;
			const float CrestFactor = (i == 0) ? 1.24f : ((i == 1 || i == 4) ? 1.06f : 0.92f);
			const float TipZ = PlinthDeckZ + 1080.0f * CrestFactor;
			const float TipR = (i == 0) ? 210.0f : 290.0f;
			const float LeanCm = (i == 2) ? 95.0f : ((i == 3) ? -95.0f : 0.0f);

			AddSweepingSpireWithFootprint(SpireAngle, OuterR * 0.90f, ValleyR * 0.80f, TipR, PlinthDeckZ, TipZ,
			                              190.0f * ModePlinthScale, 1.0f, LeanCm);

			const float ValleyAngle = SpireAngle + (UE_TWO_PI / static_cast<float>(NumPoints * 2));
			const float StairWidth = (i == 2) ? 430.0f : 300.0f;
			AddGroundedValleyStaircase(ValleyAngle, ValleyR - 8.0f, PlinthDeckZ, StairWidth);
		}
		break;
	}

	case ECornucopiaArchetype::RuinedAmphitheater:
	{
		// 6-spire breached Star Pavilion: 3 intact towering metallic spires + 3 sheared/ruined spires of
		// varying heights, encircled by a grounded semicircular white-and-gold stepped amphitheater terrace.
		constexpr int32 NumPoints = 6;
		const float PlinthDeckZ = 72.0f;
		const float OuterR = FootprintRadiusCm * 1.04f;
		const float ValleyR = FootprintRadiusCm * 0.74f;

		ActivePlinthDeckLocalZ = PlinthDeckZ;
		ActiveStarPoints = NumPoints;
		ActiveStarAngleOffsetRad = 0.0f;

		AppendStarPlinth(StructureMesh, NumPoints, OuterR, ValleyR, PlinthDeckZ, PlinthSkirtBottomLocalZ, 0.0f,
		                 StructureQuat);
		RecordStarPlinthBounds(NumPoints, OuterR, ValleyR, PlinthDeckZ, 0.0f);

		for (int32 i = 0; i < NumPoints; ++i)
		{
			const float SpireAngle = (static_cast<float>(i) / static_cast<float>(NumPoints)) * UE_TWO_PI;
			const bool bIsRuined = (i % 2 == 1);
			const float Truncation = bIsRuined ? CornucopiaRng.FRandRange(0.46f, 0.68f) : 1.0f;
			const float TipZ = PlinthDeckZ + 1140.0f;

			AddSweepingSpireWithFootprint(SpireAngle, OuterR * 0.90f, ValleyR * 0.82f, 300.0f, PlinthDeckZ, TipZ,
			                              185.0f * ModePlinthScale, Truncation, 0.0f);

			const float ValleyAngle = SpireAngle + (UE_TWO_PI / static_cast<float>(NumPoints * 2));
			AddGroundedValleyStaircase(ValleyAngle, ValleyR - 8.0f, PlinthDeckZ, 280.0f);
		}

		// Grounded outer semicircular amphitheater terrace walls outside the star plinth.
		constexpr int32 ArcSegs = 8;
		const float TerraceR = OuterR + 320.0f;
		for (int32 s = 0; s < ArcSegs; ++s)
		{
			if (s == 2 || s == 5)
			{
				continue;
			}
			const float Deg = FMath::Lerp(-105.0f, 105.0f, (static_cast<float>(s) + 0.5f) / ArcSegs);
			const float Rad = FMath::DegreesToRadians(Deg);
			const FVector2D SegWorldXY =
			    LocalToWorldXY(FVector(FMath::Cos(Rad) * TerraceR, FMath::Sin(Rad) * TerraceR, 0.0f));
			const float SegMinZ =
			    SampleMinGroundZOverFootprint(SegWorldXY, 95.0f, 230.0f, StructureYawDeg + Deg, ActorOrigin.Z);
			const float SegSkirtBotZ = (SegMinZ - ActorOrigin.Z) - 120.0f;
			const float SegTopZ = 165.0f + ((s % 2 == 0) ? 55.0f : 0.0f);
			const float FullH = FMath::Max(60.0f, SegTopZ - SegSkirtBotZ);

			AddLocalStructureBox(
			    FVector(FMath::Cos(Rad) * TerraceR, FMath::Sin(Rad) * TerraceR, SegSkirtBotZ + FullH * 0.5f),
			    FVector(82.0f, 215.0f, FullH * 0.5f), FRotator(0.0f, Deg, 0.0f), Color_CapitolGold,
			    MatSlot_CapitolGold);
			AddLocalStructureBox(FVector(FMath::Cos(Rad) * TerraceR, FMath::Sin(Rad) * TerraceR, SegTopZ + 14.0f),
			                     FVector(92.0f, 224.0f, 16.0f), FRotator(0.0f, Deg, 0.0f), Color_WhiteTrim,
			                     MatSlot_WhiteTrim);
		}
		break;
	}

	case ECornucopiaArchetype::SunkenVault:
	{
		// Low-profile fortified 6-spire Star Vault: low recessed stash deck (+34 cm) framed by wide heavily-canted
		// armored metallic spires arching inward over an open central skylight oculus + 6 valley stair entries.
		constexpr int32 NumPoints = 6;
		const float PlinthDeckZ = 34.0f;
		const float OuterR = FootprintRadiusCm * 1.10f;
		const float ValleyR = FootprintRadiusCm * 0.80f;
		const float BaseOffset = PI / 6.0f;

		ActivePlinthDeckLocalZ = PlinthDeckZ;
		ActiveStarPoints = NumPoints;
		ActiveStarAngleOffsetRad = BaseOffset;

		AppendStarPlinth(StructureMesh, NumPoints, OuterR, ValleyR, PlinthDeckZ, PlinthSkirtBottomLocalZ, BaseOffset,
		                 StructureQuat);
		RecordStarPlinthBounds(NumPoints, OuterR, ValleyR, PlinthDeckZ, BaseOffset);

		for (int32 i = 0; i < NumPoints; ++i)
		{
			const float SpireAngle = BaseOffset + (static_cast<float>(i) / static_cast<float>(NumPoints)) * UE_TWO_PI;
			AddSweepingSpireWithFootprint(SpireAngle, OuterR * 0.92f, ValleyR * 0.82f, 240.0f, PlinthDeckZ,
			                              PlinthDeckZ + 780.0f, 225.0f * ModePlinthScale, 0.92f, 0.0f);

			const float ValleyAngle = SpireAngle + (UE_TWO_PI / static_cast<float>(NumPoints * 2));
			AddGroundedValleyStaircase(ValleyAngle, ValleyR - 8.0f, PlinthDeckZ, 280.0f);
		}

		// Grounded corner blast-rib buttresses anchoring the outer star points outside the plinth.
		for (int32 i = 0; i < NumPoints; ++i)
		{
			const float Ang = BaseOffset + (static_cast<float>(i) / static_cast<float>(NumPoints)) * UE_TWO_PI;
			const float Deg = FMath::RadiansToDegrees(Ang);
			const float ButtR = OuterR + 150.0f;
			const FVector2D ButtW = LocalToWorldXY(FVector(FMath::Cos(Ang) * ButtR, FMath::Sin(Ang) * ButtR, 0.0f));
			const float ButtMinZ =
			    SampleMinGroundZOverFootprint(ButtW, 80.0f, 95.0f, StructureYawDeg + Deg, ActorOrigin.Z);
			const float ButtBotZ = (ButtMinZ - ActorOrigin.Z) - 120.0f;
			const float ButtTopZ = 140.0f;
			const float FullH = FMath::Max(50.0f, ButtTopZ - ButtBotZ);

			AddLocalStructureBox(FVector(FMath::Cos(Ang) * ButtR, FMath::Sin(Ang) * ButtR, ButtBotZ + FullH * 0.5f),
			                     FVector(78.0f, 88.0f, FullH * 0.5f), FRotator(0.0f, Deg, 0.0f), Color_DarkStone,
			                     MatSlot_DarkStone);
		}
		break;
	}

	case ECornucopiaArchetype::MonolithicRing:
	{
		// Expansive 6-point grand obelisk Star Ring: wide elevated star plinth with 6 towering upright-to-canted
		// silver-and-plum monolith spires + alternating high silver-white lintel headers spanning between pairs.
		constexpr int32 NumPoints = 6;
		const float PlinthDeckZ = 82.0f;
		const float OuterR = FootprintRadiusCm * 1.08f;
		const float ValleyR = FootprintRadiusCm * 0.78f;

		ActivePlinthDeckLocalZ = PlinthDeckZ;
		ActiveStarPoints = NumPoints;
		ActiveStarAngleOffsetRad = 0.0f;

		AppendStarPlinth(StructureMesh, NumPoints, OuterR, ValleyR, PlinthDeckZ, PlinthSkirtBottomLocalZ, 0.0f,
		                 StructureQuat);
		RecordStarPlinthBounds(NumPoints, OuterR, ValleyR, PlinthDeckZ, 0.0f);

		TArray<FVector> LintelAnchors;
		LintelAnchors.Reserve(NumPoints);

		for (int32 i = 0; i < NumPoints; ++i)
		{
			const float SpireAngle = (static_cast<float>(i) / static_cast<float>(NumPoints)) * UE_TWO_PI;
			const float TipZ = PlinthDeckZ + CornucopiaRng.FRandRange(1180.0f, 1380.0f);
			const float TipR = OuterR * 0.44f;

			AddSweepingSpireWithFootprint(SpireAngle, OuterR * 0.92f, ValleyR * 0.84f, TipR, PlinthDeckZ, TipZ,
			                              175.0f * ModePlinthScale, 1.0f, 0.0f);

			LintelAnchors.Add(FVector(FMath::Cos(SpireAngle) * (OuterR * 0.66f),
			                          FMath::Sin(SpireAngle) * (OuterR * 0.66f), PlinthDeckZ + 660.0f));

			const float ValleyAngle = SpireAngle + (UE_TWO_PI / static_cast<float>(NumPoints * 2));
			AddGroundedValleyStaircase(ValleyAngle, ValleyR - 8.0f, PlinthDeckZ, 350.0f);
		}

		for (int32 i = 0; i < NumPoints; i += 2)
		{
			const FVector& A = LintelAnchors[i];
			const FVector& B = LintelAnchors[(i + 1) % NumPoints];
			const FVector Mid = 0.5f * (A + B);
			const FVector Delta = B - A;
			const float Span = FVector2D(Delta.X, Delta.Y).Size();
			const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X));
			AddLocalStructureBox(Mid, FVector(Span * 0.52f, 52.0f, 38.0f), FRotator(0.0f, Yaw, 0.0f),
			                     Color_SilverExterior, MatSlot_SilverExterior);
			AddLocalStructureBox(Mid + FVector(0.0f, 0.0f, -44.0f), FVector(Span * 0.48f, 44.0f, 12.0f),
			                     FRotator(0.0f, Yaw, 0.0f), Color_CapitolGold, MatSlot_CapitolGold);
		}
		break;
	}

	case ECornucopiaArchetype::SplitBridgeClearing:
	{
		// Split Star Pavilion: 6-point star plinth with twin opposing 3-spire wings (+/- Y) and an open
		// central bridged grand walkway along X with white-and-gold stepped approach ramps.
		constexpr int32 NumPoints = 6;
		const float PlinthDeckZ = 66.0f;
		const float OuterR = FootprintRadiusCm * 1.08f;
		const float ValleyR = FootprintRadiusCm * 0.78f;
		const float BaseOffset = PI / 6.0f;

		ActivePlinthDeckLocalZ = PlinthDeckZ;
		ActiveStarPoints = NumPoints;
		ActiveStarAngleOffsetRad = BaseOffset;

		AppendStarPlinth(StructureMesh, NumPoints, OuterR, ValleyR, PlinthDeckZ, PlinthSkirtBottomLocalZ, BaseOffset,
		                 StructureQuat);
		RecordStarPlinthBounds(NumPoints, OuterR, ValleyR, PlinthDeckZ, BaseOffset);

		const float WingAnglesDeg[6] = {38.0f, 90.0f, 142.0f, -142.0f, -90.0f, -38.0f};
		for (int32 i = 0; i < 6; ++i)
		{
			const float Rad = FMath::DegreesToRadians(WingAnglesDeg[i]);
			const bool bIsCenterWing = (i == 1 || i == 4);
			const float TipZ = PlinthDeckZ + (bIsCenterWing ? 1180.0f : 940.0f);
			AddSweepingSpireWithFootprint(Rad, OuterR * 0.90f, ValleyR * 0.82f, 280.0f, PlinthDeckZ, TipZ,
			                              180.0f * ModePlinthScale, 1.0f, 0.0f);
		}

		AddLocalStructureBox(FVector(0.0f, 0.0f, PlinthDeckZ + 440.0f), FVector(190.0f, ValleyR * 0.86f, 34.0f),
		                     FRotator::ZeroRotator, Color_SilverExterior, MatSlot_SilverExterior);
		AddLocalStructureBox(FVector(0.0f, 0.0f, PlinthDeckZ + 402.0f), FVector(170.0f, ValleyR * 0.80f, 12.0f),
		                     FRotator::ZeroRotator, Color_CapitolGold, MatSlot_CapitolGold);

		AddGroundedValleyStaircase(0.0f, ValleyR - 8.0f, PlinthDeckZ, 440.0f);
		AddGroundedValleyStaircase(PI, ValleyR - 8.0f, PlinthDeckZ, 440.0f);
		AddGroundedValleyStaircase(PI * 0.35f, ValleyR - 8.0f, PlinthDeckZ, 260.0f);
		AddGroundedValleyStaircase(-PI * 0.65f, ValleyR - 8.0f, PlinthDeckZ, 260.0f);
		break;
	}
	}

	// Generate deterministic interior supply pedestals (inside the deep-plum sanctuary) + exterior cover barriers.
	TArray<FCoverBoxPlacement> CoverPlacements;
	const float ModeCoverScale = (Mode == EMatchMode::QuarterQuell48) ? 1.25f : 1.0f;
	const int32 TotalModules =
	    FMath::Max(6, FMath::RoundToInt(static_cast<float>(ArchetypeRow.BaseCoverModules) * ModeCoverScale));
	const int32 PedestalCount = FMath::Clamp(ActiveStarPoints, 4, 6);
	const int32 CoverCount = FMath::Max(4, TotalModules - PedestalCount);

	// 1. Interior sanctuary supply pedestals: seated flush atop the Star Plinth deck (rooted -32 cm into plinth)
	// strictly inside the Center sanctuary ring so high-tier Center weapons display prominently beneath the spires.
	const float InteriorPedestalRadiusCm = FMath::Clamp(ActivePlinthBounds.ValleyRadiusCm * 0.30f, 220.0f, 380.0f);
	for (int32 p = 0; p < PedestalCount; ++p)
	{
		const float Rad =
		    ActiveStarAngleOffsetRad + (static_cast<float>(p) + 0.5f) * (UE_TWO_PI / static_cast<float>(PedestalCount));
		const float Deg = FMath::RadiansToDegrees(Rad);
		const FVector LocalXY(FMath::Cos(Rad) * InteriorPedestalRadiusCm, FMath::Sin(Rad) * InteriorPedestalRadiusCm,
		                      0.0f);
		const FVector2D WorldXY = LocalToWorldXY(LocalXY);
		const float PedYaw = StructureYawDeg + Deg;

		const float PedestalVisibleH = CornucopiaRng.FRandRange(38.0f, 50.0f);
		const float PedestalTopLocalZ = ActivePlinthDeckLocalZ + PedestalVisibleH;
		const float RootBottomLocalZ = ActivePlinthDeckLocalZ - 32.0f;
		const float FullHeight = PedestalTopLocalZ - RootBottomLocalZ;

		FCoverBoxPlacement Ped;
		Ped.HalfExtent = FVector(76.0f, 76.0f, FullHeight * 0.5f);
		Ped.CenterLocal =
		    FVector(WorldXY.X - ActorOrigin.X, WorldXY.Y - ActorOrigin.Y, RootBottomLocalZ + FullHeight * 0.5f);
		Ped.YawDegrees = PedYaw;
		Ped.Color = Color_DarkStone;
		Ped.MaterialSlot = MatSlot_DarkStone;
		Ped.bIsPedestal = true;
		CoverPlacements.Add(Ped);

		FInteriorPedestalInfo PedInfo;
		PedInfo.CenterWorldXY = WorldXY;
		PedInfo.TopRadiusCm = 76.0f;
		PedInfo.FootprintHalfExtentCm = 80.0f;
		PedInfo.TopWorldZ = static_cast<float>(ActorOrigin.Z) + PedestalTopLocalZ;
		PedInfo.YawDegrees = PedYaw;
		InteriorPedestals.Add(PedInfo);
		ActivePlinthBounds.MaxAllowedLootWorldZ =
		    FMath::Max(ActivePlinthBounds.MaxAllowedLootWorldZ, PedInfo.TopWorldZ + PedestalSurfaceZToleranceCm);

		OutPedestalAnchorsWorldXY.Add(WorldXY);
	}

	// 2. Perimeter architectural cover barriers outside the Star Plinth apron (tactical cover only — never lootable;
	// individually ground-traced + -120 cm buried foundation skirt).
	const float CoverRingMinCm = ActivePlinthBounds.OuterPointRadiusCm + 460.0f;
	const float CoverRingMaxCm = FMath::Min(3300.0f, ActivePlinthBounds.OuterPointRadiusCm + 1150.0f);
	for (int32 c = 0; c < CoverCount; ++c)
	{
		const float Deg =
		    (static_cast<float>(c) / static_cast<float>(CoverCount)) * 360.0f + CornucopiaRng.FRandRange(-12.0f, 12.0f);
		const float Rad = FMath::DegreesToRadians(Deg);
		const float R = CornucopiaRng.FRandRange(CoverRingMinCm, CoverRingMaxCm);
		const FVector LocalXY(FMath::Cos(Rad) * R, FMath::Sin(Rad) * R, 0.0f);
		const FVector2D WorldXY = LocalToWorldXY(LocalXY);
		const float CoverYaw = StructureYawDeg + Deg + CornucopiaRng.FRandRange(-18.0f, 18.0f);

		const float HalfW = CornucopiaRng.FRandRange(70.0f, 118.0f);
		const float HalfD = CornucopiaRng.FRandRange(44.0f, 68.0f);
		const float VisibleH = CornucopiaRng.FRandRange(92.0f, 148.0f);

		const float CenterAnalyticZ = SampleTerrainHeightOrZero(WorldXY.X, WorldXY.Y);
		float CenterTracedZ = CenterAnalyticZ;
		TraceTerrainGroundZ(WorldXY.X, WorldXY.Y, CenterAnalyticZ, CenterTracedZ);
		const float MinCornerWorldZ =
		    SampleMinGroundZOverFootprint(WorldXY, HalfD + 8.0f, HalfW + 8.0f, CoverYaw, CenterTracedZ);

		const float CoverTopLocalZ = (CenterTracedZ - ActorOrigin.Z) + VisibleH;
		const float SkirtBottomLocalZ = (MinCornerWorldZ - ActorOrigin.Z) - 120.0f;
		const float FullHeight = FMath::Max(60.0f, CoverTopLocalZ - SkirtBottomLocalZ);

		FCoverBoxPlacement Cover;
		Cover.HalfExtent = FVector(HalfD, HalfW, FullHeight * 0.5f);
		Cover.CenterLocal =
		    FVector(WorldXY.X - ActorOrigin.X, WorldXY.Y - ActorOrigin.Y, SkirtBottomLocalZ + FullHeight * 0.5f);
		Cover.YawDegrees = CoverYaw;
		Cover.Color = (c % 2 == 0) ? Color_DarkStone : Color_WhiteTrim;
		Cover.MaterialSlot = (c % 2 == 0) ? MatSlot_DarkStone : MatSlot_WhiteTrim;
		Cover.bIsPedestal = false;
		CoverPlacements.Add(Cover);
	}

	// Commit main shelter geometry, bind colored procedural MIDs, & cook collision synchronously.
	if (StructureMeshComponent)
	{
		StructureMeshComponent->SetMesh(MoveTemp(StructureMesh));
		ApplyProceduralMaterialsToMesh(StructureMeshComponent, StructureMaterial);
		StructureMeshComponent->UpdateCollision(false);
	}
	if (StairRampCollisionComponent)
	{
		StairRampCollisionComponent->SetMesh(MoveTemp(StairRampMesh));
		StairRampCollisionComponent->UpdateCollision(false);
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
			// Buried foundation base + crisp gold bevel collar + white cap so pedestals & cover match the pavilion.
			const float TopZ = P.CenterLocal.Z + P.HalfExtent.Z;
			const float CollarH = P.bIsPedestal ? 10.0f : 12.0f;
			const float BodyHalfZ = FMath::Max(12.0f, P.HalfExtent.Z - CollarH * 0.5f);
			const FVector BodyCenter(P.CenterLocal.X, P.CenterLocal.Y, TopZ - CollarH - BodyHalfZ);

			AppendOrientedBox(CoverMesh, BodyCenter, FVector(P.HalfExtent.X, P.HalfExtent.Y, BodyHalfZ),
			                  FRotator(0.0f, P.YawDegrees, 0.0f), P.Color, P.MaterialSlot);
			AppendOrientedBox(CoverMesh, FVector(P.CenterLocal.X, P.CenterLocal.Y, TopZ - CollarH * 0.5f),
			                  FVector(P.HalfExtent.X + 4.0f, P.HalfExtent.Y + 4.0f, CollarH * 0.5f),
			                  FRotator(0.0f, P.YawDegrees, 0.0f), P.bIsPedestal ? Color_CapitolGold : Color_WhiteTrim,
			                  P.bIsPedestal ? MatSlot_CapitolGold : MatSlot_WhiteTrim);
			bAddedProceduralCover = true;
		}
	}

	if (CoverAndPedestalsMeshComponent)
	{
		CoverAndPedestalsMeshComponent->SetMesh(bAddedProceduralCover ? MoveTemp(CoverMesh)
		                                                              : UE::Geometry::FDynamicMesh3());
		ApplyProceduralMaterialsToMesh(CoverAndPedestalsMeshComponent, CoverMaterial);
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
	const FNamedItemEntry* GuaranteedBowEntry = nullptr;
	const FNamedItemEntry* GuaranteedArrowsEntry = nullptr;

	for (const FNamedItemEntry& Entry : AllItems)
	{
		if (Entry.ItemID == FName(TEXT("WPN_RecurveBow")))
		{
			GuaranteedBowEntry = &Entry;
		}
		else if (Entry.ItemID == FName(TEXT("AMMO_Arrow")))
		{
			GuaranteedArrowsEntry = &Entry;
		}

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

	// Remap all 3 loot tiers strictly inside the Cornucopia's walkable Star Plinth valley radius
	// (strictly avoiding star-point spire footprints):
	//   Center (Gold)  : deep-plum inner sanctuary beneath the spires (+ recorded interior supply pedestals)
	//   Mid    (Cyan)  : inner chamber floor ring inside the spire perimeter
	//   Outer  (Copper): walkable star-plinth perimeter deck & spire-valley alcove bays
	const float ValleyR = ActivePlinthBounds.ValleyRadiusCm;

	const float CenterMinR = ValleyR * CenterRingMinFraction;
	const float CenterMaxR = ValleyR * CenterRingMaxFraction;
	const float MidMinR = ValleyR * MidRingMinFraction;
	const float MidMaxR = ValleyR * MidRingMaxFraction;
	const float OuterMinR = ValleyR * OuterRingMinFraction;
	const float OuterMaxR = ValleyR * OuterRingMaxFraction;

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
	    {FName(TEXT("Center")), CenterSlots, CenterMinR, CenterMaxR, &CenterPool, true},
	    {FName(TEXT("Mid")), MidSlots, MidMinR, MidMaxR, &MidPool, false},
	    {FName(TEXT("Outer")), OuterSlots, OuterMinR, OuterMaxR, &OuterPool, false},
	};

	const FVector Origin = GetActorLocation();
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	int32 GlobalSlotIndex = 0;
	bool bGuaranteedBowSpawned = false;
	bool bGuaranteedArrowsSpawned = false;

	const int32 GuaranteedCopies = (Mode == EMatchMode::QuarterQuell48) ? 2 : 1;
	TMap<FName, TArray<const FNamedItemEntry*>> GuaranteedByTier;
	{
		static const TCHAR* GuaranteedIds[] = {
		    TEXT("WPN_RecurveBow"), TEXT("WPN_Trident"),     TEXT("WPN_ArenaSword"),      TEXT("WPN_BattleAxe"),
		    TEXT("WPN_SpikedMace"), TEXT("WPN_Machete"),     TEXT("WPN_HuntingSpear"),    TEXT("WPN_Hatchet"),
		    TEXT("WPN_Sickle"),     TEXT("WPN_CombatKnife"), TEXT("WPN_ThrowingKnife"),   TEXT("WPN_ImprovisedSpear"),
		    TEXT("WPN_Blowgun"),    TEXT("WPN_Slingshot"),   TEXT("WPN_ImprovisedSling"), TEXT("TRAP_Snare"),
		    TEXT("AMMO_Arrow"),     TEXT("AMMO_PoisonDart"), TEXT("AMMO_SlingStone"),
		};

		if (Mode == EMatchMode::ShowcaseTest)
		{
			// ShowcaseTest: spawn all 15 canonical Hunger Games weapons + snare + generous ammo stacks neatly in an
			// evenly spaced showcase ring at the Cornucopia so every weapon and ranged ammo type is immediately ready.
			TArray<const FNamedItemEntry*> ShowcaseItems;
			ShowcaseItems.Reserve(UE_ARRAY_COUNT(GuaranteedIds));
			for (const TCHAR* ReqId : GuaranteedIds)
			{
				const FName ReqName(ReqId);
				for (const FNamedItemEntry& Entry : AllItems)
				{
					if (Entry.ItemID == ReqName)
					{
						ShowcaseItems.Add(&Entry);
						break;
					}
				}
			}

			const float ShowcaseRadiusCm = FMath::Clamp(ValleyR * 0.42f, 320.0f, 900.0f);
			const int32 Count = ShowcaseItems.Num();
			TargetLootSlotCount = Count;
			for (int32 Idx = 0; Idx < Count; ++Idx)
			{
				const FNamedItemEntry* ItemEntry = ShowcaseItems[Idx];
				const float Angle = (static_cast<float>(Idx) / static_cast<float>(FMath::Max(1, Count))) * UE_TWO_PI;
				const FVector2D CandidateXY(Origin.X + FMath::Cos(Angle) * ShowcaseRadiusCm,
				                            Origin.Y + FMath::Sin(Angle) * ShowcaseRadiusCm);
				const FVector HalfExtentCm = ALootPickupActor::ComputeHalfExtentForItem(ItemEntry->Row);
				const float DesiredYawDeg = FMath::RadiansToDegrees(Angle) + 90.0f;

				FVector SnappedLocation = FVector::ZeroVector;
				float VerifiedGapCm = 0.0f;
				if (!TryFindValidGroundSnappedTransform(CandidateXY, ShowcaseRadiusCm * 0.65f, ShowcaseRadiusCm * 1.45f,
				                                        HalfExtentCm, DesiredYawDeg, false, LootRng, SnappedLocation,
				                                        VerifiedGapCm))
				{
					++DroppedLootSlotCount;
					continue;
				}

				int32 Quantity = FMath::Max(1, ItemEntry->Row.MaxStack);
				if (ItemEntry->ItemID == FName(TEXT("WPN_ThrowingKnife")))
				{
					Quantity = FMath::Clamp(5, 1, FMath::Max(1, ItemEntry->Row.MaxStack));
				}

				const float BowPitchDeg = (ItemEntry->ItemID == FName(TEXT("WPN_RecurveBow"))) ? 90.0f : 0.0f;
				const FTransform SpawnTransform(FRotator(BowPitchDeg, DesiredYawDeg, 0.0f), SnappedLocation);
				ALootPickupActor* Pickup =
				    World->SpawnActor<ALootPickupActor>(ALootPickupActor::StaticClass(), SpawnTransform, SpawnParams);
				if (!Pickup)
				{
					++DroppedLootSlotCount;
					continue;
				}

				Pickup->InitializeFromItemRow(ItemEntry->ItemID, ItemEntry->Row, Quantity, Idx, HalfExtentCm,
				                              VerifiedGapCm, LootVisualMaterial);
				Pickup->OnLootConsumed.AddDynamic(this, &ACornucopiaGenerator::HandleSpawnedLootConsumed);
				SpawnedLootActors.Add(Pickup);

				FSpawnedLootRecord Record;
				Record.SlotIndex = Idx;
				Record.ItemID = ItemEntry->ItemID;
				Record.LootTier = FName(TEXT("Center"));
				Record.Quantity = Quantity;
				Record.WorldLocation = SnappedLocation;
				Record.YawDegrees = DesiredYawDeg;
				Record.HalfExtentCm = HalfExtentCm;
				Record.GroundSnapGapCm = VerifiedGapCm;
				Record.PickupActor = Pickup;
				SpawnedLootRecords.Add(Record);
				MaxVerifiedGroundGapCm = FMath::Max(MaxVerifiedGroundGapCm, VerifiedGapCm);
			}
			return;
		}

		for (int32 Copy = 0; Copy < GuaranteedCopies; ++Copy)
		{
			for (const TCHAR* ReqId : GuaranteedIds)
			{
				const FName ReqName(ReqId);
				for (const FNamedItemEntry& Entry : AllItems)
				{
					if (Entry.ItemID == ReqName)
					{
						const FName Tier =
						    (Entry.Row.LootTier == FName(TEXT("Center")) || Entry.Row.LootTier == FName(TEXT("Mid")))
						        ? Entry.Row.LootTier
						        : FName(TEXT("Outer"));
						GuaranteedByTier.FindOrAdd(Tier).Add(&Entry);
						break;
					}
				}
			}
		}
	}
	TMap<FName, int32> GuaranteedCursorByTier;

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
			bool bIsGuaranteedQuiverSlot = false;
			const FNamedItemEntry* RolledItem = nullptr;

			// Deterministically guarantee at least 1 WPN_RecurveBow in Center (or Mid fallback) and 1 AMMO_Arrow
			// quiver bundle in Mid on every seed while preserving deterministic LootManifestHash & 100% plinth bounds.
			TArray<const FNamedItemEntry*>* TierQueue = GuaranteedByTier.Find(Ring.TierName);
			int32& TierCursor = GuaranteedCursorByTier.FindOrAdd(Ring.TierName);
			if (TierQueue && TierCursor < TierQueue->Num())
			{
				RolledItem = (*TierQueue)[TierCursor++];
				if (RolledItem && RolledItem->ItemID == FName(TEXT("AMMO_Arrow")))
				{
					bIsGuaranteedQuiverSlot = true;
				}
			}
			else if (!bGuaranteedBowSpawned && GuaranteedBowEntry &&
			         (Ring.TierName == FName(TEXT("Center")) || Ring.TierName == FName(TEXT("Mid"))))
			{
				RolledItem = GuaranteedBowEntry;
			}
			else if (!bGuaranteedArrowsSpawned && GuaranteedArrowsEntry && Ring.TierName == FName(TEXT("Mid")))
			{
				RolledItem = GuaranteedArrowsEntry;
				bIsGuaranteedQuiverSlot = true;
			}
			else
			{
				RolledItem = RollWeightedItem(*Ring.Pool, LootRng);
			}

			if (!RolledItem)
			{
				++DroppedLootSlotCount;
				continue;
			}

			int32 Quantity = RollItemQuantity(RolledItem->Row, LootRng);
			if (bIsGuaranteedQuiverSlot)
			{
				const int32 MinQuiverCount = FMath::Min(6, FMath::Max(1, RolledItem->Row.MaxStack));
				Quantity =
				    FMath::Clamp(FMath::Max(Quantity, MinQuiverCount), 1, FMath::Max(1, RolledItem->Row.MaxStack));
			}
			const FVector HalfExtentCm = ALootPickupActor::ComputeHalfExtentForItem(RolledItem->Row);
			const float DesiredYawDeg = FMath::RoundToFloat(LootRng.FRandRange(0.0f, 360.0f) * 10.0f) * 0.1f;

			// Compute deterministic interior candidate XY: prioritize interior sanctuary pedestals for initial Center
			// slots; for Outer/Mid/remaining Center slots, sample strictly within the walkable star-plinth polygon.
			FVector2D CandidateXY(Origin.X, Origin.Y);
			const bool bTargetPedestalSlot = (Ring.bPreferPedestals && LocalSlot < PedestalAnchorsWorldXY.Num());
			if (bTargetPedestalSlot)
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
				                    LootRng.FRandRange(-SectorStep * 0.30f, SectorStep * 0.30f);

				// Area-uniform radial sampling inside [MinRadiusCm, MaxRadiusCm], pulled inward into the star polygon
				// if this angle passes through a star valley rather than a star point.
				const float U = LootRng.FRand();
				const float MinSq = Ring.MinRadiusCm * Ring.MinRadiusCm;
				const float MaxSq = Ring.MaxRadiusCm * Ring.MaxRadiusCm;
				const float RadiusCm = FMath::Sqrt(FMath::Lerp(MinSq, MaxSq, U));

				CandidateXY =
				    FVector2D(Origin.X + FMath::Cos(Angle) * RadiusCm, Origin.Y + FMath::Sin(Angle) * RadiusCm);

				if (!IsPointInsideWalkablePlinth(CandidateXY))
				{
					for (int32 PullStep = 1; PullStep <= 8; ++PullStep)
					{
						const float PullAlpha = 1.0f - (static_cast<float>(PullStep) / 9.0f);
						const float PulledR = FMath::Lerp(Ring.MinRadiusCm * 0.85f, RadiusCm, PullAlpha);
						const FVector2D PulledXY(Origin.X + FMath::Cos(Angle) * PulledR,
						                         Origin.Y + FMath::Sin(Angle) * PulledR);
						if (IsPointInsideWalkablePlinth(PulledXY))
						{
							CandidateXY = PulledXY;
							break;
						}
					}
				}
			}

			FVector SnappedLocation = FVector::ZeroVector;
			float VerifiedGapCm = 0.0f;
			if (!TryFindValidGroundSnappedTransform(CandidateXY, Ring.MinRadiusCm, Ring.MaxRadiusCm, HalfExtentCm,
			                                        DesiredYawDeg, bTargetPedestalSlot, LootRng, SnappedLocation,
			                                        VerifiedGapCm))
			{
				++DroppedLootSlotCount;
				UE_LOG(LogCornucopia, Verbose,
				       TEXT("ACornucopiaGenerator: Dropped interior loot slot %d (%s, tier=%s) after spiral + "
				            "interior fallback near (%.1f, %.1f)"),
				       SlotId, *RolledItem->ItemID.ToString(), *Ring.TierName.ToString(), CandidateXY.X, CandidateXY.Y);
				continue;
			}

			const float BowPitchDeg = (RolledItem->ItemID == FName(TEXT("WPN_RecurveBow"))) ? 90.0f : 0.0f;
			const FTransform SpawnTransform(FRotator(BowPitchDeg, DesiredYawDeg, 0.0f), SnappedLocation);
			ALootPickupActor* Pickup =
			    World->SpawnActor<ALootPickupActor>(ALootPickupActor::StaticClass(), SpawnTransform, SpawnParams);
			if (!Pickup)
			{
				++DroppedLootSlotCount;
				continue;
			}

			Pickup->InitializeFromItemRow(RolledItem->ItemID, RolledItem->Row, Quantity, SlotId, HalfExtentCm,
			                              VerifiedGapCm, LootVisualMaterial);
			Pickup->OnLootConsumed.AddDynamic(this, &ACornucopiaGenerator::HandleSpawnedLootConsumed);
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

			if (RolledItem->ItemID == FName(TEXT("WPN_RecurveBow")))
			{
				bGuaranteedBowSpawned = true;
			}
			else if (RolledItem->ItemID == FName(TEXT("AMMO_Arrow")))
			{
				bGuaranteedArrowsSpawned = true;
			}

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

bool ACornucopiaGenerator::IsPointInsideWalkablePlinth(const FVector2D& WorldXY) const
{
	const int32 N = ActivePlinthBounds.WalkablePolyWorldXY.Num();
	if (N < 3)
	{
		return false;
	}

	// Classic 2D ray-casting point-in-star-polygon test.
	bool bInside = false;
	for (int32 i = 0, j = N - 1; i < N; j = i++)
	{
		const FVector2D& Pi = ActivePlinthBounds.WalkablePolyWorldXY[i];
		const FVector2D& Pj = ActivePlinthBounds.WalkablePolyWorldXY[j];
		const bool bCrossesY = ((Pi.Y > WorldXY.Y) != (Pj.Y > WorldXY.Y));
		if (bCrossesY)
		{
			const double IntersectX = (Pj.X - Pi.X) * (WorldXY.Y - Pi.Y) / (Pj.Y - Pi.Y) + Pi.X;
			if (WorldXY.X < IntersectX)
			{
				bInside = !bInside;
			}
		}
	}

	return bInside;
}

bool ACornucopiaGenerator::IsPointInsideAnySpireFootprint(const FVector2D& WorldXY, float ExtraMarginCm) const
{
	const double Margin = FMath::Max(0.0f, ExtraMarginCm);
	for (const FSpireFootprintInfo& Spire : SpireFootprints)
	{
		const FVector2D Delta = WorldXY - Spire.OriginWorldXY;
		const double ProjR = FVector2D::DotProduct(Delta, Spire.RadialDir2D);
		const double ProjT = FVector2D::DotProduct(Delta, Spire.TangentDir2D);
		if (ProjR >= (static_cast<double>(Spire.MinRadialCm) - Margin) &&
		    ProjR <= (static_cast<double>(Spire.MaxRadialCm) + Margin) &&
		    ProjT >= (static_cast<double>(Spire.MinTangentCm) - Margin) &&
		    ProjT <= (static_cast<double>(Spire.MaxTangentCm) + Margin))
		{
			return true;
		}
	}
	return false;
}

bool ACornucopiaGenerator::FindInteriorPedestalAtXY(const FVector2D& WorldXY, float InsetCm,
                                                    FInteriorPedestalInfo& OutPedestal) const
{
	for (const FInteriorPedestalInfo& Ped : InteriorPedestals)
	{
		const float AllowedHalf = FMath::Max(1.0f, Ped.TopRadiusCm - InsetCm);
		const float YawRad = FMath::DegreesToRadians(Ped.YawDegrees);
		const float CosY = FMath::Cos(YawRad);
		const float SinY = FMath::Sin(YawRad);
		const FVector2D Delta = WorldXY - Ped.CenterWorldXY;
		const double LocalX = Delta.X * CosY + Delta.Y * SinY;
		const double LocalY = -Delta.X * SinY + Delta.Y * CosY;
		if (FMath::Abs(LocalX) <= AllowedHalf && FMath::Abs(LocalY) <= AllowedHalf)
		{
			OutPedestal = Ped;
			return true;
		}
	}
	return false;
}

bool ACornucopiaGenerator::IsItemFootprintInsidePedestalTop(const FVector2D& CandidateXY,
                                                            const FVector& ItemHalfExtentCm, float DesiredYawDeg,
                                                            const FInteriorPedestalInfo& Pedestal,
                                                            float EdgeInsetCm) const
{
	const float AllowedHalf = FMath::Max(1.0f, Pedestal.TopRadiusCm - EdgeInsetCm);
	const float PedYawRad = FMath::DegreesToRadians(Pedestal.YawDegrees);
	const float PedCos = FMath::Cos(PedYawRad);
	const float PedSin = FMath::Sin(PedYawRad);

	auto PointInsidePedLocal = [&](const FVector2D& WorldPt) -> bool
	{
		const FVector2D Delta = WorldPt - Pedestal.CenterWorldXY;
		const double LocalX = Delta.X * PedCos + Delta.Y * PedSin;
		const double LocalY = -Delta.X * PedSin + Delta.Y * PedCos;
		return FMath::Abs(LocalX) <= AllowedHalf && FMath::Abs(LocalY) <= AllowedHalf;
	};

	if (!PointInsidePedLocal(CandidateXY))
	{
		return false;
	}

	const FQuat ItemQuat(FVector::UpVector, FMath::DegreesToRadians(DesiredYawDeg));
	const FVector2D CornerSigns[4] = {
	    FVector2D(-1.0f, -1.0f),
	    FVector2D(+1.0f, -1.0f),
	    FVector2D(+1.0f, +1.0f),
	    FVector2D(-1.0f, +1.0f),
	};
	for (const FVector2D& Sign : CornerSigns)
	{
		const FVector RotCorner =
		    ItemQuat.RotateVector(FVector(Sign.X * ItemHalfExtentCm.X, Sign.Y * ItemHalfExtentCm.Y, 0.0f));
		if (!PointInsidePedLocal(FVector2D(CandidateXY.X + RotCorner.X, CandidateXY.Y + RotCorner.Y)))
		{
			return false;
		}
	}
	return true;
}

bool ACornucopiaGenerator::IsPointNearAnyInteriorPedestal(const FVector2D& WorldXY, float ExtraMarginCm) const
{
	const float Margin = FMath::Max(0.0f, ExtraMarginCm);
	for (const FInteriorPedestalInfo& Ped : InteriorPedestals)
	{
		const float Limit = Ped.FootprintHalfExtentCm + Margin;
		const float PedYawRad = FMath::DegreesToRadians(Ped.YawDegrees);
		const float PedCos = FMath::Cos(PedYawRad);
		const float PedSin = FMath::Sin(PedYawRad);
		const FVector2D Delta = WorldXY - Ped.CenterWorldXY;
		const double LocalX = Delta.X * PedCos + Delta.Y * PedSin;
		const double LocalY = -Delta.X * PedSin + Delta.Y * PedCos;
		if (FMath::Abs(LocalX) <= Limit && FMath::Abs(LocalY) <= Limit)
		{
			return true;
		}
	}
	return false;
}

bool ACornucopiaGenerator::TryFindValidGroundSnappedTransform(const FVector2D& InitialCandidateXY,
                                                              float RingMinRadiusCm, float RingMaxRadiusCm,
                                                              const FVector& ItemHalfExtentCm, float DesiredYawDeg,
                                                              bool bAllowPedestal, FRandomStream& LootRng,
                                                              FVector& OutSnappedLocation,
                                                              float& OutGroundSnapGapCm) const
{
	// Pass 1: Attempt 0 (initial candidate — pedestal center if bAllowPedestal) + Attempts 1..8 deterministic radial
	// spiral (+45 cm step per §1.5 Failure #4), strictly rejecting any offset outside the walkable Cornucopia plinth.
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

		if (!IsPointInsideWalkablePlinth(CandidateXY))
		{
			continue;
		}

		const bool bPermitPedestal = bAllowPedestal && (Attempt == 0);
		if (EvaluateSingleGroundSnapCandidate(CandidateXY, ItemHalfExtentCm, DesiredYawDeg, bPermitPedestal,
		                                      OutSnappedLocation, OutGroundSnapGapCm))
		{
			return true;
		}
	}

	// Pass 2: Deterministic interior-only deck fallback sweep inside the tier's own walkable plinth band so
	// spire-base candidates relocate to an open deck bay rather than dropping or landing on spires.
	const FVector Origin = GetActorLocation();
	const float BaseFallbackAngle = LootRng.FRandRange(0.0f, UE_TWO_PI);
	const float SafeMinR = FMath::Max(40.0f, RingMinRadiusCm * 0.72f);
	const float SafeMaxR = FMath::Min(RingMaxRadiusCm, ActivePlinthBounds.ValleyRadiusCm * 0.96f);

	for (int32 FallbackIdx = 0; FallbackIdx < MaxInteriorFallbackAttempts; ++FallbackIdx)
	{
		const float Angle = BaseFallbackAngle + static_cast<float>(FallbackIdx) * GoldenAngleRad;
		const float RadialFrac = static_cast<float>((FallbackIdx * 7 + 3) % MaxInteriorFallbackAttempts) /
		                         static_cast<float>(MaxInteriorFallbackAttempts);
		const float R = FMath::Lerp(SafeMinR, FMath::Max(SafeMinR + 20.0f, SafeMaxR), RadialFrac);
		const FVector2D FallbackXY(Origin.X + FMath::Cos(Angle) * R, Origin.Y + FMath::Sin(Angle) * R);

		if (!IsPointInsideWalkablePlinth(FallbackXY))
		{
			continue;
		}

		if (EvaluateSingleGroundSnapCandidate(FallbackXY, ItemHalfExtentCm, DesiredYawDeg, /*bAllowPedestal=*/false,
		                                      OutSnappedLocation, OutGroundSnapGapCm))
		{
			return true;
		}
	}

	// Pass 3: Deterministic full-deck golden-spiral sweep strictly on the flat walkable plinth deck (deck-only,
	// enforcing 100% of spire/pedestal/headroom/gap checks) so dense 76-item QuarterQuell48 layouts drop 0 slots.
	const float DeckMinR = FMath::Max(45.0f, ActivePlinthBounds.ValleyRadiusCm * 0.08f);
	const float DeckMaxR = FMath::Max(DeckMinR + 40.0f, ActivePlinthBounds.ValleyRadiusCm * 0.95f);
	for (int32 DeckIdx = 0; DeckIdx < MaxFullDeckFallbackAttempts; ++DeckIdx)
	{
		const float Angle =
		    BaseFallbackAngle + static_cast<float>(DeckIdx + MaxInteriorFallbackAttempts) * GoldenAngleRad;
		const float Frac = (static_cast<float>(DeckIdx) + 0.5f) / static_cast<float>(MaxFullDeckFallbackAttempts);
		const float R = FMath::Sqrt(FMath::Lerp(DeckMinR * DeckMinR, DeckMaxR * DeckMaxR, Frac));
		const FVector2D DeckXY(Origin.X + FMath::Cos(Angle) * R, Origin.Y + FMath::Sin(Angle) * R);

		if (!IsPointInsideWalkablePlinth(DeckXY))
		{
			continue;
		}

		if (EvaluateSingleGroundSnapCandidate(DeckXY, ItemHalfExtentCm, DesiredYawDeg, /*bAllowPedestal=*/false,
		                                      OutSnappedLocation, OutGroundSnapGapCm))
		{
			return true;
		}
	}

	return false;
}

bool ACornucopiaGenerator::EvaluateSingleGroundSnapCandidate(const FVector2D& CandidateXY,
                                                             const FVector& ItemHalfExtentCm, float DesiredYawDeg,
                                                             bool bAllowPedestal, FVector& OutSnappedLocation,
                                                             float& OutGroundSnapGapCm) const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	// Strict interior-only polygon gate: never allow any candidate outside the walkable Star Plinth.
	if (!IsPointInsideWalkablePlinth(CandidateXY))
	{
		return false;
	}

	const float ItemRadius2D =
	    FMath::Sqrt(ItemHalfExtentCm.X * ItemHalfExtentCm.X + ItemHalfExtentCm.Y * ItemHalfExtentCm.Y);
	const FQuat YawQuat(FVector::UpVector, FMath::DegreesToRadians(DesiredYawDeg));
	const FVector2D CornerSigns[4] = {
	    FVector2D(-1.0f, -1.0f),
	    FVector2D(+1.0f, -1.0f),
	    FVector2D(+1.0f, +1.0f),
	    FVector2D(-1.0f, +1.0f),
	};

	// Never place any item inside or clipping a spire/petal/buttress horizontal footprint (with explicit margin).
	if (IsPointInsideAnySpireFootprint(CandidateXY, ItemRadius2D + SpireExclusionMarginCm))
	{
		return false;
	}

	// Determine whether this candidate is explicitly targeting a recorded interior supply pedestal top.
	bool bMatchedPedestal = false;
	FInteriorPedestalInfo MatchedPedestal;
	if (bAllowPedestal)
	{
		for (const FInteriorPedestalInfo& Ped : InteriorPedestals)
		{
			if (IsItemFootprintInsidePedestalTop(CandidateXY, ItemHalfExtentCm, DesiredYawDeg, Ped, 3.0f))
			{
				bMatchedPedestal = true;
				MatchedPedestal = Ped;
				break;
			}
		}
	}

	if (!bMatchedPedestal)
	{
		// Deck loot: all 4 item corners must remain strictly inside the walkable Star Plinth polygon
		// and strictly clear of every interior supply pedestal footprint (never clipping pedestal sides).
		if (IsPointNearAnyInteriorPedestal(CandidateXY, ItemRadius2D + PedestalSideExclusionMarginCm))
		{
			return false;
		}
		for (const FVector2D& Sign : CornerSigns)
		{
			const FVector RotCorner =
			    YawQuat.RotateVector(FVector(Sign.X * ItemHalfExtentCm.X, Sign.Y * ItemHalfExtentCm.Y, 0.0f));
			const FVector2D CornerXY(CandidateXY.X + RotCorner.X, CandidateXY.Y + RotCorner.Y);
			if (!IsPointInsideWalkablePlinth(CornerXY) ||
			    IsPointInsideAnySpireFootprint(CornerXY, SpireExclusionMarginCm))
			{
				return false;
			}
		}
	}

	// Strictly flat walkable deck/pedestal normal requirement (excludes vertical spire walls & steep stair risers).
	constexpr float MaxPlinthSurfaceSlopeDeg = 12.0f;
	const float MinNormalZ = FMath::Cos(FMath::DegreesToRadians(MaxPlinthSurfaceSlopeDeg));

	FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(CornucopiaLootSnap), /*bTraceComplex=*/true);
	TraceParams.bReturnPhysicalMaterial = false;

	// Phase 1: Downward ECC_WorldStatic line trace starting strictly BELOW overhanging spire canopies & branches
	// (PlinthDeckWorldZ + 140 cm, NEVER Z + 1000 cm above the spires).
	FHitResult SurfaceHit;
	const FVector TraceStart(CandidateXY.X, CandidateXY.Y,
	                         ActivePlinthBounds.PlinthDeckWorldZ + DeckTraceStartAbovePlinthCm);
	const FVector TraceEnd(CandidateXY.X, CandidateXY.Y, ActivePlinthBounds.PlinthDeckWorldZ - 40.0f);

	if (!World->LineTraceSingleByChannel(SurfaceHit, TraceStart, TraceEnd, ECC_WorldStatic, TraceParams) ||
	    SurfaceHit.bStartPenetrating)
	{
		return false;
	}

	// STRICT CORNUCOPIA-ONLY GATE: every loot item must rest on this ACornucopiaGenerator's own geometry—never on
	// bare terrain chunks, overhanging foliage/branches, or outside cover actors.
	if (SurfaceHit.GetActor() != this)
	{
		return false;
	}

	const UPrimitiveComponent* HitComp = SurfaceHit.GetComponent();
	if (!HitComp || HitComp == StairRampCollisionComponent)
	{
		return false;
	}

	if (SurfaceHit.ImpactNormal.Z < MinNormalZ)
	{
		return false;
	}

	const float SurfaceZ = static_cast<float>(SurfaceHit.ImpactPoint.Z);
	if (bMatchedPedestal)
	{
		// Pedestal loot: ONLY accept hits on CoverAndPedestalsMeshComponent or PedestalISMComponent within +/- 6 cm
		// of the recorded Pedestal.TopWorldZ (explicitly rejecting StructureMeshComponent spires, arches, or ledges).
		const bool bIsPedestalComp = (HitComp == CoverAndPedestalsMeshComponent || HitComp == PedestalISMComponent);
		if (!bIsPedestalComp || FMath::Abs(SurfaceZ - MatchedPedestal.TopWorldZ) > PedestalSurfaceZToleranceCm)
		{
			return false;
		}
	}
	else
	{
		// Deck loot: ONLY accept hits on StructureMeshComponent within +/- 12 cm of PlinthDeckWorldZ.
		if (HitComp != StructureMeshComponent ||
		    FMath::Abs(SurfaceZ - ActivePlinthBounds.PlinthDeckWorldZ) > DeckSurfaceZToleranceCm)
		{
			return false;
		}
	}

	// Verify all 4 rotated bounding-box corners land strictly on the SAME legal surface (deck or pedestal)
	// within CornerOverhangToleranceCm (4.5 cm) of SurfaceZ.
	float MaxCornerGapCm = 0.0f;
	for (const FVector2D& Sign : CornerSigns)
	{
		const FVector LocalCorner(Sign.X * ItemHalfExtentCm.X, Sign.Y * ItemHalfExtentCm.Y, 0.0f);
		const FVector RotCorner = YawQuat.RotateVector(LocalCorner);
		const FVector CornerStart(CandidateXY.X + RotCorner.X, CandidateXY.Y + RotCorner.Y, SurfaceZ + 28.0f);
		const FVector CornerEnd(CornerStart.X, CornerStart.Y, SurfaceZ - 60.0f);

		FHitResult CornerHit;
		if (!World->LineTraceSingleByChannel(CornerHit, CornerStart, CornerEnd, ECC_WorldStatic, TraceParams) ||
		    CornerHit.bStartPenetrating || CornerHit.GetActor() != this || CornerHit.ImpactNormal.Z < MinNormalZ)
		{
			return false;
		}

		const UPrimitiveComponent* CornerComp = CornerHit.GetComponent();
		const float CornerZ = static_cast<float>(CornerHit.ImpactPoint.Z);
		if (bMatchedPedestal)
		{
			if ((CornerComp != CoverAndPedestalsMeshComponent && CornerComp != PedestalISMComponent) ||
			    FMath::Abs(CornerZ - MatchedPedestal.TopWorldZ) > PedestalSurfaceZToleranceCm)
			{
				return false;
			}
		}
		else
		{
			if (CornerComp != StructureMeshComponent ||
			    FMath::Abs(CornerZ - ActivePlinthBounds.PlinthDeckWorldZ) > DeckSurfaceZToleranceCm)
			{
				return false;
			}
		}

		const float DeltaZ = FMath::Abs(SurfaceZ - CornerZ);
		if (DeltaZ > CornerOverhangToleranceCm)
		{
			return false;
		}
		MaxCornerGapCm = FMath::Max(MaxCornerGapCm, DeltaZ);
	}

	// Exact ground-snapped center: bottom of PickupBounds sits flush on SurfaceZ (0.0 cm center gap).
	const FVector SnappedCenter(CandidateXY.X, CandidateXY.Y, SurfaceZ + ItemHalfExtentCm.Z);

	// Phase 2: OverlapBlockingTestByChannel with item bounding box + 8 cm horizontal margin against ECC_WorldStatic.
	const float TestHalfZ = FMath::Max(2.0f, ItemHalfExtentCm.Z - 1.5f);
	const FVector OverlapExtent(ItemHalfExtentCm.X + LootClearanceMarginCm, ItemHalfExtentCm.Y + LootClearanceMarginCm,
	                            TestHalfZ);
	const FVector OverlapCenter(SnappedCenter.X, SnappedCenter.Y, SurfaceZ + TestHalfZ + 3.0f);

	if (World->OverlapBlockingTestByChannel(OverlapCenter, YawQuat, ECC_WorldStatic,
	                                        FCollisionShape::MakeBox(OverlapExtent), TraceParams))
	{
		return false;
	}

	// Full player-reachable headroom capsule check above the deck/pedestal surface so no item is ever wedged
	// beneath a low-canted spire flank, arch, or overhanging branch.
	const float HeadroomRadius = bMatchedPedestal ? 26.0f : 28.0f;
	const float HeadroomHalfHeight = bMatchedPedestal ? 52.0f : 82.0f;
	const FVector ReachCenter(CandidateXY.X, CandidateXY.Y, SurfaceZ + HeadroomHalfHeight + 10.0f);
	if (World->OverlapBlockingTestByChannel(ReachCenter, FQuat::Identity, ECC_WorldStatic,
	                                        FCollisionShape::MakeCapsule(HeadroomRadius, HeadroomHalfHeight),
	                                        TraceParams))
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

void ACornucopiaGenerator::HandleSpawnedLootConsumed(ALootPickupActor* PickupActor, AActor* /*CollectorActor*/)
{
	if (IsValid(PickupActor))
	{
		ClearReservationsForSlot(PickupActor->GetLootSlotIndex());
	}
}

bool ACornucopiaGenerator::TryReserveLootItem(int32 LootSlotIndex, int32 TributeId)
{
	if (LootSlotIndex < 0 || TributeId < 0)
	{
		return false;
	}

	// Refuse reserving a spawned slot whose pickup has already been claimed or destroyed
	if (SpawnedLootRecords.IsValidIndex(LootSlotIndex))
	{
		const ALootPickupActor* Pickup = SpawnedLootRecords[LootSlotIndex].PickupActor.Get();
		if (!IsValid(Pickup) || Pickup->IsConsumed())
		{
			LootReservationsBySlot.Remove(LootSlotIndex);
			return false;
		}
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

void ACornucopiaGenerator::ClearReservationsForSlot(int32 LootSlotIndex)
{
	LootReservationsBySlot.Remove(LootSlotIndex);
}

int32 ACornucopiaGenerator::GetReservationCount(int32 LootSlotIndex) const
{
	if (const TArray<int32>* Claimants = LootReservationsBySlot.Find(LootSlotIndex))
	{
		return Claimants->Num();
	}
	return 0;
}

int32 ACornucopiaGenerator::GetMaxActiveReservationsAcrossAllSlots() const
{
	int32 MaxCount = 0;
	for (const TPair<int32, TArray<int32>>& Pair : LootReservationsBySlot)
	{
		MaxCount = FMath::Max(MaxCount, Pair.Value.Num());
	}
	return MaxCount;
}

ALootPickupActor* ACornucopiaGenerator::FindLootActorBySlotIndex(int32 LootSlotIndex) const
{
	if (SpawnedLootRecords.IsValidIndex(LootSlotIndex) && SpawnedLootRecords[LootSlotIndex].SlotIndex == LootSlotIndex)
	{
		ALootPickupActor* Direct = SpawnedLootRecords[LootSlotIndex].PickupActor.Get();
		return (IsValid(Direct) && !Direct->IsConsumed()) ? Direct : nullptr;
	}

	for (const FSpawnedLootRecord& Rec : SpawnedLootRecords)
	{
		if (Rec.SlotIndex == LootSlotIndex)
		{
			ALootPickupActor* Found = Rec.PickupActor.Get();
			return (IsValid(Found) && !Found->IsConsumed()) ? Found : nullptr;
		}
	}
	return nullptr;
}

bool ACornucopiaGenerator::TryReserveBestAvailableLoot(int32 TributeId, const FVector& BotLocation, float RiskTolerance,
                                                       bool bNeedsWeapon, bool bNeedsConsumable, int32& OutSlotIndex,
                                                       ALootPickupActor*& OutLootActor)
{
	OutSlotIndex = INDEX_NONE;
	OutLootActor = nullptr;

	if (TributeId < 0 || SpawnedLootRecords.IsEmpty())
	{
		return false;
	}

	const float ClampedRisk = FMath::Clamp(RiskTolerance, 0.0f, 1.0f);
	int32 BestSlotIndex = INDEX_NONE;
	ALootPickupActor* BestActor = nullptr;
	float BestScore = -TNumericLimits<float>::Max();

	for (const FSpawnedLootRecord& Rec : SpawnedLootRecords)
	{
		ALootPickupActor* Pickup = Rec.PickupActor.Get();
		if (!IsValid(Pickup) || Pickup->IsConsumed())
		{
			continue;
		}

		// Check reservation capacity (allow if TributeId already holds a reservation on this slot)
		const TArray<int32>* Claimants = LootReservationsBySlot.Find(Rec.SlotIndex);
		const int32 ExistingClaimants = Claimants ? Claimants->Num() : 0;
		const bool bAlreadyMine = Claimants && Claimants->Contains(TributeId);
		if (!bAlreadyMine && ExistingClaimants >= MaxReservationsPerItem)
		{
			continue;
		}

		const FName Cat = Pickup->GetCategory();
		const FName Tier = Pickup->GetLootTier();
		const float DistMeters = static_cast<float>(FVector::Dist2D(BotLocation, Pickup->GetActorLocation())) * 0.01f;

		float Score = 0.0f;
		// Strong preference for weapons when unarmed; balanced utility once armed
		if (Cat == FName(TEXT("Weapon")))
		{
			Score += bNeedsWeapon ? 120.0f : 22.0f;
		}
		else if (Cat == FName(TEXT("Medical")) || Cat == FName(TEXT("Consumable")))
		{
			Score += bNeedsConsumable ? 68.0f : 34.0f;
		}
		else if (Cat == FName(TEXT("Gear")))
		{
			Score += 52.0f;
		}
		else if (Cat == FName(TEXT("Ammo")))
		{
			Score += bNeedsWeapon ? 18.0f : 42.0f;
		}
		else
		{
			Score += 14.0f;
		}

		// Tier preference modulated by RiskTolerance: bold bots dive Center; cautious bots favor Outer/Mid
		if (Tier == FName(TEXT("Center")))
		{
			Score += FMath::Lerp(-15.0f, 45.0f, ClampedRisk);
		}
		else if (Tier == FName(TEXT("Mid")))
		{
			Score += 15.0f;
		}
		else
		{
			Score += FMath::Lerp(32.0f, -5.0f, ClampedRisk);
		}

		// Penalize contested slots (1 existing claimant) so bots spread out cleanly across the plinth
		if (!bAlreadyMine && ExistingClaimants > 0)
		{
			Score -= 28.0f;
		}

		// Distance penalty (closer loot preferred) + deterministic slot tie-break
		Score -= DistMeters * 1.45f;
		Score -= static_cast<float>(Rec.SlotIndex) * 0.001f;

		if (Score > BestScore)
		{
			BestScore = Score;
			BestSlotIndex = Rec.SlotIndex;
			BestActor = Pickup;
		}
	}

	if (BestSlotIndex != INDEX_NONE && IsValid(BestActor))
	{
		ReleaseAllReservationsForTribute(TributeId);
		if (TryReserveLootItem(BestSlotIndex, TributeId))
		{
			OutSlotIndex = BestSlotIndex;
			OutLootActor = BestActor;
			return true;
		}
	}

	return false;
}

bool ACornucopiaGenerator::FindNearestStairEntryway(const FVector& FromWorldLocation,
                                                    FStairEntrywayInfo& OutEntryway) const
{
	if (StairEntryways.IsEmpty())
	{
		return false;
	}

	int32 BestIdx = INDEX_NONE;
	float BestDistSq = TNumericLimits<float>::Max();
	for (int32 i = 0; i < StairEntryways.Num(); ++i)
	{
		const float DistSq =
		    static_cast<float>(FVector::DistSquared2D(FromWorldLocation, StairEntryways[i].BottomEntryLocation));
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			BestIdx = i;
		}
	}

	if (StairEntryways.IsValidIndex(BestIdx))
	{
		OutEntryway = StairEntryways[BestIdx];
		return true;
	}
	return false;
}

bool ACornucopiaGenerator::IsLocationOnWalkablePlinth(const FVector& WorldLocation) const
{
	if (!bIsGenerated || ActivePlinthBounds.WalkablePolyWorldXY.Num() < 3)
	{
		return false;
	}
	return IsPointInsideWalkablePlinth(FVector2D(WorldLocation.X, WorldLocation.Y));
}

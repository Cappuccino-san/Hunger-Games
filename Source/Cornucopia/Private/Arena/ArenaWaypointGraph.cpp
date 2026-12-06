#include "Arena/ArenaWaypointGraph.h"
#include "Core/CornucopiaModule.h"
#include "Algo/Reverse.h"
#include "CollisionQueryParams.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"

namespace
{
constexpr int32 HFDim = 513;
constexpr int32 MetaDim = 512;
constexpr float ArenaSizeCm = 102400.0f;

float SampleHeightfieldBilinear(const TArray<float>& HeightfieldCm513, float WorldX, float WorldY)
{
	if (HeightfieldCm513.Num() != HFDim * HFDim)
	{
		return 0.0f;
	}
	const float U =
	    FMath::Clamp((WorldX + UArenaWaypointGraph::ArenaHalfExtentCm) / ArenaSizeCm, 0.0f, 1.0f) * (HFDim - 1);
	const float V =
	    FMath::Clamp((WorldY + UArenaWaypointGraph::ArenaHalfExtentCm) / ArenaSizeCm, 0.0f, 1.0f) * (HFDim - 1);
	const int32 X0 = FMath::Clamp(FMath::FloorToInt(U), 0, HFDim - 1);
	const int32 Y0 = FMath::Clamp(FMath::FloorToInt(V), 0, HFDim - 1);
	const int32 X1 = FMath::Min(X0 + 1, HFDim - 1);
	const int32 Y1 = FMath::Min(Y0 + 1, HFDim - 1);
	const float Fx = U - static_cast<float>(X0);
	const float Fy = V - static_cast<float>(Y0);

	const float H00 = HeightfieldCm513[Y0 * HFDim + X0];
	const float H10 = HeightfieldCm513[Y0 * HFDim + X1];
	const float H01 = HeightfieldCm513[Y1 * HFDim + X0];
	const float H11 = HeightfieldCm513[Y1 * HFDim + X1];

	return FMath::Lerp(FMath::Lerp(H00, H10, Fx), FMath::Lerp(H01, H11, Fx), Fy);
}
} // namespace

FIntPoint UArenaWaypointGraph::WorldToGridCoord(const FVector& WorldLocation)
{
	const float NormX = (WorldLocation.X + ArenaHalfExtentCm) / CellSpacingCm;
	const float NormY = (WorldLocation.Y + ArenaHalfExtentCm) / CellSpacingCm;
	return FIntPoint(FMath::Clamp(FMath::FloorToInt(NormX), 0, GraphResolution - 1),
	                 FMath::Clamp(FMath::FloorToInt(NormY), 0, GraphResolution - 1));
}

FVector UArenaWaypointGraph::GridCoordToWorldXY(const FIntPoint& Coord)
{
	const float WorldX = -ArenaHalfExtentCm + (static_cast<float>(Coord.X) + 0.5f) * CellSpacingCm;
	const float WorldY = -ArenaHalfExtentCm + (static_cast<float>(Coord.Y) + 0.5f) * CellSpacingCm;
	return FVector(WorldX, WorldY, 0.0f);
}

bool UArenaWaypointGraph::BuildAndValidatePostCollisionCook(UWorld* World, const TArray<float>& HeightfieldCm513,
                                                            const TArray<float>& WaterDepthCm512,
                                                            const TArray<uint8>& BiomeGrid512, float MaxSlopeDeg,
                                                            float MaxWaterCm)
{
	const double StartTimeSec = FPlatformTime::Seconds();

	Nodes.Reset();
	Nodes.SetNum(GraphResolution * GraphResolution);
	TotalWalkableNodes = 0;
	ReachableNodeCount = 0;
	PhysicsTraceHitCount = 0;
	bIsValidated = false;

	FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(CornucopiaWaypointBake), /*bTraceComplex=*/true);
	TraceParams.bReturnPhysicalMaterial = false;

	const bool bHasPhysicsWorld = (World != nullptr && World->GetPhysicsScene() != nullptr);
	int32 PhysicsTraceHits = 0;

	// Step 1: Sample all 32x32 nodes against cooked Chaos terrain collision (ECC_WorldStatic).
	for (int32 Y = 0; Y < GraphResolution; ++Y)
	{
		for (int32 X = 0; X < GraphResolution; ++X)
		{
			const int32 Idx = GridCoordToIndex(X, Y);
			FArenaWaypointNode& Node = Nodes[Idx];
			Node.NodeIndex = Idx;
			Node.GridCoord = FIntPoint(X, Y);

			const FVector CenterXY = GridCoordToWorldXY(Node.GridCoord);
			const int32 MetaX = FMath::Clamp(X * 16 + 8, 0, MetaDim - 1);
			const int32 MetaY = FMath::Clamp(Y * 16 + 8, 0, MetaDim - 1);
			const int32 MetaIdx = MetaY * MetaDim + MetaX;

			Node.WaterDepthCm = WaterDepthCm512.IsValidIndex(MetaIdx) ? WaterDepthCm512[MetaIdx] : 0.0f;
			Node.Biome = BiomeGrid512.IsValidIndex(MetaIdx) ? static_cast<EBiomeArchetype>(BiomeGrid512[MetaIdx])
			                                                : EBiomeArchetype::DensePineForest;

			bool bGotSurface = false;
			if (World)
			{
				FHitResult Hit;
				const FVector TraceStart(CenterXY.X, CenterXY.Y, 25000.0f);
				const FVector TraceEnd(CenterXY.X, CenterXY.Y, -25000.0f);
				if (World->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, ECC_WorldStatic, TraceParams))
				{
					Node.WorldLocation = Hit.ImpactPoint;
					const float UpDot = static_cast<float>(FMath::Clamp(
					    FVector::DotProduct(Hit.ImpactNormal.GetSafeNormal(), FVector::UpVector), -1.0, 1.0));
					Node.SlopeDegrees = FMath::RadiansToDegrees(FMath::Acos(UpDot));
					bGotSurface = true;
					++PhysicsTraceHits;
				}
			}

			if (!bGotSurface)
			{
				// Fallback to exact heightfield derivative if world has no physics scene (e.g., headless unit test).
				const float H = SampleHeightfieldBilinear(HeightfieldCm513, CenterXY.X, CenterXY.Y);
				const float HxR = SampleHeightfieldBilinear(HeightfieldCm513, CenterXY.X + 200.0f, CenterXY.Y);
				const float HxL = SampleHeightfieldBilinear(HeightfieldCm513, CenterXY.X - 200.0f, CenterXY.Y);
				const float HyU = SampleHeightfieldBilinear(HeightfieldCm513, CenterXY.X, CenterXY.Y + 200.0f);
				const float HyD = SampleHeightfieldBilinear(HeightfieldCm513, CenterXY.X, CenterXY.Y - 200.0f);
				const FVector Normal = FVector(-(HxR - HxL) / 400.0f, -(HyU - HyD) / 400.0f, 1.0f).GetSafeNormal();
				Node.WorldLocation = FVector(CenterXY.X, CenterXY.Y, H);
				Node.SlopeDegrees = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Normal.Z, -1.0f, 1.0f)));
			}

			Node.bWalkable = (Node.SlopeDegrees <= MaxSlopeDeg) && (Node.WaterDepthCm <= MaxWaterCm);
			Node.bReachableFromCenter = false;
			if (Node.bWalkable)
			{
				++TotalWalkableNodes;
			}
		}
	}

	PhysicsTraceHitCount = PhysicsTraceHits;

	// If a live physics scene exists, 0 ECC_WorldStatic hits indicates broken terrain collision or inverted winding;
	// refuse to mask the defect behind the analytical heightfield fallback.
	if (bHasPhysicsWorld && PhysicsTraceHits == 0)
	{
		const double ElapsedMs = (FPlatformTime::Seconds() - StartTimeSec) * 1000.0;
		UE_LOG(LogCornucopia, Error,
		       TEXT("UArenaWaypointGraph validation FAILED in %.2f ms: TraceHits=0/%d against ECC_WorldStatic! "
		            "Terrain collision is missing, disabled, or triangle winding is inverted. Refusing analytical "
		            "fallback."),
		       ElapsedMs, Nodes.Num());
		bIsValidated = false;
		return false;
	}

	if (bHasPhysicsWorld && PhysicsTraceHits < Nodes.Num())
	{
		UE_LOG(LogCornucopia, Warning,
		       TEXT("UArenaWaypointGraph partial collision hits: TraceHits=%d/%d (missing %d nodes)"), PhysicsTraceHits,
		       Nodes.Num(), Nodes.Num() - PhysicsTraceHits);
	}

	// Step 2: Connect 8-way walkable neighbors with edge slope validation.
	static constexpr int32 Offsets[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}};

	const float MaxEdgeTan = FMath::Tan(FMath::DegreesToRadians(MaxSlopeDeg));

	for (int32 Y = 0; Y < GraphResolution; ++Y)
	{
		for (int32 X = 0; X < GraphResolution; ++X)
		{
			const int32 Idx = GridCoordToIndex(X, Y);
			FArenaWaypointNode& Node = Nodes[Idx];
			if (!Node.bWalkable)
			{
				continue;
			}

			Node.Neighbors.Reserve(8);
			for (int32 Dir = 0; Dir < 8; ++Dir)
			{
				const int32 NX = X + Offsets[Dir][0];
				const int32 NY = Y + Offsets[Dir][1];
				if (NX < 0 || NX >= GraphResolution || NY < 0 || NY >= GraphResolution)
				{
					continue;
				}

				const int32 NIdx = GridCoordToIndex(NX, NY);
				const FArenaWaypointNode& Neighbor = Nodes[NIdx];
				if (!Neighbor.bWalkable)
				{
					continue;
				}

				const float DistXY = static_cast<float>(FVector::Dist2D(Node.WorldLocation, Neighbor.WorldLocation));
				const float DeltaZ = static_cast<float>(FMath::Abs(Neighbor.WorldLocation.Z - Node.WorldLocation.Z));
				if (DistXY > KINDA_SMALL_NUMBER && (DeltaZ / DistXY) <= MaxEdgeTan)
				{
					Node.Neighbors.Add(NIdx);
				}
			}
		}
	}

	// Step 3: BFS flood-fill from Cornucopia center (0,0) -> grid coord (16, 16).
	const FIntPoint CenterCoord = WorldToGridCoord(FVector::ZeroVector);
	CenterNodeIndex = GridCoordToIndex(CenterCoord.X, CenterCoord.Y);

	// Ensure center seed node is walkable; if slightly offset, snap to nearest walkable cell within 2 rings.
	if (!Nodes[CenterNodeIndex].bWalkable)
	{
		float BestDistSq = TNumericLimits<float>::Max();
		for (int32 DY = -2; DY <= 2; ++DY)
		{
			for (int32 DX = -2; DX <= 2; ++DX)
			{
				const int32 CX = FMath::Clamp(CenterCoord.X + DX, 0, GraphResolution - 1);
				const int32 CY = FMath::Clamp(CenterCoord.Y + DY, 0, GraphResolution - 1);
				const int32 CandidateIdx = GridCoordToIndex(CX, CY);
				if (Nodes[CandidateIdx].bWalkable)
				{
					const float DistSq = static_cast<float>(
					    FVector::DistSquared2D(Nodes[CandidateIdx].WorldLocation, FVector::ZeroVector));
					if (DistSq < BestDistSq)
					{
						BestDistSq = DistSq;
						CenterNodeIndex = CandidateIdx;
					}
				}
			}
		}
	}

	TArray<int32> Queue;
	Queue.Reserve(GraphResolution * GraphResolution);

	if (Nodes.IsValidIndex(CenterNodeIndex) && Nodes[CenterNodeIndex].bWalkable)
	{
		Nodes[CenterNodeIndex].bReachableFromCenter = true;
		Queue.Add(CenterNodeIndex);
		int32 Head = 0;

		while (Head < Queue.Num())
		{
			const int32 CurrentIdx = Queue[Head++];
			++ReachableNodeCount;

			for (const int32 NeighborIdx : Nodes[CurrentIdx].Neighbors)
			{
				if (!Nodes[NeighborIdx].bReachableFromCenter)
				{
					Nodes[NeighborIdx].bReachableFromCenter = true;
					Queue.Add(NeighborIdx);
				}
			}
		}
	}

	bIsValidated = true;
	const double ElapsedMs = (FPlatformTime::Seconds() - StartTimeSec) * 1000.0;

	UE_LOG(LogCornucopia, Log,
	       TEXT("UArenaWaypointGraph validated post-collision-cook in %.2f ms | TraceHits=%d/%d | Walkable=%d | "
	            "Reachable=%d | Isolated=%d"),
	       ElapsedMs, PhysicsTraceHits, Nodes.Num(), TotalWalkableNodes, ReachableNodeCount,
	       GetUnreachableIslandNodeCount());

	return ReachableNodeCount > 0;
}

bool UArenaWaypointGraph::IsConnectedToCenter(const FVector& WorldLocation) const
{
	if (!bIsValidated || Nodes.Num() != GraphResolution * GraphResolution)
	{
		return false;
	}

	const FIntPoint Coord = WorldToGridCoord(WorldLocation);
	const int32 Idx = GridCoordToIndex(Coord.X, Coord.Y);
	return Nodes.IsValidIndex(Idx) && Nodes[Idx].bReachableFromCenter;
}

int32 UArenaWaypointGraph::FindNearestReachableNode(const FVector& WorldLocation) const
{
	if (!bIsValidated || Nodes.Num() != GraphResolution * GraphResolution)
	{
		return INDEX_NONE;
	}

	const FIntPoint StartCoord = WorldToGridCoord(WorldLocation);
	const int32 DirectIdx = GridCoordToIndex(StartCoord.X, StartCoord.Y);
	if (Nodes.IsValidIndex(DirectIdx) && Nodes[DirectIdx].bReachableFromCenter)
	{
		return DirectIdx;
	}

	int32 BestIdx = INDEX_NONE;
	float BestDistSq = TNumericLimits<float>::Max();
	for (const FArenaWaypointNode& Node : Nodes)
	{
		if (!Node.bReachableFromCenter)
		{
			continue;
		}
		const float DistSq = static_cast<float>(FVector::DistSquared2D(Node.WorldLocation, WorldLocation));
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			BestIdx = Node.NodeIndex;
		}
	}
	return BestIdx;
}

bool UArenaWaypointGraph::FindPath(const FVector& StartWorld, const FVector& GoalWorld,
                                   TArray<FVector>& OutWaypoints) const
{
	OutWaypoints.Reset();
	if (!bIsValidated)
	{
		return false;
	}

	const int32 StartIdx = FindNearestReachableNode(StartWorld);
	const int32 GoalIdx = FindNearestReachableNode(GoalWorld);
	if (StartIdx == INDEX_NONE || GoalIdx == INDEX_NONE)
	{
		return false;
	}

	if (StartIdx == GoalIdx)
	{
		OutWaypoints.Add(Nodes[GoalIdx].WorldLocation);
		return true;
	}

	const int32 NumNodes = Nodes.Num();
	TArray<float> GScore;
	GScore.Init(TNumericLimits<float>::Max(), NumNodes);
	TArray<int32> CameFrom;
	CameFrom.Init(INDEX_NONE, NumNodes);
	TArray<uint8> Closed;
	Closed.Init(0, NumNodes);

	// Simple binary-heap-backed A* over 1024 nodes (<0.1 ms).
	struct FOpenEntry
	{
		int32 NodeIdx;
		float FScore;
		bool operator<(const FOpenEntry& Other) const { return FScore < Other.FScore; }
	};

	TArray<FOpenEntry> OpenHeap;
	OpenHeap.Reserve(128);

	GScore[StartIdx] = 0.0f;
	OpenHeap.HeapPush(
	    {StartIdx, static_cast<float>(FVector::Dist2D(Nodes[StartIdx].WorldLocation, Nodes[GoalIdx].WorldLocation))});

	while (OpenHeap.Num() > 0)
	{
		FOpenEntry Current;
		OpenHeap.HeapPop(Current);

		if (Closed[Current.NodeIdx])
		{
			continue;
		}
		Closed[Current.NodeIdx] = 1;

		if (Current.NodeIdx == GoalIdx)
		{
			TArray<FVector> Reversed;
			int32 TraceIdx = GoalIdx;
			while (TraceIdx != INDEX_NONE)
			{
				Reversed.Add(Nodes[TraceIdx].WorldLocation);
				TraceIdx = CameFrom[TraceIdx];
			}
			Algo::Reverse(Reversed);
			OutWaypoints = MoveTemp(Reversed);
			return true;
		}

		const FArenaWaypointNode& CurrentNode = Nodes[Current.NodeIdx];
		for (const int32 NeighborIdx : CurrentNode.Neighbors)
		{
			if (Closed[NeighborIdx] || !Nodes[NeighborIdx].bReachableFromCenter)
			{
				continue;
			}

			const float StepCost =
			    static_cast<float>(FVector::Dist2D(CurrentNode.WorldLocation, Nodes[NeighborIdx].WorldLocation));
			const float TentativeG = GScore[Current.NodeIdx] + StepCost;
			if (TentativeG < GScore[NeighborIdx])
			{
				CameFrom[NeighborIdx] = Current.NodeIdx;
				GScore[NeighborIdx] = TentativeG;
				const float H =
				    static_cast<float>(FVector::Dist2D(Nodes[NeighborIdx].WorldLocation, Nodes[GoalIdx].WorldLocation));
				OpenHeap.HeapPush({NeighborIdx, TentativeG + H});
			}
		}
	}

	return false;
}

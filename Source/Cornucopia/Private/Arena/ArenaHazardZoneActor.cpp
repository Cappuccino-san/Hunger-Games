#include "Arena/ArenaHazardZoneActor.h"
#include "Arena/ArenaGeneratorSubsystem.h"
#include "Arena/ArenaWaypointGraph.h"
#include "Character/TributeCharacter.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaModule.h"
#include "Core/CornucopiaRNGSubsystem.h"
#include "Core/CornucopiaTelemetrySubsystem.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"

namespace
{
int32 DeriveZoneCenterSeed(int32 InMatchSeed)
{
	const uint64 BaseSeed = static_cast<uint64>(
	    static_cast<uint32>(UCornucopiaRNGSubsystem::DeriveChannelSeed(InMatchSeed, ECornucopiaRNGChannel::Gamemaker)));
	uint64 Z = BaseSeed ^ 0x5A0E71F3C9B24D17ULL;
	Z = (Z ^ (Z >> 30)) * 0xBF58476D1CE4E5B9ULL;
	Z = (Z ^ (Z >> 27)) * 0x94D049BB133111EBULL;
	Z = Z ^ (Z >> 31);
	return static_cast<int32>(Z & 0x7FFFFFFFU);
}

TArray<FZonePhaseRow> BuildVerbatimFallbackZonePhases(EMatchMode InMode)
{
	TArray<FZonePhaseRow> Out;
	Out.Reserve(6);

	auto AddPhase = [&Out, InMode](int32 Idx, float StartT, float EndT, float StartR, float EndR, float EdgeDps)
	{
		FZonePhaseRow Row;
		Row.MatchMode = InMode;
		Row.PhaseIndex = Idx;
		Row.StartTimeSeconds = StartT;
		Row.EndTimeSeconds = EndT;
		Row.StartRadiusMeters = StartR;
		Row.EndRadiusMeters = EndR;
		Row.EdgeDamagePerSecond = EdgeDps;
		Out.Add(Row);
	};

	if (InMode == EMatchMode::QuarterQuell48)
	{
		AddPhase(0, 0.0f, 60.0f, 512.0f, 512.0f, 0.0f);
		AddPhase(1, 60.0f, 200.0f, 512.0f, 380.0f, 3.5f);
		AddPhase(2, 200.0f, 390.0f, 380.0f, 230.0f, 6.5f);
		AddPhase(3, 390.0f, 600.0f, 230.0f, 120.0f, 11.0f);
		AddPhase(4, 600.0f, 820.0f, 120.0f, 45.0f, 18.0f);
		AddPhase(5, 820.0f, 1080.0f, 45.0f, 0.0f, 35.0f);
	}
	else
	{
		AddPhase(0, 0.0f, 60.0f, 512.0f, 512.0f, 0.0f);
		AddPhase(1, 60.0f, 240.0f, 512.0f, 420.0f, 2.0f);
		AddPhase(2, 240.0f, 450.0f, 420.0f, 280.0f, 4.5f);
		AddPhase(3, 450.0f, 660.0f, 280.0f, 150.0f, 8.0f);
		AddPhase(4, 660.0f, 870.0f, 150.0f, 55.0f, 14.0f);
		AddPhase(5, 870.0f, 1080.0f, 55.0f, 0.0f, 25.0f);
	}
	return Out;
}

bool ParseZonePhasesFromCSV(EMatchMode InMode, TArray<FZonePhaseRow>& OutRows)
{
	const FString CsvPath = FPaths::Combine(FPaths::ProjectDir(), TEXT("Data/Tables/DT_ZonePhases.csv"));
	FString FileText;
	if (!FFileHelper::LoadFileToString(FileText, *CsvPath))
	{
		return false;
	}

	TArray<FString> Lines;
	FileText.ParseIntoArrayLines(Lines, /*bCullEmpty=*/true);
	if (Lines.Num() <= 1)
	{
		return false;
	}

	const FString ModeToken = (InMode == EMatchMode::QuarterQuell48) ? TEXT("QuarterQuell48") : TEXT("Standard24");
	OutRows.Reset();

	for (int32 i = 1; i < Lines.Num(); ++i)
	{
		TArray<FString> Cols;
		Lines[i].ParseIntoArray(Cols, TEXT(","), /*bCullEmpty=*/false);
		if (Cols.Num() < 8)
		{
			continue;
		}
		if (!Cols[1].TrimStartAndEnd().Equals(ModeToken, ESearchCase::IgnoreCase))
		{
			continue;
		}

		FZonePhaseRow Row;
		Row.MatchMode = InMode;
		Row.PhaseIndex = FCString::Atoi(*Cols[2]);
		Row.StartTimeSeconds = FCString::Atof(*Cols[3]);
		Row.EndTimeSeconds = FCString::Atof(*Cols[4]);
		Row.StartRadiusMeters = FCString::Atof(*Cols[5]);
		Row.EndRadiusMeters = FCString::Atof(*Cols[6]);
		Row.EdgeDamagePerSecond = FCString::Atof(*Cols[7]);
		OutRows.Add(Row);
	}

	OutRows.Sort([](const FZonePhaseRow& A, const FZonePhaseRow& B) { return A.PhaseIndex < B.PhaseIndex; });
	return OutRows.Num() >= 2;
}
} // namespace

AArenaHazardZoneActor::AArenaHazardZoneActor()
{
	PrimaryActorTick.bCanEverTick = true;

	RootScene = CreateDefaultSubobject<USceneComponent>(TEXT("RootScene"));
	SetRootComponent(RootScene);

	HazardWallMesh = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("HazardWallMesh"));
	HazardWallMesh->SetupAttachment(RootScene);
	HazardWallMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HazardWallMesh->SetCanEverAffectNavigation(false);
	HazardWallMesh->SetCastShadow(false);
	HazardWallMesh->SetGenerateOverlapEvents(false);
}

TArray<FZonePhaseRow> AArenaHazardZoneActor::LoadZonePhasesForMode(EMatchMode InMode)
{
	TArray<FZonePhaseRow> Result;

	// 1. Try imported UDataTable asset first
	static const FSoftObjectPath ZoneTablePath(TEXT("/Game/Cornucopia/Data/DT_ZonePhases.DT_ZonePhases"));
	if (FPackageName::DoesPackageExist(ZoneTablePath.GetLongPackageName()))
	{
		if (const UDataTable* Table = Cast<UDataTable>(ZoneTablePath.TryLoad()))
		{
			TArray<FZonePhaseRow*> AllRows;
			Table->GetAllRows<FZonePhaseRow>(TEXT("LoadZonePhasesForMode"), AllRows);
			for (const FZonePhaseRow* Row : AllRows)
			{
				if (Row && Row->MatchMode == InMode)
				{
					Result.Add(*Row);
				}
			}
			Result.Sort([](const FZonePhaseRow& A, const FZonePhaseRow& B) { return A.PhaseIndex < B.PhaseIndex; });
			if (Result.Num() >= 2)
			{
				return Result;
			}
		}
	}

	// 2. Fallback to raw Data/Tables/DT_ZonePhases.csv
	if (ParseZonePhasesFromCSV(InMode, Result))
	{
		return Result;
	}

	// 3. Verbatim §2.3 C++ fallback
	return BuildVerbatimFallbackZonePhases(InMode);
}

AArenaHazardZoneActor* AArenaHazardZoneActor::FindActiveHazardZone(const UWorld* World)
{
	if (!World)
	{
		return nullptr;
	}

	for (TActorIterator<AArenaHazardZoneActor> It(const_cast<UWorld*>(World)); It; ++It)
	{
		if (IsValid(*It))
		{
			return *It;
		}
	}
	return nullptr;
}

void AArenaHazardZoneActor::BeginPlay()
{
	Super::BeginPlay();

	if (!bInitialized)
	{
		int32 Seed = 1001;
		EMatchMode Mode = EMatchMode::Standard24;
		if (const UWorld* World = GetWorld())
		{
			if (const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
			{
				Seed = GS->GetMatchSeed();
				Mode = GS->GetMatchMode();
			}
		}
		InitializeForMatch(Seed, Mode);
	}
}

void AArenaHazardZoneActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearAllHazardOverlaps();
	Super::EndPlay(EndPlayReason);
}

void AArenaHazardZoneActor::InitializeForMatch(int32 InMatchSeed, EMatchMode InMode)
{
	MatchSeed = InMatchSeed;
	MatchMode = InMode;
	ZonePhases = LoadZonePhasesForMode(InMode);
	bUsingManualTimeOverride = false;
	ManualTimeOverrideSeconds = 0.0f;
	DamagePulseAccumulator = 0.0f;
	LastLoggedPhaseIndex = INDEX_NONE;

	SelectDeterministicFinalRingCenter(MatchSeed);
	BuildProceduralBoundaryWallMesh();

	bInitialized = true;

	float InitialZoneTime = 0.0f;
	if (const UWorld* World = GetWorld())
	{
		if (const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
		{
			InitialZoneTime = FMath::Max(0.0f, GS->GetMatchClockSeconds() + PodiumDurationOffsetSeconds);
		}
	}
	EvaluateZoneAtTime(InitialZoneTime, /*bLogTransitions=*/false);

	UE_LOG(LogCornucopia, Log,
	       TEXT("AArenaHazardZoneActor initialized: Seed=%d Mode=%s Phases=%d FinalRing=(%.1f m, %.1f m)"), MatchSeed,
	       MatchMode == EMatchMode::QuarterQuell48 ? TEXT("QuarterQuell48") : TEXT("Standard24"), ZonePhases.Num(),
	       FinalRingCenter.X * 0.01f, FinalRingCenter.Y * 0.01f);
}

void AArenaHazardZoneActor::SelectDeterministicFinalRingCenter(int32 InMatchSeed)
{
	FRandomStream ZoneRng(DeriveZoneCenterSeed(InMatchSeed));
	FinalRingCenter = FVector::ZeroVector;
	CurrentSafeCenter = FVector::ZeroVector;

	const UWorld* World = GetWorld();
	const UArenaGeneratorSubsystem* ArenaGen = World ? World->GetSubsystem<UArenaGeneratorSubsystem>() : nullptr;
	const UArenaWaypointGraph* WaypointGraph = ArenaGen ? ArenaGen->GetWaypointGraph() : nullptr;

	// Sample up to 32 candidate final ring centers within [90 m .. 240 m] of arena center, preferring dry,
	// gentle-slope, center-connected walkable terrain so the sudden-death finale never lands in deep water or cliffs.
	constexpr float MinFinalDistCm = 9000.0f;
	constexpr float MaxFinalDistCm = 24000.0f;

	for (int32 Attempt = 0; Attempt < 32; ++Attempt)
	{
		const float AngleRad = ZoneRng.FRandRange(0.0f, UE_TWO_PI);
		const float DistCm = ZoneRng.FRandRange(MinFinalDistCm, MaxFinalDistCm);
		const float WX = FMath::Cos(AngleRad) * DistCm;
		const float WY = FMath::Sin(AngleRad) * DistCm;

		if (ArenaGen && !ArenaGen->GetTerrainChunks().IsEmpty())
		{
			const float WaterDepth = ArenaGen->SampleWaterDepthAtWorldXY(WX, WY);
			const float SlopeDeg = ArenaGen->SampleSlopeDegreesAtWorldXY(WX, WY);
			const float GroundZ = ArenaGen->SampleHeightAtWorldXY(WX, WY);
			const FVector Candidate(WX, WY, GroundZ);

			const bool bDryAndFlat = (WaterDepth <= 1.0f) && (SlopeDeg <= 24.0f);
			const bool bConnected =
			    (!WaypointGraph || !WaypointGraph->IsValidated() || WaypointGraph->IsConnectedToCenter(Candidate));

			if (bDryAndFlat && bConnected)
			{
				FinalRingCenter = Candidate;
				return;
			}
		}
		else
		{
			// Minimal headless world without cooked terrain chunks: accept first deterministic point
			FinalRingCenter = FVector(WX, WY, 0.0f);
			return;
		}
	}

	// Deterministic safe fallback to Cornucopia clearing center
	if (ArenaGen && !ArenaGen->GetTerrainChunks().IsEmpty())
	{
		FinalRingCenter = FVector(0.0f, 0.0f, ArenaGen->SampleHeightAtWorldXY(0.0f, 0.0f));
	}
}

void AArenaHazardZoneActor::BuildProceduralBoundaryWallMesh()
{
	if (!HazardWallMesh)
	{
		return;
	}

	// Build an open-ended 64-segment unit-radius (100 cm) vertical curtain cylinder >= 250 m tall
	// (Z = -6000 cm to +26000 cm -> 320 m total height) plus a bright ground-contact ring strip (MatID 1)
	// so the shrinking storm barrier is unmistakably visible from anywhere in the arena (inside & outside).
	// Scaled dynamically every tick by (CurrentSafeRadiusMeters, CurrentSafeRadiusMeters, 1.0).
	UE::Geometry::FDynamicMesh3 WallMesh;
	WallMesh.EnableAttributes();
	WallMesh.Attributes()->EnablePrimaryColors();
	WallMesh.Attributes()->EnableMaterialID();

	constexpr int32 NumSides = 64;
	constexpr double UnitRadiusCm = 100.0;
	constexpr double BottomZ = -6000.0;
	constexpr double GroundBandBotZ = -500.0;
	constexpr double GroundBandTopZ = 750.0;
	constexpr double TopZ = 26000.0;

	TArray<int32> BotVerts;
	TArray<int32> TopVerts;
	TArray<int32> RingBotVerts;
	TArray<int32> RingTopVerts;
	TArray<int32> FlangeInnerVerts;
	TArray<int32> FlangeOuterVerts;
	BotVerts.Reserve(NumSides);
	TopVerts.Reserve(NumSides);
	RingBotVerts.Reserve(NumSides);
	RingTopVerts.Reserve(NumSides);
	FlangeInnerVerts.Reserve(NumSides);
	FlangeOuterVerts.Reserve(NumSides);

	for (int32 i = 0; i < NumSides; ++i)
	{
		const double Angle = (static_cast<double>(i) / static_cast<double>(NumSides)) * UE_DOUBLE_TWO_PI;
		const double CosA = FMath::Cos(Angle);
		const double SinA = FMath::Sin(Angle);
		const double X = CosA * UnitRadiusCm;
		const double Y = SinA * UnitRadiusCm;
		BotVerts.Add(WallMesh.AppendVertex(FVector3d(X, Y, BottomZ)));
		TopVerts.Add(WallMesh.AppendVertex(FVector3d(X, Y, TopZ)));
		RingBotVerts.Add(
		    WallMesh.AppendVertex(FVector3d(CosA * (UnitRadiusCm - 0.5), SinA * (UnitRadiusCm - 0.5), GroundBandBotZ)));
		RingTopVerts.Add(
		    WallMesh.AppendVertex(FVector3d(CosA * (UnitRadiusCm - 0.5), SinA * (UnitRadiusCm - 0.5), GroundBandTopZ)));
		FlangeInnerVerts.Add(
		    WallMesh.AppendVertex(FVector3d(CosA * (UnitRadiusCm * 0.985), SinA * (UnitRadiusCm * 0.985), 90.0)));
		FlangeOuterVerts.Add(
		    WallMesh.AppendVertex(FVector3d(CosA * (UnitRadiusCm * 1.015), SinA * (UnitRadiusCm * 1.015), 90.0)));
	}

	UE::Geometry::FDynamicMeshNormalOverlay* Normals = WallMesh.Attributes()->PrimaryNormals();
	UE::Geometry::FDynamicMeshUVOverlay* UVs = WallMesh.Attributes()->PrimaryUV();
	UE::Geometry::FDynamicMeshColorOverlay* Colors = WallMesh.Attributes()->PrimaryColors();
	UE::Geometry::FDynamicMeshMaterialAttribute* MatAttr = WallMesh.Attributes()->GetMaterialID();

	const FVector4f WallTint = (MatchMode == EMatchMode::QuarterQuell48) ? FVector4f(0.76f, 0.14f, 0.96f, 1.0f)
	                                                                     : FVector4f(0.96f, 0.12f, 0.42f, 1.0f);

	auto EmitTri = [&](int32 A, int32 B, int32 C, const FVector3f& N, int32 MatID)
	{
		const int32 Tri = WallMesh.AppendTriangle(A, B, C);
		if (Tri < 0)
		{
			return;
		}
		const int32 N0 = Normals->AppendElement(N);
		const int32 N1 = Normals->AppendElement(N);
		const int32 N2 = Normals->AppendElement(N);
		Normals->SetTriangle(Tri, UE::Geometry::FIndex3i(N0, N1, N2));

		const int32 U0 = UVs->AppendElement(FVector2f(0.0f, 0.0f));
		const int32 U1 = UVs->AppendElement(FVector2f(1.0f, 0.0f));
		const int32 U2 = UVs->AppendElement(FVector2f(0.5f, 1.0f));
		UVs->SetTriangle(Tri, UE::Geometry::FIndex3i(U0, U1, U2));

		const int32 C0 = Colors->AppendElement(WallTint);
		const int32 C1 = Colors->AppendElement(WallTint);
		const int32 C2 = Colors->AppendElement(WallTint);
		Colors->SetTriangle(Tri, UE::Geometry::FIndex3i(C0, C1, C2));

		if (MatAttr)
		{
			MatAttr->SetValue(Tri, MatID);
		}
	};

	for (int32 i = 0; i < NumSides; ++i)
	{
		const int32 Next = (i + 1) % NumSides;
		const double MidAngle = ((static_cast<double>(i) + 0.5) / static_cast<double>(NumSides)) * UE_DOUBLE_TWO_PI;
		const FVector3f InwardN(static_cast<float>(-FMath::Cos(MidAngle)), static_cast<float>(-FMath::Sin(MidAngle)),
		                        0.0f);

		// Main 320 m tall storm curtain (MatID 0)
		EmitTri(BotVerts[i], BotVerts[Next], TopVerts[Next], InwardN, 0);
		EmitTri(BotVerts[i], TopVerts[Next], TopVerts[i], InwardN, 0);

		// Bright ground-contact vertical band + horizontal ring strip (MatID 1)
		EmitTri(RingBotVerts[i], RingBotVerts[Next], RingTopVerts[Next], InwardN, 1);
		EmitTri(RingBotVerts[i], RingTopVerts[Next], RingTopVerts[i], InwardN, 1);
		EmitTri(FlangeInnerVerts[i], FlangeOuterVerts[i], FlangeOuterVerts[Next], FVector3f(0.0f, 0.0f, 1.0f), 1);
		EmitTri(FlangeInnerVerts[i], FlangeOuterVerts[Next], FlangeInnerVerts[Next], FVector3f(0.0f, 0.0f, 1.0f), 1);
	}

	HazardWallMesh->SetMesh(MoveTemp(WallMesh));

	// Dedicated two-sided unlit/emissive translucent master material (reliable visibility in PIE from inside & outside)
	UMaterialInterface* BaseMat =
	    LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Cornucopia/Materials/M_HazardEmissive.M_HazardEmissive"));
	if (!BaseMat)
	{
		BaseMat = LoadObject<UMaterialInterface>(
		    nullptr, TEXT("/Engine/EngineMaterials/Widget3DPassThrough_Translucent.Widget3DPassThrough_Translucent"));
	}
	if (BaseMat)
	{
		const FLinearColor CurtainColor = (MatchMode == EMatchMode::QuarterQuell48)
		                                      ? FLinearColor(0.76f, 0.14f, 0.96f, 1.0f)
		                                      : FLinearColor(0.96f, 0.12f, 0.42f, 1.0f);
		const FLinearColor RingColor = (MatchMode == EMatchMode::QuarterQuell48)
		                                   ? FLinearColor(0.94f, 0.35f, 1.00f, 1.0f)
		                                   : FLinearColor(1.00f, 0.24f, 0.56f, 1.0f);

		HazardWallMaterial = UMaterialInstanceDynamic::Create(BaseMat, this);
		if (HazardWallMaterial)
		{
			HazardWallMaterial->SetVectorParameterValue(FName(TEXT("TintColor")), CurtainColor);
			HazardWallMaterial->SetScalarParameterValue(FName(TEXT("EmissiveStrength")), 5.5f);
			HazardWallMaterial->SetScalarParameterValue(FName(TEXT("Opacity")), 0.40f);
			HazardWallMesh->SetMaterial(0, HazardWallMaterial);
		}

		HazardGroundRingMaterial = UMaterialInstanceDynamic::Create(BaseMat, this);
		if (HazardGroundRingMaterial)
		{
			HazardGroundRingMaterial->SetVectorParameterValue(FName(TEXT("TintColor")), RingColor);
			HazardGroundRingMaterial->SetScalarParameterValue(FName(TEXT("EmissiveStrength")), 10.0f);
			HazardGroundRingMaterial->SetScalarParameterValue(FName(TEXT("Opacity")), 0.78f);
			HazardWallMesh->SetMaterial(1, HazardGroundRingMaterial);
		}
	}
}

void AArenaHazardZoneActor::UpdateBoundaryWallTransform()
{
	if (!HazardWallMesh)
	{
		return;
	}

	const bool bShowWall = (CurrentSafeRadiusMeters > 0.25f);
	HazardWallMesh->SetVisibility(bShowWall);
	if (bShowWall)
	{
		SetActorLocation(CurrentSafeCenter);
		HazardWallMesh->SetRelativeScale3D(FVector(CurrentSafeRadiusMeters, CurrentSafeRadiusMeters, 1.0f));
	}
}

void AArenaHazardZoneActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bInitialized || DeltaSeconds <= 0.0f)
	{
		return;
	}

	UWorld* World = GetWorld();
	const ACornucopiaGameState* GS = World ? World->GetGameState<ACornucopiaGameState>() : nullptr;
	if (GS && GS->GetMatchPhase() == EMatchPhase::MatchEnded)
	{
		ClearAllHazardOverlaps();
		return;
	}
	if (MatchMode == EMatchMode::ShowcaseTest || (GS && GS->GetMatchMode() == EMatchMode::ShowcaseTest))
	{
		ClearAllHazardOverlaps();
		return;
	}

	float ZoneTime = CurrentZoneTimeSeconds;
	if (bUsingManualTimeOverride)
	{
		ManualTimeOverrideSeconds += DeltaSeconds;
		ZoneTime = ManualTimeOverrideSeconds;
	}
	else if (GS && GS->GetMatchPhase() != EMatchPhase::Initializing)
	{
		// Map GameState MatchClockSeconds [-60..1020] cleanly onto DT_ZonePhases [0..1080]
		ZoneTime = FMath::Max(0.0f, GS->GetMatchClockSeconds() + PodiumDurationOffsetSeconds);
	}
	else
	{
		ZoneTime += DeltaSeconds;
	}

	EvaluateZoneAtTime(ZoneTime, /*bLogTransitions=*/true);

	DamagePulseAccumulator += DeltaSeconds;
	if (DamagePulseAccumulator >= HazardDamageTickIntervalSeconds)
	{
		const float PulseDt = DamagePulseAccumulator;
		DamagePulseAccumulator = 0.0f;
		ApplyHazardDamagePulse(PulseDt);
	}
}

void AArenaHazardZoneActor::EvaluateZoneAtTime(float ZoneTimeSeconds, bool bLogTransitions)
{
	if (ZonePhases.IsEmpty())
	{
		ZonePhases = LoadZonePhasesForMode(MatchMode);
	}

	CurrentZoneTimeSeconds = FMath::Max(0.0f, ZoneTimeSeconds);

	// Locate active phase row in DT_ZonePhases
	const FZonePhaseRow* ActivePhase = &ZonePhases.Last();
	for (const FZonePhaseRow& Phase : ZonePhases)
	{
		if (CurrentZoneTimeSeconds < Phase.EndTimeSeconds || Phase.PhaseIndex == ZonePhases.Last().PhaseIndex)
		{
			ActivePhase = &Phase;
			break;
		}
	}

	const int32 PrevPhaseIdx = CurrentPhaseIndex;
	CurrentPhaseIndex = ActivePhase->PhaseIndex;
	CurrentEdgeDPS = ActivePhase->EdgeDamagePerSecond;
	CurrentPhaseEndRadiusMeters = ActivePhase->EndRadiusMeters;

	const float PhaseDur = FMath::Max(0.01f, ActivePhase->EndTimeSeconds - ActivePhase->StartTimeSeconds);
	const float PhaseAlpha =
	    FMath::Clamp((CurrentZoneTimeSeconds - ActivePhase->StartTimeSeconds) / PhaseDur, 0.0f, 1.0f);
	CurrentSafeRadiusMeters = FMath::Lerp(ActivePhase->StartRadiusMeters, ActivePhase->EndRadiusMeters, PhaseAlpha);
	PhaseTimeRemainingSeconds = FMath::Max(0.0f, ActivePhase->EndTimeSeconds - CurrentZoneTimeSeconds);

	// Clamp cleanly to 0.0 m at or beyond the 1080 s hard cap
	if (CurrentZoneTimeSeconds >= HardMatchCapSeconds)
	{
		CurrentSafeRadiusMeters = 0.0f;
		PhaseTimeRemainingSeconds = 0.0f;
	}

	// Smoothly nest center from (0,0) -> FinalRingCenter as radius shrinks from 512 m -> 0 m
	const float CenterAlpha = FMath::Clamp(1.0f - (CurrentSafeRadiusMeters / InitialArenaRadiusMeters), 0.0f, 1.0f);
	CurrentSafeCenter = FMath::Lerp(FVector::ZeroVector, FinalRingCenter, CenterAlpha);
	if (const UWorld* World = GetWorld())
	{
		if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
		{
			if (!ArenaGen->GetTerrainChunks().IsEmpty())
			{
				CurrentSafeCenter.Z = ArenaGen->SampleHeightAtWorldXY(static_cast<float>(CurrentSafeCenter.X),
				                                                      static_cast<float>(CurrentSafeCenter.Y));
			}
		}
	}

	UpdateBoundaryWallTransform();

	// Sync GameState + emit telemetry on phase transition
	if (UWorld* World = GetWorld())
	{
		if (ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
		{
			GS->SetActiveZonePhaseIndex(CurrentPhaseIndex);
		}

		if (bLogTransitions && LastLoggedPhaseIndex != CurrentPhaseIndex)
		{
			LastLoggedPhaseIndex = CurrentPhaseIndex;

			if (UCornucopiaTelemetrySubsystem* Telemetry = World->GetSubsystem<UCornucopiaTelemetrySubsystem>())
			{
				FGamemakerTelemetryRecord Rec;
				Rec.MatchTimestampSeconds = CurrentZoneTimeSeconds;
				Rec.EventRowName =
				    FString::Printf(TEXT("ZonePhase_%d_%s"), CurrentPhaseIndex,
				                    MatchMode == EMatchMode::QuarterQuell48 ? TEXT("QQ48") : TEXT("STD24"));
				Rec.TriggerReason =
				    FString::Printf(TEXT("ZonePhaseTransition(R=%.0fm->%.0fm,DPS=%.1f)"),
				                    ActivePhase->StartRadiusMeters, ActivePhase->EndRadiusMeters, CurrentEdgeDPS);
				Rec.TargetLocation = CurrentSafeCenter;
				Telemetry->RecordZonePhaseTransition(Rec);
			}

			if (PrevPhaseIdx != CurrentPhaseIndex)
			{
				OnZonePhaseChanged.Broadcast(CurrentPhaseIndex, CurrentSafeRadiusMeters, CurrentEdgeDPS);
				UE_LOG(LogCornucopia, Log,
				       TEXT("AArenaHazardZoneActor Phase -> %d | Time=%.1f s | Radius=%.1f m -> %.1f m | EdgeDPS=%.1f"),
				       CurrentPhaseIndex, CurrentZoneTimeSeconds, CurrentSafeRadiusMeters, CurrentPhaseEndRadiusMeters,
				       CurrentEdgeDPS);
			}
		}
	}
}

bool AArenaHazardZoneActor::ForceZonePhase(int32 TargetPhaseIndex)
{
	if (ZonePhases.IsEmpty())
	{
		ZonePhases = LoadZonePhasesForMode(MatchMode);
	}

	const FZonePhaseRow* TargetRow = nullptr;
	for (const FZonePhaseRow& Row : ZonePhases)
	{
		if (Row.PhaseIndex == TargetPhaseIndex)
		{
			TargetRow = &Row;
			break;
		}
	}
	if (!TargetRow)
	{
		return false;
	}

	bUsingManualTimeOverride = true;
	ManualTimeOverrideSeconds = TargetRow->StartTimeSeconds;
	LastLoggedPhaseIndex = INDEX_NONE; // Force telemetry logging on manual phase jump
	EvaluateZoneAtTime(ManualTimeOverrideSeconds, /*bLogTransitions=*/true);
	return true;
}

int32 AArenaHazardZoneActor::ApplyHazardDamagePulse(float DeltaSeconds)
{
	UWorld* World = GetWorld();
	if (!World || DeltaSeconds <= 0.0f)
	{
		return 0;
	}

	const bool bQuarterQuell = (MatchMode == EMatchMode::QuarterQuell48);
	const float SafeRadiusCm = GetCurrentSafeRadiusCm();
	int32 AffectedTributes = 0;

	for (TActorIterator<ATributeCharacter> It(World); It; ++It)
	{
		ATributeCharacter* Tribute = *It;
		if (!IsValid(Tribute) || Tribute->IsTrainingDummy())
		{
			continue;
		}

		UTributeAbilitySystemComponent* ASC = Tribute->GetTributeAbilitySystemComponent();
		if (!ASC)
		{
			continue;
		}

		if (Tribute->IsDead() || Tribute->IsPodiumLocked())
		{
			ASC->SetHazardSourceOverlap(this, false);
			continue;
		}

		const float Dist2DCm = static_cast<float>(FVector::Dist2D(Tribute->GetActorLocation(), CurrentSafeCenter));
		const bool bOutsideSafe = (SafeRadiusCm <= 1.0f) || (Dist2DCm > SafeRadiusCm);

		if (bOutsideSafe && CurrentEdgeDPS > KINDA_SMALL_NUMBER)
		{
			ASC->SetHazardSourceOverlap(this, true);
			const float DamageAmt = CurrentEdgeDPS * DeltaSeconds;
			const float ToxicityAmt = bQuarterQuell ? (QuarterQuellEdgeToxicityPerSecond * DeltaSeconds) : 0.0f;
			ASC->ApplyDamageViaGAS(DamageAmt, CornucopiaTags::Damage_Hazard_Zone, this, this, 0.0f, 0.0f, ToxicityAmt);
			++AffectedTributes;
		}
		else
		{
			ASC->SetHazardSourceOverlap(this, false);
		}
	}

	return AffectedTributes;
}

void AArenaHazardZoneActor::ClearAllHazardOverlaps()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	for (TActorIterator<ATributeCharacter> It(World); It; ++It)
	{
		if (ATributeCharacter* Tribute = *It)
		{
			if (UTributeAbilitySystemComponent* ASC = Tribute->GetTributeAbilitySystemComponent())
			{
				ASC->SetHazardSourceOverlap(this, false);
			}
		}
	}
}

bool AArenaHazardZoneActor::IsLocationInsideSafeZone(const FVector& WorldLocation, float MarginCm) const
{
	const float EffectiveRadiusCm = FMath::Max(0.0f, GetCurrentSafeRadiusCm() - MarginCm);
	if (EffectiveRadiusCm <= KINDA_SMALL_NUMBER)
	{
		return false;
	}
	return static_cast<float>(FVector::Dist2D(WorldLocation, CurrentSafeCenter)) <= EffectiveRadiusCm;
}

float AArenaHazardZoneActor::GetSignedDistanceOutsideSafeZoneMeters(const FVector& WorldLocation) const
{
	const float DistCm = static_cast<float>(FVector::Dist2D(WorldLocation, CurrentSafeCenter));
	return (DistCm - GetCurrentSafeRadiusCm()) * 0.01f;
}

FString AArenaHazardZoneActor::FormatZoneSummary() const
{
	return FString::Printf(
	    TEXT("Zone Phase %d (%s) | T=%.1f s | R=%.1f m (-> %.0f m in %.0f s) | Center=(%.0f, %.0f)m | EdgeDPS=%.1f"),
	    CurrentPhaseIndex, MatchMode == EMatchMode::QuarterQuell48 ? TEXT("QQ48") : TEXT("STD24"),
	    CurrentZoneTimeSeconds, CurrentSafeRadiusMeters, CurrentPhaseEndRadiusMeters, PhaseTimeRemainingSeconds,
	    CurrentSafeCenter.X * 0.01f, CurrentSafeCenter.Y * 0.01f, CurrentEdgeDPS);
}

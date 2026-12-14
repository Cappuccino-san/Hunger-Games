#include "AI/TributeTrustSubsystem.h"
#include "AI/TributeAIController.h"
#include "Camera/CameraComponent.h"
#include "Character/TributeCharacter.h"
#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaModule.h"
#include "Core/CornucopiaRNGSubsystem.h"
#include "Core/CornucopiaTelemetrySubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GAS/TributeAttributeSet.h"

DECLARE_CYCLE_STAT(TEXT("TributeTrust Tick"), STAT_CornucopiaTributeTrustTick, STATGROUP_Game);

namespace
{
int32 DeriveTrustChannelSeed(int32 MatchSeed)
{
	const uint64 BaseChannelSeed = static_cast<uint64>(
	    static_cast<uint32>(UCornucopiaRNGSubsystem::DeriveChannelSeed(MatchSeed, ECornucopiaRNGChannel::AI)));
	uint64 Z = BaseChannelSeed ^ 0x54525553543033ULL; // "TRUST03" domain separation
	Z = (Z ^ (Z >> 30)) * 0xBF58476D1CE4E5B9ULL;
	Z = (Z ^ (Z >> 27)) * 0x94D049BB133111EBULL;
	Z = Z ^ (Z >> 31);
	return static_cast<int32>(Z & 0x7FFFFFFFU);
}
} // namespace

void UTributeTrustSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	TrustMatrix.Reset();
	TributePackIds.Reset();
	ActivePacks.Reset();
	RegisteredTributes.Reset();
	CachedStats = FTrustSubsystemStats{};
	MatrixDimension = 0;
	SeededMatchSeed = 1001;
	NextPackId = 1;
	TrustSimAccumulator = 0.0f;
	bMatrixInitialized = false;
	LastBetrayalWarningText.Reset();
	LastBetrayalWarningWorldTime = -100.0;
}

void UTributeTrustSubsystem::Deinitialize()
{
	TrustMatrix.Reset();
	TributePackIds.Reset();
	ActivePacks.Reset();
	RegisteredTributes.Reset();
	bMatrixInitialized = false;
	MatrixDimension = 0;
	Super::Deinitialize();
}

TStatId UTributeTrustSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UTributeTrustSubsystem, STATGROUP_Tickables);
}

const TCHAR* UTributeTrustSubsystem::AllianceEventKindToString(EAllianceEventKind Kind)
{
	switch (Kind)
	{
	case EAllianceEventKind::Formed:
		return TEXT("Formed");
	case EAllianceEventKind::Joined:
		return TEXT("Joined");
	case EAllianceEventKind::Broken:
		return TEXT("Broken");
	case EAllianceEventKind::BetrayalDamage:
		return TEXT("BetrayalDamage");
	case EAllianceEventKind::EndgameBetrayal:
		return TEXT("EndgameBetrayal");
	case EAllianceEventKind::EndgameForcedDissolution:
		return TEXT("EndgameForcedDissolution");
	default:
		return TEXT("Unknown");
	}
}

void UTributeTrustSubsystem::InitializeMatrix(int32 TributeCount, int32 MatchSeed)
{
	const int32 ClampedN = FMath::Clamp(TributeCount, 2, 128);

	int32 ResolvedSeed = MatchSeed;
	if (ResolvedSeed < 0)
	{
		ResolvedSeed = 1001;
		if (const UWorld* World = GetWorld())
		{
			if (const UGameInstance* GI = World->GetGameInstance())
			{
				if (const UCornucopiaRNGSubsystem* RNG = GI->GetSubsystem<UCornucopiaRNGSubsystem>())
				{
					ResolvedSeed = RNG->GetMatchSeed();
				}
			}
			else if (const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
			{
				ResolvedSeed = GS->GetMatchSeed();
			}
		}
	}

	MatrixDimension = ClampedN;
	SeededMatchSeed = ResolvedSeed;
	NextPackId = 1;
	TrustSimAccumulator = 0.0f;
	ActivePacks.Reset();
	CachedStats = FTrustSubsystemStats{};
	CachedStats.MatrixDimension = MatrixDimension;
	LastBetrayalWarningText.Reset();
	LastBetrayalWarningWorldTime = -100.0;

	TrustMatrix.SetNumZeroed(MatrixDimension * MatrixDimension);
	TributePackIds.Init(INDEX_NONE, MatrixDimension);

	// Deterministic isolated trust initialization via ECornucopiaRNGChannel::AI
	TrustRng.Initialize(DeriveTrustChannelSeed(SeededMatchSeed));

	for (int32 i = 0; i < MatrixDimension; ++i)
	{
		for (int32 j = 0; j < MatrixDimension; ++j)
		{
			if (i == j)
			{
				TrustMatrix[GetMatrixIndex(i, j)] = MaxTrustValue;
			}
			else
			{
				// Mild neutral-to-wary directed baseline [-0.25, +0.28], plus subtle district-pair affinity (+0.16)
				// strictly below AllianceFormationThreshold (0.65) so alliances always emerge organically in-match.
				float InitialTrust = TrustRng.FRandRange(-0.25f, 0.28f);
				if ((i / 2) == (j / 2))
				{
					InitialTrust += 0.16f;
				}
				TrustMatrix[GetMatrixIndex(i, j)] = FMath::Clamp(InitialTrust, MinTrustValue, 0.55f);
			}
		}
	}

	bMatrixInitialized = true;
	RefreshRegisteredTributesFromWorld();

	UE_LOG(LogCornucopia, Log,
	       TEXT("UTributeTrustSubsystem::InitializeMatrix READY | %dx%d (%d floats) | Seed=%d | Registered=%d"),
	       MatrixDimension, MatrixDimension, TrustMatrix.Num(), SeededMatchSeed, RegisteredTributes.Num());
}

void UTributeTrustSubsystem::RegisterTribute(ATributeCharacter* Tribute)
{
	if (!IsValid(Tribute) || Tribute->IsTrainingDummy())
	{
		return;
	}
	const int32 Id = Tribute->GetTributeId();
	if (Id >= 0)
	{
		RegisteredTributes.Add(Id, Tribute);
	}
}

void UTributeTrustSubsystem::UnregisterTribute(ATributeCharacter* Tribute)
{
	if (!Tribute)
	{
		return;
	}
	const int32 Id = Tribute->GetTributeId();
	if (TWeakObjectPtr<ATributeCharacter>* Found = RegisteredTributes.Find(Id))
	{
		if (!Found->IsValid() || Found->Get() == Tribute)
		{
			RegisteredTributes.Remove(Id);
		}
	}
}

void UTributeTrustSubsystem::RefreshRegisteredTributesFromWorld()
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	for (TActorIterator<ATributeCharacter> It(World); It; ++It)
	{
		ATributeCharacter* Char = *It;
		if (IsValid(Char) && !Char->IsTrainingDummy() && Char->GetTributeId() >= 0)
		{
			RegisteredTributes.Add(Char->GetTributeId(), Char);
		}
	}
}

ATributeCharacter* UTributeTrustSubsystem::ResolveTributeActor(int32 TributeId) const
{
	if (const TWeakObjectPtr<ATributeCharacter>* Found = RegisteredTributes.Find(TributeId))
	{
		if (Found->IsValid())
		{
			return Found->Get();
		}
	}
	return nullptr;
}

bool UTributeTrustSubsystem::IsTributeLiving(int32 TributeId) const
{
	if (!IsValidTributeId(TributeId))
	{
		return false;
	}
	if (const ATributeCharacter* Char = ResolveTributeActor(TributeId))
	{
		return !Char->IsDead();
	}
	// Headless matrix-only tests may exercise IDs without spawned pawns
	return true;
}

float UTributeTrustSubsystem::ResolveTributeRiskTolerance(int32 TributeId) const
{
	if (const ATributeCharacter* Char = ResolveTributeActor(TributeId))
	{
		if (const ATributeAIController* AICon = Cast<ATributeAIController>(Char->GetController()))
		{
			return AICon->GetRiskTolerance();
		}
	}
	return 0.50f;
}

float UTributeTrustSubsystem::ComputeTributeCombatStrength(int32 TributeId) const
{
	const ATributeCharacter* Char = ResolveTributeActor(TributeId);
	if (!IsValid(Char) || Char->IsDead())
	{
		return 0.0f;
	}

	float HealthRatio = 1.0f;
	if (const UTributeAttributeSet* Attrs = Char->GetTributeAttributeSet())
	{
		HealthRatio = FMath::Clamp(Attrs->GetHealth() / FMath::Max(1.0f, Attrs->GetMaxHealth()), 0.0f, 1.0f);
	}

	float WeaponScore = 0.20f; // Unarmed baseline
	const ECornucopiaWeaponArchetype Arch = Char->GetEquippedWeaponArchetype();
	if (Arch != ECornucopiaWeaponArchetype::Unarmed)
	{
		const FItemDataRow& WpnRow = Char->GetEquippedWeaponRow();
		WeaponScore = FMath::Clamp(WpnRow.BaseDamage / 40.0f, 0.35f, 1.40f);
		if (Char->IsRangedWeaponEquipped())
		{
			const FName AmmoId = ATributeCharacter::GetRequiredAmmoIdForArchetype(Arch);
			if (Char->GetAmmoCount(AmmoId) <= 0)
			{
				WeaponScore = 0.25f;
			}
		}
	}

	return HealthRatio * 0.65f + WeaponScore * 0.55f;
}

float UTributeTrustSubsystem::GetTrust(int32 ObserverId, int32 TargetId) const
{
	if (!bMatrixInitialized || !IsValidTributeId(ObserverId) || !IsValidTributeId(TargetId))
	{
		return 0.0f;
	}
	return TrustMatrix[GetMatrixIndex(ObserverId, TargetId)];
}

float UTributeTrustSubsystem::SetTrust(int32 ObserverId, int32 TargetId, float NewTrustValue)
{
	if (!bMatrixInitialized || !IsValidTributeId(ObserverId) || !IsValidTributeId(TargetId))
	{
		return 0.0f;
	}
	if (ObserverId == TargetId)
	{
		TrustMatrix[GetMatrixIndex(ObserverId, TargetId)] = MaxTrustValue;
		return MaxTrustValue;
	}

	const float Clamped = FMath::Clamp(NewTrustValue, MinTrustValue, MaxTrustValue);
	TrustMatrix[GetMatrixIndex(ObserverId, TargetId)] = Clamped;
	return Clamped;
}

float UTributeTrustSubsystem::ModifyTrust(int32 ObserverId, int32 TargetId, float Delta,
                                          bool bEvaluateAllianceFormation)
{
	if (!bMatrixInitialized || !IsValidTributeId(ObserverId) || !IsValidTributeId(TargetId) || ObserverId == TargetId)
	{
		return GetTrust(ObserverId, TargetId);
	}

	const float Updated = SetTrust(ObserverId, TargetId, GetTrust(ObserverId, TargetId) + Delta);

	if (bEvaluateAllianceFormation && Updated >= AllianceFormationThreshold &&
	    GetTrust(TargetId, ObserverId) >= AllianceFormationThreshold)
	{
		TryFormOrJoinAlliance(ObserverId, TargetId, TEXT("MutualTrustThreshold"));
	}

	return Updated;
}

void UTributeTrustSubsystem::RecordProximityWithoutAggression(int32 TributeA, int32 TributeB, float DurationSeconds)
{
	if (!bMatrixInitialized || !IsValidTributeId(TributeA) || !IsValidTributeId(TributeB) || TributeA == TributeB ||
	    DurationSeconds <= 0.0f)
	{
		return;
	}
	if (ResolveCurrentAliveTributeCount() <= EndgameBetrayalAliveThreshold)
	{
		return;
	}
	if (GetTrust(TributeA, TributeB) <= -0.35f || GetTrust(TributeB, TributeA) <= -0.35f)
	{
		return; // Active grudge blocks peaceful bonding
	}

	const float RiskA = ResolveTributeRiskTolerance(TributeA);
	const float RiskB = ResolveTributeRiskTolerance(TributeB);
	const float GainA = 0.065f * (1.20f - 0.50f * RiskA) * DurationSeconds;
	const float GainB = 0.065f * (1.20f - 0.50f * RiskB) * DurationSeconds;

	ModifyTrust(TributeA, TributeB, GainA, /*bEvaluateAllianceFormation=*/false);
	ModifyTrust(TributeB, TributeA, GainB, /*bEvaluateAllianceFormation=*/true);
}

void UTributeTrustSubsystem::RecordMutualThreat(int32 TributeA, int32 TributeB, int32 SharedThreatId, float Bonus)
{
	if (!bMatrixInitialized || !IsValidTributeId(TributeA) || !IsValidTributeId(TributeB) || TributeA == TributeB ||
	    SharedThreatId == TributeA || SharedThreatId == TributeB || Bonus <= 0.0f)
	{
		return;
	}
	if (ResolveCurrentAliveTributeCount() <= EndgameBetrayalAliveThreshold)
	{
		return;
	}
	if (GetTrust(TributeA, TributeB) <= BetrayalGrudgeThreshold ||
	    GetTrust(TributeB, TributeA) <= BetrayalGrudgeThreshold)
	{
		return;
	}

	ModifyTrust(TributeA, TributeB, Bonus, /*bEvaluateAllianceFormation=*/false);
	ModifyTrust(TributeB, TributeA, Bonus, /*bEvaluateAllianceFormation=*/true);
}

void UTributeTrustSubsystem::RecordLootDropOrTrade(int32 GiverId, int32 ReceiverId, float TrustGain)
{
	if (!bMatrixInitialized || !IsValidTributeId(GiverId) || !IsValidTributeId(ReceiverId) || GiverId == ReceiverId ||
	    TrustGain <= 0.0f)
	{
		return;
	}
	if (ResolveCurrentAliveTributeCount() <= EndgameBetrayalAliveThreshold)
	{
		return;
	}
	if (GetTrust(ReceiverId, GiverId) <= BetrayalGrudgeThreshold)
	{
		return;
	}

	// Receiver trusts Giver strongly for sharing supplies; Giver gains moderate goodwill toward Receiver
	ModifyTrust(ReceiverId, GiverId, TrustGain, /*bEvaluateAllianceFormation=*/false);
	ModifyTrust(GiverId, ReceiverId, TrustGain * 0.70f, /*bEvaluateAllianceFormation=*/true);

	UE_LOG(LogCornucopia, Log,
	       TEXT("UTributeTrustSubsystem::RecordLootDropOrTrade Giver=%d -> Receiver=%d (+%.2f) | Trust[R->G]=%.2f "
	            "Trust[G->R]=%.2f"),
	       GiverId, ReceiverId, TrustGain, GetTrust(ReceiverId, GiverId), GetTrust(GiverId, ReceiverId));
}

FTributeAlliancePack* UTributeTrustSubsystem::FindPackMutable(int32 PackId)
{
	if (PackId == INDEX_NONE)
	{
		return nullptr;
	}
	for (FTributeAlliancePack& Pack : ActivePacks)
	{
		if (Pack.PackId == PackId)
		{
			return &Pack;
		}
	}
	return nullptr;
}

const FTributeAlliancePack* UTributeTrustSubsystem::FindPackConst(int32 PackId) const
{
	if (PackId == INDEX_NONE)
	{
		return nullptr;
	}
	for (const FTributeAlliancePack& Pack : ActivePacks)
	{
		if (Pack.PackId == PackId)
		{
			return &Pack;
		}
	}
	return nullptr;
}

bool UTributeTrustSubsystem::TryFormOrJoinAlliance(int32 TributeA, int32 TributeB, const FString& Reason,
                                                   bool bBypassTrustThreshold)
{
	if (!bMatrixInitialized || !IsValidTributeId(TributeA) || !IsValidTributeId(TributeB) || TributeA == TributeB)
	{
		return false;
	}

	if (!IsTributeLiving(TributeA) || !IsTributeLiving(TributeB))
	{
		return false;
	}

	// Endgame betrayal lock: never allow new alliances once Alive <= 6 so endgame always fractures cleanly
	if (ResolveCurrentAliveTributeCount() <= EndgameBetrayalAliveThreshold)
	{
		return false;
	}

	// Already in the same pack
	const int32 PackA = TributePackIds[TributeA];
	const int32 PackB = TributePackIds[TributeB];
	if (PackA != INDEX_NONE && PackA == PackB)
	{
		return true;
	}

	// Betrayal grudge prevents re-allying
	const float TrustAB = GetTrust(TributeA, TributeB);
	const float TrustBA = GetTrust(TributeB, TributeA);
	if (TrustAB <= BetrayalGrudgeThreshold || TrustBA <= BetrayalGrudgeThreshold)
	{
		return false;
	}

	if (!bBypassTrustThreshold && (TrustAB < AllianceFormationThreshold || TrustBA < AllianceFormationThreshold))
	{
		return false;
	}

	const UWorld* World = GetWorld();
	const ACornucopiaGameState* GS = World ? World->GetGameState<ACornucopiaGameState>() : nullptr;
	const float MatchTime = GS ? GS->GetMatchClockSeconds() : 0.0f;

	auto ClearMutualThreatBetween = [this](int32 Id1, int32 Id2)
	{
		ATributeCharacter* Char1 = ResolveTributeActor(Id1);
		ATributeCharacter* Char2 = ResolveTributeActor(Id2);
		if (Char1 && Char2)
		{
			if (ATributeAIController* AI1 = Cast<ATributeAIController>(Char1->GetController()))
			{
				if (AI1->GetCurrentThreatActor() == Char2)
				{
					AI1->ClearThreatIfActor(Char2);
				}
			}
			if (ATributeAIController* AI2 = Cast<ATributeAIController>(Char2->GetController()))
			{
				if (AI2->GetCurrentThreatActor() == Char1)
				{
					AI2->ClearThreatIfActor(Char1);
				}
			}
		}
	};

	// Case 1: Both tributes are solo -> form a brand-new 2-tribute alliance pack
	if (PackA == INDEX_NONE && PackB == INDEX_NONE)
	{
		FTributeAlliancePack NewPack;
		NewPack.PackId = NextPackId++;
		NewPack.MemberTributeIds.Add(FMath::Min(TributeA, TributeB));
		NewPack.MemberTributeIds.Add(FMath::Max(TributeA, TributeB));
		NewPack.FormedAtMatchTimeSeconds = MatchTime;

		TributePackIds[TributeA] = NewPack.PackId;
		TributePackIds[TributeB] = NewPack.PackId;
		ActivePacks.Add(NewPack);

		CachedStats.ActivePackCount = ActivePacks.Num();
		++CachedStats.TotalAlliancesFormed;

		ClearMutualThreatBetween(TributeA, TributeB);
		RecordAllianceTelemetry(EAllianceEventKind::Formed, NewPack.PackId, TributeA, TributeB,
		                        NewPack.MemberTributeIds.Num(), Reason);
		OnAllianceFormed.Broadcast(NewPack.PackId, TributeA, TributeB);

		UE_LOG(LogCornucopia, Log, TEXT("UTributeTrustSubsystem: Pack #%d FORMED [%d, %d] (%s) | ActivePacks=%d"),
		       NewPack.PackId, NewPack.MemberTributeIds[0], NewPack.MemberTributeIds[1], *Reason, ActivePacks.Num());
		return true;
	}

	// Case 2: One tribute is in a pack and the other is solo -> join if strictly below MaxAlliancePackSize (<= 4)
	if ((PackA != INDEX_NONE) != (PackB != INDEX_NONE))
	{
		const int32 ExistingPackId = (PackA != INDEX_NONE) ? PackA : PackB;
		const int32 JoiningId = (PackA != INDEX_NONE) ? TributeB : TributeA;
		const int32 SponsorId = (PackA != INDEX_NONE) ? TributeA : TributeB;

		FTributeAlliancePack* ExistingPack = FindPackMutable(ExistingPackId);
		if (!ExistingPack || ExistingPack->MemberTributeIds.Num() >= MaxAlliancePackSize)
		{
			return false; // Hard <= 4 member cap enforced!
		}

		// Ensure no active grudge against any current packmate
		for (const int32 ExistingMember : ExistingPack->MemberTributeIds)
		{
			if (GetTrust(JoiningId, ExistingMember) <= -0.35f || GetTrust(ExistingMember, JoiningId) <= -0.35f)
			{
				return false;
			}
		}

		// Raise baseline trust with new packmates gently so the pack stays coherent
		for (const int32 ExistingMember : ExistingPack->MemberTributeIds)
		{
			if (GetTrust(JoiningId, ExistingMember) < AllianceFormationThreshold)
			{
				SetTrust(JoiningId, ExistingMember, FMath::Max(GetTrust(JoiningId, ExistingMember), 0.65f));
			}
			if (GetTrust(ExistingMember, JoiningId) < AllianceFormationThreshold)
			{
				SetTrust(ExistingMember, JoiningId, FMath::Max(GetTrust(ExistingMember, JoiningId), 0.65f));
			}
			ClearMutualThreatBetween(JoiningId, ExistingMember);
		}

		ExistingPack->MemberTributeIds.Add(JoiningId);
		ExistingPack->MemberTributeIds.Sort();
		TributePackIds[JoiningId] = ExistingPackId;
		CachedStats.ActivePackCount = ActivePacks.Num();

		RecordAllianceTelemetry(EAllianceEventKind::Joined, ExistingPackId, JoiningId, SponsorId,
		                        ExistingPack->MemberTributeIds.Num(), Reason);
		OnAllianceFormed.Broadcast(ExistingPackId, SponsorId, JoiningId);

		UE_LOG(LogCornucopia, Log, TEXT("UTributeTrustSubsystem: Tribute[%d] JOINED Pack #%d (Size=%d/%d, %s)"),
		       JoiningId, ExistingPackId, ExistingPack->MemberTributeIds.Num(), MaxAlliancePackSize, *Reason);
		return true;
	}

	// Case 3: Both tributes belong to different packs -> merge only if combined size <= MaxAlliancePackSize (<= 4)
	FTributeAlliancePack* PackPtrA = FindPackMutable(PackA);
	FTributeAlliancePack* PackPtrB = FindPackMutable(PackB);
	if (!PackPtrA || !PackPtrB)
	{
		return false;
	}
	if (PackPtrA->MemberTributeIds.Num() + PackPtrB->MemberTributeIds.Num() > MaxAlliancePackSize)
	{
		return false; // Strictly enforce <= 4 pack cap!
	}

	for (const int32 MemberA : PackPtrA->MemberTributeIds)
	{
		for (const int32 MemberB : PackPtrB->MemberTributeIds)
		{
			if (GetTrust(MemberA, MemberB) <= -0.35f || GetTrust(MemberB, MemberA) <= -0.35f)
			{
				return false;
			}
		}
	}

	const int32 AbsorbedPackId = PackPtrB->PackId;
	TArray<int32> AbsorbedMembers = PackPtrB->MemberTributeIds;
	for (const int32 NewMember : AbsorbedMembers)
	{
		for (const int32 ExistingMember : PackPtrA->MemberTributeIds)
		{
			SetTrust(NewMember, ExistingMember, FMath::Max(GetTrust(NewMember, ExistingMember), 0.65f));
			SetTrust(ExistingMember, NewMember, FMath::Max(GetTrust(ExistingMember, NewMember), 0.65f));
			ClearMutualThreatBetween(NewMember, ExistingMember);
		}
		PackPtrA->MemberTributeIds.AddUnique(NewMember);
		TributePackIds[NewMember] = PackPtrA->PackId;
	}
	PackPtrA->MemberTributeIds.Sort();

	const int32 MergedPackId = PackPtrA->PackId;
	const int32 MergedSize = PackPtrA->MemberTributeIds.Num();
	ActivePacks.RemoveAll([AbsorbedPackId](const FTributeAlliancePack& P) { return P.PackId == AbsorbedPackId; });
	CachedStats.ActivePackCount = ActivePacks.Num();

	RecordAllianceTelemetry(EAllianceEventKind::Joined, MergedPackId, TributeA, TributeB, MergedSize, Reason);
	OnAllianceFormed.Broadcast(MergedPackId, TributeA, TributeB);
	return true;
}

void UTributeTrustSubsystem::RemoveMemberFromPack(int32 TributeId, const FString& DissolveReason)
{
	if (!IsValidTributeId(TributeId))
	{
		return;
	}

	const int32 PackId = TributePackIds[TributeId];
	if (PackId == INDEX_NONE)
	{
		return;
	}

	TributePackIds[TributeId] = INDEX_NONE;

	FTributeAlliancePack* Pack = FindPackMutable(PackId);
	if (!Pack)
	{
		return;
	}

	Pack->MemberTributeIds.Remove(TributeId);
	if (Pack->MemberTributeIds.Num() < 2)
	{
		for (const int32 RemainingId : Pack->MemberTributeIds)
		{
			if (IsValidTributeId(RemainingId))
			{
				TributePackIds[RemainingId] = INDEX_NONE;
			}
		}
		ActivePacks.RemoveAll([PackId](const FTributeAlliancePack& P) { return P.PackId == PackId; });
		CachedStats.ActivePackCount = ActivePacks.Num();
		OnAllianceDissolved.Broadcast(PackId, DissolveReason);
	}
}

bool UTributeTrustSubsystem::BreakAllianceForTribute(int32 LeavingTributeId, const FString& Reason)
{
	if (!bMatrixInitialized || !IsValidTributeId(LeavingTributeId))
	{
		return false;
	}

	const int32 PackId = TributePackIds[LeavingTributeId];
	if (PackId == INDEX_NONE)
	{
		return false;
	}

	const FTributeAlliancePack* Pack = FindPackConst(PackId);
	TArray<int32> FormerAllies;
	if (Pack)
	{
		for (const int32 MemberId : Pack->MemberTributeIds)
		{
			if (MemberId != LeavingTributeId)
			{
				FormerAllies.Add(MemberId);
				SetTrust(LeavingTributeId, MemberId, FMath::Min(GetTrust(LeavingTributeId, MemberId), -0.35f));
				SetTrust(MemberId, LeavingTributeId, FMath::Min(GetTrust(MemberId, LeavingTributeId), -0.35f));
			}
		}
	}

	const int32 SecondaryId = FormerAllies.IsEmpty() ? INDEX_NONE : FormerAllies[0];
	RemoveMemberFromPack(LeavingTributeId, Reason);

	const int32 RemainingSize = FindPackConst(PackId) ? FindPackConst(PackId)->MemberTributeIds.Num() : 0;
	RecordAllianceTelemetry(EAllianceEventKind::Broken, PackId, LeavingTributeId, SecondaryId, RemainingSize, Reason);

	UE_LOG(LogCornucopia, Log, TEXT("UTributeTrustSubsystem: Tribute[%d] LEFT Pack #%d (%s)"), LeavingTributeId, PackId,
	       *Reason);
	return true;
}

bool UTributeTrustSubsystem::AreTributesAllied(int32 TributeA, int32 TributeB) const
{
	if (!bMatrixInitialized || !IsValidTributeId(TributeA) || !IsValidTributeId(TributeB) || TributeA == TributeB)
	{
		return false;
	}
	const int32 PackA = TributePackIds[TributeA];
	return (PackA != INDEX_NONE) && (PackA == TributePackIds[TributeB]);
}

bool UTributeTrustSubsystem::AreActorsAllied(const AActor* ActorA, const AActor* ActorB) const
{
	if (!bMatrixInitialized || !IsValid(ActorA) || !IsValid(ActorB) || ActorA == ActorB)
	{
		return false;
	}
	const ATributeCharacter* CharA = Cast<ATributeCharacter>(ActorA);
	const ATributeCharacter* CharB = Cast<ATributeCharacter>(ActorB);
	if (!CharA || !CharB || CharA->IsTrainingDummy() || CharB->IsTrainingDummy())
	{
		return false;
	}
	return AreTributesAllied(CharA->GetTributeId(), CharB->GetTributeId());
}

bool UTributeTrustSubsystem::ShouldSuppressFriendlyFire(const AActor* Attacker, const AActor* Victim) const
{
	if (!bMatrixInitialized || !IsValid(Attacker) || !IsValid(Victim) || Attacker == Victim)
	{
		return false;
	}

	const ATributeCharacter* AttackerChar = Cast<ATributeCharacter>(Attacker);
	const ATributeCharacter* VictimChar = Cast<ATributeCharacter>(Victim);
	if (!AttackerChar || !VictimChar || AttackerChar->IsTrainingDummy() || VictimChar->IsTrainingDummy())
	{
		return false;
	}

	// Suppress accidental friendly fire from AI combatants onto active allies; deliberate player strikes still land
	// and trigger immediate betrayal via NotifyCombatDamage().
	if (!AttackerChar->IsAISimulatedTribute())
	{
		return false;
	}

	return AreTributesAllied(AttackerChar->GetTributeId(), VictimChar->GetTributeId());
}

int32 UTributeTrustSubsystem::GetPackIdForTribute(int32 TributeId) const
{
	return (bMatrixInitialized && IsValidTributeId(TributeId)) ? TributePackIds[TributeId] : INDEX_NONE;
}

int32 UTributeTrustSubsystem::GetPackSizeForTribute(int32 TributeId) const
{
	const int32 PackId = GetPackIdForTribute(TributeId);
	if (const FTributeAlliancePack* Pack = FindPackConst(PackId))
	{
		return Pack->MemberTributeIds.Num();
	}
	return 0;
}

TArray<int32> UTributeTrustSubsystem::GetAllyTributeIds(int32 TributeId) const
{
	TArray<int32> Result;
	const int32 PackId = GetPackIdForTribute(TributeId);
	if (const FTributeAlliancePack* Pack = FindPackConst(PackId))
	{
		for (const int32 MemberId : Pack->MemberTributeIds)
		{
			if (MemberId != TributeId)
			{
				Result.Add(MemberId);
			}
		}
	}
	return Result;
}

void UTributeTrustSubsystem::GetLivingAllyActorsForTribute(int32 TributeId, TArray<ATributeCharacter*>& OutAllies) const
{
	OutAllies.Reset();
	const int32 PackId = GetPackIdForTribute(TributeId);
	if (const FTributeAlliancePack* Pack = FindPackConst(PackId))
	{
		for (const int32 MemberId : Pack->MemberTributeIds)
		{
			if (MemberId == TributeId)
			{
				continue;
			}
			if (ATributeCharacter* Ally = ResolveTributeActor(MemberId))
			{
				if (!Ally->IsDead())
				{
					OutAllies.Add(Ally);
				}
			}
		}
	}
}

bool UTributeTrustSubsystem::ReportAllyTargetCallout(int32 CallerTributeId, int32 ThreatTributeId)
{
	if (!bMatrixInitialized || !IsValidTributeId(CallerTributeId) || !IsValidTributeId(ThreatTributeId) ||
	    CallerTributeId == ThreatTributeId)
	{
		return false;
	}
	if (AreTributesAllied(CallerTributeId, ThreatTributeId))
	{
		return false; // Never call out a packmate as an enemy
	}

	const int32 PackId = TributePackIds[CallerTributeId];
	FTributeAlliancePack* Pack = FindPackMutable(PackId);
	if (!Pack)
	{
		return false;
	}

	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;

	const bool bTargetChanged = (Pack->SharedTargetTributeId != ThreatTributeId);
	Pack->SharedTargetTributeId = ThreatTributeId;
	Pack->SharedTargetUpdatedWorldTime = Now;
	if (bTargetChanged)
	{
		++CachedStats.TotalSharedCallouts;
	}

	ATributeCharacter* ThreatActor = ResolveTributeActor(ThreatTributeId);
	if (!IsValid(ThreatActor) || ThreatActor->IsDead())
	{
		return true;
	}

	// Propagate shared target callout to living packmates so allies coordinate focus fire
	for (const int32 MemberId : Pack->MemberTributeIds)
	{
		if (MemberId == CallerTributeId)
		{
			continue;
		}
		if (ATributeCharacter* AllyChar = ResolveTributeActor(MemberId))
		{
			if (!AllyChar->IsDead())
			{
				if (ATributeAIController* AllyAI = Cast<ATributeAIController>(AllyChar->GetController()))
				{
					AllyAI->ReceiveAllyTargetCallout(ThreatActor);
				}
			}
		}
	}

	return true;
}

int32 UTributeTrustSubsystem::GetPackSharedTargetId(int32 TributeId) const
{
	const int32 PackId = GetPackIdForTribute(TributeId);
	const FTributeAlliancePack* Pack = FindPackConst(PackId);
	if (!Pack || Pack->SharedTargetTributeId == INDEX_NONE)
	{
		return INDEX_NONE;
	}

	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	if ((Now - Pack->SharedTargetUpdatedWorldTime) > SharedCalloutMaxAgeSeconds)
	{
		return INDEX_NONE;
	}

	if (!IsTributeLiving(Pack->SharedTargetTributeId) || AreTributesAllied(TributeId, Pack->SharedTargetTributeId))
	{
		return INDEX_NONE;
	}

	return Pack->SharedTargetTributeId;
}

ATributeCharacter* UTributeTrustSubsystem::GetPackSharedTargetActor(int32 TributeId) const
{
	const int32 TargetId = GetPackSharedTargetId(TributeId);
	return (TargetId != INDEX_NONE) ? ResolveTributeActor(TargetId) : nullptr;
}

bool UTributeTrustSubsystem::NotifyCombatDamage(int32 AttackerId, int32 VictimId, float DamageDealt)
{
	if (!bMatrixInitialized || !IsValidTributeId(AttackerId) || !IsValidTributeId(VictimId) || AttackerId == VictimId ||
	    DamageDealt <= 0.0f)
	{
		return false;
	}

	if (AreTributesAllied(AttackerId, VictimId))
	{
		TriggerBetrayalEvent(AttackerId, VictimId, EAllianceEventKind::BetrayalDamage, TEXT("AllyCombatDamage"));
		return true;
	}

	// Non-allied combat drops mutual trust cleanly without forming a betrayal event
	ModifyTrust(VictimId, AttackerId, -0.45f, /*bEvaluateAllianceFormation=*/false);
	ModifyTrust(AttackerId, VictimId, -0.25f, /*bEvaluateAllianceFormation=*/false);

	// If Victim belongs to a pack, broadcast the attacker as a shared pack threat callout!
	if (GetPackIdForTribute(VictimId) != INDEX_NONE)
	{
		ReportAllyTargetCallout(VictimId, AttackerId);
	}
	return false;
}

void UTributeTrustSubsystem::TriggerBetrayalEvent(int32 BetrayerId, int32 VictimId, EAllianceEventKind EventKind,
                                                  const FString& Reason)
{
	const int32 PackId = GetPackIdForTribute(BetrayerId);
	TArray<int32> OtherPackmates;
	if (const FTributeAlliancePack* Pack = FindPackConst(PackId))
	{
		for (const int32 MemberId : Pack->MemberTributeIds)
		{
			if (MemberId != BetrayerId)
			{
				OtherPackmates.Add(MemberId);
			}
		}
	}

	// Immediately sever directed trust to -1.0 between betrayer and victim
	SetTrust(VictimId, BetrayerId, MinTrustValue);
	SetTrust(BetrayerId, VictimId, MinTrustValue);

	// Remaining packmates lose trust sharply in the betrayer
	for (const int32 PackmateId : OtherPackmates)
	{
		if (PackmateId != VictimId)
		{
			SetTrust(PackmateId, BetrayerId, FMath::Min(GetTrust(PackmateId, BetrayerId) - 0.65f, -0.60f));
			SetTrust(BetrayerId, PackmateId, FMath::Min(GetTrust(BetrayerId, PackmateId) - 0.55f, -0.50f));
		}
	}

	// Expel betrayer from the pack (dissolves pack cleanly if < 2 members remain)
	RemoveMemberFromPack(BetrayerId, Reason);

	++CachedStats.TotalBetrayals;
	const int32 RemainingSize = FindPackConst(PackId) ? FindPackConst(PackId)->MemberTributeIds.Num() : 0;
	RecordAllianceTelemetry(EventKind, PackId, BetrayerId, VictimId, RemainingSize, Reason);
	OnAllianceBetrayal.Broadcast(PackId, BetrayerId, VictimId, Reason);

	// Alert AI controllers immediately so betrayer and victim engage without delay
	ATributeCharacter* BetrayerChar = ResolveTributeActor(BetrayerId);
	ATributeCharacter* VictimChar = ResolveTributeActor(VictimId);

	if (IsValid(VictimChar) && !VictimChar->IsDead() && IsValid(BetrayerChar) && !BetrayerChar->IsDead())
	{
		if (ATributeAIController* VictimAI = Cast<ATributeAIController>(VictimChar->GetController()))
		{
			VictimAI->HandleBetrayedByAlly(BetrayerChar);
		}
		if (ATributeAIController* BetrayerAI = Cast<ATributeAIController>(BetrayerChar->GetController()))
		{
			BetrayerAI->HandleBetrayedByAlly(VictimChar);
		}
	}

	// Surface diegetic HUD betrayal banner when the local human player is involved
	const bool bPlayerInvolved = (IsValid(VictimChar) && VictimChar->IsPlayerControlled()) ||
	                             (IsValid(BetrayerChar) && BetrayerChar->IsPlayerControlled()) ||
	                             (VictimId == 0 || BetrayerId == 0);
	if (bPlayerInvolved)
	{
		if (VictimId == 0)
		{
			SetBetrayalHUDWarning(FString::Printf(
			    TEXT("BETRAYAL // TRIBUTE #%d (%s) TURNED HOSTILE"), BetrayerId,
			    *CornucopiaRoster::FormatDistrictLabel(CornucopiaRoster::ResolveDistrictNumber(BetrayerId))));
		}
		else
		{
			SetBetrayalHUDWarning(FString::Printf(
			    TEXT("ALLIANCE SHATTERED // TRIBUTE #%d (%s) NOW HOSTILE"), VictimId,
			    *CornucopiaRoster::FormatDistrictLabel(CornucopiaRoster::ResolveDistrictNumber(VictimId))));
		}
	}

	UE_LOG(LogCornucopia, Warning,
	       TEXT("UTributeTrustSubsystem::BETRAYAL [%s] Pack #%d | Betrayer=%d -> Victim=%d | Reason=%s | Trust=-1.00"),
	       AllianceEventKindToString(EventKind), PackId, BetrayerId, VictimId, *Reason);
}

void UTributeTrustSubsystem::NotifyTributeEliminated(int32 TributeId)
{
	if (!bMatrixInitialized || !IsValidTributeId(TributeId))
	{
		return;
	}

	RemoveMemberFromPack(TributeId, TEXT("MemberEliminated"));

	// Check immediate forced dissolution threshold when Alive <= 2
	const int32 AliveCount = ResolveCurrentAliveTributeCount();
	CachedStats.bEndgameBetrayalPhaseActive = (AliveCount <= EndgameBetrayalAliveThreshold);
	if (AliveCount <= ForcedDissolutionAliveThreshold && !ActivePacks.IsEmpty())
	{
		ForceDissolveAllAlliances(TEXT("EndgameTwoOrFewerAlive"));
	}
}

void UTributeTrustSubsystem::ForceDissolveAllAlliances(const FString& Reason)
{
	if (!bMatrixInitialized)
	{
		return;
	}

	const TArray<FTributeAlliancePack> PacksSnapshot = ActivePacks;
	for (const FTributeAlliancePack& Pack : PacksSnapshot)
	{
		// Sever mutual trust between all remaining members to -1.0 and alert AI controllers
		for (int32 i = 0; i < Pack.MemberTributeIds.Num(); ++i)
		{
			const int32 IdA = Pack.MemberTributeIds[i];
			if (IsValidTributeId(IdA))
			{
				TributePackIds[IdA] = INDEX_NONE;
			}
			for (int32 j = i + 1; j < Pack.MemberTributeIds.Num(); ++j)
			{
				const int32 IdB = Pack.MemberTributeIds[j];
				SetTrust(IdA, IdB, MinTrustValue);
				SetTrust(IdB, IdA, MinTrustValue);

				ATributeCharacter* CharA = ResolveTributeActor(IdA);
				ATributeCharacter* CharB = ResolveTributeActor(IdB);
				if (IsValid(CharA) && !CharA->IsDead() && IsValid(CharB) && !CharB->IsDead())
				{
					if (ATributeAIController* AIA = Cast<ATributeAIController>(CharA->GetController()))
					{
						AIA->HandleBetrayedByAlly(CharB);
					}
					if (ATributeAIController* AIB = Cast<ATributeAIController>(CharB->GetController()))
					{
						AIB->HandleBetrayedByAlly(CharA);
					}
				}
			}
		}

		const int32 PrimaryId = Pack.MemberTributeIds.IsEmpty() ? INDEX_NONE : Pack.MemberTributeIds[0];
		const int32 SecondaryId = (Pack.MemberTributeIds.Num() >= 2) ? Pack.MemberTributeIds[1] : INDEX_NONE;
		++CachedStats.TotalEndgameDissolutions;

		if (Pack.MemberTributeIds.Contains(0))
		{
			SetBetrayalHUDWarning(TEXT("FINAL SHOWDOWN // ALL ALLIANCES DISSOLVED — ONLY ONE VICTOR"));
		}

		RecordAllianceTelemetry(EAllianceEventKind::EndgameForcedDissolution, Pack.PackId, PrimaryId, SecondaryId, 0,
		                        Reason);
		OnAllianceDissolved.Broadcast(Pack.PackId, Reason);
	}

	ActivePacks.Reset();
	for (int32& PackIdSlot : TributePackIds)
	{
		PackIdSlot = INDEX_NONE;
	}
	CachedStats.ActivePackCount = 0;

	UE_LOG(LogCornucopia, Warning,
	       TEXT("UTributeTrustSubsystem::ForceDissolveAllAlliances (%s) | Dissolved %d pack(s)"), *Reason,
	       PacksSnapshot.Num());
}

int32 UTributeTrustSubsystem::ResolveCurrentAliveTributeCount() const
{
	if (const UWorld* World = GetWorld())
	{
		if (const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
		{
			return GS->GetAliveTributeCount();
		}
	}

	// Fallback when no ACornucopiaGameState exists in isolated unit tests
	int32 LivingActors = 0;
	for (const TPair<int32, TWeakObjectPtr<ATributeCharacter>>& Pair : RegisteredTributes)
	{
		if (Pair.Value.IsValid() && !Pair.Value->IsDead())
		{
			++LivingActors;
		}
	}
	return (LivingActors > 0) ? LivingActors : MatrixDimension;
}

void UTributeTrustSubsystem::Tick(float DeltaTime)
{
	SCOPE_CYCLE_COUNTER(STAT_CornucopiaTributeTrustTick);

	if (!bMatrixInitialized || MatrixDimension < 2 || DeltaTime <= SMALL_NUMBER)
	{
		return;
	}

	// Do not tick organic alliance formation during pre-match podium countdown lock
	if (const UWorld* World = GetWorld())
	{
		if (const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
		{
			if (GS->IsPodiumCountdownActive() || GS->GetMatchPhase() == EMatchPhase::MatchEnded)
			{
				return;
			}
		}
	}

	TrustSimAccumulator += FMath::Min(DeltaTime, 1.0f);
	while (TrustSimAccumulator >= TrustSimStepSeconds)
	{
		TrustSimAccumulator -= TrustSimStepSeconds;
		StepTrustSimulation(TrustSimStepSeconds);
	}
}

void UTributeTrustSubsystem::ForceStepTrustSimulation(float StepSeconds)
{
	if (!bMatrixInitialized || MatrixDimension < 2)
	{
		return;
	}
	StepTrustSimulation(FMath::Max(0.05f, StepSeconds));
}

void UTributeTrustSubsystem::StepTrustSimulation(float StepSeconds)
{
	// 1. Prune eliminated tributes from active packs
	TArray<int32> DeadMembers;
	for (const FTributeAlliancePack& Pack : ActivePacks)
	{
		for (const int32 MemberId : Pack.MemberTributeIds)
		{
			if (!IsTributeLiving(MemberId))
			{
				DeadMembers.AddUnique(MemberId);
			}
		}
	}
	for (const int32 DeadId : DeadMembers)
	{
		RemoveMemberFromPack(DeadId, TEXT("MemberEliminated"));
	}

	const int32 AliveCount = ResolveCurrentAliveTributeCount();
	CachedStats.bEndgameBetrayalPhaseActive = (AliveCount <= EndgameBetrayalAliveThreshold);

	// 2. Guaranteed endgame forced dissolution at <= 2 alive tributes (never soft-lock match!)
	if (AliveCount <= ForcedDissolutionAliveThreshold)
	{
		if (!ActivePacks.IsEmpty())
		{
			ForceDissolveAllAlliances(TEXT("EndgameTwoOrFewerAlive"));
		}
		CachedStats.ActivePackCount = ActivePacks.Num();
		return;
	}

	// 3. Accelerated betrayal decay when Alive <= 6
	if (AliveCount <= EndgameBetrayalAliveThreshold)
	{
		EvaluateEndgameBetrayalDecay(AliveCount, StepSeconds);
		CachedStats.ActivePackCount = ActivePacks.Num();
		return;
	}

	// 4. Normal match phase (> 6 alive): organic proximity, mutual threats, and pack cohesion
	EvaluateOrganicProximityAndMutualThreats(StepSeconds);
	CachedStats.ActivePackCount = ActivePacks.Num();
}

void UTributeTrustSubsystem::EvaluateEndgameBetrayalDecay(int32 AliveCount, float StepSeconds)
{
	if (ActivePacks.IsEmpty())
	{
		return;
	}

	// Pressure increases sharply as AliveCount drops from 6 -> 5 -> 4 -> 3
	const float PressureScale =
	    static_cast<float>(EndgameBetrayalAliveThreshold + 1 - FMath::Clamp(AliveCount, 3, 6)) * 0.55f;

	struct FPendingBetrayal
	{
		int32 BetrayerId = INDEX_NONE;
		int32 VictimId = INDEX_NONE;
	};
	TArray<FPendingBetrayal> PendingBetrayals;

	// Iterate packs in deterministic PackId order
	TArray<FTributeAlliancePack> Snapshot = ActivePacks;
	Snapshot.Sort([](const FTributeAlliancePack& A, const FTributeAlliancePack& B) { return A.PackId < B.PackId; });

	for (const FTributeAlliancePack& Pack : Snapshot)
	{
		for (const int32 ObserverId : Pack.MemberTributeIds)
		{
			if (!IsTributeLiving(ObserverId))
			{
				continue;
			}

			// Human player decides their own betrayal (or gets betrayed by an AI ally!)
			const ATributeCharacter* ObserverChar = ResolveTributeActor(ObserverId);
			const bool bIsHumanObserver = (IsValid(ObserverChar) && ObserverChar->IsPlayerControlled());

			const float Risk = ResolveTributeRiskTolerance(ObserverId);
			const float RiskMult = bIsHumanObserver ? 0.45f : (0.65f + 1.40f * Risk);
			const float StrengthObserver = ComputeTributeCombatStrength(ObserverId);

			for (const int32 AllyId : Pack.MemberTributeIds)
			{
				if (AllyId == ObserverId || !IsTributeLiving(AllyId))
				{
					continue;
				}

				const float StrengthAlly = ComputeTributeCombatStrength(AllyId);
				const float Advantage = StrengthObserver - StrengthAlly;
				// Opportunistic backstab boost when stronger or ally is wounded; floor >= 0.85 guarantees fracture
				const float AdvantageMult = FMath::Clamp(1.0f + Advantage * 0.85f, 0.85f, 2.25f);
				const float DecayAmount =
				    BaseEndgameDecayPerSecond * PressureScale * RiskMult * AdvantageMult * StepSeconds;

				const float NewTrust = SetTrust(ObserverId, AllyId, GetTrust(ObserverId, AllyId) - DecayAmount);
				if (!bIsHumanObserver && NewTrust < AllianceBreakThreshold)
				{
					PendingBetrayals.Add({ObserverId, AllyId});
					break;
				}
			}
		}
	}

	for (const FPendingBetrayal& Betrayal : PendingBetrayals)
	{
		if (AreTributesAllied(Betrayal.BetrayerId, Betrayal.VictimId))
		{
			TriggerBetrayalEvent(Betrayal.BetrayerId, Betrayal.VictimId, EAllianceEventKind::EndgameBetrayal,
			                     FString::Printf(TEXT("EndgameDecay_Alive%d"), AliveCount));
		}
	}
}

void UTributeTrustSubsystem::EvaluateOrganicProximityAndMutualThreats(float StepSeconds)
{
	// Collect living registered tributes sorted deterministically by TributeId
	TArray<int32> LivingIds;
	LivingIds.Reserve(RegisteredTributes.Num());
	for (const TPair<int32, TWeakObjectPtr<ATributeCharacter>>& Pair : RegisteredTributes)
	{
		const ATributeCharacter* Char = Pair.Value.Get();
		if (IsValid(Char) && !Char->IsDead() && !Char->IsPodiumLocked() && IsValidTributeId(Pair.Key))
		{
			LivingIds.Add(Pair.Key);
		}
	}
	LivingIds.Sort();

	const float ProximitySq = ProximityTrustRadiusCm * ProximityTrustRadiusCm;
	const float MutualThreatSq = MutualThreatRadiusCm * MutualThreatRadiusCm;
	const float CohesionSq = AllyCohesionRadiusCm * AllyCohesionRadiusCm;
	const float SeparationSq = AllySeparationRadiusCm * AllySeparationRadiusCm;

	const UWorld* World = GetWorld();
	const ACornucopiaGameState* GS = World ? World->GetGameState<ACornucopiaGameState>() : nullptr;
	// Suppress passive proximity alliance formation during the opening bloodbath (MatchTime < 30.0 s) so bots rushing
	// the Cornucopia don't stall out forming premature truces on the stairs.
	const bool bOpeningBloodbathWindow =
	    (GS && GS->GetMatchPhase() == EMatchPhase::ActiveMatch && GS->GetMatchClockSeconds() < 30.0f);

	for (int32 i = 0; i < LivingIds.Num(); ++i)
	{
		const int32 IdA = LivingIds[i];
		const ATributeCharacter* CharA = ResolveTributeActor(IdA);
		if (!IsValid(CharA))
		{
			continue;
		}
		const FVector LocA = CharA->GetActorLocation();
		const ATributeAIController* AIA = Cast<ATributeAIController>(CharA->GetController());
		const AActor* ThreatA = (AIA && AIA->HasPerceivedThreat()) ? AIA->GetCurrentThreatActor() : nullptr;

		for (int32 j = i + 1; j < LivingIds.Num(); ++j)
		{
			const int32 IdB = LivingIds[j];
			const ATributeCharacter* CharB = ResolveTributeActor(IdB);
			if (!IsValid(CharB))
			{
				continue;
			}

			const float DistSq = static_cast<float>(FVector::DistSquared2D(LocA, CharB->GetActorLocation()));
			const ATributeAIController* AIB = Cast<ATributeAIController>(CharB->GetController());
			const AActor* ThreatB = (AIB && AIB->HasPerceivedThreat()) ? AIB->GetCurrentThreatActor() : nullptr;

			if (AreTributesAllied(IdA, IdB))
			{
				// Allies moving together reinforce trust; allies far apart drift gently toward neutral
				if (DistSq <= CohesionSq)
				{
					ModifyTrust(IdA, IdB, 0.020f * StepSeconds, /*bEvaluateAllianceFormation=*/false);
					ModifyTrust(IdB, IdA, 0.020f * StepSeconds, /*bEvaluateAllianceFormation=*/false);
				}
				else if (DistSq >= SeparationSq)
				{
					ModifyTrust(IdA, IdB, -0.008f * StepSeconds, /*bEvaluateAllianceFormation=*/false);
					ModifyTrust(IdB, IdA, -0.008f * StepSeconds, /*bEvaluateAllianceFormation=*/false);
				}
				continue;
			}

			// Skip organic bonding if either tribute is actively targeting or attacking the other
			const bool bHostileToEachOther = (ThreatA == CharB) || (ThreatB == CharA);
			if (bHostileToEachOther)
			{
				continue;
			}

			// 1. Mutual Threat Solidarity: both fighting/tracking the same third-party enemy
			if (IsValid(ThreatA) && ThreatA == ThreatB && DistSq <= MutualThreatSq)
			{
				if (const ATributeCharacter* SharedEnemy = Cast<ATributeCharacter>(ThreatA))
				{
					RecordMutualThreat(IdA, IdB, SharedEnemy->GetTributeId(), 0.12f * StepSeconds);
				}
			}

			// 2. Non-aggressive proximity (both AI, or player near calm AI) — suppressed during opening bloodbath
			// (<30s)
			if (!bOpeningBloodbathWindow && DistSq <= ProximitySq && !CharA->IsAttacking() && !CharB->IsAttacking())
			{
				// Only auto-bond AI-with-AI via proximity so the human player explicitly opts into truces via [T]
				// (player still builds trust passively so proposing a truce via [T] succeeds readily!).
				const bool bBothAI = CharA->IsAISimulatedTribute() && CharB->IsAISimulatedTribute();
				if (bBothAI)
				{
					RecordProximityWithoutAggression(IdA, IdB, StepSeconds);
				}
				else if (GetTrust(IdA, IdB) > -0.35f && GetTrust(IdB, IdA) > -0.35f)
				{
					ModifyTrust(IdA, IdB, 0.045f * StepSeconds, /*bEvaluateAllianceFormation=*/false);
					ModifyTrust(IdB, IdA, 0.045f * StepSeconds, /*bEvaluateAllianceFormation=*/false);
				}
			}
		}
	}
}

FTruceInteractionInfo UTributeTrustSubsystem::EvaluatePlayerTrucePrompt(const ATributeCharacter* PlayerTribute,
                                                                        const ATributeCharacter* TargetBot) const
{
	FTruceInteractionInfo Info;
	if (!bMatrixInitialized || !IsValid(PlayerTribute) || !IsValid(TargetBot) || PlayerTribute == TargetBot ||
	    PlayerTribute->IsDead() || TargetBot->IsDead() || TargetBot->IsTrainingDummy() ||
	    PlayerTribute->IsPodiumLocked() || TargetBot->IsPodiumLocked())
	{
		return Info;
	}

	const int32 PlayerId = PlayerTribute->GetTributeId();
	const int32 BotId = TargetBot->GetTributeId();
	if (!IsValidTributeId(PlayerId) || !IsValidTributeId(BotId))
	{
		return Info;
	}

	const float DistCm =
	    static_cast<float>(FVector::Dist(PlayerTribute->GetActorLocation(), TargetBot->GetActorLocation()));
	if (DistCm > PlayerTruceRangeCm)
	{
		return Info;
	}

	Info.bValid = true;
	Info.TargetBot = const_cast<ATributeCharacter*>(TargetBot);
	Info.TargetTributeId = BotId;
	Info.DistanceCm = DistCm;
	Info.DirectedTrustBotToPlayer = GetTrust(BotId, PlayerId);
	Info.bIsAllied = AreTributesAllied(PlayerId, BotId);
	Info.bEndgameLocked = (ResolveCurrentAliveTributeCount() <= EndgameBetrayalAliveThreshold);

	const FString BotDistrictStr = CornucopiaRoster::FormatDistrictLabel(TargetBot->GetDistrictNumber());

	if (Info.bIsAllied)
	{
		Info.bCanPropose = false;
		Info.PromptLabel = FString::Printf(TEXT("[T] BREAK TRUCE — TRIBUTE #%d (%s | ALLY)"), BotId, *BotDistrictStr);
		return Info;
	}

	if (Info.bEndgameLocked)
	{
		Info.bCanPropose = false;
		Info.PromptLabel =
		    FString::Printf(TEXT("TRIBUTE #%d (%s)  //  ENDGAME (<=6 ALIVE) — NO NEW TRUCES"), BotId, *BotDistrictStr);
		return Info;
	}

	const bool bPackFull = (GetPackSizeForTribute(PlayerId) >= MaxAlliancePackSize) ||
	                       (GetPackSizeForTribute(BotId) >= MaxAlliancePackSize);
	const bool bHasBetrayalGrudge = (Info.DirectedTrustBotToPlayer <= BetrayalGrudgeThreshold);
	const bool bActivelyAttacking = TargetBot->IsAttacking() && (Info.DirectedTrustBotToPlayer < 0.0f);

	if (bHasBetrayalGrudge || bActivelyAttacking)
	{
		Info.bCanPropose = false;
		Info.bHostileRefused = true;
		Info.PromptLabel = FString::Printf(TEXT("TRIBUTE #%d (%s) HOSTILE — TRUCE REFUSED"), BotId, *BotDistrictStr);
		return Info;
	}

	if (bPackFull)
	{
		Info.bCanPropose = false;
		Info.PromptLabel =
		    FString::Printf(TEXT("ALLIANCE PACK FULL (%d/%d)"), MaxAlliancePackSize, MaxAlliancePackSize);
		return Info;
	}

	Info.bCanPropose = true;
	Info.PromptLabel = FString::Printf(TEXT("[T] PROPOSE TRUCE — TRIBUTE #%d (%s)"), BotId, *BotDistrictStr);
	return Info;
}

FTruceInteractionInfo UTributeTrustSubsystem::FindFocusedTruceTarget(const ATributeCharacter* PlayerTribute,
                                                                     float SearchRadiusCm) const
{
	FTruceInteractionInfo Best;
	const UWorld* World = GetWorld();
	if (!bMatrixInitialized || !World || !IsValid(PlayerTribute) || PlayerTribute->IsDead() ||
	    PlayerTribute->IsPodiumLocked())
	{
		return Best;
	}

	const FVector MyLoc = PlayerTribute->GetActorLocation();
	FVector LookOrigin = MyLoc + FVector(0.0f, 0.0f, 55.0f);
	FVector LookDir = PlayerTribute->GetActorForwardVector();
	if (const UCameraComponent* Cam = PlayerTribute->GetFollowCamera())
	{
		LookOrigin = Cam->GetComponentLocation();
		LookDir = Cam->GetForwardVector();
	}

	const float MaxRange = FMath::Min(SearchRadiusCm, PlayerTruceRangeCm);
	const float MaxRangeSq = MaxRange * MaxRange;
	float BestScore = TNumericLimits<float>::Max();

	for (TActorIterator<ATributeCharacter> It(World); It; ++It)
	{
		const ATributeCharacter* Bot = *It;
		if (!IsValid(Bot) || Bot == PlayerTribute || Bot->IsDead() || Bot->IsTrainingDummy() || Bot->IsPodiumLocked() ||
		    !Bot->IsAISimulatedTribute())
		{
			continue;
		}

		const FVector BotLoc = Bot->GetActorLocation();
		const float DistSq = static_cast<float>(FVector::DistSquared(MyLoc, BotLoc));
		if (DistSq > MaxRangeSq)
		{
			continue;
		}

		const FVector ToBotDir = ((BotLoc + FVector(0.0f, 0.0f, 45.0f)) - LookOrigin).GetSafeNormal();
		const float LookDot = static_cast<float>(FVector::DotProduct(LookDir, ToBotDir));
		if (LookDot < 0.78f)
		{
			continue;
		}

		const FTruceInteractionInfo Candidate = EvaluatePlayerTrucePrompt(PlayerTribute, Bot);
		if (!Candidate.bValid)
		{
			continue;
		}

		const float Score = Candidate.DistanceCm - LookDot * 350.0f;
		if (Score < BestScore)
		{
			BestScore = Score;
			Best = Candidate;
		}
	}

	return Best;
}

bool UTributeTrustSubsystem::HandlePlayerTruceAction(ATributeCharacter* PlayerTribute, ATributeCharacter* TargetBot,
                                                     FString& OutFeedbackMessage)
{
	OutFeedbackMessage.Reset();
	if (!bMatrixInitialized || !IsValid(PlayerTribute) || !IsValid(TargetBot))
	{
		return false;
	}

	const int32 PlayerId = PlayerTribute->GetTributeId();
	const int32 BotId = TargetBot->GetTributeId();
	if (!IsValidTributeId(PlayerId) || !IsValidTributeId(BotId) || PlayerId == BotId)
	{
		return false;
	}

	// 1. If already allied -> break truce cleanly
	if (AreTributesAllied(PlayerId, BotId))
	{
		const bool bBroke = BreakAllianceForTribute(PlayerId, TEXT("PlayerBrokenTruce"));
		if (bBroke)
		{
			OutFeedbackMessage = FString::Printf(TEXT("TRUCE BROKEN WITH TRIBUTE #%d"), BotId);
			PlayerTribute->SetLastCombatEventSummary(OutFeedbackMessage);
		}
		return bBroke;
	}

	// 2. Validate truce eligibility
	const FTruceInteractionInfo Info = EvaluatePlayerTrucePrompt(PlayerTribute, TargetBot);
	if (!Info.bValid || !Info.bCanPropose)
	{
		OutFeedbackMessage = Info.bValid ? Info.PromptLabel : TEXT("NO TRIBUTE IN TRUCE RANGE");
		PlayerTribute->SetLastCombatEventSummary(OutFeedbackMessage);
		return false;
	}

	// 3. Deterministic acceptance evaluation based on bot's Trust, RiskTolerance & wounded vulnerability
	const float BotTrust = GetTrust(BotId, PlayerId);
	const float BotRisk = ResolveTributeRiskTolerance(BotId);
	float BotHpRatio = 1.0f;
	if (const UTributeAttributeSet* Attrs = TargetBot->GetTributeAttributeSet())
	{
		BotHpRatio = FMath::Clamp(Attrs->GetHealth() / FMath::Max(1.0f, Attrs->GetMaxHealth()), 0.0f, 1.0f);
	}
	const float WoundedBonus = (BotHpRatio < 0.65f) ? 0.25f : 0.0f;
	const float AcceptanceScore = (1.0f - BotRisk * 0.65f) + BotTrust + WoundedBonus;
	const bool bAccepted = (BotTrust >= 0.15f) || (BotTrust > -0.35f && AcceptanceScore >= 0.42f);

	if (!bAccepted)
	{
		ModifyTrust(BotId, PlayerId, -0.05f, /*bEvaluateAllianceFormation=*/false);
		OutFeedbackMessage = FString::Printf(TEXT("TRIBUTE #%d DECLINED TRUCE (DROP SUPPLIES TO GAIN TRUST)"), BotId);
		PlayerTribute->SetLastCombatEventSummary(OutFeedbackMessage);
		UE_LOG(LogCornucopia, Log,
		       TEXT("UTributeTrustSubsystem::HandlePlayerTruceAction DECLINED by Tribute[%d] (Trust=%.2f Risk=%.2f "
		            "Score=%.2f)"),
		       BotId, BotTrust, BotRisk, AcceptanceScore);
		return false;
	}

	// Accepted -> boost mutual trust above formation threshold & join/form alliance pack
	SetTrust(PlayerId, BotId, FMath::Max(GetTrust(PlayerId, BotId), 0.75f));
	SetTrust(BotId, PlayerId, FMath::Max(GetTrust(BotId, PlayerId), 0.75f));
	if (TryFormOrJoinAlliance(PlayerId, BotId, TEXT("PlayerTruceProposal"), /*bBypassTrustThreshold=*/false))
	{
		OutFeedbackMessage = FString::Printf(TEXT("TRUCE FORMED WITH TRIBUTE #%d (%d/%d IN PACK)"), BotId,
		                                     GetPackSizeForTribute(PlayerId), MaxAlliancePackSize);
		PlayerTribute->SetLastCombatEventSummary(OutFeedbackMessage);
		return true;
	}

	OutFeedbackMessage = FString::Printf(TEXT("UNABLE TO JOIN PACK WITH TRIBUTE #%d"), BotId);
	PlayerTribute->SetLastCombatEventSummary(OutFeedbackMessage);
	return false;
}

void UTributeTrustSubsystem::SetBetrayalHUDWarning(const FString& WarningText)
{
	LastBetrayalWarningText = WarningText;
	if (const UWorld* World = GetWorld())
	{
		LastBetrayalWarningWorldTime = World->GetTimeSeconds();
	}
	else
	{
		LastBetrayalWarningWorldTime = 0.0;
	}
}

bool UTributeTrustSubsystem::GetRecentBetrayalWarning(float MaxAgeSeconds, FString& OutWarningText,
                                                      float& OutAlpha) const
{
	OutWarningText.Reset();
	OutAlpha = 0.0f;
	if (LastBetrayalWarningText.IsEmpty())
	{
		return false;
	}

	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	const double Age = Now - LastBetrayalWarningWorldTime;
	if (Age < 0.0 || Age >= static_cast<double>(MaxAgeSeconds))
	{
		return false;
	}

	OutWarningText = LastBetrayalWarningText;
	const double FadeStart = FMath::Max(0.0, static_cast<double>(MaxAgeSeconds) - 1.5);
	OutAlpha = static_cast<float>(FMath::Clamp(1.0 - FMath::Max(0.0, Age - FadeStart) / 1.5, 0.0, 1.0));
	return true;
}

void UTributeTrustSubsystem::RecordAllianceTelemetry(EAllianceEventKind Kind, int32 PackId, int32 PrimaryId,
                                                     int32 SecondaryId, int32 PackSizeAfter,
                                                     const FString& Reason) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	if (UCornucopiaTelemetrySubsystem* Telemetry = World->GetSubsystem<UCornucopiaTelemetrySubsystem>())
	{
		FAllianceTelemetryRecord Rec;
		if (const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
		{
			Rec.MatchTimestampSeconds = GS->GetMatchClockSeconds();
		}
		Rec.EventType = AllianceEventKindToString(Kind);
		Rec.PackId = PackId;
		Rec.PrimaryTributeId = PrimaryId;
		Rec.SecondaryTributeId = SecondaryId;
		Rec.PackSizeAfter = PackSizeAfter;
		Rec.AliveTributeCount = ResolveCurrentAliveTributeCount();
		Rec.Reason = Reason;
		Telemetry->RecordAllianceEvent(Rec);
	}
}

FString UTributeTrustSubsystem::FormatAlliancesDebugSummary() const
{
	if (!bMatrixInitialized)
	{
		return TEXT("TrustMatrix=UNINITIALIZED");
	}

	const int32 AliveCount = ResolveCurrentAliveTributeCount();
	FString PackDesc;
	if (ActivePacks.IsEmpty())
	{
		PackDesc = TEXT("None");
	}
	else
	{
		for (int32 p = 0; p < ActivePacks.Num(); ++p)
		{
			const FTributeAlliancePack& Pack = ActivePacks[p];
			if (p > 0)
			{
				PackDesc += TEXT(" ");
			}
			PackDesc += FString::Printf(TEXT("P%d["), Pack.PackId);
			for (int32 m = 0; m < Pack.MemberTributeIds.Num(); ++m)
			{
				if (m > 0)
				{
					PackDesc += TEXT(",");
				}
				PackDesc += FString::FromInt(Pack.MemberTributeIds[m]);
			}
			PackDesc += TEXT("]");
			if (Pack.SharedTargetTributeId != INDEX_NONE)
			{
				PackDesc += FString::Printf(TEXT("(Tgt=#%d)"), Pack.SharedTargetTributeId);
			}
		}
	}

	return FString::Printf(
	    TEXT("Matrix=%dx%d (%d floats) | Alive=%d | EndgameBetrayal=%s | Packs=%d (%s) | Formed=%d | Betrayals=%d | "
	         "ForcedDissolutions=%d | SharedCallouts=%d"),
	    MatrixDimension, MatrixDimension, TrustMatrix.Num(), AliveCount,
	    (AliveCount <= EndgameBetrayalAliveThreshold) ? TEXT("ACTIVE") : TEXT("OFF"), ActivePacks.Num(), *PackDesc,
	    CachedStats.TotalAlliancesFormed, CachedStats.TotalBetrayals, CachedStats.TotalEndgameDissolutions,
	    CachedStats.TotalSharedCallouts);
}

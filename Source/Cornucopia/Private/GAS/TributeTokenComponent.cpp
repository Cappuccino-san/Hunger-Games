#include "GAS/TributeTokenComponent.h"
#include "AbilitySystemInterface.h"
#include "Character/TributeCharacter.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaModule.h"
#include "Core/CornucopiaRNGSubsystem.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Engine/DataTable.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"
#include "GameplayEffect.h"
#include "GameplayEffectComponents/TargetTagsGameplayEffectComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"

namespace
{
constexpr int32 CharmMat_Primary = 0;
constexpr int32 CharmMat_Accent = 1;

FGameplayTag ResolveNativeTokenTag(FName TokenId)
{
	if (TokenId == FName(TEXT("TOK_MockingjayPin")))
	{
		return CornucopiaTags::Token_MockingjayPin;
	}
	if (TokenId == FName(TEXT("TOK_CoalCharm")))
	{
		return CornucopiaTags::Token_CoalCharm;
	}
	if (TokenId == FName(TEXT("TOK_SilverLocket")))
	{
		return CornucopiaTags::Token_SilverLocket;
	}
	if (TokenId == FName(TEXT("TOK_WovenCord")))
	{
		return CornucopiaTags::Token_WovenCord;
	}
	if (TokenId == FName(TEXT("TOK_RiverStone")))
	{
		return CornucopiaTags::Token_RiverStone;
	}
	if (TokenId == FName(TEXT("TOK_PineNeedleBrooch")))
	{
		return CornucopiaTags::Token_PineNeedleBrooch;
	}
	if (TokenId == FName(TEXT("TOK_IronRing")))
	{
		return CornucopiaTags::Token_IronRing;
	}
	if (TokenId == FName(TEXT("TOK_DriedHerbSachet")))
	{
		return CornucopiaTags::Token_DriedHerbSachet;
	}
	return FGameplayTag();
}

void ParseCsvLine(const FString& Line, TArray<FString>& OutFields)
{
	OutFields.Reset();
	FString Current;
	bool bInQuotes = false;

	for (int32 i = 0; i < Line.Len(); ++i)
	{
		const TCHAR Ch = Line[i];
		if (bInQuotes)
		{
			if (Ch == TEXT('"'))
			{
				if (i + 1 < Line.Len() && Line[i + 1] == TEXT('"'))
				{
					Current.AppendChar(TEXT('"'));
					++i;
				}
				else
				{
					bInQuotes = false;
				}
			}
			else
			{
				Current.AppendChar(Ch);
			}
		}
		else
		{
			if (Ch == TEXT('"'))
			{
				bInQuotes = true;
			}
			else if (Ch == TEXT(','))
			{
				OutFields.Add(MoveTemp(Current));
				Current.Reset();
			}
			else if (Ch != TEXT('\r'))
			{
				Current.AppendChar(Ch);
			}
		}
	}
	OutFields.Add(MoveTemp(Current));
}

FGameplayTag ExtractTagFromCsvField(const FString& TagField, FName TokenId)
{
	// Expected CSV format: (TagName="Token.MockingjayPin")
	FString TagName;
	const int32 QuoteStart = TagField.Find(TEXT("\""));
	const int32 QuoteEnd = TagField.Find(TEXT("\""), ESearchCase::IgnoreCase, ESearchDir::FromEnd);
	if (QuoteStart != INDEX_NONE && QuoteEnd > QuoteStart)
	{
		TagName = TagField.Mid(QuoteStart + 1, QuoteEnd - QuoteStart - 1);
	}
	else
	{
		TagName = TagField.TrimStartAndEnd();
	}

	if (!TagName.IsEmpty())
	{
		const FGameplayTag Requested = FGameplayTag::RequestGameplayTag(FName(*TagName), false);
		if (Requested.IsValid())
		{
			return Requested;
		}
	}
	return ResolveNativeTokenTag(TokenId);
}

bool TryLoadEntriesFromRawCsv(TArray<FNamedTributeTokenEntry>& OutEntries)
{
	const FString CsvPath = FPaths::Combine(FPaths::ProjectDir(), TEXT("Data/Tables/DT_TributeTokens.csv"));
	TArray<FString> Lines;
	if (!FFileHelper::LoadFileToStringArray(Lines, *CsvPath) || Lines.Num() < 2)
	{
		return false;
	}

	OutEntries.Reset();
	for (int32 LineIdx = 1; LineIdx < Lines.Num(); ++LineIdx)
	{
		const FString Trimmed = Lines[LineIdx].TrimStartAndEnd();
		if (Trimmed.IsEmpty())
		{
			continue;
		}

		TArray<FString> Fields;
		ParseCsvLine(Trimmed, Fields);
		if (Fields.Num() < 8)
		{
			continue;
		}

		FNamedTributeTokenEntry Entry;
		Entry.TokenId = FName(*Fields[0].TrimStartAndEnd());
		Entry.Row.DisplayName = Fields[1].TrimStartAndEnd();
		Entry.Row.TokenTag = ExtractTagFromCsvField(Fields[2], Entry.TokenId);
		Entry.Row.TargetAttribute = FName(*Fields[3].TrimStartAndEnd());
		Entry.Row.ModifierOp = FName(*Fields[4].TrimStartAndEnd());
		Entry.Row.ModifierMagnitude = FCString::Atof(*Fields[5].TrimStartAndEnd());
		Entry.Row.CharmSocketName = FName(*Fields[6].TrimStartAndEnd());
		Entry.Row.Description = Fields[7].TrimStartAndEnd();

		if (!Entry.TokenId.IsNone())
		{
			OutEntries.Add(MoveTemp(Entry));
		}
	}

	return !OutEntries.IsEmpty();
}

void PopulateFallbackTokenEntries(TArray<FNamedTributeTokenEntry>& OutEntries)
{
	// Deterministic fallback mirroring Data/Tables/DT_TributeTokens.csv verbatim.
	OutEntries.Reset();

	auto AddToken = [&OutEntries](const TCHAR* Id, const TCHAR* Display, FGameplayTag Tag, const TCHAR* TargetAttr,
	                              const TCHAR* ModOp, float Mag, const TCHAR* Socket, const TCHAR* Desc)
	{
		FNamedTributeTokenEntry Entry;
		Entry.TokenId = FName(Id);
		Entry.Row.DisplayName = Display;
		Entry.Row.TokenTag = Tag;
		Entry.Row.TargetAttribute = FName(TargetAttr);
		Entry.Row.ModifierOp = FName(ModOp);
		Entry.Row.ModifierMagnitude = Mag;
		Entry.Row.CharmSocketName = FName(Socket);
		Entry.Row.Description = Desc;
		OutEntries.Add(MoveTemp(Entry));
	};

	AddToken(TEXT("TOK_MockingjayPin"), TEXT("Mockingjay Pin"), CornucopiaTags::Token_MockingjayPin,
	         TEXT("BowDrawStaminaCost"), TEXT("Multiply"), -0.12f, TEXT("socket_collar_left"),
	         TEXT("Reduces bow draw stamina drain by 12% and tightens sway."));
	AddToken(TEXT("TOK_CoalCharm"), TEXT("District 12 Coal Charm"), CornucopiaTags::Token_CoalCharm,
	         TEXT("SprintStaminaCost"), TEXT("Multiply"), -0.10f, TEXT("socket_wrist_left"),
	         TEXT("Reduces sprinting stamina drain by 10%."));
	AddToken(TEXT("TOK_SilverLocket"), TEXT("Silver Locket"), CornucopiaTags::Token_SilverLocket,
	         TEXT("IncomingBleedRate"), TEXT("Multiply"), -0.15f, TEXT("socket_collar_left"),
	         TEXT("Reduces incoming bleed rate by 15%."));
	AddToken(TEXT("TOK_WovenCord"), TEXT("Woven Reed Cord"), CornucopiaTags::Token_WovenCord,
	         TEXT("CraftDurationScale"), TEXT("Multiply"), -0.14f, TEXT("socket_wrist_right"),
	         TEXT("Speeds up radial field crafting by 14%."));
	AddToken(TEXT("TOK_RiverStone"), TEXT("Polished River Stone"), CornucopiaTags::Token_RiverStone,
	         TEXT("HydrationDrainRate"), TEXT("Multiply"), -0.12f, TEXT("socket_belt_left"),
	         TEXT("Conserves hydration by slowing drain by 12%."));
	AddToken(TEXT("TOK_PineNeedleBrooch"), TEXT("Pine Needle Brooch"), CornucopiaTags::Token_PineNeedleBrooch,
	         TEXT("CrouchNoiseRadius"), TEXT("Multiply"), -0.15f, TEXT("socket_collar_right"),
	         TEXT("Reduces crouch footstep hearing radius by 15%."));
	AddToken(TEXT("TOK_IronRing"), TEXT("Forged Iron Ring"), CornucopiaTags::Token_IronRing, TEXT("PoiseRegenRate"),
	         TEXT("Multiply"), 0.12f, TEXT("socket_hand_left"), TEXT("Accelerates combat poise recovery by 12%."));
	AddToken(TEXT("TOK_DriedHerbSachet"), TEXT("Dried Herb Sachet"), CornucopiaTags::Token_DriedHerbSachet,
	         TEXT("IncomingToxicityRate"), TEXT("Multiply"), -0.15f, TEXT("socket_belt_right"),
	         TEXT("Reduces toxicity accumulation from bad water or fog by 15%."));
}

struct FCharmFallbackAttachment
{
	TArray<FName> CandidateBones;
	FVector BoneRelativeOffset = FVector::ZeroVector;
	FRotator BoneRelativeRotation = FRotator::ZeroRotator;
	FVector FallbackBodyOffset = FVector::ZeroVector;
};

FCharmFallbackAttachment ResolveFallbackAttachmentForSocket(FName SocketName)
{
	FCharmFallbackAttachment Info;
	if (SocketName == FName(TEXT("socket_collar_left")))
	{
		Info.CandidateBones = {FName(TEXT("clavicle_l")), FName(TEXT("spine_03")), FName(TEXT("spine_02"))};
		Info.BoneRelativeOffset = FVector(6.0f, 8.0f, 2.0f);
		Info.FallbackBodyOffset = FVector(12.8f, -8.5f, 134.0f);
	}
	else if (SocketName == FName(TEXT("socket_collar_right")))
	{
		Info.CandidateBones = {FName(TEXT("clavicle_r")), FName(TEXT("spine_03")), FName(TEXT("spine_02"))};
		Info.BoneRelativeOffset = FVector(6.0f, -8.0f, 2.0f);
		Info.FallbackBodyOffset = FVector(12.8f, 8.5f, 134.0f);
	}
	else if (SocketName == FName(TEXT("socket_wrist_left")))
	{
		Info.CandidateBones = {FName(TEXT("lowerarm_l")), FName(TEXT("hand_l"))};
		Info.BoneRelativeOffset = FVector(18.0f, 0.0f, 2.5f);
		Info.FallbackBodyOffset = FVector(2.5f, -25.5f, 92.0f);
	}
	else if (SocketName == FName(TEXT("socket_wrist_right")))
	{
		Info.CandidateBones = {FName(TEXT("lowerarm_r")), FName(TEXT("hand_r"))};
		Info.BoneRelativeOffset = FVector(18.0f, 0.0f, 2.5f);
		Info.FallbackBodyOffset = FVector(2.5f, 25.5f, 92.0f);
	}
	else if (SocketName == FName(TEXT("socket_belt_left")))
	{
		Info.CandidateBones = {FName(TEXT("pelvis")), FName(TEXT("spine_01"))};
		Info.BoneRelativeOffset = FVector(4.0f, -15.0f, 2.0f);
		Info.FallbackBodyOffset = FVector(9.5f, -18.5f, 88.0f);
	}
	else if (SocketName == FName(TEXT("socket_belt_right")))
	{
		Info.CandidateBones = {FName(TEXT("pelvis")), FName(TEXT("spine_01"))};
		Info.BoneRelativeOffset = FVector(4.0f, 15.0f, 2.0f);
		Info.FallbackBodyOffset = FVector(9.5f, 18.5f, 88.0f);
	}
	else if (SocketName == FName(TEXT("socket_hand_left")))
	{
		Info.CandidateBones = {FName(TEXT("hand_l")), FName(TEXT("lowerarm_l"))};
		Info.BoneRelativeOffset = FVector(6.0f, 0.0f, 1.5f);
		Info.FallbackBodyOffset = FVector(4.5f, -25.5f, 85.0f);
	}
	else
	{
		Info.CandidateBones = {FName(TEXT("spine_03")), FName(TEXT("spine_02"))};
		Info.BoneRelativeOffset = FVector(10.0f, 0.0f, 4.0f);
		Info.FallbackBodyOffset = FVector(13.0f, 0.0f, 130.0f);
	}
	return Info;
}

void GetCharmColorsForToken(FName TokenId, FLinearColor& OutPrimary, FLinearColor& OutAccent)
{
	if (TokenId == FName(TEXT("TOK_MockingjayPin")))
	{
		OutPrimary = FLinearColor(0.85f, 0.64f, 0.18f, 1.0f); // Burnished Mockingjay Gold
		OutAccent = FLinearColor(0.96f, 0.84f, 0.42f, 1.0f);
	}
	else if (TokenId == FName(TEXT("TOK_CoalCharm")))
	{
		OutPrimary = FLinearColor(0.09f, 0.10f, 0.12f, 1.0f); // District 12 Anthracite Coal
		OutAccent = FLinearColor(0.80f, 0.36f, 0.12f, 1.0f);  // Warm Seam Ember
	}
	else if (TokenId == FName(TEXT("TOK_SilverLocket")))
	{
		OutPrimary = FLinearColor(0.76f, 0.80f, 0.85f, 1.0f); // Brushed Silver
		OutAccent = FLinearColor(0.94f, 0.96f, 0.98f, 1.0f);
	}
	else if (TokenId == FName(TEXT("TOK_WovenCord")))
	{
		OutPrimary = FLinearColor(0.58f, 0.44f, 0.24f, 1.0f); // Woven Reed Cord
		OutAccent = FLinearColor(0.78f, 0.66f, 0.42f, 1.0f);
	}
	else if (TokenId == FName(TEXT("TOK_RiverStone")))
	{
		OutPrimary = FLinearColor(0.24f, 0.44f, 0.47f, 1.0f); // Polished River Stone
		OutAccent = FLinearColor(0.56f, 0.72f, 0.74f, 1.0f);
	}
	else if (TokenId == FName(TEXT("TOK_PineNeedleBrooch")))
	{
		OutPrimary = FLinearColor(0.16f, 0.36f, 0.20f, 1.0f); // Evergreen Pine Brooch
		OutAccent = FLinearColor(0.68f, 0.50f, 0.22f, 1.0f);  // Bronze Clasp
	}
	else if (TokenId == FName(TEXT("TOK_IronRing")))
	{
		OutPrimary = FLinearColor(0.32f, 0.35f, 0.39f, 1.0f); // Forged Iron
		OutAccent = FLinearColor(0.60f, 0.63f, 0.68f, 1.0f);
	}
	else
	{
		OutPrimary = FLinearColor(0.40f, 0.47f, 0.24f, 1.0f); // Dried Herb Sachet
		OutAccent = FLinearColor(0.66f, 0.56f, 0.34f, 1.0f);  // Twine Tie
	}
}

void AppendCharmTri(UE::Geometry::FDynamicMesh3& Mesh, int32 V0, int32 V1, int32 V2, const FVector3d& OutwardHint,
                    const FVector4f& Color, int32 MaterialID)
{
	const FVector3d P0 = Mesh.GetVertex(V0);
	const FVector3d P1 = Mesh.GetVertex(V1);
	const FVector3d P2 = Mesh.GetVertex(V2);

	FVector3d N = (P2 - P0).Cross(P1 - P0);
	if (N.SquaredLength() <= UE_DOUBLE_SMALL_NUMBER)
	{
		return;
	}

	int32 A = V0;
	int32 B = V1;
	int32 C = V2;
	if (N.Dot(OutwardHint) < 0.0)
	{
		Swap(B, C);
		N = -N;
	}
	N.Normalize();

	const int32 Tri = Mesh.AppendTriangle(A, B, C);
	if (Tri < 0)
	{
		return;
	}

	UE::Geometry::FDynamicMeshNormalOverlay* Normals = Mesh.Attributes()->PrimaryNormals();
	UE::Geometry::FDynamicMeshUVOverlay* UVs = Mesh.Attributes()->PrimaryUV();
	UE::Geometry::FDynamicMeshColorOverlay* Colors = Mesh.Attributes()->PrimaryColors();
	UE::Geometry::FDynamicMeshMaterialAttribute* MatAttr = Mesh.Attributes()->GetMaterialID();

	const FVector3f FaceN(static_cast<float>(N.X), static_cast<float>(N.Y), static_cast<float>(N.Z));
	const int32 N0 = Normals->AppendElement(FaceN);
	const int32 N1 = Normals->AppendElement(FaceN);
	const int32 N2 = Normals->AppendElement(FaceN);
	Normals->SetTriangle(Tri, UE::Geometry::FIndex3i(N0, N1, N2));

	const int32 U0 = UVs->AppendElement(FVector2f(0.0f, 0.0f));
	const int32 U1 = UVs->AppendElement(FVector2f(1.0f, 0.0f));
	const int32 U2 = UVs->AppendElement(FVector2f(0.5f, 1.0f));
	UVs->SetTriangle(Tri, UE::Geometry::FIndex3i(U0, U1, U2));

	const int32 C0 = Colors->AppendElement(Color);
	const int32 C1 = Colors->AppendElement(Color);
	const int32 C2 = Colors->AppendElement(Color);
	Colors->SetTriangle(Tri, UE::Geometry::FIndex3i(C0, C1, C2));

	if (MatAttr)
	{
		MatAttr->SetValue(Tri, MaterialID);
	}
}

void AppendCharmBox(UE::Geometry::FDynamicMesh3& Mesh, const FVector3d& Center, const FVector3d& HalfExtents,
                    const FVector4f& Color, int32 MaterialID)
{
	const double X0 = Center.X - HalfExtents.X;
	const double X1 = Center.X + HalfExtents.X;
	const double Y0 = Center.Y - HalfExtents.Y;
	const double Y1 = Center.Y + HalfExtents.Y;
	const double Z0 = Center.Z - HalfExtents.Z;
	const double Z1 = Center.Z + HalfExtents.Z;

	const int32 V[8] = {
	    Mesh.AppendVertex(FVector3d(X0, Y0, Z0)), Mesh.AppendVertex(FVector3d(X1, Y0, Z0)),
	    Mesh.AppendVertex(FVector3d(X1, Y1, Z0)), Mesh.AppendVertex(FVector3d(X0, Y1, Z0)),
	    Mesh.AppendVertex(FVector3d(X0, Y0, Z1)), Mesh.AppendVertex(FVector3d(X1, Y0, Z1)),
	    Mesh.AppendVertex(FVector3d(X1, Y1, Z1)), Mesh.AppendVertex(FVector3d(X0, Y1, Z1)),
	};

	auto Quad = [&](int32 A, int32 B, int32 C, int32 D, const FVector3d& Hint)
	{
		AppendCharmTri(Mesh, A, B, C, Hint, Color, MaterialID);
		AppendCharmTri(Mesh, A, C, D, Hint, Color, MaterialID);
	};

	Quad(V[4], V[5], V[6], V[7], FVector3d(0.0, 0.0, 1.0));
	Quad(V[0], V[3], V[2], V[1], FVector3d(0.0, 0.0, -1.0));
	Quad(V[1], V[2], V[6], V[5], FVector3d(1.0, 0.0, 0.0));
	Quad(V[0], V[4], V[7], V[3], FVector3d(-1.0, 0.0, 0.0));
	Quad(V[3], V[7], V[6], V[2], FVector3d(0.0, 1.0, 0.0));
	Quad(V[0], V[1], V[5], V[4], FVector3d(0.0, -1.0, 0.0));
}

void AppendCharmPrismDisc(UE::Geometry::FDynamicMesh3& Mesh, const FVector3d& Center, double RadiusY, double RadiusZ,
                          double HalfThicknessX, int32 Sides, const FVector4f& Color, int32 MaterialID)
{
	const int32 FrontCenter = Mesh.AppendVertex(Center + FVector3d(HalfThicknessX, 0.0, 0.0));
	const int32 BackCenter = Mesh.AppendVertex(Center + FVector3d(-HalfThicknessX, 0.0, 0.0));

	TArray<int32> FrontRing;
	TArray<int32> BackRing;
	FrontRing.Reserve(Sides);
	BackRing.Reserve(Sides);

	for (int32 i = 0; i < Sides; ++i)
	{
		const double Angle = (static_cast<double>(i) / static_cast<double>(Sides)) * UE_DOUBLE_TWO_PI;
		const double Y = FMath::Cos(Angle) * RadiusY;
		const double Z = FMath::Sin(Angle) * RadiusZ;
		FrontRing.Add(Mesh.AppendVertex(Center + FVector3d(HalfThicknessX, Y, Z)));
		BackRing.Add(Mesh.AppendVertex(Center + FVector3d(-HalfThicknessX, Y, Z)));
	}

	for (int32 i = 0; i < Sides; ++i)
	{
		const int32 Next = (i + 1) % Sides;
		AppendCharmTri(Mesh, FrontCenter, FrontRing[i], FrontRing[Next], FVector3d(1.0, 0.0, 0.0), Color, MaterialID);
		AppendCharmTri(Mesh, BackCenter, BackRing[Next], BackRing[i], FVector3d(-1.0, 0.0, 0.0), Color, MaterialID);

		const double MidAngle = ((static_cast<double>(i) + 0.5) / static_cast<double>(Sides)) * UE_DOUBLE_TWO_PI;
		const FVector3d RadialHint(0.0, FMath::Cos(MidAngle), FMath::Sin(MidAngle));
		AppendCharmTri(Mesh, BackRing[i], FrontRing[i], FrontRing[Next], RadialHint, Color, MaterialID);
		AppendCharmTri(Mesh, BackRing[i], FrontRing[Next], BackRing[Next], RadialHint, Color, MaterialID);
	}
}
} // namespace

UTributeTokenComponent::UTributeTokenComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UTributeTokenComponent::BeginPlay()
{
	Super::BeginPlay();
}

void UTributeTokenComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	RemoveEquippedToken();
	Super::EndPlay(EndPlayReason);
}

void UTributeTokenComponent::LoadAllTokenEntries(const UDataTable* OverrideTable,
                                                 TArray<FNamedTributeTokenEntry>& OutEntries)
{
	OutEntries.Reset();

	const UDataTable* EffectiveTable = OverrideTable;
	if (!EffectiveTable)
	{
		static const FSoftObjectPath TokenTablePath(TEXT("/Game/Cornucopia/Data/DT_TributeTokens.DT_TributeTokens"));
		if (FPackageName::DoesPackageExist(TokenTablePath.GetLongPackageName()))
		{
			EffectiveTable = Cast<UDataTable>(TokenTablePath.TryLoad());
		}
	}

	if (EffectiveTable)
	{
		TArray<FName> RowNames = EffectiveTable->GetRowNames();
		RowNames.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });

		for (const FName& RowName : RowNames)
		{
			if (const FTributeTokenRow* Row =
			        EffectiveTable->FindRow<FTributeTokenRow>(RowName, TEXT("LoadAllTokenEntries")))
			{
				FNamedTributeTokenEntry Entry;
				Entry.TokenId = RowName;
				Entry.Row = *Row;
				if (!Entry.Row.TokenTag.IsValid())
				{
					Entry.Row.TokenTag = ResolveNativeTokenTag(RowName);
				}
				OutEntries.Add(MoveTemp(Entry));
			}
		}
	}

	if (OutEntries.IsEmpty())
	{
		if (!TryLoadEntriesFromRawCsv(OutEntries))
		{
			PopulateFallbackTokenEntries(OutEntries);
		}
	}

	OutEntries.Sort([](const FNamedTributeTokenEntry& A, const FNamedTributeTokenEntry& B)
	                { return A.TokenId.LexicalLess(B.TokenId); });
}

bool UTributeTokenComponent::ResolveTokenEntry(FName QueryTokenId, const UDataTable* OverrideTable,
                                               FNamedTributeTokenEntry& OutEntry)
{
	if (QueryTokenId.IsNone())
	{
		return false;
	}

	TArray<FNamedTributeTokenEntry> Entries;
	LoadAllTokenEntries(OverrideTable, Entries);

	const FString QueryStr = QueryTokenId.ToString().TrimStartAndEnd();
	for (const FNamedTributeTokenEntry& Entry : Entries)
	{
		if (Entry.TokenId == QueryTokenId || Entry.TokenId.ToString().Equals(QueryStr, ESearchCase::IgnoreCase))
		{
			OutEntry = Entry;
			return true;
		}
	}

	// Friendly fallback: accept short names ("MockingjayPin"), display names, or Token.* tag strings
	for (const FNamedTributeTokenEntry& Entry : Entries)
	{
		FString ShortId = Entry.TokenId.ToString();
		ShortId.RemoveFromStart(TEXT("TOK_"));

		if (ShortId.Equals(QueryStr, ESearchCase::IgnoreCase) ||
		    Entry.Row.DisplayName.Equals(QueryStr, ESearchCase::IgnoreCase) ||
		    (Entry.Row.TokenTag.IsValid() && Entry.Row.TokenTag.ToString().Equals(QueryStr, ESearchCase::IgnoreCase)))
		{
			OutEntry = Entry;
			return true;
		}
	}

	return false;
}

float UTributeTokenComponent::ComputeClampedSignedDelta(float RawMagnitude)
{
	if (FMath::IsNearlyZero(RawMagnitude))
	{
		return 0.0f;
	}

	const float Sign = (RawMagnitude < 0.0f) ? -1.0f : 1.0f;
	const float ClampedAbs = FMath::Clamp(FMath::Abs(RawMagnitude), MinModifierAbsMagnitude, MaxModifierAbsMagnitude);
	return Sign * ClampedAbs;
}

float UTributeTokenComponent::ComputeClampedModifierScalar(FName ModifierOp, float RawMagnitude)
{
	const float SignedDelta = ComputeClampedSignedDelta(RawMagnitude);
	if (ModifierOp == FName(TEXT("Override")))
	{
		return FMath::Clamp(RawMagnitude, MinTokenScalarBound, MaxTokenScalarBound);
	}
	return FMath::Clamp(1.0f + SignedDelta, MinTokenScalarBound, MaxTokenScalarBound);
}

TArray<FNamedTributeTokenEntry> UTributeTokenComponent::GetAvailableTokens()
{
	TArray<FNamedTributeTokenEntry> Entries;
	LoadAllTokenEntries(nullptr, Entries);
	return Entries;
}

UTributeAbilitySystemComponent* UTributeTokenComponent::ResolveOwnerASC() const
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor)
	{
		return nullptr;
	}

	if (const IAbilitySystemInterface* ASI = Cast<IAbilitySystemInterface>(OwnerActor))
	{
		return Cast<UTributeAbilitySystemComponent>(ASI->GetAbilitySystemComponent());
	}
	return OwnerActor->FindComponentByClass<UTributeAbilitySystemComponent>();
}

const UTributeAttributeSet* UTributeTokenComponent::ResolveOwnerAttributeSet() const
{
	const UTributeAbilitySystemComponent* ASC = ResolveOwnerASC();
	return ASC ? ASC->GetSet<UTributeAttributeSet>() : nullptr;
}

UGameplayEffect* UTributeTokenComponent::BuildPassiveTokenGameplayEffect(FName TokenId, const FTributeTokenRow& Row,
                                                                         const FGameplayAttribute& TargetAttr,
                                                                         float ClampedScalar, float ClampedDelta)
{
	const FName EffectName = MakeUniqueObjectName(this, UGameplayEffect::StaticClass(),
	                                              FName(*FString::Printf(TEXT("GE_%s"), *TokenId.ToString())));
	UGameplayEffect* TokenGE = NewObject<UGameplayEffect>(this, EffectName, RF_Transient);
	if (!TokenGE)
	{
		return nullptr;
	}

	// §1.5 Failure Mode #5: Infinite passive GE with AggregateBySource & StackLimitCount = 1
	TokenGE->DurationPolicy = EGameplayEffectDurationType::Infinite;
	TokenGE->StackingType = EGameplayEffectStackingType::AggregateBySource;
	TokenGE->StackLimitCount = 1;
	TokenGE->bDenyOverflowApplication = true;
	TokenGE->StackDurationRefreshPolicy = EGameplayEffectStackingDurationPolicy::NeverRefresh;
	TokenGE->StackPeriodResetPolicy = EGameplayEffectStackingPeriodPolicy::NeverReset;
	TokenGE->StackExpirationPolicy = EGameplayEffectStackingExpirationPolicy::ClearEntireStack;
	TokenGE->bFactorInStackCount = false;

	// Grant the unique Token.* GameplayTag via UE 5.6 UTargetTagsGameplayEffectComponent
	if (Row.TokenTag.IsValid())
	{
		UTargetTagsGameplayEffectComponent& TargetTagsComp =
		    TokenGE->FindOrAddComponent<UTargetTagsGameplayEffectComponent>();
		FInheritedTagContainer TagChanges = TargetTagsComp.GetConfiguredTargetTagChanges();
		TagChanges.Added.AddTag(Row.TokenTag);
		TargetTagsComp.SetAndApplyTargetTagChanges(TagChanges);
	}

	// Add the single strictly bounded modifier (5%-15% => scalar in [0.85, 1.15])
	FGameplayModifierInfo ModInfo;
	ModInfo.Attribute = TargetAttr;
	if (Row.ModifierOp == FName(TEXT("Add")) || Row.ModifierOp == FName(TEXT("Additive")))
	{
		ModInfo.ModifierOp = EGameplayModOp::Additive;
		ModInfo.ModifierMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(ClampedDelta));
	}
	else if (Row.ModifierOp == FName(TEXT("Override")))
	{
		ModInfo.ModifierOp = EGameplayModOp::Override;
		ModInfo.ModifierMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(ClampedScalar));
	}
	else
	{
		ModInfo.ModifierOp = EGameplayModOp::Multiplicitive;
		ModInfo.ModifierMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(ClampedScalar));
	}
	TokenGE->Modifiers.Add(ModInfo);

	return TokenGE;
}

bool UTributeTokenComponent::ApplyToken(FName TokenRowName)
{
	UTributeAbilitySystemComponent* ASC = ResolveOwnerASC();
	if (!ASC)
	{
		UE_LOG(LogCornucopia, Warning, TEXT("UTributeTokenComponent::ApplyToken('%s') failed: owner %s has no ASC."),
		       *TokenRowName.ToString(), *GetNameSafe(GetOwner()));
		return false;
	}

	// §1.5 Failure Mode #5: runtime assert TokenTagCount == 0 before applying any Tribute Token passive GE
	const int32 ExistingTokenTagCount = ASC->GetEquippedTokenTagCount();
	if (!ensureMsgf(ExistingTokenTagCount == 0 && !HasEquippedToken(),
	                TEXT("UTributeTokenComponent::ApplyToken blocked duplicate/stacked token '%s' on %s "
	                     "(TokenTagCount=%d, ExistingToken=%s)"),
	                *TokenRowName.ToString(), *GetNameSafe(GetOwner()), ExistingTokenTagCount,
	                *EquippedTokenId.ToString()))
	{
		return false;
	}

	FNamedTributeTokenEntry Entry;
	if (!ResolveTokenEntry(TokenRowName, TokensDataTable, Entry))
	{
		UE_LOG(LogCornucopia, Warning, TEXT("UTributeTokenComponent::ApplyToken: unknown TokenRowName '%s' on %s."),
		       *TokenRowName.ToString(), *GetNameSafe(GetOwner()));
		return false;
	}

	if (!Entry.Row.TokenTag.IsValid())
	{
		Entry.Row.TokenTag = ResolveNativeTokenTag(Entry.TokenId);
	}

	static const FGameplayTag TokenRoot = FGameplayTag::RequestGameplayTag(FName(TEXT("Token")), false);
	if (!Entry.Row.TokenTag.IsValid() || (TokenRoot.IsValid() && !Entry.Row.TokenTag.MatchesTag(TokenRoot)))
	{
		UE_LOG(LogCornucopia, Error,
		       TEXT("UTributeTokenComponent::ApplyToken('%s') rejected: invalid Token.* GameplayTag '%s'."),
		       *Entry.TokenId.ToString(), *Entry.Row.TokenTag.ToString());
		return false;
	}

	const FGameplayAttribute TargetAttr =
	    UTributeAttributeSet::FindTokenTargetAttributeByName(Entry.Row.TargetAttribute);
	if (!TargetAttr.IsValid())
	{
		UE_LOG(LogCornucopia, Error,
		       TEXT("UTributeTokenComponent::ApplyToken('%s') rejected: TargetAttribute '%s' not found on "
		            "UTributeAttributeSet."),
		       *Entry.TokenId.ToString(), *Entry.Row.TargetAttribute.ToString());
		return false;
	}

	const float ClampedDelta = ComputeClampedSignedDelta(Entry.Row.ModifierMagnitude);
	const float ClampedScalar = ComputeClampedModifierScalar(Entry.Row.ModifierOp, Entry.Row.ModifierMagnitude);

	ActiveTokenEffectTemplate =
	    BuildPassiveTokenGameplayEffect(Entry.TokenId, Entry.Row, TargetAttr, ClampedScalar, ClampedDelta);
	if (!ActiveTokenEffectTemplate)
	{
		return false;
	}

	FGameplayEffectContextHandle ContextHandle = ASC->MakeEffectContext();
	ContextHandle.AddSourceObject(this);
	const FGameplayEffectSpec Spec(ActiveTokenEffectTemplate, ContextHandle, 1.0f);
	const FActiveGameplayEffectHandle AppliedHandle = ASC->ApplyGameplayEffectSpecToSelf(Spec);
	if (!AppliedHandle.IsValid())
	{
		UE_LOG(LogCornucopia, Error, TEXT("UTributeTokenComponent::ApplyToken('%s') failed to apply passive GE on %s."),
		       *Entry.TokenId.ToString(), *GetNameSafe(GetOwner()));
		ActiveTokenEffectTemplate = nullptr;
		return false;
	}

	if (!ASC->RegisterActiveTokenEffect(AppliedHandle, Entry.Row.TokenTag))
	{
		ActiveTokenEffectTemplate = nullptr;
		return false;
	}

	EquippedTokenId = Entry.TokenId;
	EquippedTokenRow = Entry.Row;
	AppliedModifierScalar = ClampedScalar;
	ActiveTokenEffectHandle = AppliedHandle;

	CreateOrUpdateCharmVisual();

	const UTributeAttributeSet* Attrs = ResolveOwnerAttributeSet();
	const float LiveAttrVal = Attrs ? TargetAttr.GetNumericValue(Attrs) : ClampedScalar;

	UE_LOG(LogCornucopia, Log,
	       TEXT("UTributeTokenComponent equipped %s (%s) on %s | Tag=%s | Target=%s=%.2f | Stack=%d | TokenTags=%d | "
	            "CharmAttach=%s"),
	       *EquippedTokenId.ToString(), *EquippedTokenRow.DisplayName, *GetNameSafe(GetOwner()),
	       *EquippedTokenRow.TokenTag.ToString(), *EquippedTokenRow.TargetAttribute.ToString(), LiveAttrVal,
	       GetActiveTokenStackCount(), ASC->GetEquippedTokenTagCount(), *ResolvedCharmAttachSocket.ToString());

	OnTokenChanged.Broadcast(EquippedTokenId, EquippedTokenRow.TokenTag);
	return true;
}

bool UTributeTokenComponent::EquipToken(FName TokenRowName)
{
	FNamedTributeTokenEntry Entry;
	if (!ResolveTokenEntry(TokenRowName, TokensDataTable, Entry))
	{
		UE_LOG(LogCornucopia, Warning, TEXT("UTributeTokenComponent::EquipToken: unknown token '%s'."),
		       *TokenRowName.ToString());
		return false;
	}

	if (HasEquippedToken() || (ResolveOwnerASC() && ResolveOwnerASC()->HasEquippedTokenTag()))
	{
		RemoveEquippedToken();
	}

	return ApplyToken(Entry.TokenId);
}

void UTributeTokenComponent::RemoveEquippedToken()
{
	const bool bHadToken = !EquippedTokenId.IsNone() || ActiveTokenEffectHandle.IsValid();

	if (UTributeAbilitySystemComponent* ASC = ResolveOwnerASC())
	{
		ASC->ClearActiveTokenEffect();
		if (ActiveTokenEffectHandle.IsValid())
		{
			ASC->RemoveActiveGameplayEffect(ActiveTokenEffectHandle);
		}
	}

	ActiveTokenEffectHandle.Invalidate();
	ActiveTokenEffectTemplate = nullptr;
	EquippedTokenId = NAME_None;
	EquippedTokenRow = FTributeTokenRow{};
	AppliedModifierScalar = 1.0f;
	ResolvedCharmAttachSocket = NAME_None;

	DestroyCharmVisuals();

	if (bHadToken)
	{
		OnTokenChanged.Broadcast(NAME_None, FGameplayTag());
	}
}

bool UTributeTokenComponent::RollAndEquipSeededToken()
{
	TArray<FNamedTributeTokenEntry> Entries;
	LoadAllTokenEntries(TokensDataTable, Entries);
	if (Entries.IsEmpty())
	{
		return false;
	}

	int32 SelectedIndex = 0;
	if (const UWorld* World = GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (UCornucopiaRNGSubsystem* RNG = GI->GetSubsystem<UCornucopiaRNGSubsystem>())
			{
				SelectedIndex = RNG->RandRangeInt(ECornucopiaRNGChannel::Tokens, 0, Entries.Num() - 1);
			}
		}
	}

	return EquipToken(Entries[SelectedIndex].TokenId);
}

void UTributeTokenComponent::RefreshCharmAttachment()
{
	if (!HasEquippedToken())
	{
		return;
	}

	if (OverrideCharmStaticMesh)
	{
		AttachCharmComponent(OverrideCharmStaticMesh);
	}
	else if (ProceduralCharmMesh)
	{
		AttachCharmComponent(ProceduralCharmMesh);
	}
	else
	{
		CreateOrUpdateCharmVisual();
	}
}

int32 UTributeTokenComponent::GetActiveTokenStackCount() const
{
	const UTributeAbilitySystemComponent* ASC = ResolveOwnerASC();
	return ASC ? ASC->GetActiveTokenStackCount() : 0;
}

bool UTributeTokenComponent::IsCharmVisualAttached() const
{
	if (OverrideCharmStaticMesh && OverrideCharmStaticMesh->GetAttachParent() != nullptr)
	{
		return true;
	}
	return ProceduralCharmMesh && ProceduralCharmMesh->GetAttachParent() != nullptr;
}

FString UTributeTokenComponent::FormatTokenSummary() const
{
	const UTributeAbilitySystemComponent* ASC = ResolveOwnerASC();
	const UTributeAttributeSet* Attrs = ResolveOwnerAttributeSet();

	if (!HasEquippedToken())
	{
		return FString::Printf(TEXT("Token=<none> | TokenTags=%d | Stack=0"),
		                       ASC ? ASC->GetEquippedTokenTagCount() : 0);
	}

	const FGameplayAttribute TargetAttr =
	    UTributeAttributeSet::FindTokenTargetAttributeByName(EquippedTokenRow.TargetAttribute);
	const float LiveValue = (Attrs && TargetAttr.IsValid()) ? TargetAttr.GetNumericValue(Attrs) : AppliedModifierScalar;

	return FString::Printf(
	    TEXT("Token=%s (%s) | Tag=%s | %s=%.2f (raw=%.2f) | Stack=%d | TokenTags=%d | Charm=%s -> %s"),
	    *EquippedTokenId.ToString(), *EquippedTokenRow.DisplayName, *EquippedTokenRow.TokenTag.ToString(),
	    *EquippedTokenRow.TargetAttribute.ToString(), LiveValue, EquippedTokenRow.ModifierMagnitude,
	    GetActiveTokenStackCount(), ASC ? ASC->GetEquippedTokenTagCount() : 0,
	    *EquippedTokenRow.CharmSocketName.ToString(), *ResolvedCharmAttachSocket.ToString());
}

void UTributeTokenComponent::CreateOrUpdateCharmVisual()
{
	DestroyCharmVisuals();

	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || EquippedTokenId.IsNone())
	{
		return;
	}

	// 1. Optional authored UStaticMesh override if configured on Blueprint subclass
	if (const TSoftObjectPtr<UStaticMesh>* MeshOverridePtr = TokenCharmMeshOverrides.Find(EquippedTokenId))
	{
		const FSoftObjectPath MeshPath = MeshOverridePtr->ToSoftObjectPath();
		if (MeshPath.IsValid() && FPackageName::DoesPackageExist(MeshPath.GetLongPackageName()))
		{
			if (UStaticMesh* LoadedMesh = Cast<UStaticMesh>(MeshPath.TryLoad()))
			{
				OverrideCharmStaticMesh =
				    NewObject<UStaticMeshComponent>(OwnerActor, TEXT("TributeTokenCharmStaticMesh"), RF_Transient);
				if (OverrideCharmStaticMesh)
				{
					OverrideCharmStaticMesh->SetStaticMesh(LoadedMesh);
					OverrideCharmStaticMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					OverrideCharmStaticMesh->SetGenerateOverlapEvents(false);
					OverrideCharmStaticMesh->SetCastShadow(false);
					OverrideCharmStaticMesh->PrimaryComponentTick.bCanEverTick = false;
					OverrideCharmStaticMesh->PrimaryComponentTick.bStartWithTickEnabled = false;
					OverrideCharmStaticMesh->RegisterComponent();
					OverrideCharmStaticMesh->SetComponentTickEnabled(false);
					AttachCharmComponent(OverrideCharmStaticMesh);
					return;
				}
			}
		}
	}

	// 2. Default lightweight procedural diegetic charm emblem (zero external asset dependencies)
	ProceduralCharmMesh =
	    NewObject<UDynamicMeshComponent>(OwnerActor, TEXT("TributeTokenCharmDynamicMesh"), RF_Transient);
	if (!ProceduralCharmMesh)
	{
		return;
	}

	ProceduralCharmMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ProceduralCharmMesh->SetGenerateOverlapEvents(false);
	ProceduralCharmMesh->SetCastShadow(false);
	ProceduralCharmMesh->PrimaryComponentTick.bCanEverTick = false;
	ProceduralCharmMesh->PrimaryComponentTick.bStartWithTickEnabled = false;
	ProceduralCharmMesh->RegisterComponent();
	ProceduralCharmMesh->SetComponentTickEnabled(false);

	BuildProceduralCharmMesh(ProceduralCharmMesh, EquippedTokenId);
	AttachCharmComponent(ProceduralCharmMesh);
}

void UTributeTokenComponent::AttachCharmComponent(USceneComponent* CharmComp)
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !CharmComp)
	{
		return;
	}

	const FName DesiredSocket = EquippedTokenRow.CharmSocketName;
	const FCharmFallbackAttachment FallbackInfo = ResolveFallbackAttachmentForSocket(DesiredSocket);

	ATributeCharacter* TributeChar = Cast<ATributeCharacter>(OwnerActor);
	USkeletalMeshComponent* SkelMesh = TributeChar ? TributeChar->GetMesh() : nullptr;

	// Priority 1: Exact authored socket on SkeletalMesh (e.g. socket_collar_left)
	if (SkelMesh && SkelMesh->GetSkeletalMeshAsset() && !DesiredSocket.IsNone() &&
	    SkelMesh->DoesSocketExist(DesiredSocket))
	{
		CharmComp->AttachToComponent(SkelMesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale, DesiredSocket);
		CharmComp->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
		ResolvedCharmAttachSocket = DesiredSocket;
		return;
	}

	// Priority 2: Standard UE Mannequin / GASP bone fallback (checked with DoesSocketExist -> zero warnings)
	if (SkelMesh && SkelMesh->GetSkeletalMeshAsset())
	{
		for (const FName& BoneName : FallbackInfo.CandidateBones)
		{
			if (SkelMesh->DoesSocketExist(BoneName))
			{
				CharmComp->AttachToComponent(SkelMesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale,
				                             BoneName);
				CharmComp->SetRelativeLocationAndRotation(FallbackInfo.BoneRelativeOffset,
				                                          FallbackInfo.BoneRelativeRotation);
				ResolvedCharmAttachSocket = BoneName;
				return;
			}
		}
	}

	// Priority 3: FallbackBodyMesh or RootComponent anatomical placement
	USceneComponent* FallbackParent = (TributeChar && TributeChar->GetFallbackBodyMesh())
	                                      ? static_cast<USceneComponent*>(TributeChar->GetFallbackBodyMesh())
	                                      : OwnerActor->GetRootComponent();
	if (FallbackParent)
	{
		CharmComp->AttachToComponent(FallbackParent, FAttachmentTransformRules::KeepRelativeTransform);
		CharmComp->SetRelativeLocationAndRotation(FallbackInfo.FallbackBodyOffset, FRotator::ZeroRotator);
		ResolvedCharmAttachSocket = DesiredSocket.IsNone() ? FName(TEXT("FallbackBody"))
		                                                   : FName(*(DesiredSocket.ToString() + TEXT("_Fallback")));
	}
}

void UTributeTokenComponent::DestroyCharmVisuals()
{
	if (ProceduralCharmMesh)
	{
		ProceduralCharmMesh->DestroyComponent();
		ProceduralCharmMesh = nullptr;
	}
	if (OverrideCharmStaticMesh)
	{
		OverrideCharmStaticMesh->DestroyComponent();
		OverrideCharmStaticMesh = nullptr;
	}
	CharmPrimaryMaterial = nullptr;
	CharmAccentMaterial = nullptr;
}

void UTributeTokenComponent::BuildProceduralCharmMesh(UDynamicMeshComponent* TargetMesh, FName TokenId)
{
	if (!TargetMesh)
	{
		return;
	}

	FLinearColor PrimaryColor;
	FLinearColor AccentColor;
	GetCharmColorsForToken(TokenId, PrimaryColor, AccentColor);

	const FVector4f PrimaryV4(PrimaryColor.R, PrimaryColor.G, PrimaryColor.B, 1.0f);
	const FVector4f AccentV4(AccentColor.R, AccentColor.G, AccentColor.B, 1.0f);

	UE::Geometry::FDynamicMesh3 Mesh;
	Mesh.EnableAttributes();
	Mesh.Attributes()->EnablePrimaryColors();
	Mesh.Attributes()->EnableMaterialID();

	if (TokenId == FName(TEXT("TOK_MockingjayPin")))
	{
		// Circular burnished gold medallion + swept wing bar
		AppendCharmPrismDisc(Mesh, FVector3d::ZeroVector, 3.2, 3.2, 0.55, 12, PrimaryV4, CharmMat_Primary);
		AppendCharmBox(Mesh, FVector3d(0.45, 0.0, 0.4), FVector3d(0.30, 2.4, 0.75), AccentV4, CharmMat_Accent);
		AppendCharmBox(Mesh, FVector3d(0.50, 0.4, 1.4), FVector3d(0.25, 1.3, 0.65), AccentV4, CharmMat_Accent);
	}
	else if (TokenId == FName(TEXT("TOK_CoalCharm")))
	{
		// Faceted District 12 anthracite crystal with warm ember band
		AppendCharmPrismDisc(Mesh, FVector3d::ZeroVector, 2.4, 3.4, 1.3, 6, PrimaryV4, CharmMat_Primary);
		AppendCharmBox(Mesh, FVector3d(0.2, 0.0, 0.0), FVector3d(1.45, 2.55, 0.45), AccentV4, CharmMat_Accent);
	}
	else if (TokenId == FName(TEXT("TOK_SilverLocket")))
	{
		// Oval brushed-silver locket with inner crest
		AppendCharmPrismDisc(Mesh, FVector3d::ZeroVector, 2.4, 3.2, 0.75, 12, PrimaryV4, CharmMat_Primary);
		AppendCharmPrismDisc(Mesh, FVector3d(0.45, 0.0, 0.0), 1.4, 2.0, 0.40, 10, AccentV4, CharmMat_Accent);
	}
	else if (TokenId == FName(TEXT("TOK_WovenCord")))
	{
		// Braided wrist cuff band
		AppendCharmBox(Mesh, FVector3d::ZeroVector, FVector3d(2.6, 2.6, 1.1), PrimaryV4, CharmMat_Primary);
		AppendCharmBox(Mesh, FVector3d(0.0, 0.0, 0.0), FVector3d(2.8, 2.8, 0.35), AccentV4, CharmMat_Accent);
	}
	else if (TokenId == FName(TEXT("TOK_RiverStone")))
	{
		// Smooth oval river pebble on cord
		AppendCharmPrismDisc(Mesh, FVector3d::ZeroVector, 2.8, 2.1, 1.25, 10, PrimaryV4, CharmMat_Primary);
		AppendCharmBox(Mesh, FVector3d(0.0, 0.0, 2.3), FVector3d(0.6, 0.8, 0.6), AccentV4, CharmMat_Accent);
	}
	else if (TokenId == FName(TEXT("TOK_PineNeedleBrooch")))
	{
		// Evergreen needle cluster + bronze clasp
		AppendCharmBox(Mesh, FVector3d::ZeroVector, FVector3d(0.6, 2.6, 1.1), PrimaryV4, CharmMat_Primary);
		AppendCharmBox(Mesh, FVector3d(0.25, 0.0, 0.0), FVector3d(0.55, 0.9, 2.6), PrimaryV4, CharmMat_Primary);
		AppendCharmPrismDisc(Mesh, FVector3d(0.45, 0.0, 0.0), 1.1, 1.1, 0.45, 8, AccentV4, CharmMat_Accent);
	}
	else if (TokenId == FName(TEXT("TOK_IronRing")))
	{
		// Forged iron ring band
		AppendCharmPrismDisc(Mesh, FVector3d::ZeroVector, 1.6, 1.6, 0.75, 10, PrimaryV4, CharmMat_Primary);
		AppendCharmBox(Mesh, FVector3d(0.4, 0.0, 1.3), FVector3d(0.65, 0.85, 0.55), AccentV4, CharmMat_Accent);
	}
	else
	{
		// Dried herb pouch + twine tie
		AppendCharmPrismDisc(Mesh, FVector3d(0.0, 0.0, -0.6), 2.5, 2.8, 1.6, 8, PrimaryV4, CharmMat_Primary);
		AppendCharmBox(Mesh, FVector3d(0.0, 0.0, 2.2), FVector3d(1.2, 1.3, 0.65), AccentV4, CharmMat_Accent);
	}

	TargetMesh->SetMesh(MoveTemp(Mesh));

	if (UMaterialInterface* BaseMat =
	        LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
	{
		CharmPrimaryMaterial = UMaterialInstanceDynamic::Create(BaseMat, this);
		CharmAccentMaterial = UMaterialInstanceDynamic::Create(BaseMat, this);
		if (CharmPrimaryMaterial)
		{
			CharmPrimaryMaterial->SetVectorParameterValue(FName(TEXT("Color")), PrimaryColor);
			TargetMesh->SetMaterial(CharmMat_Primary, CharmPrimaryMaterial);
		}
		if (CharmAccentMaterial)
		{
			CharmAccentMaterial->SetVectorParameterValue(FName(TEXT("Color")), AccentColor);
			TargetMesh->SetMaterial(CharmMat_Accent, CharmAccentMaterial);
		}
	}
}

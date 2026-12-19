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

FCharmFallbackAttachment ResolveFallbackAttachmentForToken(FName TokenId, FName SocketName)
{
	// Exact TutorialTPP measured bone frames:
	//   spine_03   : +X = UP, +Y = FORWARD (vest front face sits at Y = +15.6 cm), +Z = RIGHT (-Z = LEFT)
	//   pelvis     : +X = UP, +Y = FORWARD, +Z = RIGHT (belt side sits at Z = +/-18.4 cm)
	//   lowerarm_l : +X = ELBOW->WRIST (+31.26 cm), +Y = FORWARD, +Z = UP (wrist radius ~4.2 cm)
	//   lowerarm_r : -X = ELBOW->WRIST (-31.26 cm), -Y = BACK, -Z = DOWN (wrist radius ~4.2 cm)
	FCharmFallbackAttachment Info;

	if (TokenId == FName(TEXT("TOK_SilverLocket")))
	{
		// Silver Locket hangs on a V-shaped neck chain seated flush on the upper chest sternum (clear of chin)
		Info.CandidateBones = {FName(TEXT("spine_03")), FName(TEXT("spine_02"))};
		Info.BoneRelativeOffset = FVector(-0.5f, 11.8f, 0.0f);
		Info.FallbackBodyOffset = FVector(14.5f, 0.0f, 134.0f);
	}
	else if (TokenId == FName(TEXT("TOK_MockingjayPin")) || SocketName == FName(TEXT("socket_collar_left")))
	{
		// Left lapel brooch pinned cleanly outside the tactical vest chest panel (Y = +16.45 > +15.6 cm)
		Info.CandidateBones = {FName(TEXT("spine_03")), FName(TEXT("spine_02"))};
		Info.BoneRelativeOffset = FVector(6.8f, 16.45f, -7.2f);
		Info.FallbackBodyOffset = FVector(14.5f, -7.5f, 136.0f);
	}
	else if (TokenId == FName(TEXT("TOK_PineNeedleBrooch")) || SocketName == FName(TEXT("socket_collar_right")))
	{
		// Right lapel brooch pinned cleanly outside the tactical vest chest panel
		Info.CandidateBones = {FName(TEXT("spine_03")), FName(TEXT("spine_02"))};
		Info.BoneRelativeOffset = FVector(6.8f, 16.45f, 7.2f);
		Info.FallbackBodyOffset = FVector(14.5f, 7.5f, 136.0f);
	}
	else if (TokenId == FName(TEXT("TOK_CoalCharm")) || SocketName == FName(TEXT("socket_wrist_left")))
	{
		// Braided leather cord + faceted anthracite coal pendant wrapped concentrically around the distal left wrist
		// MPFB2 wrist center sits slightly below the TutorialTPP lowerarm_l centerline (-Z ~ 2.6 cm)
		Info.CandidateBones = {FName(TEXT("lowerarm_l")), FName(TEXT("hand_l"))};
		Info.BoneRelativeOffset = FVector(25.5f, 0.0f, -2.6f);
		Info.FallbackBodyOffset = FVector(2.5f, -25.5f, 92.0f);
	}
	else if (TokenId == FName(TEXT("TOK_WovenCord")) || SocketName == FName(TEXT("socket_wrist_right")))
	{
		// Braided reed/compass bracelet wrapped concentrically around the distal right wrist (-X toward hand_r)
		// Mirror of lowerarm_l: MPFB2 right wrist center sits at +Z ~ 2.6 cm in lowerarm_r local frame
		Info.CandidateBones = {FName(TEXT("lowerarm_r")), FName(TEXT("hand_r"))};
		Info.BoneRelativeOffset = FVector(-25.5f, 0.0f, 2.6f);
		Info.FallbackBodyOffset = FVector(2.5f, 25.5f, 92.0f);
	}
	else if (TokenId == FName(TEXT("TOK_IronRing")) || SocketName == FName(TEXT("socket_hand_left")))
	{
		// Forged iron signet cuff/band seated concentrically on the distal left wrist (clear of palm)
		Info.CandidateBones = {FName(TEXT("lowerarm_l")), FName(TEXT("hand_l"))};
		Info.BoneRelativeOffset = FVector(26.2f, 0.0f, -2.6f);
		Info.FallbackBodyOffset = FVector(4.5f, -25.5f, 85.0f);
	}
	else if (TokenId == FName(TEXT("TOK_RiverStone")) || SocketName == FName(TEXT("socket_belt_left")))
	{
		// Polished teal river stone pendant seated flush against the left utility belt hip line
		Info.CandidateBones = {FName(TEXT("pelvis")), FName(TEXT("spine_01"))};
		Info.BoneRelativeOffset = FVector(4.5f, 2.2f, -19.0f);
		Info.FallbackBodyOffset = FVector(9.5f, -19.0f, 88.0f);
	}
	else if (TokenId == FName(TEXT("TOK_DriedHerbSachet")) || SocketName == FName(TEXT("socket_belt_right")))
	{
		// Cinched apothecary herb sachet pouch seated flush against the right utility belt hip line
		Info.CandidateBones = {FName(TEXT("pelvis")), FName(TEXT("spine_01"))};
		Info.BoneRelativeOffset = FVector(4.5f, 2.2f, 19.0f);
		Info.FallbackBodyOffset = FVector(9.5f, 19.0f, 88.0f);
	}
	else
	{
		Info.CandidateBones = {FName(TEXT("spine_03")), FName(TEXT("spine_02"))};
		Info.BoneRelativeOffset = FVector(6.8f, 16.45f, -7.2f);
		Info.FallbackBodyOffset = FVector(14.5f, 0.0f, 134.0f);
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

/** Appends a forward-facing (+Y normal) disc/medallion in spine_03/pelvis local space (+X=UP, +Y=FORWARD, +Z=RIGHT). */
void AppendCharmDiscY(UE::Geometry::FDynamicMesh3& Mesh, const FVector3d& Center, double RadiusX, double RadiusZ,
                      double HalfThickY, int32 Sides, const FVector4f& Color, int32 MaterialID)
{
	const int32 FrontCenter = Mesh.AppendVertex(Center + FVector3d(0.0, HalfThickY, 0.0));
	const int32 BackCenter = Mesh.AppendVertex(Center + FVector3d(0.0, -HalfThickY, 0.0));

	TArray<int32> FrontRing, BackRing;
	FrontRing.Reserve(Sides);
	BackRing.Reserve(Sides);
	for (int32 i = 0; i < Sides; ++i)
	{
		const double Ang = (static_cast<double>(i) / static_cast<double>(Sides)) * UE_DOUBLE_TWO_PI;
		const double X = FMath::Cos(Ang) * RadiusX;
		const double Z = FMath::Sin(Ang) * RadiusZ;
		FrontRing.Add(Mesh.AppendVertex(Center + FVector3d(X, HalfThickY, Z)));
		BackRing.Add(Mesh.AppendVertex(Center + FVector3d(X, -HalfThickY, Z)));
	}
	for (int32 i = 0; i < Sides; ++i)
	{
		const int32 Next = (i + 1) % Sides;
		AppendCharmTri(Mesh, FrontCenter, FrontRing[i], FrontRing[Next], FVector3d(0.0, 1.0, 0.0), Color, MaterialID);
		AppendCharmTri(Mesh, BackCenter, BackRing[Next], BackRing[i], FVector3d(0.0, -1.0, 0.0), Color, MaterialID);
		const double MidAng = ((static_cast<double>(i) + 0.5) / static_cast<double>(Sides)) * UE_DOUBLE_TWO_PI;
		const FVector3d RadialHint(FMath::Cos(MidAng), 0.0, FMath::Sin(MidAng));
		AppendCharmTri(Mesh, BackRing[i], FrontRing[i], FrontRing[Next], RadialHint, Color, MaterialID);
		AppendCharmTri(Mesh, BackRing[i], FrontRing[Next], BackRing[Next], RadialHint, Color, MaterialID);
	}
}

/** Appends a forward-facing (+Y normal) hollow ring/annulus (for Mockingjay circle border, locket bezel, etc.). */
void AppendCharmRingY(UE::Geometry::FDynamicMesh3& Mesh, const FVector3d& Center, double InnerR, double OuterR,
                      double HalfThickY, int32 Sides, const FVector4f& Color, int32 MaterialID)
{
	TArray<int32> InF, InB, OutF, OutB;
	InF.Reserve(Sides);
	InB.Reserve(Sides);
	OutF.Reserve(Sides);
	OutB.Reserve(Sides);
	for (int32 i = 0; i < Sides; ++i)
	{
		const double Ang = (static_cast<double>(i) / static_cast<double>(Sides)) * UE_DOUBLE_TWO_PI;
		const double C = FMath::Cos(Ang);
		const double S = FMath::Sin(Ang);
		InF.Add(Mesh.AppendVertex(Center + FVector3d(C * InnerR, HalfThickY, S * InnerR)));
		InB.Add(Mesh.AppendVertex(Center + FVector3d(C * InnerR, -HalfThickY, S * InnerR)));
		OutF.Add(Mesh.AppendVertex(Center + FVector3d(C * OuterR, HalfThickY, S * OuterR)));
		OutB.Add(Mesh.AppendVertex(Center + FVector3d(C * OuterR, -HalfThickY, S * OuterR)));
	}
	for (int32 i = 0; i < Sides; ++i)
	{
		const int32 Next = (i + 1) % Sides;
		const double MidAng = ((static_cast<double>(i) + 0.5) / static_cast<double>(Sides)) * UE_DOUBLE_TWO_PI;
		const FVector3d OutHint(FMath::Cos(MidAng), 0.0, FMath::Sin(MidAng));
		// Front face (+Y)
		AppendCharmTri(Mesh, InF[i], OutF[i], OutF[Next], FVector3d(0.0, 1.0, 0.0), Color, MaterialID);
		AppendCharmTri(Mesh, InF[i], OutF[Next], InF[Next], FVector3d(0.0, 1.0, 0.0), Color, MaterialID);
		// Back face (-Y)
		AppendCharmTri(Mesh, InB[i], OutB[Next], OutB[i], FVector3d(0.0, -1.0, 0.0), Color, MaterialID);
		AppendCharmTri(Mesh, InB[i], InB[Next], OutB[Next], FVector3d(0.0, -1.0, 0.0), Color, MaterialID);
		// Outer rim
		AppendCharmTri(Mesh, OutB[i], OutF[i], OutF[Next], OutHint, Color, MaterialID);
		AppendCharmTri(Mesh, OutB[i], OutF[Next], OutB[Next], OutHint, Color, MaterialID);
		// Inner rim
		AppendCharmTri(Mesh, InB[i], InF[Next], InF[i], -OutHint, Color, MaterialID);
		AppendCharmTri(Mesh, InB[i], InB[Next], InF[Next], -OutHint, Color, MaterialID);
	}
}

/** Appends a cylindrical wrist cuff / bracelet wrapping cleanly around the bone's X axis. */
void AppendWristCuffX(UE::Geometry::FDynamicMesh3& Mesh, double HalfWidthX, double InnerR, double OuterR, int32 Sides,
                      const FVector4f& Color, int32 MaterialID)
{
	TArray<int32> InA, InB, OutA, OutB;
	InA.Reserve(Sides);
	InB.Reserve(Sides);
	OutA.Reserve(Sides);
	OutB.Reserve(Sides);
	for (int32 i = 0; i < Sides; ++i)
	{
		const double Ang = (static_cast<double>(i) / static_cast<double>(Sides)) * UE_DOUBLE_TWO_PI;
		const double C = FMath::Cos(Ang);
		const double S = FMath::Sin(Ang);
		InA.Add(Mesh.AppendVertex(FVector3d(-HalfWidthX, C * InnerR, S * InnerR)));
		InB.Add(Mesh.AppendVertex(FVector3d(HalfWidthX, C * InnerR, S * InnerR)));
		OutA.Add(Mesh.AppendVertex(FVector3d(-HalfWidthX, C * OuterR, S * OuterR)));
		OutB.Add(Mesh.AppendVertex(FVector3d(HalfWidthX, C * OuterR, S * OuterR)));
	}
	for (int32 i = 0; i < Sides; ++i)
	{
		const int32 Next = (i + 1) % Sides;
		const double MidAng = ((static_cast<double>(i) + 0.5) / static_cast<double>(Sides)) * UE_DOUBLE_TWO_PI;
		const FVector3d OutHint(0.0, FMath::Cos(MidAng), FMath::Sin(MidAng));
		AppendCharmTri(Mesh, OutA[i], OutB[i], OutB[Next], OutHint, Color, MaterialID);
		AppendCharmTri(Mesh, OutA[i], OutB[Next], OutA[Next], OutHint, Color, MaterialID);
		AppendCharmTri(Mesh, InA[i], InB[Next], InB[i], -OutHint, Color, MaterialID);
		AppendCharmTri(Mesh, InA[i], InA[Next], InB[Next], -OutHint, Color, MaterialID);
		AppendCharmTri(Mesh, InB[i], OutB[i], OutB[Next], FVector3d(1.0, 0.0, 0.0), Color, MaterialID);
		AppendCharmTri(Mesh, InB[i], OutB[Next], InB[Next], FVector3d(1.0, 0.0, 0.0), Color, MaterialID);
		AppendCharmTri(Mesh, InA[i], OutA[Next], OutA[i], FVector3d(-1.0, 0.0, 0.0), Color, MaterialID);
		AppendCharmTri(Mesh, InA[i], InA[Next], OutA[Next], FVector3d(-1.0, 0.0, 0.0), Color, MaterialID);
	}
}

/** Appends a slender 3D beam segment between two arbitrary points (for chains, arrows, wings, pine needles). */
void AppendCharmSegment(UE::Geometry::FDynamicMesh3& Mesh, const FVector3d& Start, const FVector3d& End,
                        double HalfThick, const FVector4f& Color, int32 MaterialID)
{
	const FVector3d Axis = End - Start;
	const double Len = Axis.Length();
	if (Len <= 1e-4)
	{
		return;
	}
	const FVector3d Dir = Axis / Len;
	const FVector3d RefUp = (FMath::Abs(Dir.Y) < 0.9) ? FVector3d(0.0, 1.0, 0.0) : FVector3d(1.0, 0.0, 0.0);
	const FVector3d SideA = Dir.Cross(RefUp).GetSafeNormal() * HalfThick;
	const FVector3d SideB = Dir.Cross(SideA).GetSafeNormal() * HalfThick;

	const int32 V[8] = {
	    Mesh.AppendVertex(Start - SideA - SideB), Mesh.AppendVertex(Start + SideA - SideB),
	    Mesh.AppendVertex(Start + SideA + SideB), Mesh.AppendVertex(Start - SideA + SideB),
	    Mesh.AppendVertex(End - SideA - SideB),   Mesh.AppendVertex(End + SideA - SideB),
	    Mesh.AppendVertex(End + SideA + SideB),   Mesh.AppendVertex(End - SideA + SideB),
	};
	auto Quad = [&](int32 A, int32 B, int32 C, int32 D, const FVector3d& Hint)
	{
		AppendCharmTri(Mesh, A, B, C, Hint, Color, MaterialID);
		AppendCharmTri(Mesh, A, C, D, Hint, Color, MaterialID);
	};
	Quad(V[0], V[1], V[5], V[4], -SideB);
	Quad(V[2], V[3], V[7], V[6], SideB);
	Quad(V[1], V[2], V[6], V[5], SideA);
	Quad(V[3], V[0], V[4], V[7], -SideA);
	Quad(V[3], V[2], V[1], V[0], -Dir);
	Quad(V[4], V[5], V[6], V[7], Dir);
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
	// UE 5.9.0 omits UE_API on UGameplayEffect::SetStackingType(); suppress C4996 on direct assignment.
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	TokenGE->StackingType = EGameplayEffectStackingType::AggregateBySource;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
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

USceneComponent* UTributeTokenComponent::GetCharmComponent() const
{
	if (OverrideCharmStaticMesh)
	{
		return OverrideCharmStaticMesh.Get();
	}
	return ProceduralCharmMesh.Get();
}

FVector UTributeTokenComponent::GetCharmRelativeOffset() const
{
	if (const USceneComponent* Comp = GetCharmComponent())
	{
		return Comp->GetRelativeLocation();
	}
	return FVector::ZeroVector;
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
	ProceduralCharmMesh->bCastDynamicShadow = false;
	ProceduralCharmMesh->LDMaxDrawDistance = 5500.0f;
	ProceduralCharmMesh->SetCachedMaxDrawDistance(5500.0f);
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
	const FCharmFallbackAttachment FallbackInfo = ResolveFallbackAttachmentForToken(EquippedTokenId, DesiredSocket);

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
				FVector FinalOffset = FallbackInfo.BoneRelativeOffset;
				FRotator FinalRot = FallbackInfo.BoneRelativeRotation;

				// Custom SKM_Tribute_D* meshes have a contoured jacket chest (no protruding +15.6 cm tactical vest):
				// seat lapel pins flush on the upper pectoral (Y=10.4 cm) and nudge Silver Locket clear of the sternum
				// (Y=13.4 cm).
				const bool bCustomTributeMesh = (TributeChar && TributeChar->IsUsingCustomBlenderMesh());
				if (bCustomTributeMesh && BoneName == FName(TEXT("spine_03")))
				{
					if (EquippedTokenId == FName(TEXT("TOK_SilverLocket")))
					{
						FinalOffset = FVector(-0.5f, 13.4f, 0.0f);
					}
					else if (EquippedTokenId == FName(TEXT("TOK_PineNeedleBrooch")) ||
					         DesiredSocket == FName(TEXT("socket_collar_right")))
					{
						FinalOffset = FVector(3.8f, 10.4f, 7.2f);
					}
					else
					{
						FinalOffset = FVector(3.8f, 10.4f, -7.2f);
					}
				}

				// Dynamically align wrist cuffs concentrically around the actual lowerarm -> hand bone axis
				if (BoneName == FName(TEXT("lowerarm_l")) || BoneName == FName(TEXT("lowerarm_r")))
				{
					const bool bRightArm = (BoneName == FName(TEXT("lowerarm_r")));
					const FName HandBone = bRightArm ? FName(TEXT("hand_r")) : FName(TEXT("hand_l"));
					if (SkelMesh->DoesSocketExist(HandBone))
					{
						const FTransform ArmCS = SkelMesh->GetSocketTransform(BoneName, RTS_Component);
						const FTransform HandCS = SkelMesh->GetSocketTransform(HandBone, RTS_Component);
						const FVector LocalHand = ArmCS.InverseTransformPosition(HandCS.GetLocation());
						const float ArmLen = LocalHand.Size();
						if (ArmLen > 8.0f)
						{
							const FVector ForearmAxis = LocalHand / ArmLen;
							const FVector CuffAxis = bRightArm ? -FVector::ForwardVector : FVector::ForwardVector;
							const FQuat AlignQuat = FQuat::FindBetweenNormals(CuffAxis, ForearmAxis);
							FinalRot = AlignQuat.Rotator();
							const float DistAlongArm = FMath::Max(25.5f, ArmLen * 0.82f);
							const FVector RadialCenterOffset =
							    AlignQuat.RotateVector(FVector(0.0f, 0.0f, FinalOffset.Z));
							FinalOffset = ForearmAxis * DistAlongArm + RadialCenterOffset;
						}
					}
				}

				CharmComp->AttachToComponent(SkelMesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale,
				                             BoneName);
				CharmComp->SetRelativeLocationAndRotation(FinalOffset, FinalRot);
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
	LastCharmTriangleCount = 0;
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

	bool bPrimaryMetallic = true;
	bool bAccentMetallic = true;

	if (TokenId == FName(TEXT("TOK_MockingjayPin")))
	{
		// Iconic Mockingjay Pin on left lapel (+X=UP, +Y=OUTWARD FORWARD, +Z=RIGHT):
		// Hollow burnished-gold outer ring + diagonal arrow + swept-wing Mockingjay bird silhouette
		AppendCharmRingY(Mesh, FVector3d(0.0, 0.0, 0.0), 2.55, 3.25, 0.34, 16, PrimaryV4, CharmMat_Primary);
		// Crossed slender golden arrow behind the bird
		AppendCharmSegment(Mesh, FVector3d(-2.3, 0.10, -2.2), FVector3d(2.5, 0.10, 2.3), 0.22, AccentV4,
		                   CharmMat_Accent);
		// Arrowhead + tail fletching
		AppendCharmSegment(Mesh, FVector3d(2.5, 0.14, 2.3), FVector3d(1.7, 0.14, 2.4), 0.18, AccentV4, CharmMat_Accent);
		AppendCharmSegment(Mesh, FVector3d(2.5, 0.14, 2.3), FVector3d(2.3, 0.14, 1.5), 0.18, AccentV4, CharmMat_Accent);
		// Sculpted Mockingjay body + head/beak + dual upward-swept articulated wings + fanned tail
		AppendCharmSegment(Mesh, FVector3d(-0.9, 0.32, -0.8), FVector3d(0.7, 0.36, 0.5), 0.52, AccentV4,
		                   CharmMat_Accent);
		AppendCharmSegment(Mesh, FVector3d(0.7, 0.38, 0.5), FVector3d(1.3, 0.38, 1.2), 0.36, AccentV4, CharmMat_Accent);
		AppendCharmSegment(Mesh, FVector3d(1.3, 0.36, 1.2), FVector3d(1.6, 0.36, 1.85), 0.16, PrimaryV4,
		                   CharmMat_Primary);
		// Swept upper left wing (3 feather tiers)
		AppendCharmSegment(Mesh, FVector3d(0.1, 0.42, 0.1), FVector3d(2.35, 0.48, -1.75), 0.40, AccentV4,
		                   CharmMat_Accent);
		AppendCharmSegment(Mesh, FVector3d(-0.1, 0.40, -0.1), FVector3d(1.65, 0.44, -2.35), 0.32, PrimaryV4,
		                   CharmMat_Primary);
		AppendCharmSegment(Mesh, FVector3d(-0.3, 0.38, -0.2), FVector3d(0.85, 0.40, -2.45), 0.26, AccentV4,
		                   CharmMat_Accent);
		// Swept upper right wing
		AppendCharmSegment(Mesh, FVector3d(0.3, 0.36, 0.3), FVector3d(2.45, 0.40, -0.35), 0.32, PrimaryV4,
		                   CharmMat_Primary);
		// Fanned tail feathers
		AppendCharmSegment(Mesh, FVector3d(-0.9, 0.30, -0.8), FVector3d(-2.25, 0.26, -1.65), 0.28, PrimaryV4,
		                   CharmMat_Primary);
		AppendCharmSegment(Mesh, FVector3d(-0.9, 0.30, -0.8), FVector3d(-2.35, 0.26, -0.95), 0.24, AccentV4,
		                   CharmMat_Accent);
	}
	else if (TokenId == FName(TEXT("TOK_SilverLocket")))
	{
		// Brushed Silver Locket suspended on a V-shaped neck chain draped cleanly from collar down to sternum
		// Fine silver V-chain up to collar edges
		AppendCharmSegment(Mesh, FVector3d(2.4, 0.0, 0.0), FVector3d(8.6, -0.85, -4.8), 0.20, AccentV4,
		                   CharmMat_Accent);
		AppendCharmSegment(Mesh, FVector3d(2.4, 0.0, 0.0), FVector3d(8.6, -0.85, 4.8), 0.20, AccentV4, CharmMat_Accent);
		// Bail loop & hinged locket body (forward-facing +Y oval pendant + raised silver filigree bezel)
		AppendCharmRingY(Mesh, FVector3d(2.4, 0.10, 0.0), 0.35, 0.65, 0.22, 10, AccentV4, CharmMat_Accent);
		AppendCharmDiscY(Mesh, FVector3d(0.0, 0.0, 0.0), 2.35, 1.85, 0.52, 16, PrimaryV4, CharmMat_Primary);
		AppendCharmRingY(Mesh, FVector3d(0.0, 0.42, 0.0), 1.25, 1.75, 0.22, 14, AccentV4, CharmMat_Accent);
		// Side clasp & central filigree diamond crest
		AppendCharmBox(Mesh, FVector3d(0.0, 0.0, 1.95), FVector3d(0.55, 0.35, 0.32), AccentV4, CharmMat_Accent);
		AppendCharmSegment(Mesh, FVector3d(-0.95, 0.56, 0.0), FVector3d(0.95, 0.56, 0.0), 0.22, AccentV4,
		                   CharmMat_Accent);
		AppendCharmSegment(Mesh, FVector3d(0.0, 0.56, -0.75), FVector3d(0.0, 0.56, 0.75), 0.22, AccentV4,
		                   CharmMat_Accent);
	}
	else if (TokenId == FName(TEXT("TOK_PineNeedleBrooch")))
	{
		// Right-lapel Pine Needle Brooch: sculpted bronze pin clasp + 7 radiating evergreen pine needles + tiny cone
		bPrimaryMetallic = false;
		AppendCharmSegment(Mesh, FVector3d(0.0, 0.0, -2.8), FVector3d(0.0, 0.0, 2.8), 0.26, AccentV4, CharmMat_Accent);
		// Radiating fan of 7 slender evergreen pine needles
		const double FanAnglesDeg[7] = {-52.0, -34.0, -16.0, 0.0, 16.0, 34.0, 52.0};
		for (int32 i = 0; i < 7; ++i)
		{
			const double Rad = FMath::DegreesToRadians(FanAnglesDeg[i]);
			const double Len = (i % 2 == 0) ? 3.4 : 2.9;
			const FVector3d Tip(FMath::Cos(Rad) * Len, 0.26, FMath::Sin(Rad) * Len);
			AppendCharmSegment(Mesh, FVector3d(-0.6, 0.14, 0.0), Tip, 0.20, PrimaryV4, CharmMat_Primary);
		}
		// Sculpted bronze pinecone clasp stud at base
		AppendCharmDiscY(Mesh, FVector3d(-0.7, 0.38, 0.0), 1.05, 0.85, 0.45, 10, AccentV4, CharmMat_Accent);
	}
	else if (TokenId == FName(TEXT("TOK_CoalCharm")))
	{
		// Left wrist: Snug concentric braided dark-leather wrist cuff around distal forearm (~3.3 cm wrist radius)
		bPrimaryMetallic = false;
		const FVector4f LeatherStrap(0.14f, 0.10f, 0.07f, 1.0f);
		AppendWristCuffX(Mesh, 1.10, 3.30, 3.95, 16, LeatherStrap, CharmMat_Primary);
		AppendWristCuffX(Mesh, 0.26, 3.85, 4.10, 16, AccentV4, CharmMat_Accent);
		// Faceted coal crystal seated flush on dorsal wrist (+Z)
		AppendCharmBox(Mesh, FVector3d(0.0, 0.0, 4.24), FVector3d(1.05, 0.95, 0.42), PrimaryV4, CharmMat_Primary);
		AppendCharmBox(Mesh, FVector3d(0.0, 0.0, 4.56), FVector3d(0.70, 0.60, 0.28), PrimaryV4, CharmMat_Primary);
		AppendCharmBox(Mesh, FVector3d(0.0, 0.0, 4.30), FVector3d(0.24, 1.02, 0.46), AccentV4, CharmMat_Accent);
	}
	else if (TokenId == FName(TEXT("TOK_WovenCord")))
	{
		// Right wrist: Snug concentric braided reed/leather compass bracelet + compact brass dial
		bPrimaryMetallic = false;
		AppendWristCuffX(Mesh, 1.15, 3.30, 3.95, 16, PrimaryV4, CharmMat_Primary);
		AppendWristCuffX(Mesh, 0.26, 3.85, 4.10, 16, AccentV4, CharmMat_Accent);
		// Compact brass compass bezel + dial needle resting flush on outer wrist (-Z on lowerarm_r)
		AppendCharmBox(Mesh, FVector3d(0.0, 0.0, -4.22), FVector3d(1.05, 1.05, 0.34), AccentV4, CharmMat_Accent);
		AppendCharmBox(Mesh, FVector3d(0.0, 0.0, -4.48), FVector3d(0.72, 0.72, 0.16), PrimaryV4, CharmMat_Primary);
		AppendCharmSegment(Mesh, FVector3d(-0.55, 0.0, -4.60), FVector3d(0.55, 0.0, -4.60), 0.12, AccentV4,
		                   CharmMat_Accent);
	}
	else if (TokenId == FName(TEXT("TOK_IronRing")))
	{
		// Left wrist cuff: Snug concentric Forged Iron Signet Band seated cleanly around distal wrist
		AppendWristCuffX(Mesh, 0.95, 3.30, 3.95, 16, PrimaryV4, CharmMat_Primary);
		AppendWristCuffX(Mesh, 0.26, 3.85, 4.10, 16, AccentV4, CharmMat_Accent);
		// Raised forged octagonal signet plate flush on dorsal face (+Z)
		AppendCharmBox(Mesh, FVector3d(0.0, 0.0, 4.22), FVector3d(0.95, 1.05, 0.36), AccentV4, CharmMat_Accent);
		AppendCharmBox(Mesh, FVector3d(0.0, 0.0, 4.50), FVector3d(0.60, 0.62, 0.16), PrimaryV4, CharmMat_Primary);
	}
	else if (TokenId == FName(TEXT("TOK_RiverStone")))
	{
		// Left belt: Leather belt loop + corded sling cradling a smooth polished teal river pebble
		bPrimaryMetallic = false;
		bAccentMetallic = false;
		// Belt attachment strap (+X=UP, -Z=OUTWARD LEFT)
		AppendCharmBox(Mesh, FVector3d(2.6, 0.0, 0.35), FVector3d(1.35, 0.85, 0.65), AccentV4, CharmMat_Accent);
		AppendCharmSegment(Mesh, FVector3d(1.6, -0.5, 0.0), FVector3d(-0.6, -1.6, -0.3), 0.22, AccentV4,
		                   CharmMat_Accent);
		AppendCharmSegment(Mesh, FVector3d(1.6, 0.5, 0.0), FVector3d(-0.6, 1.6, -0.3), 0.22, AccentV4, CharmMat_Accent);
		// Multi-layered smooth polished river pebble
		AppendCharmPrismDisc(Mesh, FVector3d(-1.4, 0.0, -0.4), 2.35, 1.85, 1.15, 12, PrimaryV4, CharmMat_Primary);
		AppendCharmBox(Mesh, FVector3d(-1.4, 0.0, -0.4), FVector3d(1.2, 2.55, 0.45), AccentV4, CharmMat_Accent);
	}
	else
	{
		// TOK_DriedHerbSachet on right belt: Gathered apothecary cloth pouch + golden twine tie + green herb sprigs
		bPrimaryMetallic = false;
		bAccentMetallic = false;
		// Belt loop & cinched twine collar
		AppendCharmBox(Mesh, FVector3d(2.8, 0.0, -0.35), FVector3d(1.25, 0.80, 0.65), AccentV4, CharmMat_Accent);
		AppendCharmBox(Mesh, FVector3d(1.3, 0.0, 0.25), FVector3d(0.55, 1.35, 1.25), AccentV4, CharmMat_Accent);
		// Plump gathered pouch belly
		AppendCharmPrismDisc(Mesh, FVector3d(-1.1, 0.0, 0.35), 2.35, 2.15, 1.85, 10, PrimaryV4, CharmMat_Primary);
		// Protruding dried sage/herb sprigs peeking out of top neck
		const FVector4f HerbLeaf(0.24f, 0.48f, 0.20f, 1.0f);
		AppendCharmSegment(Mesh, FVector3d(1.5, -0.3, 0.25), FVector3d(3.4, -1.0, 0.55), 0.22, HerbLeaf,
		                   CharmMat_Primary);
		AppendCharmSegment(Mesh, FVector3d(1.5, 0.2, 0.25), FVector3d(3.6, 0.85, 0.60), 0.22, HerbLeaf,
		                   CharmMat_Primary);
		AppendCharmSegment(Mesh, FVector3d(1.5, 0.0, 0.25), FVector3d(3.2, 0.10, 1.05), 0.20, HerbLeaf,
		                   CharmMat_Primary);
	}

	LastCharmTriangleCount = Mesh.TriangleCount();
	TargetMesh->SetMesh(MoveTemp(Mesh));

	UMaterialInterface* GearMat =
	    LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Cornucopia/Character/M_TributeGear.M_TributeGear"));
	const bool bUsingGearPBR = (GearMat != nullptr);
	if (!GearMat)
	{
		GearMat =
		    LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	}

	if (GearMat)
	{
		CharmPrimaryMaterial = UMaterialInstanceDynamic::Create(GearMat, this);
		CharmAccentMaterial = UMaterialInstanceDynamic::Create(GearMat, this);
		if (CharmPrimaryMaterial)
		{
			if (bUsingGearPBR)
			{
				CharmPrimaryMaterial->SetVectorParameterValue(FName(TEXT("TintColor")), FLinearColor::White);
				CharmPrimaryMaterial->SetScalarParameterValue(FName(TEXT("Metallic")),
				                                              bPrimaryMetallic ? 0.85f : 0.06f);
				CharmPrimaryMaterial->SetScalarParameterValue(FName(TEXT("Roughness")),
				                                              bPrimaryMetallic ? 0.24f : 0.72f);
				CharmPrimaryMaterial->SetScalarParameterValue(FName(TEXT("RimIntensity")),
				                                              bPrimaryMetallic ? 0.16f : 0.08f);
			}
			else
			{
				CharmPrimaryMaterial->SetVectorParameterValue(FName(TEXT("Color")), PrimaryColor);
			}
			TargetMesh->SetMaterial(CharmMat_Primary, CharmPrimaryMaterial);
		}
		if (CharmAccentMaterial)
		{
			if (bUsingGearPBR)
			{
				CharmAccentMaterial->SetVectorParameterValue(FName(TEXT("TintColor")), FLinearColor::White);
				CharmAccentMaterial->SetScalarParameterValue(FName(TEXT("Metallic")), bAccentMetallic ? 0.88f : 0.08f);
				CharmAccentMaterial->SetScalarParameterValue(FName(TEXT("Roughness")), bAccentMetallic ? 0.22f : 0.68f);
				CharmAccentMaterial->SetScalarParameterValue(FName(TEXT("RimIntensity")),
				                                             bAccentMetallic ? 0.18f : 0.08f);
			}
			else
			{
				CharmAccentMaterial->SetVectorParameterValue(FName(TEXT("Color")), AccentColor);
			}
			TargetMesh->SetMaterial(CharmMat_Accent, CharmAccentMaterial);
		}
	}
}

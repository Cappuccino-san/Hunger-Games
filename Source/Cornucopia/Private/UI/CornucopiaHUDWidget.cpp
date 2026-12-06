#include "UI/CornucopiaHUDWidget.h"
#include "AI/TributeTrustSubsystem.h"
#include "Arena/ArenaHazardZoneActor.h"
#include "Character/CraftingComponent.h"
#include "Character/InventoryComponent.h"
#include "Character/TributeCharacter.h"
#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Engine/World.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"
#include "GAS/TributeTokenComponent.h"
#include "Gamemaker/GamemakerDirectorSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "UI/FieldCraftRadialWidget.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"

namespace
{
// Ultra-dark high-contrast Cornucopia diegetic palette (#000000 / #07080A) with crisp high-contrast white text
const FLinearColor HudBgVoid(0.000f, 0.000f, 0.000f, 0.90f);
const FLinearColor HudBgPanel(0.027f, 0.031f, 0.039f, 0.92f);
const FLinearColor HudBgTrack(0.055f, 0.062f, 0.075f, 0.94f);
const FLinearColor HudBorderHairline(0.220f, 0.250f, 0.305f, 0.92f);
const FLinearColor HudTextBright(1.000f, 1.000f, 1.000f, 1.00f);
const FLinearColor HudTextDim(0.840f, 0.875f, 0.930f, 1.00f);
const FLinearColor HudGold(0.920f, 0.745f, 0.310f, 1.00f);
const FLinearColor HudCrimson(0.940f, 0.260f, 0.270f, 1.00f);
const FLinearColor HudAmber(0.940f, 0.680f, 0.200f, 1.00f);
const FLinearColor HudCyan(0.480f, 0.840f, 0.940f, 1.00f);
const FLinearColor HudEmerald(0.280f, 0.860f, 0.560f, 1.00f);
const FLinearColor HudToxic(0.740f, 0.860f, 0.250f, 1.00f);

void DrawHudRect(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& Geo, const FVector2D& Pos,
                 const FVector2D& Size, const FLinearColor& Fill, const FLinearColor& Border, float BorderWidth = 1.0f)
{
	const FSlateBrush* Brush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	FSlateDrawElement::MakeBox(OutDrawElements, LayerId, Geo.ToPaintGeometry(Size, FSlateLayoutTransform(Pos)), Brush,
	                           ESlateDrawEffect::None, Fill);
	if (BorderWidth > 0.0f)
	{
		TArray<FVector2D> Pts = {
		    Pos,
		    FVector2D(Pos.X + Size.X, Pos.Y),
		    FVector2D(Pos.X + Size.X, Pos.Y + Size.Y),
		    FVector2D(Pos.X, Pos.Y + Size.Y),
		    Pos,
		};
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, Geo.ToPaintGeometry(), Pts, ESlateDrawEffect::None,
		                             Border, true, BorderWidth);
	}
}

void DrawHudText(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& Geo, const FString& Text,
                 const FSlateFontInfo& Font, const FVector2D& Pos, const FLinearColor& Color)
{
	if (Text.IsEmpty())
	{
		return;
	}
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const FVector2D Size = Measure->Measure(Text, Font);
	FSlateDrawElement::MakeText(OutDrawElements, LayerId, Geo.ToPaintGeometry(Size, FSlateLayoutTransform(Pos)), Text,
	                            Font, ESlateDrawEffect::None, Color);
}

void DrawHudTextCentered(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& Geo,
                         const FString& Text, const FSlateFontInfo& Font, const FVector2D& CenterPos,
                         const FLinearColor& Color)
{
	if (Text.IsEmpty())
	{
		return;
	}
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const FVector2D Size = Measure->Measure(Text, Font);
	const FVector2D Pos(CenterPos.X - Size.X * 0.5f, CenterPos.Y - Size.Y * 0.5f);
	FSlateDrawElement::MakeText(OutDrawElements, LayerId, Geo.ToPaintGeometry(Size, FSlateLayoutTransform(Pos)), Text,
	                            Font, ESlateDrawEffect::None, Color);
}

void DrawHudTextRight(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& Geo,
                      const FString& Text, const FSlateFontInfo& Font, const FVector2D& RightTopPos,
                      const FLinearColor& Color)
{
	if (Text.IsEmpty())
	{
		return;
	}
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const FVector2D Size = Measure->Measure(Text, Font);
	const FVector2D Pos(RightTopPos.X - Size.X, RightTopPos.Y);
	FSlateDrawElement::MakeText(OutDrawElements, LayerId, Geo.ToPaintGeometry(Size, FSlateLayoutTransform(Pos)), Text,
	                            Font, ESlateDrawEffect::None, Color);
}

void DrawTickedBar(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& Geo, const FVector2D& Pos,
                   const FVector2D& Size, float NormalizedValue, const FLinearColor& FillColor, int32 NumTicks = 10)
{
	const FSlateBrush* Brush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	// Dark track
	FSlateDrawElement::MakeBox(OutDrawElements, LayerId, Geo.ToPaintGeometry(Size, FSlateLayoutTransform(Pos)), Brush,
	                           ESlateDrawEffect::None, HudBgTrack);
	// Fill
	const float Clamped = FMath::Clamp(NormalizedValue, 0.0f, 1.0f);
	if (Clamped > 0.002f)
	{
		FSlateDrawElement::MakeBox(OutDrawElements, LayerId + 1,
		                           Geo.ToPaintGeometry(FVector2D(Size.X * Clamped, Size.Y), FSlateLayoutTransform(Pos)),
		                           Brush, ESlateDrawEffect::None, FillColor);
	}
	// Precision hairline tick subdivisions
	for (int32 t = 1; t < NumTicks; ++t)
	{
		const float X = Pos.X + (Size.X * static_cast<float>(t) / static_cast<float>(NumTicks));
		TArray<FVector2D> TickPts = {FVector2D(X, Pos.Y), FVector2D(X, Pos.Y + Size.Y)};
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 2, Geo.ToPaintGeometry(), TickPts,
		                             ESlateDrawEffect::None, FLinearColor(0.0f, 0.0f, 0.0f, 0.65f), false, 1.0f);
	}
}

FString FormatShortSlotTitle(const FInventoryItemSlot& Slot)
{
	if (Slot.ItemId == FName(TEXT("WPN_CombatKnife")))
	{
		return TEXT("KNIFE");
	}
	if (Slot.ItemId == FName(TEXT("WPN_HuntingSpear")))
	{
		return TEXT("SPEAR");
	}
	if (Slot.ItemId == FName(TEXT("WPN_ImprovisedSpear")))
	{
		return TEXT("WOOD SPEAR");
	}
	if (Slot.ItemId == FName(TEXT("WPN_Hatchet")))
	{
		return TEXT("HATCHET");
	}
	if (Slot.ItemId == FName(TEXT("WPN_Machete")))
	{
		return TEXT("MACHETE");
	}
	if (Slot.ItemId == FName(TEXT("WPN_RecurveBow")))
	{
		return TEXT("RECURVE BOW");
	}
	if (Slot.ItemId == FName(TEXT("WPN_ImprovisedSling")))
	{
		return TEXT("SLING");
	}
	if (Slot.ItemId == FName(TEXT("CONS_WaterPurified")))
	{
		return TEXT("PURE H2O");
	}
	if (Slot.ItemId == FName(TEXT("CONS_WaterUntreated")))
	{
		return TEXT("RIVER H2O");
	}
	if (Slot.ItemId == FName(TEXT("CONS_RationPack")))
	{
		return TEXT("RATIONS");
	}
	if (Slot.ItemId == FName(TEXT("MED_Bandage")))
	{
		return TEXT("BANDAGE");
	}
	if (Slot.ItemId == FName(TEXT("MED_AntidoteVial")))
	{
		return TEXT("ANTIDOTE");
	}
	if (Slot.ItemId == FName(TEXT("TRAP_Snare")))
	{
		return TEXT("SNARE TRAP");
	}
	return Slot.ItemRow.DisplayName.Left(11).ToUpper();
}

FString FormatClockMMSS(float SignedSeconds)
{
	const bool bNegative = (SignedSeconds < 0.0f);
	const int32 TotalSec = FMath::CeilToInt(FMath::Abs(SignedSeconds));
	const int32 Mins = TotalSec / 60;
	const int32 Secs = TotalSec % 60;
	return FString::Printf(TEXT("%s%02d:%02d"), bNegative ? TEXT("-") : TEXT(""), Mins, Secs);
}

FString FormatTokenEffectShort(const FTributeTokenRow& Row, float Scalar)
{
	const int32 Pct = FMath::RoundToInt((Scalar - 1.0f) * 100.0f);
	const FString Sign = (Pct >= 0) ? TEXT("+") : TEXT("");
	FString ShortAttr = Row.TargetAttribute.ToString();
	if (Row.TargetAttribute == FName(TEXT("BowDrawStaminaCost")))
	{
		ShortAttr = TEXT("BOW STA");
	}
	else if (Row.TargetAttribute == FName(TEXT("SprintStaminaCost")))
	{
		ShortAttr = TEXT("SPRINT STA");
	}
	else if (Row.TargetAttribute == FName(TEXT("IncomingBleedRate")))
	{
		ShortAttr = TEXT("BLEED IN");
	}
	else if (Row.TargetAttribute == FName(TEXT("CraftDurationScale")))
	{
		ShortAttr = TEXT("CRAFT TIME");
	}
	else if (Row.TargetAttribute == FName(TEXT("HydrationDrainRate")))
	{
		ShortAttr = TEXT("HYD DRAIN");
	}
	else if (Row.TargetAttribute == FName(TEXT("CrouchNoiseRadius")))
	{
		ShortAttr = TEXT("CROUCH NOISE");
	}
	else if (Row.TargetAttribute == FName(TEXT("PoiseRegenRate")))
	{
		ShortAttr = TEXT("POISE REGEN");
	}
	else if (Row.TargetAttribute == FName(TEXT("IncomingToxicityRate")))
	{
		ShortAttr = TEXT("TOXICITY IN");
	}
	return FString::Printf(TEXT("%s%d%% %s"), *Sign, Pct, *ShortAttr);
}
} // namespace

class SCornucopiaHUDCanvas : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SCornucopiaHUDCanvas) {}
	SLATE_ARGUMENT(TWeakObjectPtr<UCornucopiaHUDWidget>, OwnerWidget)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs) { OwnerWidget = InArgs._OwnerWidget; }

	virtual FVector2D ComputeDesiredSize(float /*LayoutScaleMultiplier*/) const override
	{
		return FVector2D(1920.0f, 1080.0f);
	}

	virtual int32 OnPaint(const FPaintArgs& /*Args*/, const FGeometry& AllottedGeometry,
	                      const FSlateRect& /*MyCullingRect*/, FSlateWindowElementList& OutDrawElements, int32 LayerId,
	                      const FWidgetStyle& /*InWidgetStyle*/, bool /*bParentEnabled*/) const override
	{
		const UCornucopiaHUDWidget* HUD = OwnerWidget.Get();
		if (!HUD)
		{
			return LayerId;
		}

		const ATributeCharacter* Tribute = HUD->GetBoundTribute();
		if (!Tribute)
		{
			if (const APlayerController* PC = HUD->GetOwningPlayer())
			{
				Tribute = Cast<ATributeCharacter>(PC->GetPawn());
			}
		}
		if (!Tribute)
		{
			return LayerId;
		}

		const UWorld* World = Tribute->GetWorld();
		const ACornucopiaGameState* GS = World ? World->GetGameState<ACornucopiaGameState>() : nullptr;
		const UTributeTrustSubsystem* TrustSub = World ? World->GetSubsystem<UTributeTrustSubsystem>() : nullptr;
		const UGamemakerDirectorSubsystem* GMDirector =
		    World ? World->GetSubsystem<UGamemakerDirectorSubsystem>() : nullptr;
		const AArenaHazardZoneActor* HazardZone = AArenaHazardZoneActor::FindActiveHazardZone(World);
		const UTributeAttributeSet* Attrs = Tribute->GetTributeAttributeSet();
		const UTributeAbilitySystemComponent* ASC = Tribute->GetTributeAbilitySystemComponent();
		const UTributeTokenComponent* TokenComp = Tribute->GetTokenComponent();
		const UInventoryComponent* InvComp = Tribute->GetInventoryComponent();
		const UCraftingComponent* CraftComp = Tribute->GetCraftingComponent();

		const FVector2D ViewSize = AllottedGeometry.GetLocalSize();
		const FVector2D Center = ViewSize * 0.5f;

		const FSlateFontInfo FontLarge = FCoreStyle::GetDefaultFontStyle("Mono", 14);
		const FSlateFontInfo FontMed = FCoreStyle::GetDefaultFontStyle("Mono", 11);
		const FSlateFontInfo FontSmall = FCoreStyle::GetDefaultFontStyle("Mono", 9);
		const FSlateFontInfo FontMicro = FCoreStyle::GetDefaultFontStyle("Mono", 8);

		// =========================================================================
		// 1. TOP COMPASS BAR + SKYWARD ALIVE COUNTER + MATCH CLOCK (Zero Minimap)
		// =========================================================================
		{
			const float CompassW = 460.0f;
			const float CompassH = 34.0f;
			const float TopY = 18.0f;
			const FVector2D CompassPos(Center.X - CompassW * 0.5f, TopY);

			DrawHudRect(OutDrawElements, LayerId, AllottedGeometry, CompassPos, FVector2D(CompassW, CompassH),
			            HudBgPanel, HudBorderHairline, 1.0f);

			float HeadingDeg = 0.0f;
			if (const AController* Ctrl = Tribute->GetController())
			{
				HeadingDeg = FRotator::ClampAxis(Ctrl->GetControlRotation().Yaw);
			}
			else
			{
				HeadingDeg = FRotator::ClampAxis(Tribute->GetActorRotation().Yaw);
			}

			// Sliding degree ticks across +/- 70 degrees window
			const float HalfFovDeg = 70.0f;
			const float PixelsPerDeg = (CompassW - 24.0f) / (HalfFovDeg * 2.0f);
			const int32 BaseTickDeg = FMath::FloorToInt((HeadingDeg - HalfFovDeg) / 5.0f) * 5;
			const int32 EndTickDeg = FMath::CeilToInt((HeadingDeg + HalfFovDeg) / 5.0f) * 5;

			for (int32 Deg = BaseTickDeg; Deg <= EndTickDeg; Deg += 5)
			{
				const float DeltaDeg = static_cast<float>(Deg) - HeadingDeg;
				const float X = Center.X + DeltaDeg * PixelsPerDeg;
				if (X < CompassPos.X + 10.0f || X > CompassPos.X + CompassW - 10.0f)
				{
					continue;
				}

				int32 NormDeg = Deg % 360;
				if (NormDeg < 0)
				{
					NormDeg += 360;
				}

				const bool bCardinal = (NormDeg % 90 == 0);
				const bool bIntercardinal = (!bCardinal && NormDeg % 45 == 0);
				const float TickH = bCardinal ? 11.0f : (bIntercardinal ? 8.0f : ((NormDeg % 15 == 0) ? 6.0f : 3.5f));

				TArray<FVector2D> TickLine = {FVector2D(X, CompassPos.Y + CompassH - TickH),
				                              FVector2D(X, CompassPos.Y + CompassH - 1.0f)};
				FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 2, AllottedGeometry.ToPaintGeometry(), TickLine,
				                             ESlateDrawEffect::None,
				                             bCardinal ? HudGold : (bIntercardinal ? HudTextBright : HudTextDim), false,
				                             bCardinal ? 1.5f : 1.0f);

				const TCHAR* DirLabel = nullptr;
				switch (NormDeg)
				{
				case 0:
					DirLabel = TEXT("N");
					break;
				case 45:
					DirLabel = TEXT("NE");
					break;
				case 90:
					DirLabel = TEXT("E");
					break;
				case 135:
					DirLabel = TEXT("SE");
					break;
				case 180:
					DirLabel = TEXT("S");
					break;
				case 225:
					DirLabel = TEXT("SW");
					break;
				case 270:
					DirLabel = TEXT("W");
					break;
				case 315:
					DirLabel = TEXT("NW");
					break;
				default:
					break;
				}

				if (DirLabel)
				{
					DrawHudTextCentered(OutDrawElements, LayerId + 3, AllottedGeometry, DirLabel,
					                    bCardinal ? FontSmall : FontMicro, FVector2D(X, CompassPos.Y + 12.0f),
					                    bCardinal ? HudGold : HudTextBright);
				}
			}

			// Subtle diegetic compass ally bearing markers (zero minimap, pure bearing pips)
			if (TrustSub && TrustSub->IsMatrixInitialized())
			{
				TArray<ATributeCharacter*> LivingAllies;
				TrustSub->GetLivingAllyActorsForTribute(Tribute->GetTributeId(), LivingAllies);
				const FVector PlayerLoc = Tribute->GetActorLocation();
				const bool bEndgameTension = TrustSub->IsEndgameBetrayalPhaseActive();
				const FLinearColor AllyPipColor = bEndgameTension ? HudAmber : HudEmerald;

				for (const ATributeCharacter* Ally : LivingAllies)
				{
					if (!IsValid(Ally))
					{
						continue;
					}
					const FVector ToAlly = Ally->GetActorLocation() - PlayerLoc;
					const float AllyYaw = FRotator::ClampAxis(ToAlly.Rotation().Yaw);
					const float DeltaDeg = FMath::FindDeltaAngleDegrees(HeadingDeg, AllyYaw);
					if (FMath::Abs(DeltaDeg) > HalfFovDeg - 4.0f)
					{
						continue;
					}

					const float PipX = Center.X + DeltaDeg * PixelsPerDeg;
					const FVector2D PipC(PipX, CompassPos.Y + 8.0f);
					TArray<FVector2D> AllyDiamond = {
					    PipC + FVector2D(0.0f, -4.5f), PipC + FVector2D(4.5f, 0.0f),  PipC + FVector2D(0.0f, 4.5f),
					    PipC + FVector2D(-4.5f, 0.0f), PipC + FVector2D(0.0f, -4.5f),
					};
					FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 4, AllottedGeometry.ToPaintGeometry(),
					                             AllyDiamond, ESlateDrawEffect::None, AllyPipColor, true, 1.5f);
					DrawHudTextCentered(OutDrawElements, LayerId + 4, AllottedGeometry,
					                    FString::Printf(TEXT("A%d"), Ally->GetTributeId()), FontMicro,
					                    FVector2D(PipX, CompassPos.Y + CompassH - 9.0f), AllyPipColor);
				}
			}

			// Subtle diegetic compass beacon pip for active Silver Parachute Sponsor Drop ([M3.04])
			if (GMDirector)
			{
				FVector DropLoc;
				bool bDropLanded = false;
				if (GMDirector->GetActiveSponsorDropLocation(DropLoc, bDropLanded))
				{
					const FVector ToDrop = DropLoc - Tribute->GetActorLocation();
					const float DropYaw = FRotator::ClampAxis(ToDrop.Rotation().Yaw);
					const float DeltaDeg = FMath::FindDeltaAngleDegrees(HeadingDeg, DropYaw);
					if (FMath::Abs(DeltaDeg) <= HalfFovDeg - 4.0f)
					{
						const float PipX = Center.X + DeltaDeg * PixelsPerDeg;
						const FVector2D PipC(PipX, CompassPos.Y + 8.0f);
						TArray<FVector2D> DropDiamond = {
						    PipC + FVector2D(0.0f, -5.0f), PipC + FVector2D(5.0f, 0.0f),  PipC + FVector2D(0.0f, 5.0f),
						    PipC + FVector2D(-5.0f, 0.0f), PipC + FVector2D(0.0f, -5.0f),
						};
						FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 4, AllottedGeometry.ToPaintGeometry(),
						                             DropDiamond, ESlateDrawEffect::None, HudGold, true, 1.75f);
						const int32 DistM = FMath::RoundToInt(static_cast<float>(ToDrop.Size2D()) * 0.01f);
						DrawHudTextCentered(OutDrawElements, LayerId + 4, AllottedGeometry,
						                    FString::Printf(TEXT("DROP %dm"), DistM), FontMicro,
						                    FVector2D(PipX, CompassPos.Y + CompassH - 9.0f), HudGold);
					}
				}
			}

			// Center heading numeric readout pill
			const FVector2D HeadingBoxSize(46.0f, 18.0f);
			const FVector2D HeadingBoxPos(Center.X - HeadingBoxSize.X * 0.5f, CompassPos.Y + CompassH - 2.0f);
			DrawHudRect(OutDrawElements, LayerId + 3, AllottedGeometry, HeadingBoxPos, HeadingBoxSize, HudBgVoid,
			            HudGold, 1.0f);
			DrawHudTextCentered(OutDrawElements, LayerId + 5, AllottedGeometry,
			                    FString::Printf(TEXT("%03d"), FMath::RoundToInt(HeadingDeg) % 360), FontMicro,
			                    HeadingBoxPos + HeadingBoxSize * 0.5f, HudGold);

			// Left flanking wing: Skyward Alive Tribute Counter
			const float WingW = 136.0f;
			const FVector2D LeftWingPos(CompassPos.X - WingW - 8.0f, TopY);
			DrawHudRect(OutDrawElements, LayerId, AllottedGeometry, LeftWingPos, FVector2D(WingW, CompassH), HudBgPanel,
			            HudBorderHairline, 1.0f);
			const int32 AliveCount = GS ? GS->GetAliveTributeCount() : 24;
			const int32 TotalCount = GS ? GS->GetTotalTributeCount() : 24;
			const TCHAR* ModeStr =
			    (GS && GS->GetMatchMode() == EMatchMode::QuarterQuell48) ? TEXT("QQ48") : TEXT("STD24");
			DrawHudText(OutDrawElements, LayerId + 2, AllottedGeometry, TEXT("ALIVE"), FontMicro,
			            LeftWingPos + FVector2D(8.0f, 5.0f), HudTextDim);
			DrawHudText(OutDrawElements, LayerId + 2, AllottedGeometry, ModeStr, FontMicro,
			            LeftWingPos + FVector2D(8.0f, 18.0f), HudGold);
			DrawHudTextRight(OutDrawElements, LayerId + 2, AllottedGeometry,
			                 FString::Printf(TEXT("%02d/%02d"), AliveCount, TotalCount), FontMed,
			                 LeftWingPos + FVector2D(WingW - 8.0f, 9.0f), HudTextBright);

			// Right flanking wing: Match Clock & Zone Phase
			const FVector2D RightWingPos(CompassPos.X + CompassW + 8.0f, TopY);
			DrawHudRect(OutDrawElements, LayerId, AllottedGeometry, RightWingPos, FVector2D(WingW, CompassH),
			            HudBgPanel, HudBorderHairline, 1.0f);
			const float ClockSec = GS ? GS->GetMatchClockSeconds() : 0.0f;
			const bool bCountdown = GS && GS->IsPodiumCountdownActive();
			const int32 PhaseIdx = GS ? GS->GetActiveZonePhaseIndex() : 0;
			DrawHudText(OutDrawElements, LayerId + 2, AllottedGeometry,
			            bCountdown ? TEXT("LOCKED") : FString::Printf(TEXT("PHASE %d"), PhaseIdx), FontMicro,
			            RightWingPos + FVector2D(8.0f, 11.0f), bCountdown ? HudGold : HudTextDim);
			DrawHudTextRight(OutDrawElements, LayerId + 2, AllottedGeometry, FormatClockMMSS(ClockSec), FontMed,
			                 RightWingPos + FVector2D(WingW - 8.0f, 9.0f), bCountdown ? HudGold : HudTextBright);

			// Diegetic Safe-Zone / Storm Distance & Collapse Timer pill beneath right wing ([M3.04])
			if (!bCountdown && HazardZone)
			{
				const float SignedOutM =
				    HazardZone->GetSignedDistanceOutsideSafeZoneMeters(Tribute->GetActorLocation());
				const bool bOutsideSafe = (SignedOutM > 0.0f);
				const FString ZoneText =
				    bOutsideSafe
				        ? FString::Printf(TEXT("STORM +%.0fm  -%.1f/s"), SignedOutM, HazardZone->GetCurrentEdgeDPS())
				        : FString::Printf(TEXT("SAFE %.0fm  //  %s"), FMath::Abs(SignedOutM),
				                          *FormatClockMMSS(HazardZone->GetPhaseTimeRemainingSeconds()));
				const TSharedRef<FSlateFontMeasure> ZoneMeasure =
				    FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
				const FVector2D ZoneTxtSz = ZoneMeasure->Measure(ZoneText, FontMicro);
				const FVector2D ZonePillSz(FMath::Max(WingW, ZoneTxtSz.X + 16.0f), 20.0f);
				const FVector2D ZonePillPos(RightWingPos.X + WingW - ZonePillSz.X, RightWingPos.Y + CompassH + 6.0f);
				const FLinearColor ZoneAccent = bOutsideSafe ? HudCrimson : HudCyan;
				DrawHudRect(OutDrawElements, LayerId + 1, AllottedGeometry, ZonePillPos, ZonePillSz, HudBgVoid,
				            ZoneAccent, bOutsideSafe ? 1.5f : 1.0f);
				DrawHudTextCentered(OutDrawElements, LayerId + 3, AllottedGeometry, ZoneText, FontMicro,
				                    ZonePillPos + ZonePillSz * 0.5f, ZoneAccent);
			}

			// Podium Lock countdown banner OR Betrayal / Gamemaker Alert strip beneath compass
			if (bCountdown)
			{
				const FVector2D BannerSize(460.0f, 24.0f);
				const FVector2D BannerPos(Center.X - BannerSize.X * 0.5f, CompassPos.Y + CompassH + 22.0f);
				DrawHudRect(OutDrawElements, LayerId + 1, AllottedGeometry, BannerPos, BannerSize, HudBgVoid, HudGold,
				            1.0f);
				DrawHudTextCentered(
				    OutDrawElements, LayerId + 3, AllottedGeometry,
				    FString::Printf(TEXT("PODIUM LANDMINE ARMED  //  STAY ON PEDESTAL — RELEASE IN %.1fs"),
				                    GS->GetCountdownRemainingSeconds()),
				    FontMicro, BannerPos + BannerSize * 0.5f, HudGold);
			}
			else
			{
				// Subtle Ally Pack indicator beneath left Alive wing when player belongs to a temporary pack
				if (TrustSub && TrustSub->IsMatrixInitialized())
				{
					const TArray<int32> PlayerAllies = TrustSub->GetAllyTributeIds(Tribute->GetTributeId());
					if (!PlayerAllies.IsEmpty())
					{
						const bool bEndgameTension = TrustSub->IsEndgameBetrayalPhaseActive();
						FString MembersStr;
						for (int32 a = 0; a < PlayerAllies.Num(); ++a)
						{
							if (a > 0)
							{
								MembersStr += TEXT(",");
							}
							MembersStr += FString::Printf(TEXT("#%d"), PlayerAllies[a]);
						}
						const FString PackText =
						    bEndgameTension
						        ? FString::Printf(TEXT("PACK (%d/%d): %s  //  ENDGAME TENSION"), PlayerAllies.Num() + 1,
						                          UTributeTrustSubsystem::MaxAlliancePackSize, *MembersStr)
						        : FString::Printf(TEXT("ALLIES (%d/%d): %s"), PlayerAllies.Num() + 1,
						                          UTributeTrustSubsystem::MaxAlliancePackSize, *MembersStr);
						const TSharedRef<FSlateFontMeasure> PackMeasure =
						    FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
						const FVector2D PackTxtSz = PackMeasure->Measure(PackText, FontMicro);
						const FVector2D PackPillSz(FMath::Max(WingW, PackTxtSz.X + 16.0f), 20.0f);
						const FVector2D PackPillPos(LeftWingPos.X, LeftWingPos.Y + CompassH + 6.0f);
						const FLinearColor PackAccent = bEndgameTension ? HudCrimson : HudEmerald;
						DrawHudRect(OutDrawElements, LayerId + 1, AllottedGeometry, PackPillPos, PackPillSz, HudBgVoid,
						            PackAccent, 1.1f);
						DrawHudText(OutDrawElements, LayerId + 3, AllottedGeometry, PackText, FontMicro,
						            PackPillPos + FVector2D(8.0f, 4.0f), PackAccent);
					}
				}

				// Transient Crimson Betrayal Alert beneath compass (or Gamemaker Hazard / Sponsor Drop alert)
				FString BetrayalText;
				float BetrayalAlpha = 0.0f;
				FString GmAlertText;
				float GmAlertAlpha = 0.0f;
				bool bGmIsSponsor = false;
				const bool bHasBetrayal = TrustSub && TrustSub->IsMatrixInitialized() &&
				                          TrustSub->GetRecentBetrayalWarning(5.0f, BetrayalText, BetrayalAlpha);
				const bool bHasGmAlert =
				    GMDirector && GMDirector->GetActiveAlertBanner(6.5f, GmAlertText, GmAlertAlpha, bGmIsSponsor);

				if (bHasBetrayal)
				{
					const FVector2D WarnSize(460.0f, 24.0f);
					const FVector2D WarnPos(Center.X - WarnSize.X * 0.5f, CompassPos.Y + CompassH + 22.0f);
					FLinearColor WarnBg = HudBgVoid;
					WarnBg.A *= BetrayalAlpha;
					FLinearColor WarnCol = HudCrimson;
					WarnCol.A = BetrayalAlpha;
					DrawHudRect(OutDrawElements, LayerId + 2, AllottedGeometry, WarnPos, WarnSize, WarnBg, WarnCol,
					            1.5f);
					DrawHudTextCentered(OutDrawElements, LayerId + 4, AllottedGeometry, BetrayalText, FontMicro,
					                    WarnPos + WarnSize * 0.5f, WarnCol);
				}
				else if (bHasGmAlert)
				{
					const FVector2D WarnSize(460.0f, 24.0f);
					const FVector2D WarnPos(Center.X - WarnSize.X * 0.5f, CompassPos.Y + CompassH + 22.0f);
					FLinearColor WarnBg = HudBgVoid;
					WarnBg.A *= GmAlertAlpha;
					FLinearColor WarnCol = bGmIsSponsor ? HudGold : HudCrimson;
					WarnCol.A = GmAlertAlpha;
					DrawHudRect(OutDrawElements, LayerId + 2, AllottedGeometry, WarnPos, WarnSize, WarnBg, WarnCol,
					            1.5f);
					DrawHudTextCentered(OutDrawElements, LayerId + 4, AllottedGeometry, GmAlertText, FontMicro,
					                    WarnPos + WarnSize * 0.5f, WarnCol);
				}
			}
		}

		// =========================================================================
		// 2. BOTTOM-LEFT MINIMAL VITAL BARS/TICKS + STATUS PILLS + TOKEN BADGE
		// =========================================================================
		if (Attrs)
		{
			const float PanelW = 286.0f;
			const float PanelH = 148.0f;
			const FVector2D PanelPos(26.0f, ViewSize.Y - PanelH - 26.0f);

			// Equipped Tribute Token Badge strip directly above vitals panel
			if (TokenComp && TokenComp->HasEquippedToken())
			{
				const FVector2D TokenPos(PanelPos.X, PanelPos.Y - 30.0f);
				const FVector2D TokenSize(PanelW, 24.0f);
				DrawHudRect(OutDrawElements, LayerId, AllottedGeometry, TokenPos, TokenSize, HudBgVoid, HudGold, 1.0f);
				// Small gold diamond emblem pip
				const FVector2D PipC(TokenPos.X + 12.0f, TokenPos.Y + 12.0f);
				TArray<FVector2D> Diamond = {
				    PipC + FVector2D(0.0f, -5.0f), PipC + FVector2D(5.0f, 0.0f),  PipC + FVector2D(0.0f, 5.0f),
				    PipC + FVector2D(-5.0f, 0.0f), PipC + FVector2D(0.0f, -5.0f),
				};
				FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 2, AllottedGeometry.ToPaintGeometry(), Diamond,
				                             ESlateDrawEffect::None, HudGold, true, 1.5f);

				DrawHudText(OutDrawElements, LayerId + 2, AllottedGeometry,
				            TokenComp->GetEquippedTokenRow().DisplayName.ToUpper(), FontMicro,
				            TokenPos + FVector2D(22.0f, 6.0f), HudGold);
				DrawHudTextRight(
				    OutDrawElements, LayerId + 2, AllottedGeometry,
				    FormatTokenEffectShort(TokenComp->GetEquippedTokenRow(), TokenComp->GetAppliedModifierScalar()),
				    FontMicro, TokenPos + FVector2D(TokenSize.X - 8.0f, 6.0f), HudTextBright);
			}

			// Active Warning Indicators stacked above the Token Badge (Bleed / Toxicity / Poise / Exhausted)
			float PillY = (TokenComp && TokenComp->HasEquippedToken()) ? (PanelPos.Y - 56.0f) : (PanelPos.Y - 28.0f);
			float PillX = PanelPos.X;
			auto DrawWarningPill = [&](const FString& Label, const FLinearColor& Accent)
			{
				const TSharedRef<FSlateFontMeasure> Measure =
				    FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
				const FVector2D TxtSz = Measure->Measure(Label, FontMicro);
				const FVector2D PillSz(TxtSz.X + 14.0f, 20.0f);
				if (PillX + PillSz.X > PanelPos.X + PanelW + 40.0f)
				{
					PillX = PanelPos.X;
					PillY -= 24.0f;
				}
				DrawHudRect(OutDrawElements, LayerId + 1, AllottedGeometry, FVector2D(PillX, PillY), PillSz, HudBgVoid,
				            Accent, 1.25f);
				DrawHudText(OutDrawElements, LayerId + 3, AllottedGeometry, Label, FontMicro,
				            FVector2D(PillX + 7.0f, PillY + 4.0f), Accent);
				PillX += PillSz.X + 6.0f;
			};

			if (ASC && ASC->IsInAnyHazard())
			{
				DrawWarningPill(TEXT("IN HAZARD"), HudCrimson);
			}
			if (Attrs->GetBleedRate() > KINDA_SMALL_NUMBER)
			{
				DrawWarningPill(FString::Printf(TEXT("BLEED %.1f/s"), Attrs->GetBleedRate()), HudCrimson);
			}
			if (Attrs->GetToxicity() > KINDA_SMALL_NUMBER)
			{
				DrawWarningPill(
				    FString::Printf(TEXT("%s %.0f%%"),
				                    Attrs->GetToxicity() > UTributeAttributeSet::IntoxicatedThreshold ? TEXT("TOXIC")
				                                                                                      : TEXT("TOX"),
				                    Attrs->GetToxicity()),
				    Attrs->GetToxicity() > UTributeAttributeSet::IntoxicatedThreshold ? HudAmber : HudToxic);
			}
			if (Tribute->IsPoiseBroken())
			{
				DrawWarningPill(TEXT("POISE BROKEN"), HudCrimson);
			}
			if (ASC && ASC->HasMatchingGameplayTag(CornucopiaTags::State_Exhausted))
			{
				DrawWarningPill(TEXT("EXHAUSTED"), HudAmber);
			}
			if (Attrs->IsHypothermic())
			{
				DrawWarningPill(TEXT("HYPOTHERMIA"), HudCyan);
			}
			else if (Attrs->IsHeatstroked())
			{
				DrawWarningPill(TEXT("HEATSTROKE"), HudCrimson);
			}

			// Main Vitals Container
			DrawHudRect(OutDrawElements, LayerId, AllottedGeometry, PanelPos, FVector2D(PanelW, PanelH), HudBgPanel,
			            HudBorderHairline, 1.0f);

			const float BarX = PanelPos.X + 46.0f;
			const float BarW = PanelW - 92.0f;
			const float RightX = PanelPos.X + PanelW - 10.0f;

			// Health
			const float HpRatio = Attrs->GetHealth() / FMath::Max(1.0f, Attrs->GetMaxHealth());
			const FLinearColor HpCol = (HpRatio < 0.30f) ? HudCrimson : HudTextBright;
			DrawHudText(OutDrawElements, LayerId + 2, AllottedGeometry, TEXT("HP"), FontSmall,
			            FVector2D(PanelPos.X + 10.0f, PanelPos.Y + 11.0f), HpCol);
			DrawTickedBar(OutDrawElements, LayerId + 1, AllottedGeometry, FVector2D(BarX, PanelPos.Y + 13.0f),
			              FVector2D(BarW, 10.0f), HpRatio, HpCol, 10);
			DrawHudTextRight(OutDrawElements, LayerId + 2, AllottedGeometry,
			                 FString::Printf(TEXT("%3.0f"), Attrs->GetHealth()), FontSmall,
			                 FVector2D(RightX, PanelPos.Y + 11.0f), HpCol);

			// Stamina
			const float EffMaxSta = Attrs->GetEffectiveMaxStamina();
			const float StaRatio = Attrs->GetStamina() / FMath::Max(1.0f, EffMaxSta);
			const FLinearColor StaCol =
			    (Attrs->GetStamina() < UTributeAttributeSet::MinSprintStaminaThreshold) ? HudAmber : HudCyan;
			DrawHudText(OutDrawElements, LayerId + 2, AllottedGeometry, TEXT("STA"), FontSmall,
			            FVector2D(PanelPos.X + 10.0f, PanelPos.Y + 35.0f), HudTextDim);
			DrawTickedBar(OutDrawElements, LayerId + 1, AllottedGeometry, FVector2D(BarX, PanelPos.Y + 38.0f),
			              FVector2D(BarW, 8.0f), StaRatio, StaCol, 10);
			DrawHudTextRight(OutDrawElements, LayerId + 2, AllottedGeometry,
			                 FString::Printf(TEXT("%3.0f"), Attrs->GetStamina()), FontSmall,
			                 FVector2D(RightX, PanelPos.Y + 35.0f), StaCol);

			// Poise
			const float PoiseRatio = Attrs->GetPoise() / FMath::Max(1.0f, Attrs->GetMaxPoise());
			const FLinearColor PoiseCol = Tribute->IsPoiseBroken() ? HudCrimson : HudGold;
			DrawHudText(OutDrawElements, LayerId + 2, AllottedGeometry, TEXT("PSE"), FontSmall,
			            FVector2D(PanelPos.X + 10.0f, PanelPos.Y + 57.0f), HudTextDim);
			DrawTickedBar(OutDrawElements, LayerId + 1, AllottedGeometry, FVector2D(BarX, PanelPos.Y + 60.0f),
			              FVector2D(BarW, 7.0f), PoiseRatio, PoiseCol, 10);
			DrawHudTextRight(OutDrawElements, LayerId + 2, AllottedGeometry,
			                 FString::Printf(TEXT("%3.0f"), Attrs->GetPoise()), FontSmall,
			                 FVector2D(RightX, PanelPos.Y + 57.0f), PoiseCol);

			// Thin divider before survival micro-meters
			TArray<FVector2D> DivPts = {FVector2D(PanelPos.X + 10.0f, PanelPos.Y + 80.0f),
			                            FVector2D(PanelPos.X + PanelW - 10.0f, PanelPos.Y + 80.0f)};
			FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 2, AllottedGeometry.ToPaintGeometry(), DivPts,
			                             ESlateDrawEffect::None, HudBorderHairline, false, 1.0f);

			// Secondary Survival Micro-Bars: Hydration, Nutrition, BodyTemp
			const float MicroW = 82.0f;
			const float MicroY = PanelPos.Y + 90.0f;

			// Hydration
			const float HydRatio = Attrs->GetHydration() / FMath::Max(1.0f, Attrs->GetMaxHydration());
			const FLinearColor HydCol =
			    (Attrs->GetHydration() < UTributeAttributeSet::LowHydrationThreshold) ? HudAmber : HudCyan;
			DrawHudText(OutDrawElements, LayerId + 2, AllottedGeometry, TEXT("HYD"), FontMicro,
			            FVector2D(PanelPos.X + 10.0f, MicroY), HudTextDim);
			DrawHudTextRight(OutDrawElements, LayerId + 2, AllottedGeometry,
			                 FString::Printf(TEXT("%.0f%%"), Attrs->GetHydration()), FontMicro,
			                 FVector2D(PanelPos.X + 10.0f + MicroW, MicroY), HydCol);
			DrawTickedBar(OutDrawElements, LayerId + 1, AllottedGeometry, FVector2D(PanelPos.X + 10.0f, MicroY + 15.0f),
			              FVector2D(MicroW, 5.0f), HydRatio, HydCol, 5);

			// Nutrition
			const float NutX = PanelPos.X + 102.0f;
			const float NutRatio = Attrs->GetNutrition() / FMath::Max(1.0f, Attrs->GetMaxNutrition());
			const FLinearColor NutCol =
			    (Attrs->GetNutrition() < UTributeAttributeSet::LowNutritionThreshold) ? HudAmber : HudGold;
			DrawHudText(OutDrawElements, LayerId + 2, AllottedGeometry, TEXT("NUT"), FontMicro, FVector2D(NutX, MicroY),
			            HudTextDim);
			DrawHudTextRight(OutDrawElements, LayerId + 2, AllottedGeometry,
			                 FString::Printf(TEXT("%.0f%%"), Attrs->GetNutrition()), FontMicro,
			                 FVector2D(NutX + MicroW, MicroY), NutCol);
			DrawTickedBar(OutDrawElements, LayerId + 1, AllottedGeometry, FVector2D(NutX, MicroY + 15.0f),
			              FVector2D(MicroW, 5.0f), NutRatio, NutCol, 5);

			// Body Temperature
			const float TmpX = PanelPos.X + 194.0f;
			const float TempC = Attrs->GetBodyTemp();
			const float TempNorm =
			    FMath::Clamp((TempC - UTributeAttributeSet::MinBodyTempC) /
			                     (UTributeAttributeSet::MaxBodyTempC - UTributeAttributeSet::MinBodyTempC),
			                 0.0f, 1.0f);
			const FLinearColor TempCol =
			    Attrs->IsHypothermic() ? HudCyan : (Attrs->IsHeatstroked() ? HudCrimson : HudTextBright);
			DrawHudText(OutDrawElements, LayerId + 2, AllottedGeometry, TEXT("TMP"), FontMicro, FVector2D(TmpX, MicroY),
			            HudTextDim);
			DrawHudTextRight(OutDrawElements, LayerId + 2, AllottedGeometry, FString::Printf(TEXT("%.1fC"), TempC),
			                 FontMicro, FVector2D(TmpX + MicroW, MicroY), TempCol);
			DrawTickedBar(OutDrawElements, LayerId + 1, AllottedGeometry, FVector2D(TmpX, MicroY + 15.0f),
			              FVector2D(MicroW, 5.0f), TempNorm, TempCol, 5);

			// Compact equipped weapon + combat stance footer inside vitals card
			const FString WpnFoot =
			    Tribute->GetEquippedWeaponId().IsNone()
			        ? TEXT("STANCE: UNARMED")
			        : FString::Printf(TEXT("ARMED: %s"), *Tribute->GetEquippedWeaponRow().DisplayName.ToUpper());
			DrawHudText(OutDrawElements, LayerId + 2, AllottedGeometry, WpnFoot.Left(32), FontMicro,
			            FVector2D(PanelPos.X + 10.0f, PanelPos.Y + 124.0f), HudTextDim);
		}

		// =========================================================================
		// 3. BOTTOM-CENTER 1-5 QUICK-SLOT TOOLBAR + ENCUMBRANCE READOUT
		// =========================================================================
		if (InvComp)
		{
			const float SlotW = 94.0f;
			const float SlotH = 54.0f;
			const float SlotGap = 6.0f;
			const float TotalToolbarW =
			    UInventoryComponent::NumQuickSlots * SlotW + (UInventoryComponent::NumQuickSlots - 1) * SlotGap;
			const float ToolbarX = Center.X - TotalToolbarW * 0.5f;
			const float ToolbarY = ViewSize.Y - SlotH - 60.0f;

			const FName EquippedWpnId = Tribute->GetEquippedWeaponId();

			for (int32 s = 0; s < UInventoryComponent::NumQuickSlots; ++s)
			{
				const FVector2D SlotPos(ToolbarX + static_cast<float>(s) * (SlotW + SlotGap), ToolbarY);
				FInventoryItemSlot SlotData;
				const bool bHasItem = InvComp->GetQuickSlotData(s, SlotData);
				const bool bIsEquipped = bHasItem && !EquippedWpnId.IsNone() && (SlotData.ItemId == EquippedWpnId);

				DrawHudRect(OutDrawElements, LayerId, AllottedGeometry, SlotPos, FVector2D(SlotW, SlotH),
				            bIsEquipped ? FLinearColor(0.060f, 0.055f, 0.038f, 0.94f) : HudBgPanel,
				            bIsEquipped ? HudGold : HudBorderHairline, bIsEquipped ? 1.75f : 1.0f);

				// Slot number keycap [1..5]
				DrawHudText(OutDrawElements, LayerId + 2, AllottedGeometry, FString::Printf(TEXT("%d"), s + 1),
				            FontMicro, SlotPos + FVector2D(6.0f, 5.0f), bIsEquipped ? HudGold : HudTextDim);

				if (bHasItem)
				{
					// Top category color accent strip
					FLinearColor CatColor = HudTextDim;
					if (SlotData.ItemRow.Category == FName(TEXT("Weapon")))
					{
						CatColor = HudGold;
					}
					else if (SlotData.ItemRow.Category == FName(TEXT("Medical")))
					{
						CatColor = HudCrimson;
					}
					else if (SlotData.ItemRow.Category == FName(TEXT("Consumable")))
					{
						CatColor = HudCyan;
					}
					const FSlateBrush* Brush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
					FSlateDrawElement::MakeBox(
					    OutDrawElements, LayerId + 1,
					    AllottedGeometry.ToPaintGeometry(FVector2D(SlotW - 2.0f, 2.5f),
					                                     FSlateLayoutTransform(SlotPos + FVector2D(1.0f, 1.0f))),
					    Brush, ESlateDrawEffect::None, CatColor);

					DrawHudTextCentered(OutDrawElements, LayerId + 3, AllottedGeometry, FormatShortSlotTitle(SlotData),
					                    FontMicro, SlotPos + FVector2D(SlotW * 0.5f, 28.0f), HudTextBright);

					// Quantity / Ammo badge
					FString CountLabel;
					if (SlotData.ItemRow.Category == FName(TEXT("Weapon")))
					{
						const ECornucopiaWeaponArchetype Arch =
						    ATributeCharacter::ResolveArchetypeFromName(SlotData.ItemRow.WeaponArchetype);
						const FName ReqAmmo = ATributeCharacter::GetRequiredAmmoIdForArchetype(Arch);
						if (!ReqAmmo.IsNone())
						{
							CountLabel = FString::Printf(TEXT("x%d"), Tribute->GetAmmoCount(ReqAmmo));
						}
					}
					else
					{
						CountLabel = FString::Printf(TEXT("x%d"), SlotData.Quantity);
					}
					if (!CountLabel.IsEmpty())
					{
						DrawHudTextRight(OutDrawElements, LayerId + 3, AllottedGeometry, CountLabel, FontMicro,
						                 SlotPos + FVector2D(SlotW - 6.0f, SlotH - 14.0f), CatColor);
					}
				}
				else
				{
					DrawHudTextCentered(OutDrawElements, LayerId + 2, AllottedGeometry, TEXT("--"), FontMicro,
					                    SlotPos + FVector2D(SlotW * 0.5f, 28.0f),
					                    FLinearColor(0.62f, 0.67f, 0.75f, 0.90f));
				}
			}

			// Encumbrance Bar + Tabular Weight Readout directly below quick-slots
			const float EncY = ToolbarY + SlotH + 6.0f;
			const float EncH = 18.0f;
			const float EncRatio = InvComp->GetEncumbranceRatio();
			const FLinearColor EncCol =
			    InvComp->IsOverloaded() ? HudCrimson : (InvComp->IsEncumbered() ? HudAmber : HudTextBright);

			DrawHudRect(OutDrawElements, LayerId, AllottedGeometry, FVector2D(ToolbarX, EncY),
			            FVector2D(TotalToolbarW, EncH), HudBgVoid, HudBorderHairline, 1.0f);

			const FVector2D BarStart(ToolbarX + 6.0f, EncY + 12.0f);
			const FVector2D BarSize(TotalToolbarW - 12.0f, 3.0f);
			DrawTickedBar(OutDrawElements, LayerId + 1, AllottedGeometry, BarStart, BarSize, EncRatio,
			              InvComp->IsOverloaded() ? HudCrimson : (InvComp->IsEncumbered() ? HudAmber : HudGold), 4);

			// 75% movement-penalty threshold notch on encumbrance bar
			const float NotchX = BarStart.X + BarSize.X * 0.75f;
			TArray<FVector2D> NotchPts = {FVector2D(NotchX, BarStart.Y - 2.0f),
			                              FVector2D(NotchX, BarStart.Y + BarSize.Y + 1.0f)};
			FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 3, AllottedGeometry.ToPaintGeometry(), NotchPts,
			                             ESlateDrawEffect::None, HudAmber, false, 1.5f);

			const FString WeightLeft =
			    FString::Printf(TEXT("ENC %.1f / %.1f KG (%.0f%%)"), InvComp->GetCurrentWeightKg(),
			                    InvComp->GetMaxWeightKg(), EncRatio * 100.0f);
			DrawHudText(OutDrawElements, LayerId + 2, AllottedGeometry, WeightLeft, FontMicro,
			            FVector2D(ToolbarX + 6.0f, EncY + 1.0f), EncCol);

			const TCHAR* EncStatus = InvComp->IsOverloaded() ? TEXT("OVERLOADED -35% / NO SPRINT")
			                                                 : (InvComp->IsEncumbered() ? TEXT("HEAVY -15% SPD")
			                                                                            : TEXT("[F] CRAFT  [Z] DROP"));
			DrawHudTextRight(OutDrawElements, LayerId + 2, AllottedGeometry, EncStatus, FontMicro,
			                 FVector2D(ToolbarX + TotalToolbarW - 6.0f, EncY + 1.0f), EncCol);

			// High-contrast keybind bar on a dark backing pill at bottom margin (legible over bright terrain/snow/sky)
			const FString KeybindLine =
			    TEXT("[E] PICKUP  [1-5] SLOTS  [0] UNARMED  [F] CRAFT  [T] TRUCE  [Q] PARRY  [G] THROW  [X] DODGE");
			const TSharedRef<FSlateFontMeasure> KeyMeasure =
			    FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
			const FVector2D KeyTextSz = KeyMeasure->Measure(KeybindLine, FontMicro);
			const FVector2D KeyPillSz(KeyTextSz.X + 24.0f, 20.0f);
			const FVector2D KeyPillPos(Center.X - KeyPillSz.X * 0.5f, ViewSize.Y - KeyPillSz.Y - 6.0f);
			DrawHudRect(OutDrawElements, LayerId + 1, AllottedGeometry, KeyPillPos, KeyPillSz, HudBgVoid,
			            HudBorderHairline, 1.0f);
			DrawHudTextCentered(OutDrawElements, LayerId + 3, AllottedGeometry, KeybindLine, FontMicro,
			                    KeyPillPos + KeyPillSz * 0.5f, HudTextBright);
		}

		// =========================================================================
		// 4. INTERACTIVE WORLD PICKUP PROMPT ([E] PICK UP <ITEM>)
		// =========================================================================
		if (!HUD->IsCraftRadialOpen())
		{
			const FFocusedInteractTarget& Target = Tribute->GetFocusedInteractTarget();
			if (Target.bValid)
			{
				const FString ActionVerb = Target.bIsProjectileRecovery ? TEXT("RECOVER") : TEXT("PICK UP");
				const FString PromptStr =
				    (Target.Quantity > 1)
				        ? FString::Printf(TEXT("[E] %s %s x%d  (%.2f KG)"), *ActionVerb, *Target.DisplayName.ToUpper(),
				                          Target.Quantity, Target.TotalWeightKg)
				        : FString::Printf(TEXT("[E] %s %s  (%.2f KG)"), *ActionVerb, *Target.DisplayName.ToUpper(),
				                          Target.TotalWeightKg);

				const TSharedRef<FSlateFontMeasure> Measure =
				    FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
				const FVector2D TxtSz = Measure->Measure(PromptStr, FontSmall);
				const FVector2D PillSz(TxtSz.X + 24.0f, 28.0f);
				const FVector2D PillPos(Center.X - PillSz.X * 0.5f, Center.Y + 96.0f);

				DrawHudRect(OutDrawElements, LayerId + 2, AllottedGeometry, PillPos, PillSz, HudBgVoid, HudGold, 1.25f);
				DrawHudTextCentered(OutDrawElements, LayerId + 4, AllottedGeometry, PromptStr, FontSmall,
				                    PillPos + PillSz * 0.5f, HudTextBright);
			}
			else if (TrustSub && TrustSub->IsMatrixInitialized() && !Tribute->IsDead() && !Tribute->IsPodiumLocked())
			{
				// Diegetic Truce Proposal / Break cue when aiming at a nearby AI tribute within 12 m
				const FTruceInteractionInfo TruceInfo = TrustSub->FindFocusedTruceTarget(Tribute);
				if (TruceInfo.bValid && !TruceInfo.PromptLabel.IsEmpty())
				{
					const TSharedRef<FSlateFontMeasure> Measure =
					    FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
					const FVector2D TxtSz = Measure->Measure(TruceInfo.PromptLabel, FontSmall);
					const FVector2D PillSz(TxtSz.X + 24.0f, 28.0f);
					const FVector2D PillPos(Center.X - PillSz.X * 0.5f, Center.Y + 96.0f);
					const FLinearColor BorderCol =
					    TruceInfo.bIsAllied
					        ? HudAmber
					        : (TruceInfo.bCanPropose ? HudEmerald
					                                 : (TruceInfo.bHostileRefused ? HudCrimson : HudTextDim));
					DrawHudRect(OutDrawElements, LayerId + 2, AllottedGeometry, PillPos, PillSz, HudBgVoid, BorderCol,
					            1.25f);
					DrawHudTextCentered(OutDrawElements, LayerId + 4, AllottedGeometry, TruceInfo.PromptLabel,
					                    FontSmall, PillPos + PillSz * 0.5f,
					                    (TruceInfo.bCanPropose || TruceInfo.bIsAllied) ? HudTextBright : BorderCol);
				}
			}
		}

		// =========================================================================
		// 5. REAL-TIME NON-PAUSING CRAFT / CONSUME PROGRESS BAR
		// =========================================================================
		{
			const bool bCraftingNow = CraftComp && CraftComp->IsCrafting();
			const bool bConsumingNow = Tribute->IsConsuming();
			if (bCraftingNow || bConsumingNow)
			{
				const float Prog = bCraftingNow ? CraftComp->GetCraftProgress() : Tribute->GetConsumeProgress();
				const FString Title =
				    bCraftingNow ? FString::Printf(TEXT("CRAFTING %s  %.1fs"),
				                                   *CraftComp->GetActiveRecipeRow().DisplayName.ToUpper(),
				                                   CraftComp->GetCraftRemainingSeconds())
				                 : FString::Printf(TEXT("USING %s..."), *Tribute->GetActiveConsumeLabel().ToUpper());
				const FLinearColor BarCol = bCraftingNow ? HudGold : HudCyan;

				const FVector2D BoxSz(320.0f, 40.0f);
				const FVector2D BoxPos(Center.X - BoxSz.X * 0.5f, ViewSize.Y - 166.0f);
				DrawHudRect(OutDrawElements, LayerId + 2, AllottedGeometry, BoxPos, BoxSz, HudBgVoid, BarCol, 1.25f);
				DrawHudTextCentered(OutDrawElements, LayerId + 4, AllottedGeometry, Title, FontSmall,
				                    FVector2D(Center.X, BoxPos.Y + 13.0f), HudTextBright);
				DrawTickedBar(OutDrawElements, LayerId + 3, AllottedGeometry,
				              FVector2D(BoxPos.X + 12.0f, BoxPos.Y + 26.0f), FVector2D(BoxSz.X - 24.0f, 6.0f), Prog,
				              BarCol, 12);
			}
		}

		// =========================================================================
		// 6. CENTER AIMING RETICLE (Dynamic during State.BowDrawing / Ranged Equip)
		// =========================================================================
		if (!HUD->IsCraftRadialOpen() && !Tribute->IsDead())
		{
			const bool bRanged = Tribute->IsRangedWeaponEquipped();
			const bool bDrawing = Tribute->IsBowDrawing();
			const bool bBowADS = (Tribute->GetCameraMode() == ETributeCameraMode::BowADS);

			if (bRanged || bDrawing || bBowADS)
			{
				const float DrawAlpha = Tribute->GetBowDrawAlpha();
				const bool bFullDraw = bDrawing && (DrawAlpha >= 0.98f);
				const float Gap = bDrawing ? FMath::Lerp(22.0f, 5.0f, DrawAlpha) : (bBowADS ? 12.0f : 18.0f);
				const float TickLen = bDrawing ? 9.0f : 7.0f;
				const FLinearColor ReticleCol =
				    bFullDraw ? HudGold : (bDrawing ? HudTextBright : FLinearColor(0.86f, 0.89f, 0.93f, 0.80f));

				// 4 precision crosshair arms
				const TArray<FVector2D> TopArm = {Center + FVector2D(0.0f, -(Gap + TickLen)),
				                                  Center + FVector2D(0.0f, -Gap)};
				const TArray<FVector2D> BotArm = {Center + FVector2D(0.0f, Gap),
				                                  Center + FVector2D(0.0f, Gap + TickLen)};
				const TArray<FVector2D> LeftArm = {Center + FVector2D(-(Gap + TickLen), 0.0f),
				                                   Center + FVector2D(-Gap, 0.0f)};
				const TArray<FVector2D> RightArm = {Center + FVector2D(Gap, 0.0f),
				                                    Center + FVector2D(Gap + TickLen, 0.0f)};

				FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 4, AllottedGeometry.ToPaintGeometry(), TopArm,
				                             ESlateDrawEffect::None, ReticleCol, false, 1.5f);
				FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 4, AllottedGeometry.ToPaintGeometry(), BotArm,
				                             ESlateDrawEffect::None, ReticleCol, false, 1.5f);
				FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 4, AllottedGeometry.ToPaintGeometry(), LeftArm,
				                             ESlateDrawEffect::None, ReticleCol, false, 1.5f);
				FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 4, AllottedGeometry.ToPaintGeometry(), RightArm,
				                             ESlateDrawEffect::None, ReticleCol, false, 1.5f);

				// Center dot
				const FSlateBrush* Brush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
				FSlateDrawElement::MakeBox(
				    OutDrawElements, LayerId + 5,
				    AllottedGeometry.ToPaintGeometry(FVector2D(2.5f, 2.5f),
				                                     FSlateLayoutTransform(Center - FVector2D(1.25f, 1.25f))),
				    Brush, ESlateDrawEffect::None, bFullDraw ? HudGold : HudTextBright);

				// Subtle adjacent ammo readout
				const FName ReqAmmo =
				    ATributeCharacter::GetRequiredAmmoIdForArchetype(Tribute->GetEquippedWeaponArchetype());
				if (!ReqAmmo.IsNone())
				{
					const int32 AmmoCount = Tribute->GetAmmoCount(ReqAmmo);
					DrawHudText(OutDrawElements, LayerId + 4, AllottedGeometry,
					            FString::Printf(TEXT("%02d"), AmmoCount), FontMicro,
					            Center + FVector2D(Gap + TickLen + 8.0f, -6.0f),
					            (AmmoCount > 0) ? ReticleCol : HudCrimson);
				}
			}
			else
			{
				// Subtle minimalist 2px center pip for crisp world interaction & melee aiming
				const FSlateBrush* Brush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
				FSlateDrawElement::MakeBox(
				    OutDrawElements, LayerId + 4,
				    AllottedGeometry.ToPaintGeometry(FVector2D(2.0f, 2.0f),
				                                     FSlateLayoutTransform(Center - FVector2D(1.0f, 1.0f))),
				    Brush, ESlateDrawEffect::None, FLinearColor(0.90f, 0.92f, 0.95f, 0.45f));
			}
		}

		// =========================================================================
		// 7. SUBTLE TRANSIENT EVENT FEED + ELIMINATED BANNER
		// =========================================================================
		if (World && !Tribute->GetLastCombatEventSummary().IsEmpty())
		{
			const double AgeSec = World->GetTimeSeconds() - Tribute->GetLastCombatEventWorldTime();
			if (AgeSec >= 0.0 && AgeSec < 4.5)
			{
				const float Alpha =
				    static_cast<float>(FMath::Clamp(1.0 - FMath::Max(0.0, AgeSec - 3.2) / 1.3, 0.0, 1.0));
				const FString FeedStr = Tribute->GetLastCombatEventSummary().ToUpper();
				const TSharedRef<FSlateFontMeasure> FeedMeasure =
				    FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
				const FVector2D FeedTextSz = FeedMeasure->Measure(FeedStr, FontMicro);
				const FVector2D FeedPillSz(FeedTextSz.X + 20.0f, 20.0f);
				const FVector2D FeedPillPos(Center.X - FeedPillSz.X * 0.5f, ViewSize.Y - 144.0f);

				FLinearColor FeedBg = HudBgVoid;
				FeedBg.A *= Alpha;
				FLinearColor FeedBorder = HudBorderHairline;
				FeedBorder.A *= Alpha;
				FLinearColor FeedCol = HudTextBright;
				FeedCol.A = Alpha;

				DrawHudRect(OutDrawElements, LayerId + 2, AllottedGeometry, FeedPillPos, FeedPillSz, FeedBg, FeedBorder,
				            1.0f);
				DrawHudTextCentered(OutDrawElements, LayerId + 4, AllottedGeometry, FeedStr, FontMicro,
				                    FeedPillPos + FeedPillSz * 0.5f, FeedCol);
			}
		}

		if (Tribute->IsDead())
		{
			const FVector2D DeadSz(340.0f, 64.0f);
			const FVector2D DeadPos = Center - DeadSz * 0.5f;
			DrawHudRect(OutDrawElements, LayerId + 5, AllottedGeometry, DeadPos, DeadSz, HudBgVoid, HudCrimson, 1.5f);
			DrawHudTextCentered(OutDrawElements, LayerId + 6, AllottedGeometry, TEXT("TRIBUTE ELIMINATED"), FontLarge,
			                    Center - FVector2D(0.0f, 10.0f), HudCrimson);
			DrawHudTextCentered(OutDrawElements, LayerId + 6, AllottedGeometry,
			                    FString::Printf(TEXT("ALIVE REMAINING: %d"), GS ? GS->GetAliveTributeCount() : 0),
			                    FontSmall, Center + FVector2D(0.0f, 14.0f), HudTextDim);
		}

		return LayerId + 7;
	}

private:
	TWeakObjectPtr<UCornucopiaHUDWidget> OwnerWidget;
};

UCornucopiaHUDWidget::UCornucopiaHUDWidget(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UCornucopiaHUDWidget::BindToTribute(ATributeCharacter* InTribute)
{
	BoundTribute = InTribute;
	if (CraftRadialWidget)
	{
		CraftRadialWidget->SetOwningTribute(InTribute);
	}
}

void UCornucopiaHUDWidget::SetCraftRadialOpen(bool bInOpen)
{
	if (CraftRadialWidget)
	{
		CraftRadialWidget->SetRadialOpen(bInOpen);
	}
}

void UCornucopiaHUDWidget::ToggleCraftRadial()
{
	SetCraftRadialOpen(!IsCraftRadialOpen());
}

bool UCornucopiaHUDWidget::IsCraftRadialOpen() const
{
	return CraftRadialWidget && CraftRadialWidget->IsRadialOpen();
}

TSharedRef<SWidget> UCornucopiaHUDWidget::RebuildWidget()
{
	HUDCanvas = SNew(SCornucopiaHUDCanvas).OwnerWidget(this);

	if (!CraftRadialWidget && GetWorld())
	{
		CraftRadialWidget = CreateWidget<UFieldCraftRadialWidget>(this, UFieldCraftRadialWidget::StaticClass());
		if (CraftRadialWidget && BoundTribute.IsValid())
		{
			CraftRadialWidget->SetOwningTribute(BoundTribute.Get());
		}
	}

	TSharedRef<SOverlay> RootOverlay = SNew(SOverlay) + SOverlay::Slot()[HUDCanvas.ToSharedRef()];
	if (CraftRadialWidget)
	{
		RootOverlay->AddSlot()[CraftRadialWidget->TakeWidget()];
	}
	return RootOverlay;
}

void UCornucopiaHUDWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	HUDCanvas.Reset();
}

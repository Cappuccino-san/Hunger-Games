#include "UI/CornucopiaHUDWidget.h"
#include "AI/TributeTrustSubsystem.h"
#include "Arena/ArenaHazardZoneActor.h"
#include "Character/CraftingComponent.h"
#include "Character/InventoryComponent.h"
#include "Character/TributeCharacter.h"
#include "Character/TributePlayerController.h"
#include "Core/CornucopiaGameInstance.h"
#include "Core/CornucopiaGameMode.h"
#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"
#include "GAS/TributeTokenComponent.h"
#include "Gamemaker/GamemakerDirectorSubsystem.h"
#include "Gamemaker/HazardFirestormActor.h"
#include "Gamemaker/HazardToxicFogActor.h"
#include "Gamemaker/SponsorParachuteActor.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "UI/FieldCraftRadialWidget.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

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
		if (const UWorld* HudWorld = HUD->GetWorld())
		{
			if (const ACornucopiaGameState* HudGS = HudWorld->GetGameState<ACornucopiaGameState>())
			{
				if (HudGS->GetMatchPhase() == EMatchPhase::MainMenu)
				{
					return LayerId;
				}
			}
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

		// Support spectator view-targets (viewing another tribute or post-elimination camera)
		bool bIsSpectatingTarget = false;
		if (const APlayerController* PC = HUD->GetOwningPlayer())
		{
			if (const ATributeCharacter* ViewTribute = Cast<ATributeCharacter>(PC->GetViewTarget()))
			{
				if (ViewTribute != Tribute)
				{
					Tribute = ViewTribute;
					bIsSpectatingTarget = true;
				}
			}
			else if (Tribute->IsDead())
			{
				bIsSpectatingTarget = true;
			}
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
		// 0. FULL-SCREEN HAZARD & TOXIC FOG SCREEN-EDGE OVERLAYS
		// =========================================================================
		if (World && !Tribute->IsDead())
		{
			bool bInsideToxicFog = false;
			for (TActorIterator<AHazardToxicFogActor> FogIt(const_cast<UWorld*>(World)); FogIt; ++FogIt)
			{
				const AHazardToxicFogActor* Fog = *FogIt;
				if (IsValid(Fog) && !Fog->IsTelegraphing())
				{
					const float FogRadSq = Fog->GetCurrentRadiusCm() * Fog->GetCurrentRadiusCm();
					if (FVector::DistSquared2D(Tribute->GetActorLocation(), Fog->GetActorLocation()) <= FogRadSq)
					{
						bInsideToxicFog = true;
						break;
					}
				}
			}

			const bool bInHazardTag = ASC && ASC->HasMatchingGameplayTag(CornucopiaTags::State_InHazard);
			const float Pulse = 0.75f + 0.25f * FMath::Sin(static_cast<float>(World->GetTimeSeconds()) * 4.5f);
			const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));

			auto DrawEdgeBands = [&](const FLinearColor& EdgeColor, float BandThickness)
			{
				FSlateDrawElement::MakeBox(
				    OutDrawElements, LayerId,
				    AllottedGeometry.ToPaintGeometry(FVector2D(ViewSize.X, BandThickness), FSlateLayoutTransform()),
				    WhiteBrush, ESlateDrawEffect::None, EdgeColor);
				FSlateDrawElement::MakeBox(OutDrawElements, LayerId,
				                           AllottedGeometry.ToPaintGeometry(
				                               FVector2D(ViewSize.X, BandThickness),
				                               FSlateLayoutTransform(FVector2D(0.0f, ViewSize.Y - BandThickness))),
				                           WhiteBrush, ESlateDrawEffect::None, EdgeColor);
				FSlateDrawElement::MakeBox(
				    OutDrawElements, LayerId,
				    AllottedGeometry.ToPaintGeometry(FVector2D(BandThickness, ViewSize.Y - 2.0f * BandThickness),
				                                     FSlateLayoutTransform(FVector2D(0.0f, BandThickness))),
				    WhiteBrush, ESlateDrawEffect::None, EdgeColor);
				FSlateDrawElement::MakeBox(
				    OutDrawElements, LayerId,
				    AllottedGeometry.ToPaintGeometry(
				        FVector2D(BandThickness, ViewSize.Y - 2.0f * BandThickness),
				        FSlateLayoutTransform(FVector2D(ViewSize.X - BandThickness, BandThickness))),
				    WhiteBrush, ESlateDrawEffect::None, EdgeColor);
			};

			if (bInsideToxicFog)
			{
				// Subtle full-screen acid-green atmospheric tint + stronger green edge vignette
				FSlateDrawElement::MakeBox(
				    OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(ViewSize, FSlateLayoutTransform()),
				    WhiteBrush, ESlateDrawEffect::None, FLinearColor(0.24f, 0.86f, 0.14f, 0.14f * Pulse));
				DrawEdgeBands(FLinearColor(0.28f, 0.94f, 0.16f, 0.22f * Pulse), 28.0f);
			}
			else if (bInHazardTag)
			{
				// Subtle crimson screen-edge hazard warning overlay (outer + inner feathered bands)
				DrawEdgeBands(FLinearColor(0.92f, 0.10f, 0.16f, 0.20f * Pulse), 22.0f);
				DrawEdgeBands(FLinearColor(0.92f, 0.10f, 0.16f, 0.09f * Pulse), 48.0f);
			}

			// Pulsing crimson blood vignette (BleedRate > 0 / State.Bleeding), deeper <35% HP heartbeat vignette,
			// and brief ~0.35 s red hit-flash border on combat or bleed-triggering damage.
			const FCornucopiaBleedHUDFeedback BleedFX =
			    UCornucopiaHUDWidget::EvaluateBleedingHUDFeedback(Tribute, static_cast<float>(World->GetTimeSeconds()));

			if (BleedFX.BleedVignetteAlpha > KINDA_SMALL_NUMBER)
			{
				const float A = BleedFX.BleedVignetteAlpha;
				DrawEdgeBands(FLinearColor(0.56f, 0.015f, 0.025f, 0.44f * A), 18.0f);
				DrawEdgeBands(FLinearColor(0.48f, 0.012f, 0.020f, 0.28f * A), 44.0f);
				DrawEdgeBands(FLinearColor(0.38f, 0.010f, 0.018f, 0.15f * A), 78.0f);
				DrawEdgeBands(FLinearColor(0.30f, 0.008f, 0.015f, 0.07f * A), 122.0f);
			}

			if (BleedFX.LowHealthHeartbeatAlpha > KINDA_SMALL_NUMBER)
			{
				const float H = BleedFX.LowHealthHeartbeatAlpha;
				DrawEdgeBands(FLinearColor(0.42f, 0.006f, 0.012f, 0.46f * H), 26.0f);
				DrawEdgeBands(FLinearColor(0.34f, 0.005f, 0.010f, 0.26f * H), 64.0f);
				DrawEdgeBands(FLinearColor(0.24f, 0.004f, 0.008f, 0.12f * H), 116.0f);
			}

			if (BleedFX.DamageFlashAlpha > KINDA_SMALL_NUMBER)
			{
				const float F = BleedFX.DamageFlashAlpha;
				DrawEdgeBands(FLinearColor(0.95f, 0.05f, 0.06f, 0.56f * F), 16.0f);
				DrawEdgeBands(FLinearColor(0.86f, 0.03f, 0.04f, 0.26f * F), 42.0f);
				FSlateDrawElement::MakeBox(
				    OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(ViewSize, FSlateLayoutTransform()),
				    WhiteBrush, ESlateDrawEffect::None, FLinearColor(0.75f, 0.02f, 0.03f, 0.11f * F));
			}

			// Prominent high-contrast BLEEDING alert banner so the player can never bleed out unaware
			if (BleedFX.bIsBleeding && !BleedFX.BleedAlertBannerText.IsEmpty())
			{
				const FSlateFontInfo BleedBannerFont = FCoreStyle::GetDefaultFontStyle("Bold", 11);
				const TSharedRef<FSlateFontMeasure> BleedMeasure =
				    FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
				const FVector2D BannerTxtSz = BleedMeasure->Measure(BleedFX.BleedAlertBannerText, BleedBannerFont);
				const FVector2D BleedBoxSz(FMath::Max(420.0f, static_cast<float>(BannerTxtSz.X) + 32.0f), 30.0f);
				const FVector2D BleedBoxPos(Center.X - BleedBoxSz.X * 0.5f, ViewSize.Y - 216.0f);

				const float AlertPulse = 0.68f + 0.32f * FMath::Sin(static_cast<float>(World->GetTimeSeconds()) * 7.5f);
				const FLinearColor AlertBg(0.18f, 0.012f, 0.018f, 0.94f);
				FLinearColor AlertBorder = HudCrimson;
				AlertBorder.A = AlertPulse;

				DrawHudRect(OutDrawElements, LayerId + 4, AllottedGeometry, BleedBoxPos, BleedBoxSz, AlertBg,
				            AlertBorder, 2.2f);
				DrawHudTextCentered(OutDrawElements, LayerId + 5, AllottedGeometry, BleedFX.BleedAlertBannerText,
				                    BleedBannerFont, BleedBoxPos + BleedBoxSz * 0.5f, HudTextBright);
			}
		}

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

			// Safe-Zone Direction Marker on Compass when Tribute is Outside the Safe Ring
			if (HazardZone && !(GS && GS->IsPodiumCountdownActive()))
			{
				const float SignedOutM =
				    HazardZone->GetSignedDistanceOutsideSafeZoneMeters(Tribute->GetActorLocation());
				if (SignedOutM > 0.0f)
				{
					const FVector ToSafeCenter = HazardZone->GetCurrentSafeCenter() - Tribute->GetActorLocation();
					const float SafeYaw = FRotator::ClampAxis(ToSafeCenter.Rotation().Yaw);
					const float RawDeltaDeg = FMath::FindDeltaAngleDegrees(HeadingDeg, SafeYaw);
					const float ClampedDelta = FMath::Clamp(RawDeltaDeg, -(HalfFovDeg - 7.0f), HalfFovDeg - 7.0f);
					const float PipX = Center.X + ClampedDelta * PixelsPerDeg;
					const FVector2D PipC(PipX, CompassPos.Y + 8.0f);

					const bool bOffLeft = (RawDeltaDeg < -(HalfFovDeg - 7.0f));
					const bool bOffRight = (RawDeltaDeg > (HalfFovDeg - 7.0f));

					// High-contrast safe-zone chevron pip
					TArray<FVector2D> SafeChevron = {
					    PipC + FVector2D(-5.5f, 3.0f),
					    PipC + FVector2D(0.0f, -4.5f),
					    PipC + FVector2D(5.5f, 3.0f),
					};
					FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 5, AllottedGeometry.ToPaintGeometry(),
					                             SafeChevron, ESlateDrawEffect::None, HudCyan, true, 2.0f);

					const FString SafeDirLabel = bOffLeft
					                                 ? FString::Printf(TEXT("<< SAFE %.0fm"), SignedOutM)
					                                 : (bOffRight ? FString::Printf(TEXT("SAFE %.0fm >>"), SignedOutM)
					                                              : FString::Printf(TEXT("SAFE %.0fm"), SignedOutM));
					DrawHudTextCentered(OutDrawElements, LayerId + 5, AllottedGeometry, SafeDirLabel, FontMicro,
					                    FVector2D(PipX, CompassPos.Y + CompassH - 8.0f), HudCyan);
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

			// Prominent High-Contrast Safe-Zone / Storm Countdown Card beneath right wing
			if (HazardZone)
			{
				const float SignedOutM =
				    HazardZone->GetSignedDistanceOutsideSafeZoneMeters(Tribute->GetActorLocation());
				const bool bOutsideSafe = (!bCountdown && SignedOutM > 0.0f);
				const float CurRadiusM = HazardZone->GetCurrentSafeRadiusMeters();
				const float EndRadiusM = HazardZone->GetCurrentPhaseEndRadiusMeters();
				const bool bStormClosed = (!bCountdown && CurRadiusM <= 0.1f);
				const bool bStormShrinking = (!bCountdown && !bStormClosed && (CurRadiusM > EndRadiusM + 0.25f));
				const float CountdownDisplaySec = bCountdown ? (GS ? GS->GetCountdownRemainingSeconds() : 0.0f)
				                                             : HazardZone->GetPhaseTimeRemainingSeconds();

				const FString StormHeader =
				    bStormClosed
				        ? TEXT("STORM CLOSED: 00:00")
				        : (bStormShrinking
				               ? FString::Printf(TEXT("STORM SHRINKS: %s"), *FormatClockMMSS(CountdownDisplaySec))
				               : FString::Printf(TEXT("STORM HOLDS: %s"), *FormatClockMMSS(CountdownDisplaySec)));

				FString ZoneDistLine;
				if (bOutsideSafe)
				{
					const FVector ToSafeCenter = HazardZone->GetCurrentSafeCenter() - Tribute->GetActorLocation();
					const float SafeYaw = FRotator::ClampAxis(ToSafeCenter.Rotation().Yaw);
					const float DeltaDeg = FMath::FindDeltaAngleDegrees(HeadingDeg, SafeYaw);
					const TCHAR* DirArrow =
					    (DeltaDeg < -25.0f) ? TEXT("<-") : ((DeltaDeg > 25.0f) ? TEXT("->") : TEXT("^"));
					ZoneDistLine = FString::Printf(TEXT("OUTSIDE ZONE: %.0fm %s  (-%.1f/s)"), SignedOutM, DirArrow,
					                               HazardZone->GetCurrentEdgeDPS());
				}
				else
				{
					ZoneDistLine =
					    FString::Printf(TEXT("SAFE: %.0fm  //  RING R:%.0fm"), FMath::Abs(SignedOutM), CurRadiusM);
				}

				const TSharedRef<FSlateFontMeasure> ZoneMeasure =
				    FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
				const FVector2D HeaderSz = ZoneMeasure->Measure(StormHeader, FontMed);
				const FVector2D SubSz = ZoneMeasure->Measure(ZoneDistLine, FontSmall);
				const float CardW =
				    FMath::Max3(212.0f, static_cast<float>(HeaderSz.X) + 22.0f, static_cast<float>(SubSz.X) + 22.0f);
				const float CardH = 44.0f;
				const FVector2D CardPos(RightWingPos.X, RightWingPos.Y + CompassH + 8.0f);
				const FLinearColor CardBorder = bOutsideSafe ? HudCrimson : (bStormShrinking ? HudAmber : HudCyan);
				const FLinearColor HeaderCol = bOutsideSafe ? HudCrimson : (bStormShrinking ? HudAmber : HudTextBright);
				const FLinearColor SubCol = bOutsideSafe ? HudCrimson : HudCyan;

				DrawHudRect(OutDrawElements, LayerId + 1, AllottedGeometry, CardPos, FVector2D(CardW, CardH), HudBgVoid,
				            CardBorder, bOutsideSafe ? 2.0f : 1.35f);
				DrawHudText(OutDrawElements, LayerId + 3, AllottedGeometry, StormHeader, FontMed,
				            CardPos + FVector2D(10.0f, 5.0f), HeaderCol);
				DrawHudText(OutDrawElements, LayerId + 3, AllottedGeometry, ZoneDistLine, FontSmall,
				            CardPos + FVector2D(10.0f, 24.0f), SubCol);
			}

			// Subtle diegetic Tribute District & Spectator Identity Badge beneath left Alive wing
			float LeftSubStackY = LeftWingPos.Y + CompassH + 6.0f;
			{
				const FString DistrictReadout = UCornucopiaHUDWidget::FormatTributeDistrictReadout(
				    FMath::Max(0, Tribute->GetTributeId()), Tribute->GetDistrictNumber(), bIsSpectatingTarget);
				const TSharedRef<FSlateFontMeasure> DistMeasure =
				    FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
				const FVector2D DistTxtSz = DistMeasure->Measure(DistrictReadout, FontMicro);
				const FVector2D DistPillSz(FMath::Max(WingW, DistTxtSz.X + 16.0f), 20.0f);
				const FVector2D DistPillPos(LeftWingPos.X, LeftSubStackY);
				const FLinearColor DistAccent = bIsSpectatingTarget ? HudCyan : HudGold;
				DrawHudRect(OutDrawElements, LayerId + 1, AllottedGeometry, DistPillPos, DistPillSz, HudBgVoid,
				            DistAccent, 1.15f);
				DrawHudText(OutDrawElements, LayerId + 3, AllottedGeometry, DistrictReadout, FontMicro,
				            DistPillPos + FVector2D(8.0f, 4.0f), DistAccent);
				LeftSubStackY += 24.0f;
			}

			// Compact Live Killfeed beneath District pill (recent eliminations with Victim/Attacker District 01..12)
			if (GS && World)
			{
				const TArray<FKillfeedEntry>& Killfeed = GS->GetKillfeedEntries();
				const double NowSec = World->GetTimeSeconds();
				const TSharedRef<FSlateFontMeasure> KfMeasure =
				    FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
				float KfY = LeftSubStackY + 26.0f;
				int32 ShownCount = 0;
				for (int32 idx = Killfeed.Num() - 1; idx >= 0 && ShownCount < 4; --idx)
				{
					const FKillfeedEntry& Entry = Killfeed[idx];
					const double Age = NowSec - Entry.WorldTimeAddedSeconds;
					if (Age < 0.0 || Age > 9.0)
					{
						continue;
					}
					const float Fade =
					    static_cast<float>(FMath::Clamp(1.0 - FMath::Max(0.0, Age - 6.5) / 2.5, 0.0, 1.0));
					const FString Line = UCornucopiaHUDWidget::FormatKillfeedEntryText(Entry);
					const FVector2D LineSz = KfMeasure->Measure(Line, FontMicro);
					const FVector2D KfSz(FMath::Max(160.0f, LineSz.X + 14.0f), 18.0f);
					const FVector2D KfPos(26.0f, KfY);

					FLinearColor Bg = HudBgVoid;
					Bg.A *= Fade;
					FLinearColor Border = (Entry.AttackerId == Tribute->GetTributeId()) ? HudGold : HudCrimson;
					Border.A *= Fade;
					FLinearColor Txt = HudTextBright;
					Txt.A = Fade;

					DrawHudRect(OutDrawElements, LayerId + 1, AllottedGeometry, KfPos, KfSz, Bg, Border, 1.0f);
					DrawHudText(OutDrawElements, LayerId + 3, AllottedGeometry, Line, FontMicro,
					            KfPos + FVector2D(7.0f, 3.0f), Txt);
					KfY += 21.0f;
					++ShownCount;
				}
			}

			// Podium Lock countdown banner OR Betrayal / Gamemaker Alert strip beneath compass
			if (bCountdown)
			{
				const float CountdownRemSec = GS->GetCountdownRemainingSeconds();
				const FSlateFontInfo BannerFont = FCoreStyle::GetDefaultFontStyle("Bold", 10);
				const FString BannerText = FString::Printf(
				    TEXT("PODIUM LANDMINE ARMED  //  STAY ON PEDESTAL — RELEASE IN %.1fs"), CountdownRemSec);
				const TSharedRef<FSlateFontMeasure> BannerMeasure =
				    FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
				const FVector2D BannerTxtSz = BannerMeasure->Measure(BannerText, BannerFont);
				const FVector2D BannerSize(FMath::Max(496.0f, static_cast<float>(BannerTxtSz.X) + 32.0f), 28.0f);
				const FVector2D BannerPos(Center.X - BannerSize.X * 0.5f, CompassPos.Y + CompassH + 26.0f);
				DrawHudRect(OutDrawElements, LayerId + 5, AllottedGeometry, BannerPos, BannerSize,
				            FLinearColor(0.012f, 0.014f, 0.020f, 0.95f), HudGold, 1.5f);
				DrawHudTextCentered(OutDrawElements, LayerId + 7, AllottedGeometry, BannerText, BannerFont,
				                    BannerPos + BannerSize * 0.5f, HudGold);

				const bool bIsPausedNow = HUD->IsPauseMenuOpen() || (World && UGameplayStatics::IsGamePaused(World));
				if (UCornucopiaHUDWidget::ShouldShowPodiumSkipHint(GS, Tribute, bIsPausedNow))
				{
					const FSlateFontInfo SkipFont = FCoreStyle::GetDefaultFontStyle("Bold", 11);
					const FString SkipLabel = TEXT("[Y] SKIP COUNTDOWN TO 10s");
					const FVector2D SkipTxtSz = BannerMeasure->Measure(SkipLabel, SkipFont);
					const FVector2D HintSize(FMath::Max(286.0f, static_cast<float>(SkipTxtSz.X) + 40.0f), 30.0f);
					const FVector2D HintPos(Center.X - HintSize.X * 0.5f, BannerPos.Y + BannerSize.Y + 8.0f);
					const float SkipPulse =
					    World ? (0.78f + 0.22f * FMath::Sin(static_cast<float>(World->GetTimeSeconds()) * 4.5f)) : 1.0f;
					FLinearColor SkipBorder = HudGold;
					SkipBorder.A = SkipPulse;

					DrawHudRect(OutDrawElements, LayerId + 6, AllottedGeometry, HintPos, HintSize,
					            FLinearColor(0.010f, 0.012f, 0.018f, 0.96f), SkipBorder, 2.0f);
					// Crisp left gold accent bar for instant visual anchor
					const FSlateBrush* SkipBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
					FSlateDrawElement::MakeBox(
					    OutDrawElements, LayerId + 7,
					    AllottedGeometry.ToPaintGeometry(FVector2D(4.0f, HintSize.Y - 4.0f),
					                                     FSlateLayoutTransform(HintPos + FVector2D(2.0f, 2.0f))),
					    SkipBrush, ESlateDrawEffect::None, HudGold);
					DrawHudTextCentered(OutDrawElements, LayerId + 8, AllottedGeometry, SkipLabel, SkipFont,
					                    HintPos + HintSize * 0.5f + FVector2D(2.0f, 0.0f), HudTextBright);
				}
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
						const FVector2D PackPillPos(LeftWingPos.X, LeftSubStackY);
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

				// Universal On-Screen Event & Storm Countdown Pop-Up (Storm Ring, Dogs, Supply Drop, Fog, Firestorm,
				// Acid Squall)
				bool bHasCountdownPopup = false;
				FString PopupHeader;
				FString PopupBody;
				float PopupSeconds = 0.0f;
				float PopupMaxSeconds = 10.0f;
				FLinearColor PopupColor = HudAmber;
				bool bPopupUrgent = false;

				if (World)
				{
					// Priority 1: Active Hazard Telegraph (Toxic Fog / Firestorm / Acid Squall - 8s zero-damage
					// warning)
					float BestTelegraphRem = TNumericLimits<float>::Max();
					for (TActorIterator<AHazardToxicFogActor> FogIt(const_cast<UWorld*>(World)); FogIt; ++FogIt)
					{
						const AHazardToxicFogActor* Fog = *FogIt;
						if (IsValid(Fog) && Fog->IsTelegraphing())
						{
							const float Rem = Fog->GetTelegraphRemainingSeconds();
							if (Rem < BestTelegraphRem)
							{
								BestTelegraphRem = Rem;
								bHasCountdownPopup = true;
								PopupSeconds = Rem;
								PopupMaxSeconds = AHazardToxicFogActor::TelegraphDurationSeconds;
								const float DistM = static_cast<float>(FVector::Dist2D(Tribute->GetActorLocation(),
								                                                       Fog->GetActorLocation())) /
								                    100.0f;
								bPopupUrgent = (DistM <= Fog->GetMaxRadiusMeters() + 12.0f);
								PopupColor = bPopupUrgent ? HudCrimson : HudToxic;
								PopupHeader = bPopupUrgent ? TEXT("GAMEMAKER HAZARD // EVACUATE IMMEDIATELY")
								                           : TEXT("GAMEMAKER EVENT INBOUND");
								PopupBody = bPopupUrgent ? TEXT("TOXIC FOG DROPPING ON YOUR POSITION")
								                         : FString::Printf(TEXT("TOXIC FOG FORMING %.0fm AWAY"), DistM);
							}
						}
					}
					for (TActorIterator<AHazardFirestormActor> FireIt(const_cast<UWorld*>(World)); FireIt; ++FireIt)
					{
						const AHazardFirestormActor* Haz = *FireIt;
						if (IsValid(Haz) && Haz->IsTelegraphing())
						{
							const float Rem = Haz->GetTelegraphRemainingSeconds();
							if (Rem < BestTelegraphRem)
							{
								BestTelegraphRem = Rem;
								bHasCountdownPopup = true;
								PopupSeconds = Rem;
								PopupMaxSeconds = AHazardFirestormActor::TelegraphDurationSeconds;
								const float DistM = static_cast<float>(FVector::Dist2D(Tribute->GetActorLocation(),
								                                                       Haz->GetActorLocation())) /
								                    100.0f;
								bPopupUrgent = (DistM <= Haz->GetMaxRadiusMeters() + 12.0f);
								const TCHAR* NameStr = Haz->IsAcidSquall() ? TEXT("ACID SQUALL") : TEXT("FIRESTORM");
								PopupColor = bPopupUrgent ? HudCrimson : (Haz->IsAcidSquall() ? HudToxic : HudAmber);
								PopupHeader = bPopupUrgent ? TEXT("GAMEMAKER HAZARD // EVACUATE IMMEDIATELY")
								                           : TEXT("GAMEMAKER EVENT INBOUND");
								PopupBody = bPopupUrgent
								                ? FString::Printf(TEXT("%s DROPPING ON YOUR POSITION"), NameStr)
								                : FString::Printf(TEXT("%s IGNITING %.0fm AWAY"), NameStr, DistM);
							}
						}
					}

					// Priority 2: Scheduled Gamemaker Event Countdown (Muttation Dogs, Supply Drop, etc. - 8s
					// countdown)
					if (!bHasCountdownPopup && GMDirector)
					{
						FString PendingLabel;
						float PendingRem = 0.0f;
						FVector PendingLoc = FVector::ZeroVector;
						FName PendingType = NAME_None;
						if (GMDirector->GetPendingEventCountdown(PendingLabel, PendingRem, PendingLoc, PendingType))
						{
							bHasCountdownPopup = true;
							PopupSeconds = PendingRem;
							PopupMaxSeconds = UGamemakerDirectorSubsystem::EventCountdownLeadSeconds;
							const float DistM =
							    static_cast<float>(FVector::Dist2D(Tribute->GetActorLocation(), PendingLoc)) / 100.0f;
							const bool bIsDogs = (PendingType == FName(TEXT("MuttationPack")));
							const bool bIsDrop = (PendingType == FName(TEXT("SponsorDrop")));
							bPopupUrgent = bIsDogs && (DistM <= 120.0f);
							PopupColor = bIsDrop ? HudGold : (bIsDogs ? HudCrimson : HudAmber);
							PopupHeader = bIsDrop ? TEXT("CAPITOL SPONSOR // SUPPLY DROP")
							                      : TEXT("GAMEMAKER ALERT // RANDOM EVENT");
							PopupBody = FString::Printf(TEXT("%s (%.0fm AWAY)"), *PendingLabel, DistM);
						}
					}

					// Priority 3: Main Arena Storm Ring closing / phase shift within 10 seconds
					if (!bHasCountdownPopup)
					{
						if (const AArenaHazardZoneActor* PopupZone = AArenaHazardZoneActor::FindActiveHazardZone(World))
						{
							const int32 CurPhase = PopupZone->GetCurrentPhaseIndex();
							const float PhaseRem = PopupZone->GetPhaseTimeRemainingSeconds();
							const int32 TotalPhases = PopupZone->GetLoadedPhases().Num();
							if (CurPhase >= 1 && CurPhase + 1 < TotalPhases && PhaseRem > 0.05f && PhaseRem <= 10.0f)
							{
								bHasCountdownPopup = true;
								PopupSeconds = PhaseRem;
								PopupMaxSeconds = 10.0f;
								const bool bHoldingNow =
								    FMath::Abs(PopupZone->GetCurrentSafeRadiusMeters() -
								               PopupZone->GetCurrentPhaseEndRadiusMeters()) <= 1.5f;
								const float OutsideM =
								    PopupZone->GetSignedDistanceOutsideSafeZoneMeters(Tribute->GetActorLocation());
								bPopupUrgent = (OutsideM > -25.0f);
								PopupColor = bPopupUrgent ? HudCrimson : HudAmber;
								PopupHeader = TEXT("ARENA STORM WARNING");
								PopupBody = bHoldingNow
								                ? TEXT("STORM RING CLOSING SOON - MOVE TOWARD SAFE ZONE")
								                : FString::Printf(TEXT("STORM PHASE %d BEGINS SOON"), CurPhase + 1);
							}
						}
					}

					// Priority 4: Active Sponsor Supply Drop descending on parachute
					if (!bHasCountdownPopup)
					{
						for (TActorIterator<ASponsorParachuteActor> DropIt(const_cast<UWorld*>(World)); DropIt;
						     ++DropIt)
						{
							const ASponsorParachuteActor* Drop = *DropIt;
							if (IsValid(Drop) && !Drop->HasLanded())
							{
								const float LandSec = Drop->GetEstimatedSecondsToLanding();
								if (LandSec > 0.1f)
								{
									bHasCountdownPopup = true;
									PopupSeconds = LandSec;
									PopupMaxSeconds = 18.0f;
									PopupColor = HudGold;
									bPopupUrgent = false;
									const float DistM =
									    static_cast<float>(FVector::Dist2D(Tribute->GetActorLocation(),
									                                       Drop->GetTargetGroundLocation())) /
									    100.0f;
									PopupHeader = TEXT("CAPITOL SPONSOR // PARACHUTE DESCENDING");
									PopupBody = FString::Printf(TEXT("SUPPLY DROP LANDING %.0fm AWAY"), DistM);
									break;
								}
							}
						}
					}
				}

				if (bHasCountdownPopup)
				{
					const float Flash = 0.72f + 0.28f * FMath::Sin(static_cast<float>(World->GetTimeSeconds()) * 10.0f);
					const FVector2D PopSize(560.0f, 54.0f);
					const FVector2D PopPos(Center.X - PopSize.X * 0.5f, CompassPos.Y + CompassH + 22.0f);
					const FLinearColor PopBg = bPopupUrgent ? FLinearColor(0.15f, 0.01f, 0.01f, 0.94f)
					                                        : FLinearColor(0.02f, 0.025f, 0.035f, 0.94f);
					FLinearColor BorderCol = PopupColor;
					BorderCol.A = Flash;

					DrawHudRect(OutDrawElements, LayerId + 3, AllottedGeometry, PopPos, PopSize, PopBg, BorderCol,
					            2.2f);

					// Countdown progress bar along bottom of pop-up card
					const float FillFrac = FMath::Clamp(PopupSeconds / FMath::Max(0.1f, PopupMaxSeconds), 0.0f, 1.0f);
					const FSlateBrush* BarBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
					FSlateDrawElement::MakeBox(
					    OutDrawElements, LayerId + 4,
					    AllottedGeometry.ToPaintGeometry(
					        FVector2D((PopSize.X - 4.0f) * FillFrac, 4.0f),
					        FSlateLayoutTransform(FVector2D(PopPos.X + 2.0f, PopPos.Y + PopSize.Y - 6.0f))),
					    BarBrush, ESlateDrawEffect::None, PopupColor);

					const FSlateFontInfo HeaderFont = FCoreStyle::GetDefaultFontStyle("Bold", 9);
					const FSlateFontInfo BodyFont = FCoreStyle::GetDefaultFontStyle("Bold", 12);
					const FSlateFontInfo TimerFont = FCoreStyle::GetDefaultFontStyle("Bold", 18);

					DrawHudText(OutDrawElements, LayerId + 5, AllottedGeometry, PopupHeader, HeaderFont,
					            FVector2D(PopPos.X + 14.0f, PopPos.Y + 6.0f), PopupColor);
					DrawHudText(OutDrawElements, LayerId + 5, AllottedGeometry, PopupBody, BodyFont,
					            FVector2D(PopPos.X + 14.0f, PopPos.Y + 23.0f), HudTextBright);

					// Right-aligned large ticking timer badge
					const FVector2D BadgeSize(88.0f, 36.0f);
					const FVector2D BadgePos(PopPos.X + PopSize.X - BadgeSize.X - 10.0f, PopPos.Y + 7.0f);
					DrawHudRect(OutDrawElements, LayerId + 4, AllottedGeometry, BadgePos, BadgeSize, HudBgVoid,
					            PopupColor, 1.5f);
					DrawHudTextCentered(OutDrawElements, LayerId + 5, AllottedGeometry,
					                    FString::Printf(TEXT("%.1fs"), PopupSeconds), TimerFont,
					                    BadgePos + BadgeSize * 0.5f, bPopupUrgent ? HudTextBright : PopupColor);
				}
				else if (bHasBetrayal)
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
				const FString TokenNameStr = TokenComp->GetEquippedTokenRow().DisplayName.ToUpper();
				const FString TokenEffectStr =
				    FormatTokenEffectShort(TokenComp->GetEquippedTokenRow(), TokenComp->GetAppliedModifierScalar());
				const TSharedRef<FSlateFontMeasure> TokMeasure =
				    FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
				const FVector2D NameSz = TokMeasure->Measure(TokenNameStr, FontMicro);
				const FVector2D EffectSz = TokMeasure->Measure(TokenEffectStr, FontMicro);
				const float MinBreathW = 24.0f + NameSz.X + 26.0f + EffectSz.X + 12.0f;
				const FVector2D TokenSize(FMath::Max(PanelW, MinBreathW), 26.0f);
				const FVector2D TokenPos(PanelPos.X, PanelPos.Y - TokenSize.Y - 6.0f);

				DrawHudRect(OutDrawElements, LayerId, AllottedGeometry, TokenPos, TokenSize, HudBgVoid, HudGold, 1.0f);

				const FVector2D PipC = TokenPos + FVector2D(12.0f, TokenSize.Y * 0.5f);
				TArray<FVector2D> Diamond = {
				    PipC + FVector2D(0.0f, -5.0f), PipC + FVector2D(5.0f, 0.0f),  PipC + FVector2D(0.0f, 5.0f),
				    PipC + FVector2D(-5.0f, 0.0f), PipC + FVector2D(0.0f, -5.0f),
				};
				FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 2, AllottedGeometry.ToPaintGeometry(), Diamond,
				                             ESlateDrawEffect::None, HudGold, true, 1.5f);

				const float TextY = (TokenSize.Y - NameSz.Y) * 0.5f;
				DrawHudText(OutDrawElements, LayerId + 2, AllottedGeometry, TokenNameStr, FontMicro,
				            TokenPos + FVector2D(24.0f, TextY), HudGold);
				DrawHudTextRight(OutDrawElements, LayerId + 2, AllottedGeometry, TokenEffectStr, FontMicro,
				                 TokenPos + FVector2D(TokenSize.X - 10.0f, TextY), HudTextBright);
			}

			// Active Warning Indicators stacked above the Token Badge (Bleed / Toxicity / Poise / Exhausted)
			float PillY = (TokenComp && TokenComp->HasEquippedToken()) ? (PanelPos.Y - 60.0f) : (PanelPos.Y - 28.0f);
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
			if (Tribute->IsSnared())
			{
				DrawWarningPill(TEXT("SNARED"), HudCrimson);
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

			// Compact equipped weapon + District badge footer inside vitals card
			const FString WpnFoot =
			    Tribute->GetEquippedWeaponId().IsNone()
			        ? TEXT("STANCE: UNARMED")
			        : FString::Printf(TEXT("ARMED: %s"), *Tribute->GetEquippedWeaponRow().DisplayName.ToUpper());
			DrawHudText(OutDrawElements, LayerId + 2, AllottedGeometry, WpnFoot.Left(22), FontMicro,
			            FVector2D(PanelPos.X + 10.0f, PanelPos.Y + 124.0f), HudTextDim);
			DrawHudTextRight(OutDrawElements, LayerId + 2, AllottedGeometry,
			                 CornucopiaRoster::FormatDistrictLabel(Tribute->GetDistrictNumber()), FontMicro,
			                 FVector2D(PanelPos.X + PanelW - 10.0f, PanelPos.Y + 124.0f), HudGold);
		}

		// =========================================================================
		// 3. BOTTOM-CENTER 1-5 QUICK-SLOT TOOLBAR + ENCUMBRANCE READOUT
		// =========================================================================
		if (InvComp)
		{
			const int32 ActiveSlotCount = InvComp->GetActiveQuickSlotCapacity();
			const bool bHasBackpack = InvComp->HasTacticalPack();
			const float SlotW = (ActiveSlotCount > UInventoryComponent::NumQuickSlots) ? 82.0f : 94.0f;
			const float SlotH = 54.0f;
			const float SlotGap = 6.0f;
			const float TotalToolbarW = ActiveSlotCount * SlotW + (ActiveSlotCount - 1) * SlotGap;
			const float ToolbarX = Center.X - TotalToolbarW * 0.5f;
			const float ToolbarY = ViewSize.Y - SlotH - 60.0f;

			const FName EquippedWpnId = Tribute->GetEquippedWeaponId();

			for (int32 s = 0; s < ActiveSlotCount; ++s)
			{
				const FVector2D SlotPos(ToolbarX + static_cast<float>(s) * (SlotW + SlotGap), ToolbarY);
				FInventoryItemSlot SlotData;
				const bool bHasItem = InvComp->GetQuickSlotData(s, SlotData);
				const bool bIsEquipped = bHasItem && !EquippedWpnId.IsNone() && (SlotData.ItemId == EquippedWpnId);

				const bool bIsPackSlot = (s >= UInventoryComponent::NumQuickSlots);
				const FLinearColor SlotBorderCol =
				    bIsEquipped ? HudGold
				                : (bIsPackSlot ? FLinearColor(0.24f, 0.58f, 0.72f, 0.92f) : HudBorderHairline);
				DrawHudRect(OutDrawElements, LayerId, AllottedGeometry, SlotPos, FVector2D(SlotW, SlotH),
				            bIsEquipped ? FLinearColor(0.060f, 0.055f, 0.038f, 0.94f) : HudBgPanel, SlotBorderCol,
				            bIsEquipped ? 1.75f : 1.0f);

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
					else if (SlotData.ItemRow.Category == FName(TEXT("Trap")))
					{
						CatColor = HudAmber;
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
						const FName ReqAmmo = ATributeCharacter::GetRequiredAmmoIdForRow(SlotData.ItemRow);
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

			const TCHAR* EncStatus =
			    InvComp->IsOverloaded()
			        ? TEXT("OVERLOADED -35% / NO SPRINT")
			        : (InvComp->IsEncumbered()
			               ? (bHasBackpack ? TEXT("PACK +4  |  HEAVY -15% SPD") : TEXT("HEAVY -15% SPD"))
			               : (bHasBackpack ? TEXT("PACK +4 SLOTS [1-9]") : TEXT("SLOTS [1-5]")));
			DrawHudTextRight(OutDrawElements, LayerId + 2, AllottedGeometry, EncStatus, FontMicro,
			                 FVector2D(ToolbarX + TotalToolbarW - 6.0f, EncY + 1.0f), EncCol);

			// Context-aware bottom keybind bar (adapts to held weapon + live Options keybinds)
			const ATributePlayerController* KbPC = Cast<ATributePlayerController>(HUD->GetOwningPlayer());
			auto BindTag = [KbPC](const TCHAR* ActionIdStr, const TCHAR* Fallback) -> FString
			{
				if (KbPC)
				{
					const FKey K = KbPC->GetBoundKeyForAction(FName(ActionIdStr));
					if (K.IsValid())
					{
						if (K == EKeys::LeftMouseButton)
							return TEXT("LMB");
						if (K == EKeys::RightMouseButton)
							return TEXT("RMB");
						if (K == EKeys::MiddleMouseButton)
							return TEXT("MMB");
						if (K == EKeys::SpaceBar)
							return TEXT("SPACE");
						if (K == EKeys::LeftShift || K == EKeys::RightShift)
							return TEXT("SHIFT");
						if (K == EKeys::LeftControl || K == EKeys::RightControl)
							return TEXT("CTRL");
						return K.GetDisplayName().ToString().ToUpper();
					}
				}
				return Fallback;
			};

			const FString KParry = BindTag(TEXT("Parry"), TEXT("Q"));
			const FString KHeavy = BindTag(TEXT("HeavyAttack"), TEXT("R"));
			const FString KThrow = BindTag(TEXT("ThrowWeapon"), TEXT("G"));
			const FString KDodge = BindTag(TEXT("Dodge"), TEXT("X"));
			const FString KInteract = BindTag(TEXT("EquipInteract"), TEXT("E"));
			const FString KCraft = BindTag(TEXT("FieldCraft"), TEXT("F"));
			const FString KDrop = BindTag(TEXT("DropItem"), TEXT("Z"));
			const FString KTruce = BindTag(TEXT("TruceToggle"), TEXT("T"));
			const FString KMap = BindTag(TEXT("ToggleMinimap"), TEXT("M"));
			const FString SlotRange = bHasBackpack ? TEXT("1-9") : TEXT("1-5");

			const ECornucopiaWeaponArchetype HeldArch = Tribute->GetEquippedWeaponArchetype();
			const bool bHoldingRanged = (HeldArch == ECornucopiaWeaponArchetype::RecurveBow ||
			                             HeldArch == ECornucopiaWeaponArchetype::ImprovisedSling);
			const bool bHoldingMelee = (HeldArch != ECornucopiaWeaponArchetype::Unarmed && !bHoldingRanged);
			bool bCanThrowHeld = bHoldingMelee;
			if (bHoldingMelee)
			{
				FInventoryItemSlot ActiveSlotData;
				if (InvComp->GetQuickSlotData(InvComp->GetActiveQuickSlotIndex(), ActiveSlotData))
				{
					bCanThrowHeld = ActiveSlotData.ItemRow.bThrowable;
				}
			}

			FString KeybindLine;
			if (bHoldingRanged)
			{
				KeybindLine = FString::Printf(TEXT("[LMB] DRAW/FIRE  [RMB] AIM  [%s] DODGE  |  [%s] SLOTS  [0] UNARMED "
				                                   " [%s] PICKUP  [%s] CRAFT  [%s] DROP  [%s] MAP"),
				                              *KDodge, *SlotRange, *KInteract, *KCraft, *KDrop, *KMap);
			}
			else if (bHoldingMelee)
			{
				if (bCanThrowHeld)
				{
					KeybindLine = FString::Printf(
					    TEXT("[LMB] ATTACK  [%s] HEAVY  [%s] BLOCK/PARRY  [%s] THROW  [%s] DODGE  |  [%s] SLOTS  [0] "
					         "UNARMED  [%s] PICKUP  [%s] CRAFT  [%s] DROP  [%s] MAP"),
					    *KHeavy, *KParry, *KThrow, *KDodge, *SlotRange, *KInteract, *KCraft, *KDrop, *KMap);
				}
				else
				{
					KeybindLine =
					    FString::Printf(TEXT("[LMB] ATTACK  [%s] HEAVY  [%s] BLOCK/PARRY  [%s] DODGE  |  [%s] SLOTS  "
					                         "[0] UNARMED  [%s] PICKUP  [%s] CRAFT  [%s] DROP  [%s] MAP"),
					                    *KHeavy, *KParry, *KDodge, *SlotRange, *KInteract, *KCraft, *KDrop, *KMap);
				}
			}
			else
			{
				KeybindLine = FString::Printf(TEXT("[LMB] STRIKE  [%s] BLOCK/PARRY  [%s] DODGE  |  [%s] SLOTS  [%s] "
				                                   "PICKUP  [%s] CRAFT  [%s] TRUCE  [%s] MAP"),
				                              *KParry, *KDodge, *SlotRange, *KInteract, *KCraft, *KTruce, *KMap);
			}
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
		// 6. CENTER AIMING RETICLE & SHIPPING-SAFE BALLISTIC ARC (RecurveBow / Sling)
		// =========================================================================
		if (!HUD->IsCraftRadialOpen() && !Tribute->IsDead())
		{
			const bool bRanged = Tribute->IsRangedWeaponEquipped();
			const bool bDrawing = Tribute->IsBowDrawing();
			const bool bAimingNow = Tribute->IsAiming() || (Tribute->GetCameraMode() == ETributeCameraMode::BowADS);

			if (bRanged || bDrawing || bAimingNow)
			{
				const FSlateBrush* Brush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
				const ECornucopiaWeaponArchetype WpnArch = Tribute->GetEquippedWeaponArchetype();
				const bool bIsSling = (WpnArch == ECornucopiaWeaponArchetype::ImprovisedSling);
				const float DrawAlpha = Tribute->GetBowDrawAlpha();
				const float VisualCharge =
				    bDrawing ? FMath::Clamp(FMath::Max(DrawAlpha, Tribute->GetBowDrawVisualProgress()), 0.0f, 1.0f)
				             : 0.0f;
				const bool bFullDraw = bDrawing && (DrawAlpha >= 0.98f);
				const bool bEnhancedADS = bDrawing || bAimingNow;

				const FLinearColor ShadowCol(0.0f, 0.0f, 0.0f, 0.84f);
				const FLinearColor ReticleCol =
				    bFullDraw ? HudGold
				              : (bDrawing ? FLinearColor(0.68f, 0.92f, 1.0f, 0.98f)
				                          : (bEnhancedADS ? HudTextBright : FLinearColor(0.90f, 0.93f, 0.96f, 0.88f)));

				// 6a. Shipping-safe projected Slate ballistic arc & impact marker during RMB ADS / draw
				FCornucopiaBallisticPreview BallisticPreview;
				if (bRanged && Tribute->ComputeLiveBallisticPreview(BallisticPreview) &&
				    BallisticPreview.TrajectoryPoints.Num() >= 2)
				{
					const APlayerController* PC = HUD->GetOwningPlayer();
					if (PC)
					{
						int32 ViewportW = 0;
						int32 ViewportH = 0;
						PC->GetViewportSize(ViewportW, ViewportH);
						const FVector2D ScreenToLocal = (ViewportW > 0 && ViewportH > 0)
						                                    ? FVector2D(ViewSize.X / static_cast<float>(ViewportW),
						                                                ViewSize.Y / static_cast<float>(ViewportH))
						                                    : FVector2D(1.0f, 1.0f);

						auto ProjectToLocal = [&](const FVector& WorldPt, FVector2D& OutLocal) -> bool
						{
							FVector2D RawScreen = FVector2D::ZeroVector;
							if (!PC->ProjectWorldLocationToScreen(WorldPt, RawScreen, true))
							{
								return false;
							}
							OutLocal = FVector2D(RawScreen.X * ScreenToLocal.X, RawScreen.Y * ScreenToLocal.Y);
							return OutLocal.X >= -60.0f && OutLocal.X <= ViewSize.X + 60.0f && OutLocal.Y >= -60.0f &&
							       OutLocal.Y <= ViewSize.Y + 60.0f;
						};

						const FLinearColor BaseArcCol = bFullDraw
						                                    ? HudGold
						                                    : (bDrawing ? FLinearColor(0.56f, 0.90f, 1.0f, 1.0f)
						                                                : FLinearColor(0.96f, 0.90f, 0.72f, 0.82f));

						const int32 NumPts = BallisticPreview.TrajectoryPoints.Num();
						for (int32 i = 1; i + 1 < NumPts; ++i)
						{
							FVector2D P0;
							FVector2D P1;
							if (!ProjectToLocal(BallisticPreview.TrajectoryPoints[i], P0) ||
							    !ProjectToLocal(BallisticPreview.TrajectoryPoints[i + 1], P1))
							{
								continue;
							}

							const float SegFrac = static_cast<float>(i) / static_cast<float>(FMath::Max(1, NumPts - 1));
							const float SegAlpha = FMath::Lerp(0.88f, 0.48f, SegFrac) * (bDrawing ? 1.0f : 0.78f);

							// Subtle dashed/segmented arc for clean visibility without cluttering target sightline
							const FVector2D DashEnd = FMath::Lerp(P0, P1, 0.62f);
							const TArray<FVector2D> DashSeg = {P0, DashEnd};
							FLinearColor DashShadow = ShadowCol;
							DashShadow.A *= SegAlpha;
							FLinearColor DashCol = BaseArcCol;
							DashCol.A *= SegAlpha;

							FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 2,
							                             AllottedGeometry.ToPaintGeometry(), DashSeg,
							                             ESlateDrawEffect::None, DashShadow, true, 3.0f);
							FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 3,
							                             AllottedGeometry.ToPaintGeometry(), DashSeg,
							                             ESlateDrawEffect::None, DashCol, true, 1.6f);
						}

						// Small crisp impact-point ring + center pip at predicted impact point
						FVector2D ImpactScreen;
						if (ProjectToLocal(BallisticPreview.PredictedImpactPoint, ImpactScreen))
						{
							const float RingR = bFullDraw ? 7.0f : (bDrawing ? 8.0f : 9.0f);
							constexpr int32 RingSegs = 16;
							TArray<FVector2D> RingPts;
							RingPts.Reserve(RingSegs + 1);
							for (int32 s = 0; s <= RingSegs; ++s)
							{
								const float Ang = (static_cast<float>(s) / static_cast<float>(RingSegs)) * UE_TWO_PI;
								RingPts.Add(ImpactScreen + FVector2D(FMath::Cos(Ang) * RingR, FMath::Sin(Ang) * RingR));
							}
							FLinearColor RingCol = BaseArcCol;
							RingCol.A = bDrawing ? 0.96f : 0.82f;
							FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 3,
							                             AllottedGeometry.ToPaintGeometry(), RingPts,
							                             ESlateDrawEffect::None, ShadowCol, true, 3.2f);
							FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 4,
							                             AllottedGeometry.ToPaintGeometry(), RingPts,
							                             ESlateDrawEffect::None, RingCol, true, 1.6f);

							// Impact center pip
							FSlateDrawElement::MakeBox(
							    OutDrawElements, LayerId + 4,
							    AllottedGeometry.ToPaintGeometry(
							        FVector2D(4.0f, 4.0f), FSlateLayoutTransform(ImpactScreen - FVector2D(2.0f, 2.0f))),
							    Brush, ESlateDrawEffect::None, ShadowCol);
							FSlateDrawElement::MakeBox(
							    OutDrawElements, LayerId + 5,
							    AllottedGeometry.ToPaintGeometry(
							        FVector2D(2.4f, 2.4f), FSlateLayoutTransform(ImpactScreen - FVector2D(1.2f, 1.2f))),
							    Brush, ESlateDrawEffect::None, RingCol);
						}
					}
				}

				// 6b. Dynamic converging crosshair arms + ADS brackets + drop-compensation pip
				const float Gap = bDrawing ? FMath::Lerp(24.0f, 6.0f, VisualCharge) : (bEnhancedADS ? 13.0f : 20.0f);
				const float TickLen = bDrawing ? 10.0f : (bEnhancedADS ? 8.5f : 7.0f);

				auto DrawOutlinedLine = [&](const TArray<FVector2D>& Pts, float Thickness, const FLinearColor& Col)
				{
					FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 4, AllottedGeometry.ToPaintGeometry(), Pts,
					                             ESlateDrawEffect::None, ShadowCol, true, Thickness + 1.8f);
					FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 5, AllottedGeometry.ToPaintGeometry(), Pts,
					                             ESlateDrawEffect::None, Col, true, Thickness);
				};

				DrawOutlinedLine({Center + FVector2D(0.0f, -(Gap + TickLen)), Center + FVector2D(0.0f, -Gap)}, 1.8f,
				                 ReticleCol);
				DrawOutlinedLine({Center + FVector2D(0.0f, Gap), Center + FVector2D(0.0f, Gap + TickLen)}, 1.8f,
				                 ReticleCol);
				DrawOutlinedLine({Center + FVector2D(-(Gap + TickLen), 0.0f), Center + FVector2D(-Gap, 0.0f)}, 1.8f,
				                 ReticleCol);
				DrawOutlinedLine({Center + FVector2D(Gap, 0.0f), Center + FVector2D(Gap + TickLen, 0.0f)}, 1.8f,
				                 ReticleCol);

				// Enhanced ADS converging side brackets + drop-compensation pip
				if (bEnhancedADS)
				{
					const float BracketX = Gap + TickLen + 7.5f;
					const float BracketHalfH = FMath::Lerp(11.0f, 7.0f, VisualCharge);
					const float BracketHook = 4.0f;
					DrawOutlinedLine({Center + FVector2D(-BracketX + BracketHook, -BracketHalfH),
					                  Center + FVector2D(-BracketX, -BracketHalfH),
					                  Center + FVector2D(-BracketX, BracketHalfH),
					                  Center + FVector2D(-BracketX + BracketHook, BracketHalfH)},
					                 1.5f, ReticleCol);
					DrawOutlinedLine({Center + FVector2D(BracketX - BracketHook, -BracketHalfH),
					                  Center + FVector2D(BracketX, -BracketHalfH),
					                  Center + FVector2D(BracketX, BracketHalfH),
					                  Center + FVector2D(BracketX - BracketHook, BracketHalfH)},
					                 1.5f, ReticleCol);

					// Subtle drop-compensation pip below center
					const FVector2D DropPipCenter = Center + FVector2D(0.0f, Gap + TickLen + 7.0f);
					DrawOutlinedLine({DropPipCenter + FVector2D(-3.5f, 0.0f), DropPipCenter + FVector2D(3.5f, 0.0f)},
					                 1.4f, bFullDraw ? HudGold : FLinearColor(0.88f, 0.92f, 0.96f, 0.82f));
				}

				// Crisp high-contrast center dot
				FSlateDrawElement::MakeBox(
				    OutDrawElements, LayerId + 5,
				    AllottedGeometry.ToPaintGeometry(FVector2D(5.0f, 5.0f),
				                                     FSlateLayoutTransform(Center - FVector2D(2.5f, 2.5f))),
				    Brush, ESlateDrawEffect::None, ShadowCol);
				FSlateDrawElement::MakeBox(
				    OutDrawElements, LayerId + 6,
				    AllottedGeometry.ToPaintGeometry(FVector2D(3.0f, 3.0f),
				                                     FSlateLayoutTransform(Center - FVector2D(1.5f, 1.5f))),
				    Brush, ESlateDrawEffect::None, bFullDraw ? HudGold : HudTextBright);

				// Subtle charge progress bar directly beneath reticle during active draw/spin-up
				if (bDrawing)
				{
					const FVector2D ChargeBarSz(48.0f, 4.5f);
					const FVector2D ChargeBarPos(Center.X - ChargeBarSz.X * 0.5f, Center.Y + Gap + TickLen + 15.0f);
					DrawHudRect(OutDrawElements, LayerId + 4, AllottedGeometry, ChargeBarPos, ChargeBarSz, HudBgVoid,
					            bFullDraw ? HudGold : HudBorderHairline, 1.0f);
					FSlateDrawElement::MakeBox(
					    OutDrawElements, LayerId + 5,
					    AllottedGeometry.ToPaintGeometry(
					        FVector2D(FMath::Max(1.0f, (ChargeBarSz.X - 2.0f) * VisualCharge), ChargeBarSz.Y - 2.0f),
					        FSlateLayoutTransform(ChargeBarPos + FVector2D(1.0f, 1.0f))),
					    Brush, ESlateDrawEffect::None, ReticleCol);
				}

				// Live ammo count (ARROWS: N / DARTS: N / STONES: N) + charge/draw state right next to the reticle
				const FName ReqAmmo = Tribute->GetRequiredAmmoId();
				if (!ReqAmmo.IsNone())
				{
					const int32 AmmoCount = Tribute->GetAmmoCount(ReqAmmo);
					const bool bIsBlowgun = (ReqAmmo == FName(TEXT("AMMO_PoisonDart")));
					const FString AmmoLabel = bIsBlowgun ? FString::Printf(TEXT("DARTS: %d"), AmmoCount)
					                                     : (bIsSling ? FString::Printf(TEXT("STONES: %d"), AmmoCount)
					                                                 : FString::Printf(TEXT("ARROWS: %d"), AmmoCount));
					const FString StateLabel =
					    (AmmoCount <= 0)
					        ? TEXT("NO AMMO")
					        : (bFullDraw
					               ? (bIsBlowgun ? TEXT("STEADY") : (bIsSling ? TEXT("MAX SPIN") : TEXT("FULL DRAW")))
					               : (bDrawing ? FString::Printf(TEXT("%s %d%%"),
					                                             bIsBlowgun ? TEXT("AIM")
					                                                        : (bIsSling ? TEXT("SPIN") : TEXT("DRAW")),
					                                             FMath::RoundToInt(VisualCharge * 100.0f))
					                           : (bEnhancedADS ? TEXT("ADS READY") : TEXT("RMB AIM"))));

					const TSharedRef<FSlateFontMeasure> RetMeasure =
					    FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
					const FVector2D AmmoSz = RetMeasure->Measure(AmmoLabel, FontMicro);
					const FVector2D StateSz = RetMeasure->Measure(StateLabel, FontMicro);
					const float InfoW = FMath::Max(AmmoSz.X, StateSz.X) + 12.0f;
					const float InfoH = 28.0f;
					const float InfoX = Center.X + Gap + TickLen + (bEnhancedADS ? 16.0f : 10.0f);
					const FVector2D InfoPos(InfoX, Center.Y - InfoH * 0.5f);

					const FLinearColor AmmoCol = (AmmoCount > 0) ? HudTextBright : HudCrimson;
					const FLinearColor StateCol = (AmmoCount <= 0) ? HudCrimson : ReticleCol;
					DrawHudRect(OutDrawElements, LayerId + 4, AllottedGeometry, InfoPos, FVector2D(InfoW, InfoH),
					            FLinearColor(0.01f, 0.012f, 0.018f, 0.84f),
					            (AmmoCount <= 0) ? HudCrimson : (bFullDraw ? HudGold : HudBorderHairline), 1.0f);
					DrawHudText(OutDrawElements, LayerId + 6, AllottedGeometry, AmmoLabel, FontMicro,
					            InfoPos + FVector2D(6.0f, 3.0f), AmmoCol);
					DrawHudText(OutDrawElements, LayerId + 6, AllottedGeometry, StateLabel, FontMicro,
					            InfoPos + FVector2D(6.0f, 15.0f), StateCol);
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

		// =========================================================================
		// 8. TOP-RIGHT TACTICAL ZONE MINIMAP ([M] TOGGLE — NO HOSTILE WALLHACK)
		// =========================================================================
		if (HUD->IsMinimapVisible() && World)
		{
			const float MapSize = 188.0f;
			const float HeaderH = 20.0f;
			const float FooterH = 18.0f;
			const float Margin = 20.0f;
			const FVector2D FramePos(ViewSize.X - MapSize - Margin, 18.0f);
			const FVector2D FrameSize(MapSize, HeaderH + MapSize + FooterH);
			const FVector2D MapOrigin(FramePos.X, FramePos.Y + HeaderH);
			const FVector2D MapCenter = MapOrigin + FVector2D(MapSize * 0.5f, MapSize * 0.5f);

			constexpr float ArenaHalfExtentCm = 51200.0f; // 1024 m full arena span
			const float CmToMapPx = (MapSize * 0.5f) / ArenaHalfExtentCm;

			auto WorldToMap = [&](const FVector& WorldLoc) -> FVector2D
			{
				// Compass orientation: +X = North (Up), +Y = East (Right)
				const float NormRight = FMath::Clamp(static_cast<float>(WorldLoc.Y) / ArenaHalfExtentCm, -1.0f, 1.0f);
				const float NormUp = FMath::Clamp(static_cast<float>(WorldLoc.X) / ArenaHalfExtentCm, -1.0f, 1.0f);
				return FVector2D(MapCenter.X + NormRight * (MapSize * 0.5f), MapCenter.Y - NormUp * (MapSize * 0.5f));
			};

			auto DrawMapCircle = [&](const FVector2D& CircleCenter, float RadiusPx, const FLinearColor& Color,
			                         float Thickness, int32 Segments = 48)
			{
				if (RadiusPx < 1.0f)
				{
					return;
				}
				TArray<FVector2D> Pts;
				Pts.Reserve(Segments + 1);
				for (int32 s = 0; s <= Segments; ++s)
				{
					const float Ang = (static_cast<float>(s) / static_cast<float>(Segments)) * UE_TWO_PI;
					FVector2D P(CircleCenter.X + FMath::Cos(Ang) * RadiusPx,
					            CircleCenter.Y + FMath::Sin(Ang) * RadiusPx);
					P.X = FMath::Clamp(P.X, MapOrigin.X + 1.0f, MapOrigin.X + MapSize - 1.0f);
					P.Y = FMath::Clamp(P.Y, MapOrigin.Y + 1.0f, MapOrigin.Y + MapSize - 1.0f);
					Pts.Add(P);
				}
				FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 3, AllottedGeometry.ToPaintGeometry(), Pts,
				                             ESlateDrawEffect::None, Color, true, Thickness);
			};

			// Outer ultra-dark container (#000000 / #07080A)
			DrawHudRect(OutDrawElements, LayerId, AllottedGeometry, FramePos, FrameSize, HudBgPanel, HudBorderHairline,
			            1.0f);
			DrawHudRect(OutDrawElements, LayerId + 1, AllottedGeometry, MapOrigin, FVector2D(MapSize, MapSize),
			            HudBgVoid, HudBorderHairline, 1.0f);

			// Header strip
			DrawHudText(OutDrawElements, LayerId + 2, AllottedGeometry, TEXT("ARENA ZONE"), FontMicro,
			            FramePos + FVector2D(7.0f, 4.0f), HudTextBright);
			DrawHudTextRight(OutDrawElements, LayerId + 2, AllottedGeometry, TEXT("[M] HIDE"), FontMicro,
			                 FramePos + FVector2D(MapSize - 7.0f, 4.0f), HudTextDim);

			// Subtle tactical 4x4 grid lines inside 1024 m bounds
			const FLinearColor GridCol(0.14f, 0.17f, 0.21f, 0.45f);
			for (int32 g = 1; g < 4; ++g)
			{
				const float Offset = MapSize * (static_cast<float>(g) / 4.0f);
				TArray<FVector2D> VLine = {FVector2D(MapOrigin.X + Offset, MapOrigin.Y + 1.0f),
				                           FVector2D(MapOrigin.X + Offset, MapOrigin.Y + MapSize - 1.0f)};
				TArray<FVector2D> HLine = {FVector2D(MapOrigin.X + 1.0f, MapOrigin.Y + Offset),
				                           FVector2D(MapOrigin.X + MapSize - 1.0f, MapOrigin.Y + Offset)};
				FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, AllottedGeometry.ToPaintGeometry(), VLine,
				                             ESlateDrawEffect::None, GridCol, false, 1.0f);
				FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, AllottedGeometry.ToPaintGeometry(), HLine,
				                             ESlateDrawEffect::None, GridCol, false, 1.0f);
			}

			// Shaded red/amber afflicted outer hazard zone + live safe-zone ring
			const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
			if (HazardZone)
			{
				const FVector2D SafeMapCenter = WorldToMap(HazardZone->GetCurrentSafeCenter());
				const float SafeRadiusPx = HazardZone->GetCurrentSafeRadiusCm() * CmToMapPx;
				const FLinearColor OuterHazardTint(0.86f, 0.22f, 0.12f, 0.26f);

				constexpr float StripStepPx = 3.0f;
				for (float LocalY = 0.0f; LocalY < MapSize; LocalY += StripStepPx)
				{
					const float StripH = FMath::Min(StripStepPx, MapSize - LocalY);
					const float SampleY = MapOrigin.Y + LocalY + StripH * 0.5f;
					const float Dy = SampleY - SafeMapCenter.Y;
					const float DySq = Dy * Dy;
					const float RadSq = SafeRadiusPx * SafeRadiusPx;

					if (SafeRadiusPx <= 0.5f || DySq >= RadSq)
					{
						FSlateDrawElement::MakeBox(
						    OutDrawElements, LayerId + 2,
						    AllottedGeometry.ToPaintGeometry(
						        FVector2D(MapSize - 2.0f, StripH),
						        FSlateLayoutTransform(FVector2D(MapOrigin.X + 1.0f, MapOrigin.Y + LocalY))),
						    WhiteBrush, ESlateDrawEffect::None, OuterHazardTint);
					}
					else
					{
						const float HalfChord = FMath::Sqrt(RadSq - DySq);
						const float LeftEdge = MapOrigin.X + 1.0f;
						const float RightEdge = MapOrigin.X + MapSize - 1.0f;
						const float CircleLeft = FMath::Clamp(SafeMapCenter.X - HalfChord, LeftEdge, RightEdge);
						const float CircleRight = FMath::Clamp(SafeMapCenter.X + HalfChord, LeftEdge, RightEdge);

						if (CircleLeft > LeftEdge + 0.5f)
						{
							FSlateDrawElement::MakeBox(
							    OutDrawElements, LayerId + 2,
							    AllottedGeometry.ToPaintGeometry(
							        FVector2D(CircleLeft - LeftEdge, StripH),
							        FSlateLayoutTransform(FVector2D(LeftEdge, MapOrigin.Y + LocalY))),
							    WhiteBrush, ESlateDrawEffect::None, OuterHazardTint);
						}
						if (RightEdge > CircleRight + 0.5f)
						{
							FSlateDrawElement::MakeBox(
							    OutDrawElements, LayerId + 2,
							    AllottedGeometry.ToPaintGeometry(
							        FVector2D(RightEdge - CircleRight, StripH),
							        FSlateLayoutTransform(FVector2D(CircleRight, MapOrigin.Y + LocalY))),
							    WhiteBrush, ESlateDrawEffect::None, OuterHazardTint);
						}
					}
				}

				const FLinearColor RingCol = (HazardZone->GetCurrentSafeRadiusMeters() <= 60.0f) ? HudCrimson : HudCyan;
				DrawMapCircle(SafeMapCenter, SafeRadiusPx, RingCol, 1.75f, 56);
			}

			// Active & Telegraphing Gamemaker Hazards: Firestorm / AcidSquall / Toxic Fog circles
			const float MapPulse = 0.45f + 0.55f * FMath::Sin(static_cast<float>(World->GetTimeSeconds()) * 9.0f);
			for (TActorIterator<AHazardFirestormActor> It(const_cast<UWorld*>(World)); It; ++It)
			{
				const AHazardFirestormActor* Hazard = *It;
				if (!IsValid(Hazard))
				{
					continue;
				}
				const FVector2D HazCenter = WorldToMap(Hazard->GetActorLocation());
				const float CurRadPx = FMath::Max(3.5f, Hazard->GetEffectRadiusCm() * CmToMapPx);
				const float MaxRadPx = FMath::Max(4.0f, Hazard->GetMaxRadiusCm() * CmToMapPx);
				const FLinearColor HazCol = Hazard->IsAcidSquall() ? HudToxic : HudAmber;
				if (Hazard->IsTelegraphing())
				{
					DrawMapCircle(HazCenter, MaxRadPx, FLinearColor(HudCrimson.R, HudCrimson.G, HudCrimson.B, MapPulse),
					              1.6f, 32);
					DrawMapCircle(HazCenter, CurRadPx, FLinearColor(HazCol.R, HazCol.G, HazCol.B, 0.90f), 1.4f, 18);
				}
				else
				{
					if (MaxRadPx > CurRadPx + 2.0f)
					{
						DrawMapCircle(HazCenter, MaxRadPx, FLinearColor(HazCol.R, HazCol.G, HazCol.B, 0.28f), 1.0f, 32);
					}
					DrawMapCircle(HazCenter, CurRadPx, HazCol, 1.85f, 32);
					DrawMapCircle(HazCenter, CurRadPx * 0.55f, FLinearColor(HazCol.R, HazCol.G, HazCol.B, 0.55f), 1.0f,
					              24);
				}
			}

			for (TActorIterator<AHazardToxicFogActor> It(const_cast<UWorld*>(World)); It; ++It)
			{
				const AHazardToxicFogActor* Fog = *It;
				if (!IsValid(Fog))
				{
					continue;
				}
				const FVector2D FogCenter = WorldToMap(Fog->GetActorLocation());
				const float CurRadPx = FMath::Max(3.5f, Fog->GetCurrentRadiusCm() * CmToMapPx);
				const float MaxRadPx = FMath::Max(4.0f, Fog->GetMaxRadiusCm() * CmToMapPx);
				if (Fog->IsTelegraphing())
				{
					DrawMapCircle(FogCenter, MaxRadPx, FLinearColor(HudCrimson.R, HudCrimson.G, HudCrimson.B, MapPulse),
					              1.6f, 32);
					DrawMapCircle(FogCenter, CurRadPx, FLinearColor(HudToxic.R, HudToxic.G, HudToxic.B, 0.90f), 1.4f,
					              18);
				}
				else
				{
					if (MaxRadPx > CurRadPx + 2.0f)
					{
						DrawMapCircle(FogCenter, MaxRadPx, FLinearColor(HudToxic.R, HudToxic.G, HudToxic.B, 0.28f),
						              1.0f, 32);
					}
					DrawMapCircle(FogCenter, CurRadPx, HudToxic, 1.75f, 32);
					DrawMapCircle(FogCenter, CurRadPx * 0.6f, FLinearColor(HudToxic.R, HudToxic.G, HudToxic.B, 0.50f),
					              1.0f, 24);
				}
			}

			// PendingEventMinimapMarker: show pulsing marker for incoming Dogs / Supply Drop during 8s countdown
			if (GMDirector)
			{
				FString PendingMapLabel;
				float PendingMapRem = 0.0f;
				FVector PendingMapLoc = FVector::ZeroVector;
				FName PendingMapType = NAME_None;
				if (GMDirector->GetPendingEventCountdown(PendingMapLabel, PendingMapRem, PendingMapLoc, PendingMapType))
				{
					const FVector2D EvPos = WorldToMap(PendingMapLoc);
					const FLinearColor EvCol = (PendingMapType == FName(TEXT("SponsorDrop"))) ? HudGold : HudCrimson;
					DrawMapCircle(EvPos, 7.0f + 5.0f * MapPulse, FLinearColor(EvCol.R, EvCol.G, EvCol.B, MapPulse),
					              1.8f, 20);
				}
			}

			// Central Cornucopia mark (gold diamond at arena origin)
			{
				const FVector2D CornC = WorldToMap(FVector::ZeroVector);
				TArray<FVector2D> CornDiamond = {
				    CornC + FVector2D(0.0f, -5.0f), CornC + FVector2D(5.0f, 0.0f),  CornC + FVector2D(0.0f, 5.0f),
				    CornC + FVector2D(-5.0f, 0.0f), CornC + FVector2D(0.0f, -5.0f),
				};
				FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 4, AllottedGeometry.ToPaintGeometry(),
				                             CornDiamond, ESlateDrawEffect::None, HudGold, true, 1.5f);
			}

			// Active Silver Parachute Sponsor Drop beacons
			for (TActorIterator<ASponsorParachuteActor> It(const_cast<UWorld*>(World)); It; ++It)
			{
				const ASponsorParachuteActor* Drop = *It;
				if (!IsValid(Drop))
				{
					continue;
				}
				const FVector2D DropPos = WorldToMap(Drop->GetTargetGroundLocation());
				TArray<FVector2D> DropPip = {
				    DropPos + FVector2D(0.0f, -4.5f), DropPos + FVector2D(4.5f, 0.0f),  DropPos + FVector2D(0.0f, 4.5f),
				    DropPos + FVector2D(-4.5f, 0.0f), DropPos + FVector2D(0.0f, -4.5f),
				};
				FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 5, AllottedGeometry.ToPaintGeometry(), DropPip,
				                             ESlateDrawEffect::None, HudGold, true, 1.75f);
				FSlateDrawElement::MakeBox(
				    OutDrawElements, LayerId + 5,
				    AllottedGeometry.ToPaintGeometry(FVector2D(3.0f, 3.0f),
				                                     FSlateLayoutTransform(DropPos - FVector2D(1.5f, 1.5f))),
				    WhiteBrush, ESlateDrawEffect::None, HudTextBright);
			}

			// Allied Tribute Dots ONLY (hostile enemy tributes stay strictly hidden to preserve stealth/audio radar)
			if (TrustSub && TrustSub->IsMatrixInitialized())
			{
				TArray<ATributeCharacter*> LivingAllies;
				TrustSub->GetLivingAllyActorsForTribute(Tribute->GetTributeId(), LivingAllies);
				const FLinearColor AllyDotCol = TrustSub->IsEndgameBetrayalPhaseActive() ? HudAmber : HudEmerald;
				for (const ATributeCharacter* Ally : LivingAllies)
				{
					if (!IsValid(Ally))
					{
						continue;
					}
					const FVector2D AllyPos = WorldToMap(Ally->GetActorLocation());
					FSlateDrawElement::MakeBox(
					    OutDrawElements, LayerId + 5,
					    AllottedGeometry.ToPaintGeometry(FVector2D(5.0f, 5.0f),
					                                     FSlateLayoutTransform(AllyPos - FVector2D(2.5f, 2.5f))),
					    WhiteBrush, ESlateDrawEffect::None, AllyDotCol);
				}
			}

			// Player Position + Facing Cone
			{
				const FVector2D PlayerPos = WorldToMap(Tribute->GetActorLocation());
				float PlayerYawDeg = 0.0f;
				if (const AController* Ctrl = Tribute->GetController())
				{
					PlayerYawDeg = FRotator::ClampAxis(Ctrl->GetControlRotation().Yaw);
				}
				else
				{
					PlayerYawDeg = FRotator::ClampAxis(Tribute->GetActorRotation().Yaw);
				}

				// Map direction: Yaw=0 (+X North -> (0,-1)), Yaw=90 (+Y East -> (+1,0))
				auto YawToMapDir = [](float YawDeg) -> FVector2D
				{
					const float Rad = FMath::DegreesToRadians(YawDeg);
					return FVector2D(FMath::Sin(Rad), -FMath::Cos(Rad));
				};

				const float ConeLen = 18.0f;
				const FVector2D LeftRay = PlayerPos + YawToMapDir(PlayerYawDeg - 28.0f) * ConeLen;
				const FVector2D RightRay = PlayerPos + YawToMapDir(PlayerYawDeg + 28.0f) * ConeLen;
				const FVector2D CenterRay = PlayerPos + YawToMapDir(PlayerYawDeg) * (ConeLen * 0.85f);

				TArray<FVector2D> ConeLines = {LeftRay, PlayerPos, RightRay};
				FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 5, AllottedGeometry.ToPaintGeometry(),
				                             ConeLines, ESlateDrawEffect::None,
				                             FLinearColor(HudGold.R, HudGold.G, HudGold.B, 0.85f), true, 1.35f);
				TArray<FVector2D> AimTick = {PlayerPos, CenterRay};
				FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 5, AllottedGeometry.ToPaintGeometry(), AimTick,
				                             ESlateDrawEffect::None, HudTextBright, true, 1.0f);
				FSlateDrawElement::MakeBox(
				    OutDrawElements, LayerId + 6,
				    AllottedGeometry.ToPaintGeometry(FVector2D(5.0f, 5.0f),
				                                     FSlateLayoutTransform(PlayerPos - FVector2D(2.5f, 2.5f))),
				    WhiteBrush, ESlateDrawEffect::None, HudTextBright);
			}

			// Cardinal N label + Footer readout
			DrawHudTextCentered(OutDrawElements, LayerId + 6, AllottedGeometry, TEXT("N"), FontMicro,
			                    FVector2D(MapCenter.X, MapOrigin.Y + 7.0f), HudGold);
			const float RingRadM = HazardZone ? HazardZone->GetCurrentSafeRadiusMeters() : 512.0f;
			DrawHudText(OutDrawElements, LayerId + 2, AllottedGeometry, TEXT("1024m"), FontMicro,
			            FVector2D(FramePos.X + 7.0f, MapOrigin.Y + MapSize + 3.0f), HudTextDim);
			DrawHudTextRight(OutDrawElements, LayerId + 2, AllottedGeometry,
			                 FString::Printf(TEXT("RING R:%.0fm"), RingRadM), FontMicro,
			                 FVector2D(FramePos.X + MapSize - 7.0f, MapOrigin.Y + MapSize + 3.0f), HudCyan);
		}
		else if (World)
		{
			// Compact collapsed pill in top-right corner reminding user of [M] toggle
			const FVector2D PillSz(92.0f, 20.0f);
			const FVector2D PillPos(ViewSize.X - PillSz.X - 20.0f, 18.0f);
			DrawHudRect(OutDrawElements, LayerId, AllottedGeometry, PillPos, PillSz, HudBgVoid, HudBorderHairline,
			            1.0f);
			DrawHudTextCentered(OutDrawElements, LayerId + 2, AllottedGeometry, TEXT("[M] MAP"), FontMicro,
			                    PillPos + PillSz * 0.5f, HudTextDim);
		}

		// Overhead Ally Shield & Enemy Skull markers (allies <=120m; enemies <=45m with direct LOS only)
		if (World && !World->IsPaused() && !Tribute->IsDead())
		{
			const ACornucopiaGameState* IconGS = World->GetGameState<ACornucopiaGameState>();
			const APlayerController* IconPC = HUD->GetOwningPlayer();
			const UTributeTrustSubsystem* IconTrustSub = World->GetSubsystem<UTributeTrustSubsystem>();
			if (IconPC && (!IconGS || IconGS->GetMatchPhase() != EMatchPhase::MatchEnded))
			{
				int32 VPX = 0;
				int32 VPY = 0;
				IconPC->GetViewportSize(VPX, VPY);
				if (VPX > 1 && VPY > 1)
				{
					FVector IconCamLoc = FVector::ZeroVector;
					FRotator IconCamRot = FRotator::ZeroRotator;
					IconPC->GetPlayerViewPoint(IconCamLoc, IconCamRot);
					const FSlateBrush* IconBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
					const int32 LocalPlayerTributeId = FMath::Max(0, Tribute->GetTributeId());

					for (TActorIterator<ATributeCharacter> It(World); It; ++It)
					{
						const ATributeCharacter* Other = *It;
						if (!IsValid(Other) || Other == Tribute || Other->IsDead() || Other->IsHidden())
						{
							continue;
						}

						const bool bAllied =
						    IconTrustSub && IconTrustSub->IsMatrixInitialized() && Other->GetTributeId() >= 0 &&
						    IconTrustSub->AreTributesAllied(LocalPlayerTributeId, Other->GetTributeId());

						const float DistCm =
						    static_cast<float>(FVector::Dist(Tribute->GetActorLocation(), Other->GetActorLocation()));
						const float MaxIconDistCm = bAllied ? 12000.0f : 4500.0f;
						if (DistCm > MaxIconDistCm)
						{
							continue;
						}

						const FVector HeadWorld = Other->GetActorLocation() + FVector(0.0f, 0.0f, 114.0f);
						FVector2D ScreenPx = FVector2D::ZeroVector;
						if (!IconPC->ProjectWorldLocationToScreen(HeadWorld, ScreenPx,
						                                          /*bPlayerViewportRelative=*/true))
						{
							continue;
						}

						const FVector2D IconPos((ScreenPx.X / static_cast<float>(VPX)) * ViewSize.X,
						                        (ScreenPx.Y / static_cast<float>(VPY)) * ViewSize.Y - 14.0f);
						if (IconPos.X < 18.0f || IconPos.X > ViewSize.X - 18.0f || IconPos.Y < 48.0f ||
						    IconPos.Y > ViewSize.Y - 56.0f)
						{
							continue;
						}

						// Gate enemy skull icons to direct line-of-sight so terrain/cover stays stealthy
						if (!bAllied)
						{
							FCollisionQueryParams LosParams(SCENE_QUERY_STAT(CornucopiaOverheadLOS), false, Tribute);
							LosParams.AddIgnoredActor(Other);
							const FVector LosTarget = Other->GetActorLocation() + FVector(0.0f, 0.0f, 55.0f);
							if (World->LineTraceTestByChannel(IconCamLoc, LosTarget, ECC_WorldStatic, LosParams))
							{
								continue;
							}
						}

						if (bAllied)
						{
							// Emerald/Cyan Ally Shield
							FSlateDrawElement::MakeBox(
							    OutDrawElements, LayerId + 1,
							    AllottedGeometry.ToPaintGeometry(
							        FVector2D(18.0f, 20.0f), FSlateLayoutTransform(IconPos - FVector2D(9.0f, 10.0f))),
							    IconBrush, ESlateDrawEffect::None, FLinearColor(0.0f, 0.05f, 0.03f, 0.74f));
							TArray<FVector2D> ShieldPts = {
							    IconPos + FVector2D(0.0f, -9.5f), IconPos + FVector2D(7.5f, -6.5f),
							    IconPos + FVector2D(6.5f, 2.5f),  IconPos + FVector2D(0.0f, 9.5f),
							    IconPos + FVector2D(-6.5f, 2.5f), IconPos + FVector2D(-7.5f, -6.5f),
							    IconPos + FVector2D(0.0f, -9.5f),
							};
							FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 2,
							                             AllottedGeometry.ToPaintGeometry(), ShieldPts,
							                             ESlateDrawEffect::None, HudEmerald, true, 2.2f);
							TArray<FVector2D> CrossV = {IconPos + FVector2D(0.0f, -4.8f),
							                            IconPos + FVector2D(0.0f, 4.8f)};
							TArray<FVector2D> CrossH = {IconPos + FVector2D(-3.8f, -0.5f),
							                            IconPos + FVector2D(3.8f, -0.5f)};
							FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 3,
							                             AllottedGeometry.ToPaintGeometry(), CrossV,
							                             ESlateDrawEffect::None, HudCyan, true, 1.8f);
							FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 3,
							                             AllottedGeometry.ToPaintGeometry(), CrossH,
							                             ESlateDrawEffect::None, HudCyan, true, 1.8f);
							if (DistCm <= 5500.0f)
							{
								DrawHudTextCentered(
								    OutDrawElements, LayerId + 3, AllottedGeometry,
								    FString::Printf(TEXT("ALLY %s"),
								                    *CornucopiaRoster::FormatDistrictShort(Other->GetDistrictNumber())),
								    FontMicro, IconPos - FVector2D(0.0f, 16.0f), HudEmerald);
							}
						}
						else
						{
							// Crimson Enemy Skull
							FSlateDrawElement::MakeBox(
							    OutDrawElements, LayerId + 1,
							    AllottedGeometry.ToPaintGeometry(
							        FVector2D(18.0f, 20.0f), FSlateLayoutTransform(IconPos - FVector2D(9.0f, 10.0f))),
							    IconBrush, ESlateDrawEffect::None, FLinearColor(0.07f, 0.0f, 0.0f, 0.74f));
							TArray<FVector2D> SkullPts = {
							    IconPos + FVector2D(-4.5f, -8.5f), IconPos + FVector2D(4.5f, -8.5f),
							    IconPos + FVector2D(7.5f, -4.5f),  IconPos + FVector2D(7.0f, 1.5f),
							    IconPos + FVector2D(4.0f, 4.0f),   IconPos + FVector2D(3.8f, 8.5f),
							    IconPos + FVector2D(-3.8f, 8.5f),  IconPos + FVector2D(-4.0f, 4.0f),
							    IconPos + FVector2D(-7.0f, 1.5f),  IconPos + FVector2D(-7.5f, -4.5f),
							    IconPos + FVector2D(-4.5f, -8.5f),
							};
							FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 2,
							                             AllottedGeometry.ToPaintGeometry(), SkullPts,
							                             ESlateDrawEffect::None, HudCrimson, true, 2.0f);
							FSlateDrawElement::MakeBox(
							    OutDrawElements, LayerId + 3,
							    AllottedGeometry.ToPaintGeometry(
							        FVector2D(3.2f, 3.2f), FSlateLayoutTransform(IconPos + FVector2D(-4.8f, -3.2f))),
							    IconBrush, ESlateDrawEffect::None, HudCrimson);
							FSlateDrawElement::MakeBox(
							    OutDrawElements, LayerId + 3,
							    AllottedGeometry.ToPaintGeometry(
							        FVector2D(3.2f, 3.2f), FSlateLayoutTransform(IconPos + FVector2D(1.6f, -3.2f))),
							    IconBrush, ESlateDrawEffect::None, HudCrimson);
							FSlateDrawElement::MakeBox(
							    OutDrawElements, LayerId + 3,
							    AllottedGeometry.ToPaintGeometry(
							        FVector2D(2.0f, 2.0f), FSlateLayoutTransform(IconPos + FVector2D(-1.0f, 1.0f))),
							    IconBrush, ESlateDrawEffect::None, HudCrimson);
							TArray<FVector2D> Tooth1 = {IconPos + FVector2D(-1.5f, 5.2f),
							                            IconPos + FVector2D(-1.5f, 8.5f)};
							TArray<FVector2D> Tooth2 = {IconPos + FVector2D(1.5f, 5.2f),
							                            IconPos + FVector2D(1.5f, 8.5f)};
							FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 3,
							                             AllottedGeometry.ToPaintGeometry(), Tooth1,
							                             ESlateDrawEffect::None, HudCrimson, true, 1.2f);
							FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 3,
							                             AllottedGeometry.ToPaintGeometry(), Tooth2,
							                             ESlateDrawEffect::None, HudCrimson, true, 1.2f);
							if (DistCm <= 3000.0f)
							{
								DrawHudTextCentered(OutDrawElements, LayerId + 3, AllottedGeometry,
								                    CornucopiaRoster::FormatDistrictShort(Other->GetDistrictNumber()),
								                    FontMicro, IconPos - FVector2D(0.0f, 16.0f), HudCrimson);
							}
						}
					}
				}
			}
		}

		return LayerId + 7;
	}

private:
	TWeakObjectPtr<UCornucopiaHUDWidget> OwnerWidget;
};

namespace
{
TSharedRef<SWidget> MakeCornucopiaMenuButton(const FText& Label, const FLinearColor& BorderTint,
                                             const FLinearColor& TextTint, FOnClicked OnClickedCallback,
                                             float MinHeight = 42.0f)
{
	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	const FSlateFontInfo BtnFont = FCoreStyle::GetDefaultFontStyle("Mono", 11);

	return SNew(SBorder)
	    .BorderImage(WhiteBrush)
	    .BorderBackgroundColor(BorderTint)
	    .Padding(
	        FMargin(1.5f))[SNew(SButton)
	                           .ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("NoBorder"))
	                           .ClickMethod(EButtonClickMethod::DownAndUp)
	                           .TouchMethod(EButtonTouchMethod::DownAndUp)
	                           .IsFocusable(false)
	                           .ContentPadding(FMargin(16.0f, 10.0f))
	                           .OnClicked(OnClickedCallback)
	                               [SNew(SBorder)
	                                    .Visibility(EVisibility::HitTestInvisible)
	                                    .BorderImage(WhiteBrush)
	                                    .BorderBackgroundColor(FLinearColor(0.025f, 0.028f, 0.036f, 0.96f))
	                                    .Padding(FMargin(10.0f, 6.0f))
	                                        [SNew(SBox)
	                                             .MinDesiredHeight(MinHeight - 16.0f)
	                                             .HAlign(HAlign_Center)
	                                             .VAlign(VAlign_Center)[SNew(STextBlock)
	                                                                        .Text(Label)
	                                                                        .Font(BtnFont)
	                                                                        .ColorAndOpacity(TextTint)
	                                                                        .Justification(ETextJustify::Center)]]]];
}
} // namespace

UCornucopiaHUDWidget::UCornucopiaHUDWidget(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	SetIsFocusable(true);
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

void UCornucopiaHUDWidget::RefreshTokenCatalog()
{
	if (TokenCatalog.IsEmpty())
	{
		UTributeTokenComponent::LoadAllTokenEntries(nullptr, TokenCatalog);
	}
	if (!TokenCatalog.IsEmpty())
	{
		SelectedTokenIndex = FMath::Clamp(SelectedTokenIndex, 0, TokenCatalog.Num() - 1);
	}
}

void UCornucopiaHUDWidget::SyncMenuSelectionFromGameMode()
{
	RefreshTokenCatalog();

	// Always default Main Menu to Standard (24 Tributes), a fresh random Arena Seed, and Token 1/8
	SelectedMenuMode = EMatchMode::Standard24;
	const uint32 Entropy =
	    static_cast<uint32>(FPlatformTime::Cycles()) ^ static_cast<uint32>(FDateTime::Now().GetTicks() & 0xFFFFFFFFULL);
	FRandomStream MenuSeedRng(static_cast<int32>(Entropy));
	SelectedMenuSeed = MenuSeedRng.RandRange(1000, 999999);
	SelectedTokenIndex = 0;

	if (SeedInputBox.IsValid())
	{
		SeedInputBox->SetText(FText::FromString(FString::FromInt(SelectedMenuSeed)));
	}
}

FString UCornucopiaHUDWidget::FormatSelectedTokenBuffReadout() const
{
	FString Result = [this]() -> FString
	{
		if (!TokenCatalog.IsValidIndex(SelectedTokenIndex))
		{
			return TEXT("NO TOKEN");
		}
		const FNamedTributeTokenEntry& Entry = TokenCatalog[SelectedTokenIndex];
		const float Scalar =
		    UTributeTokenComponent::ComputeClampedModifierScalar(Entry.Row.ModifierOp, Entry.Row.ModifierMagnitude);
		const FString ShortEffect = FormatTokenEffectShort(Entry.Row, Scalar);
		return FString::Printf(TEXT("%s  [%s]"), *ShortEffect, *Entry.TokenId.ToString());
	}();
	int32 BracketIdx = INDEX_NONE;
	if (Result.FindChar(TEXT('['), BracketIdx))
	{
		Result = Result.Left(BracketIdx);
		Result.TrimEndInline();
	}
	return Result;
}

bool UCornucopiaHUDWidget::IsMainMenuVisible() const
{
	const UWorld* World = GetWorld();
	const ACornucopiaGameState* GS = World ? World->GetGameState<ACornucopiaGameState>() : nullptr;
	return GS && (GS->GetMatchPhase() == EMatchPhase::MainMenu);
}

bool UCornucopiaHUDWidget::IsMatchEndVisible() const
{
	if (IsMainMenuVisible())
	{
		return false;
	}
	const UWorld* World = GetWorld();
	const ACornucopiaGameState* GS = World ? World->GetGameState<ACornucopiaGameState>() : nullptr;
	if (GS && (GS->GetMatchPhase() == EMatchPhase::MatchEnded || GS->IsPlayerEliminated()))
	{
		return true;
	}
	const ATributeCharacter* Tribute = BoundTribute.Get();
	if (!IsValid(Tribute))
	{
		if (const APlayerController* PC = GetOwningPlayer())
		{
			Tribute = Cast<ATributeCharacter>(PC->GetPawn());
		}
	}
	return IsValid(Tribute) && Tribute->IsDead();
}

bool UCornucopiaHUDWidget::IsPlayerVictor() const
{
	const UWorld* World = GetWorld();
	const ACornucopiaGameState* GS = World ? World->GetGameState<ACornucopiaGameState>() : nullptr;
	const ATributeCharacter* Tribute = BoundTribute.Get();
	const int32 PlayerId = IsValid(Tribute) ? Tribute->GetTributeId() : 0;
	return GS && GS->GetMatchPhase() == EMatchPhase::MatchEnded && GS->GetVictorTributeId() == PlayerId &&
	       (!IsValid(Tribute) || !Tribute->IsDead());
}

TSharedRef<SWidget> UCornucopiaHUDWidget::BuildMainMenuOverlay()
{
	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	const FSlateFontInfo FontTitle = FCoreStyle::GetDefaultFontStyle("Mono", 22);
	const FSlateFontInfo FontSub = FCoreStyle::GetDefaultFontStyle("Mono", 10);
	const FSlateFontInfo FontLabel = FCoreStyle::GetDefaultFontStyle("Mono", 10);
	const FSlateFontInfo FontValue = FCoreStyle::GetDefaultFontStyle("Mono", 12);

	return SNew(SBorder)
	    .BorderImage(WhiteBrush)
	    .BorderBackgroundColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.88f))
	    .HAlign(HAlign_Center)
	    .VAlign(VAlign_Center)
	    .Visibility_Lambda([this]() { return IsMainMenuVisible() ? EVisibility::Visible : EVisibility::Collapsed; })
	        [SNew(SBorder)
	             .BorderImage(WhiteBrush)
	             .BorderBackgroundColor(HudGold)
	             .Padding(FMargin(1.5f))
	                 [SNew(SBorder)
	                      .BorderImage(WhiteBrush)
	                      .BorderBackgroundColor(FLinearColor(0.027f, 0.031f, 0.039f, 0.98f))
	                      .Padding(FMargin(32.0f, 28.0f))[SNew(SBox).MinDesiredWidth(540.0f).MaxDesiredWidth(
	                          600.0f)[SNew(SVerticalBox)

	                                  // Header
	                                  + SVerticalBox::Slot().AutoHeight().HAlign(
	                                        HAlign_Center)[SNew(STextBlock)
	                                                           .Text(FText::FromString(TEXT("PROJECT CORNUCOPIA")))
	                                                           .Font(FontTitle)
	                                                           .ColorAndOpacity(HudGold)] +
	                                  SVerticalBox::Slot()
	                                      .AutoHeight()
	                                      .HAlign(HAlign_Center)
	                                      .Padding(0, 4, 0,
	                                               20)[SNew(STextBlock)
	                                                       .Text(FText::FromString(TEXT("HUNGER GAMES ARENA  //  "
	                                                                                    "CAPITOL SIMULATION TERMINAL")))
	                                                       .Font(FontSub)
	                                                       .ColorAndOpacity(HudTextDim)]

	                                  // Game Mode selector
	                                  + SVerticalBox::Slot().AutoHeight().Padding(
	                                        0, 0, 0, 6)[SNew(STextBlock)
	                                                        .Text(FText::FromString(TEXT("GAME MODE")))
	                                                        .Font(FontLabel)
	                                                        .ColorAndOpacity(HudTextDim)] +
	                                  SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 16)
	                                      [SNew(SHorizontalBox) +
	                                       SHorizontalBox::Slot().FillWidth(1.0f).Padding(0, 0, 6, 0)
	                                           [SNew(SBorder)
	                                                .BorderImage(WhiteBrush)
	                                                .BorderBackgroundColor_Lambda(
	                                                    [this]()
	                                                    {
		                                                    return (SelectedMenuMode == EMatchMode::Standard24)
		                                                               ? HudGold
		                                                               : HudBorderHairline;
	                                                    })
	                                                .Padding(FMargin(1.5f))
	                                                    [SNew(SButton)
	                                                         .ButtonStyle(
	                                                             &FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("NoBor"
	                                                                                                             "der"))
	                                                         .ClickMethod(EButtonClickMethod::DownAndUp)
	                                                         .TouchMethod(EButtonTouchMethod::DownAndUp)
	                                                         .IsFocusable(false)
	                                                         .OnClicked_Lambda(
	                                                             [this]()
	                                                             {
		                                                             SelectedMenuMode = EMatchMode::Standard24;
		                                                             return FReply::Handled();
	                                                             })[SNew(SBorder)
	                                                                    .Visibility(EVisibility::HitTestInvisible)
	                                                                    .BorderImage(WhiteBrush)
	                                                                    .BorderBackgroundColor_Lambda(
	                                                                        [this]()
	                                                                        {
		                                                                        return (SelectedMenuMode ==
		                                                                                EMatchMode::Standard24)
		                                                                                   ? FLinearColor(0.08f, 0.07f,
		                                                                                                  0.03f, 0.98f)
		                                                                                   : HudBgVoid;
	                                                                        })
	                                                                    .Padding(FMargin(10.0f, 10.0f))
	                                                                    .HAlign(HAlign_Center)
	                                                                        [SNew(STextBlock)
	                                                                             .Text(FText::FromString(
	                                                                                 TEXT("STANDARD (24 TRIBUTES)")))
	                                                                             .Font(FontLabel)
	                                                                             .ColorAndOpacity_Lambda(
	                                                                                 [this]()
	                                                                                 {
		                                                                                 return (SelectedMenuMode ==
		                                                                                         EMatchMode::Standard24)
		                                                                                            ? HudGold
		                                                                                            : HudTextDim;
	                                                                                 })]]]] +
	                                       SHorizontalBox::Slot().FillWidth(1.0f).Padding(6, 0, 6, 0)
	                                           [SNew(SBorder)
	                                                .BorderImage(WhiteBrush)
	                                                .BorderBackgroundColor_Lambda(
	                                                    [this]()
	                                                    {
		                                                    return (SelectedMenuMode == EMatchMode::QuarterQuell48)
		                                                               ? HudCrimson
		                                                               : HudBorderHairline;
	                                                    })
	                                                .Padding(FMargin(1.5f))
	                                                    [SNew(SButton)
	                                                         .ButtonStyle(
	                                                             &FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("NoBor"
	                                                                                                             "der"))
	                                                         .ClickMethod(EButtonClickMethod::DownAndUp)
	                                                         .TouchMethod(EButtonTouchMethod::DownAndUp)
	                                                         .IsFocusable(false)
	                                                         .OnClicked_Lambda(
	                                                             [this]()
	                                                             {
		                                                             SelectedMenuMode = EMatchMode::QuarterQuell48;
		                                                             return FReply::Handled();
	                                                             })[SNew(SBorder)
	                                                                    .Visibility(EVisibility::HitTestInvisible)
	                                                                    .BorderImage(WhiteBrush)
	                                                                    .BorderBackgroundColor_Lambda(
	                                                                        [this]()
	                                                                        {
		                                                                        return (SelectedMenuMode ==
		                                                                                EMatchMode::QuarterQuell48)
		                                                                                   ? FLinearColor(0.10f, 0.03f,
		                                                                                                  0.03f, 0.98f)
		                                                                                   : HudBgVoid;
	                                                                        })
	                                                                    .Padding(FMargin(10.0f, 10.0f))
	                                                                    .HAlign(HAlign_Center)
	                                                                        [SNew(STextBlock)
	                                                                             .Text(FText::FromString(
	                                                                                 TEXT("50TH QUARTER QUELL (48)")))
	                                                                             .Font(FontLabel)
	                                                                             .ColorAndOpacity_Lambda(
	                                                                                 [this]()
	                                                                                 {
		                                                                                 return (SelectedMenuMode ==
		                                                                                         EMatchMode::
		                                                                                             QuarterQuell48)
		                                                                                            ? HudCrimson
		                                                                                            : HudTextDim;
	                                                                                 })]]]] +
	                                       SHorizontalBox::Slot().AutoWidth().Padding(6, 0, 0, 0)
	                                           [SNew(SBorder)
	                                                .BorderImage(WhiteBrush)
	                                                .BorderBackgroundColor_Lambda(
	                                                    [this]()
	                                                    {
		                                                    return (SelectedMenuMode == EMatchMode::ShowcaseTest)
		                                                               ? HudCyan
		                                                               : HudBorderHairline;
	                                                    })
	                                                .Padding(FMargin(1.5f))
	                                                    [SNew(SButton)
	                                                         .ButtonStyle(
	                                                             &FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("NoBor"
	                                                                                                             "der"))
	                                                         .ClickMethod(EButtonClickMethod::DownAndUp)
	                                                         .TouchMethod(EButtonTouchMethod::DownAndUp)
	                                                         .IsFocusable(false)
	                                                         .OnClicked_Lambda(
	                                                             [this]()
	                                                             {
		                                                             SelectedMenuMode = EMatchMode::ShowcaseTest;
		                                                             return FReply::Handled();
	                                                             })[SNew(SBorder)
	                                                                    .Visibility(EVisibility::HitTestInvisible)
	                                                                    .BorderImage(WhiteBrush)
	                                                                    .BorderBackgroundColor_Lambda(
	                                                                        [this]()
	                                                                        {
		                                                                        return (SelectedMenuMode ==
		                                                                                EMatchMode::ShowcaseTest)
		                                                                                   ? FLinearColor(0.03f, 0.09f,
		                                                                                                  0.11f, 0.98f)
		                                                                                   : HudBgVoid;
	                                                                        })
	                                                                    .Padding(FMargin(14.0f, 10.0f))
	                                                                    .HAlign(HAlign_Center)
	                                                                        [SNew(STextBlock)
	                                                                             .Text(FText::FromString(TEXT("TEST")))
	                                                                             .Font(FontLabel)
	                                                                             .ColorAndOpacity_Lambda(
	                                                                                 [this]()
	                                                                                 {
		                                                                                 return (SelectedMenuMode ==
		                                                                                         EMatchMode::
		                                                                                             ShowcaseTest)
		                                                                                            ? HudCyan
		                                                                                            : HudTextDim;
	                                                                                 })]]]]]

	                                  // Arena Seed selector
	                                  + SVerticalBox::Slot().AutoHeight().Padding(
	                                        0, 0, 0, 6)[SNew(STextBlock)
	                                                        .Text(FText::FromString(TEXT("ARENA SEED")))
	                                                        .Font(FontLabel)
	                                                        .ColorAndOpacity(HudTextDim)] +
	                                  SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 16)
	                                      [SNew(SHorizontalBox) +
	                                       SHorizontalBox::Slot().FillWidth(1.0f).Padding(0, 0, 8, 0)
	                                           [SNew(SBorder)
	                                                .BorderImage(WhiteBrush)
	                                                .BorderBackgroundColor(HudBorderHairline)
	                                                .Padding(FMargin(
	                                                    1.0f))[SAssignNew(SeedInputBox, SEditableTextBox)
	                                                               .Font(FontValue)
	                                                               .Text_Lambda(
	                                                                   [this]()
	                                                                   {
		                                                                   return FText::FromString(
		                                                                       FString::FromInt(SelectedMenuSeed));
	                                                                   })
	                                                               .OnTextCommitted_Lambda(
	                                                                   [this](const FText& NewText, ETextCommit::Type)
	                                                                   {
		                                                                   FString Clean =
		                                                                       NewText.ToString().TrimStartAndEnd();
		                                                                   Clean.ReplaceInline(TEXT(","), TEXT(""));
		                                                                   if (Clean.IsNumeric())
		                                                                   {
			                                                                   SelectedMenuSeed = FMath::Max(
			                                                                       1, FCString::Atoi(*Clean));
		                                                                   }
	                                                                   })]] +
	                                       SHorizontalBox::Slot().AutoWidth()[MakeCornucopiaMenuButton(
	                                           FText::FromString(TEXT("RANDOMIZE")), HudGold, HudGold,
	                                           FOnClicked::CreateLambda(
	                                               [this]()
	                                               {
		                                               const int32 PrevSeed = SelectedMenuSeed;
		                                               int32 NewSeed = PrevSeed;
		                                               for (int32 Attempt = 0; Attempt < 16 && NewSeed == PrevSeed;
		                                                    ++Attempt)
		                                               {
			                                               NewSeed = FMath::RandRange(1000, 999999);
		                                               }
		                                               if (NewSeed == PrevSeed)
		                                               {
			                                               NewSeed = (PrevSeed >= 999999) ? 1001 : (PrevSeed + 1);
		                                               }
		                                               SelectedMenuSeed = NewSeed;
		                                               if (SeedInputBox.IsValid())
		                                               {
			                                               SeedInputBox->SetText(
			                                                   FText::FromString(FString::FromInt(SelectedMenuSeed)));
		                                               }
		                                               return FReply::Handled();
	                                               }),
	                                           36.0f)]]

	                                  // Tribute Token selector
	                                  + SVerticalBox::Slot().AutoHeight().Padding(
	                                        0, 0, 0, 6)[SNew(STextBlock)
	                                                        .Text(FText::FromString(TEXT("TRIBUTE TOKEN (BOUNDED "
	                                                                                     "5%-15% PASSIVE)")))
	                                                        .Font(FontLabel)
	                                                        .ColorAndOpacity(HudTextDim)] +
	                                  SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 22)
	                                      [SNew(SBorder)
	                                           .BorderImage(WhiteBrush)
	                                           .BorderBackgroundColor(HudBorderHairline)
	                                           .Padding(FMargin(1.0f))
	                                               [SNew(SBorder)
	                                                    .BorderImage(WhiteBrush)
	                                                    .BorderBackgroundColor(HudBgVoid)
	                                                    .Padding(FMargin(10.0f))
	                                                        [SNew(SHorizontalBox) +
	                                                         SHorizontalBox::Slot().AutoWidth().VAlign(
	                                                             VAlign_Center)[MakeCornucopiaMenuButton(
	                                                             FText::FromString(TEXT("<")), HudBorderHairline,
	                                                             HudTextBright,
	                                                             FOnClicked::CreateLambda(
	                                                                 [this]()
	                                                                 {
		                                                                 RefreshTokenCatalog();
		                                                                 if (!TokenCatalog.IsEmpty())
		                                                                 {
			                                                                 SelectedTokenIndex =
			                                                                     (SelectedTokenIndex - 1 +
			                                                                      TokenCatalog.Num()) %
			                                                                     TokenCatalog.Num();
		                                                                 }
		                                                                 return FReply::Handled();
	                                                                 }),
	                                                             36.0f)] +
	                                                         SHorizontalBox::Slot()
	                                                             .FillWidth(1.0f)
	                                                             .VAlign(VAlign_Center)
	                                                             .Padding(12, 0)
	                                                                 [SNew(SVerticalBox) +
	                                                                  SVerticalBox::Slot().AutoHeight().HAlign(
	                                                                      HAlign_Center)
	                                                                      [SNew(STextBlock)
	                                                                           .Text_Lambda(
	                                                                               [this]()
	                                                                               {
		                                                                               if (TokenCatalog.IsValidIndex(
		                                                                                       SelectedTokenIndex))
		                                                                               {
			                                                                               return FText::FromString(
			                                                                                   FString::Printf(
			                                                                                       TEXT("%s  (%d/%d)"),
			                                                                                       *TokenCatalog
			                                                                                            [SelectedTokenIndex]
			                                                                                                .Row
			                                                                                                .DisplayName
			                                                                                                .ToUpper(),
			                                                                                       SelectedTokenIndex +
			                                                                                           1,
			                                                                                       TokenCatalog.Num()));
		                                                                               }
		                                                                               return FText::FromString(
		                                                                                   TEXT("MOCKINGJAY PIN"));
	                                                                               })
	                                                                           .Font(FontValue)
	                                                                           .ColorAndOpacity(HudGold)] +
	                                                                  SVerticalBox::Slot()
	                                                                      .AutoHeight()
	                                                                      .HAlign(HAlign_Center)
	                                                                      .Padding(0, 4, 0, 0)
	                                                                          [SNew(STextBlock)
	                                                                               .Text_Lambda(
	                                                                                   [this]()
	                                                                                   {
		                                                                                   return FText::FromString(
		                                                                                       FormatSelectedTokenBuffReadout());
	                                                                                   })
	                                                                               .Font(FontSub)
	                                                                               .ColorAndOpacity(HudTextBright)]] +
	                                                         SHorizontalBox::Slot().AutoWidth().VAlign(
	                                                             VAlign_Center)[MakeCornucopiaMenuButton(
	                                                             FText::FromString(TEXT(">")), HudBorderHairline,
	                                                             HudTextBright,
	                                                             FOnClicked::CreateLambda(
	                                                                 [this]()
	                                                                 {
		                                                                 RefreshTokenCatalog();
		                                                                 if (!TokenCatalog.IsEmpty())
		                                                                 {
			                                                                 SelectedTokenIndex =
			                                                                     (SelectedTokenIndex + 1) %
			                                                                     TokenCatalog.Num();
		                                                                 }
		                                                                 return FReply::Handled();
	                                                                 }),
	                                                             36.0f)]]]]

	                                  // Action buttons: ENTER ARENA + QUIT
	                                  + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)[MakeCornucopiaMenuButton(
	                                        FText::FromString(TEXT("ENTER ARENA")), HudGold, HudGold,
	                                        FOnClicked::CreateLambda(
	                                            [this]()
	                                            {
		                                            if (SeedInputBox.IsValid())
		                                            {
			                                            FString Raw =
			                                                SeedInputBox->GetText().ToString().TrimStartAndEnd();
			                                            Raw.ReplaceInline(TEXT(","), TEXT(""));
			                                            if (Raw.IsNumeric())
			                                            {
				                                            SelectedMenuSeed = FMath::Max(1, FCString::Atoi(*Raw));
			                                            }
		                                            }
		                                            RefreshTokenCatalog();
		                                            const FName ChosenToken =
		                                                TokenCatalog.IsValidIndex(SelectedTokenIndex)
		                                                    ? TokenCatalog[SelectedTokenIndex].TokenId
		                                                    : FName(TEXT("TOK_MockingjayPin"));
		                                            if (UWorld* World = GetWorld())
		                                            {
			                                            UGameplayStatics::SetGamePaused(World, false);
			                                            if (ACornucopiaGameMode* GM =
			                                                    World->GetAuthGameMode<ACornucopiaGameMode>())
			                                            {
				                                            GM->StartMatchFromMenu(SelectedMenuMode, SelectedMenuSeed,
				                                                                   ChosenToken);
			                                            }
		                                            }
		                                            return FReply::Handled();
	                                            }),
	                                        48.0f)] +
	                                  SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)[MakeCornucopiaMenuButton(
	                                      FText::FromString(TEXT("OPTIONS & KEYBINDS")), HudCyan, HudCyan,
	                                      FOnClicked::CreateLambda(
	                                          [this]()
	                                          {
		                                          ActiveOptionsTab = 0;
		                                          ListeningRebindActionId = NAME_None;
		                                          bOptionsMenuOpen = true;
		                                          return FReply::Handled();
	                                          }))] +
	                                  SVerticalBox::Slot().AutoHeight()[MakeCornucopiaMenuButton(
	                                      FText::FromString(TEXT("QUIT")), HudCrimson, HudCrimson,
	                                      FOnClicked::CreateLambda(
	                                          [this]()
	                                          {
		                                          UKismetSystemLibrary::QuitGame(GetWorld(), GetOwningPlayer(),
		                                                                         EQuitPreference::Quit, false);
		                                          return FReply::Handled();
	                                          }),
	                                      40.0f)]]]]];
}

TSharedRef<SWidget> UCornucopiaHUDWidget::BuildPauseMenuOverlay()
{
	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	const FSlateFontInfo FontTitle = FCoreStyle::GetDefaultFontStyle("Mono", 18);
	const FSlateFontInfo FontSub = FCoreStyle::GetDefaultFontStyle("Mono", 10);

	return SNew(SBorder)
	    .BorderImage(WhiteBrush)
	    .BorderBackgroundColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.72f))
	    .HAlign(HAlign_Center)
	    .VAlign(VAlign_Center)
	    .Visibility_Lambda(
	        [this]()
	        {
		        return (bPauseMenuOpen && !IsMainMenuVisible() && !IsMatchEndVisible()) ? EVisibility::Visible
		                                                                                : EVisibility::Collapsed;
	        })[SNew(SBorder)
	               .BorderImage(WhiteBrush)
	               .BorderBackgroundColor(HudGold)
	               .Padding(FMargin(1.5f))
	                   [SNew(SBorder)
	                        .BorderImage(WhiteBrush)
	                        .BorderBackgroundColor(FLinearColor(0.027f, 0.031f, 0.039f, 0.98f))
	                        .Padding(FMargin(28.0f, 24.0f))[SNew(SBox).MinDesiredWidth(
	                            360.0f)[SNew(SVerticalBox) +
	                                    SVerticalBox::Slot().AutoHeight().HAlign(
	                                        HAlign_Center)[SNew(STextBlock)
	                                                           .Text(FText::FromString(TEXT("MATCH PAUSED")))
	                                                           .Font(FontTitle)
	                                                           .ColorAndOpacity(HudGold)] +
	                                    SVerticalBox::Slot()
	                                        .AutoHeight()
	                                        .HAlign(HAlign_Center)
	                                        .Padding(0, 4, 0,
	                                                 18)[SNew(STextBlock)
	                                                         .Text_Lambda(
	                                                             [this]()
	                                                             {
		                                                             const UWorld* World = GetWorld();
		                                                             const ACornucopiaGameState* GS =
		                                                                 World ? World->GetGameState<
		                                                                             ACornucopiaGameState>()
		                                                                       : nullptr;
		                                                             const TCHAR* ModeStr =
		                                                                 (GS && GS->GetMatchMode() ==
		                                                                            EMatchMode::QuarterQuell48)
		                                                                     ? TEXT("QUARTER QUELL 48")
		                                                                     : TEXT("STANDARD 24");
		                                                             return FText::FromString(FString::Printf(
		                                                                 TEXT("%s  //  SEED %d"), ModeStr,
		                                                                 GS ? GS->GetMatchSeed() : SelectedMenuSeed));
	                                                             })
	                                                         .Font(FontSub)
	                                                         .ColorAndOpacity(HudTextDim)] +
	                                    SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)[MakeCornucopiaMenuButton(
	                                        FText::FromString(TEXT("RESUME")), HudGold, HudGold,
	                                        FOnClicked::CreateLambda(
	                                            [this]()
	                                            {
		                                            if (ATributePlayerController* PC =
		                                                    Cast<ATributePlayerController>(GetOwningPlayer()))
		                                            {
			                                            PC->SetPauseMenuOpen(false);
		                                            }
		                                            return FReply::Handled();
	                                            }))] +
	                                    SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)[MakeCornucopiaMenuButton(
	                                        FText::FromString(TEXT("RESTART MATCH")), HudBorderHairline, HudTextBright,
	                                        FOnClicked::CreateLambda(
	                                            [this]()
	                                            {
		                                            bPauseMenuOpen = false;
		                                            if (ATributePlayerController* PC =
		                                                    Cast<ATributePlayerController>(GetOwningPlayer()))
		                                            {
			                                            PC->SetPauseMenuOpen(false);
		                                            }
		                                            if (UWorld* World = GetWorld())
		                                            {
			                                            UGameplayStatics::SetGamePaused(World, false);
			                                            if (ACornucopiaGameMode* GM =
			                                                    World->GetAuthGameMode<ACornucopiaGameMode>())
			                                            {
				                                            GM->RestartMatch(/*bUseNewRandomSeed=*/false);
			                                            }
		                                            }
		                                            return FReply::Handled();
	                                            }))] +
	                                    SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)[MakeCornucopiaMenuButton(
	                                        FText::FromString(TEXT("OPTIONS & KEYBINDS")), HudCyan, HudCyan,
	                                        FOnClicked::CreateLambda(
	                                            [this]()
	                                            {
		                                            ActiveOptionsTab = 0;
		                                            ListeningRebindActionId = NAME_None;
		                                            bOptionsMenuOpen = true;
		                                            return FReply::Handled();
	                                            }))] +
	                                    SVerticalBox::Slot().AutoHeight()[MakeCornucopiaMenuButton(
	                                        FText::FromString(TEXT("MAIN MENU")), HudCrimson, HudCrimson,
	                                        FOnClicked::CreateLambda(
	                                            [this]()
	                                            {
		                                            bPauseMenuOpen = false;
		                                            if (ATributePlayerController* PC =
		                                                    Cast<ATributePlayerController>(GetOwningPlayer()))
		                                            {
			                                            PC->SetPauseMenuOpen(false);
		                                            }
		                                            SyncMenuSelectionFromGameMode();
		                                            if (UWorld* World = GetWorld())
		                                            {
			                                            UGameplayStatics::SetGamePaused(World, false);
			                                            if (ACornucopiaGameMode* GM =
			                                                    World->GetAuthGameMode<ACornucopiaGameMode>())
			                                            {
				                                            GM->ReturnToMainMenu();
			                                            }
		                                            }
		                                            return FReply::Handled();
	                                            }))]]]]];
}

TSharedRef<SWidget> UCornucopiaHUDWidget::BuildMatchEndOverlay()
{
	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	const FSlateFontInfo FontHeadline = FCoreStyle::GetDefaultFontStyle("Mono", 20);
	const FSlateFontInfo FontSub = FCoreStyle::GetDefaultFontStyle("Mono", 11);
	const FSlateFontInfo FontStat = FCoreStyle::GetDefaultFontStyle("Mono", 10);

	return SNew(SBorder)
	    .BorderImage(WhiteBrush)
	    .BorderBackgroundColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.80f))
	    .HAlign(HAlign_Center)
	    .VAlign(VAlign_Center)
	    .Visibility_Lambda([this]() { return IsMatchEndVisible() ? EVisibility::Visible : EVisibility::Collapsed; })
	        [SNew(SBorder)
	             .BorderImage(WhiteBrush)
	             .BorderBackgroundColor_Lambda([this]() { return IsPlayerVictor() ? HudGold : HudCrimson; })
	             .Padding(FMargin(1.5f))
	                 [SNew(SBorder)
	                      .BorderImage(WhiteBrush)
	                      .BorderBackgroundColor(FLinearColor(0.027f, 0.031f, 0.039f, 0.98f))
	                      .Padding(FMargin(32.0f, 26.0f))[SNew(SBox).MinDesiredWidth(520.0f).MaxDesiredWidth(
	                          580.0f)[SNew(SVerticalBox)

	                                  // Headline: VICTORY vs ELIMINATED
	                                  + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
	                                        [SNew(STextBlock)
	                                             .Text_Lambda(
	                                                 [this]()
	                                                 {
		                                                 return FText::FromString(
		                                                     IsPlayerVictor() ? TEXT("VICTOR OF THE HUNGER GAMES")
		                                                                      : TEXT("TRIBUTE ELIMINATED"));
	                                                 })
	                                             .Font(FontHeadline)
	                                             .ColorAndOpacity_Lambda(
	                                                 [this]() { return IsPlayerVictor() ? HudGold : HudCrimson; })]

	                                  // Rank + Cause subtitle
	                                  + SVerticalBox::Slot()
	                                        .AutoHeight()
	                                        .HAlign(HAlign_Center)
	                                        .Padding(0, 6, 0, 18)
	                                            [SNew(STextBlock)
	                                                 .Text_Lambda(
	                                                     [this]()
	                                                     {
		                                                     const UWorld* World = GetWorld();
		                                                     const ACornucopiaGameState* GS =
		                                                         World ? World->GetGameState<ACornucopiaGameState>()
		                                                               : nullptr;
		                                                     const int32 Total = GS ? GS->GetTotalTributeCount() : 24;
		                                                     if (IsPlayerVictor())
		                                                     {
			                                                     return FText::FromString(FString::Printf(
			                                                         TEXT("RANK #1 / %d  //  SOLE SURVIVOR"), Total));
		                                                     }
		                                                     const int32 Rank =
		                                                         (GS && GS->GetPlayerFinalRank() > 0)
		                                                             ? GS->GetPlayerFinalRank()
		                                                             : FMath::Max(2, GS ? GS->GetAliveTributeCount() + 1
		                                                                                : 2);
		                                                     const FString Cause =
		                                                         (GS && !GS->GetPlayerEliminationCause().IsEmpty())
		                                                             ? GS->GetPlayerEliminationCause()
		                                                             : TEXT("ARENA ELIMINATION");
		                                                     return FText::FromString(FString::Printf(
		                                                         TEXT("RANK #%d / %d  //  %s"), Rank, Total, *Cause));
	                                                     })
	                                                 .Font(FontSub)
	                                                 .ColorAndOpacity(HudTextBright)]

	                                  // Match Summary Stats Box
	                                  +
	                                  SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 20)
	                                      [SNew(SBorder)
	                                           .BorderImage(WhiteBrush)
	                                           .BorderBackgroundColor(HudBorderHairline)
	                                           .Padding(FMargin(1.0f))
	                                               [SNew(SBorder)
	                                                    .BorderImage(WhiteBrush)
	                                                    .BorderBackgroundColor(HudBgVoid)
	                                                    .Padding(FMargin(14.0f, 12.0f))
	                                                        [SNew(SVerticalBox) +
	                                                         SVerticalBox::Slot().AutoHeight().Padding(0, 2)
	                                                             [SNew(STextBlock)
	                                                                  .Text_Lambda(
	                                                                      [this]()
	                                                                      {
		                                                                      const UWorld* World = GetWorld();
		                                                                      const ACornucopiaGameState* GS =
		                                                                          World ? World->GetGameState<
		                                                                                      ACornucopiaGameState>()
		                                                                                : nullptr;
		                                                                      const TCHAR* ModeStr =
		                                                                          TEXT("STANDARD (24)");
		                                                                      if (GS && GS->GetMatchMode() ==
		                                                                                    EMatchMode::QuarterQuell48)
		                                                                      {
			                                                                      ModeStr =
			                                                                          TEXT("50TH QUARTER QUELL (48)");
		                                                                      }
		                                                                      else if (GS &&
		                                                                               GS->GetMatchMode() ==
		                                                                                   EMatchMode::ShowcaseTest)
		                                                                      {
			                                                                      ModeStr = TEXT("TEST (SHOWCASE)");
		                                                                      }
		                                                                      return FText::FromString(FString::Printf(
		                                                                          TEXT("MODE:          %s"), ModeStr));
	                                                                      })
	                                                                  .Font(FontStat)
	                                                                  .ColorAndOpacity(HudTextBright)] +
	                                                         SVerticalBox::Slot().AutoHeight().Padding(
	                                                             0, 2)[SNew(STextBlock)
	                                                                       .Text_Lambda(
	                                                                           [this]()
	                                                                           {
		                                                                           const UWorld* World = GetWorld();
		                                                                           const ACornucopiaGameState* GS =
		                                                                               World
		                                                                                   ? World->GetGameState<
		                                                                                         ACornucopiaGameState>()
		                                                                                   : nullptr;
		                                                                           return FText::FromString(
		                                                                               FString::Printf(
		                                                                                   TEXT("SEED:          %d"),
		                                                                                   GS ? GS->GetMatchSeed()
		                                                                                      : SelectedMenuSeed));
	                                                                           })
	                                                                       .Font(FontStat)
	                                                                       .ColorAndOpacity(HudTextBright)] +
	                                                         SVerticalBox::Slot().AutoHeight().Padding(0, 2)
	                                                             [SNew(STextBlock)
	                                                                  .Text_Lambda(
	                                                                      [this]()
	                                                                      {
		                                                                      const UWorld* World = GetWorld();
		                                                                      const ACornucopiaGameState* GS =
		                                                                          World ? World->GetGameState<
		                                                                                      ACornucopiaGameState>()
		                                                                                : nullptr;
		                                                                      const float SurvSec =
		                                                                          GS ? ((GS->GetMatchEndSurvivalSeconds() >
		                                                                                 0.0f)
		                                                                                    ? GS->GetMatchEndSurvivalSeconds()
		                                                                                    : FMath::Max(
		                                                                                          0.0f,
		                                                                                          GS->GetMatchClockSeconds()))
		                                                                             : 0.0f;
		                                                                      return FText::FromString(FString::Printf(
		                                                                          TEXT("SURVIVAL TIME: %s"),
		                                                                          *FormatClockMMSS(SurvSec)));
	                                                                      })
	                                                                  .Font(FontStat)
	                                                                  .ColorAndOpacity(HudTextBright)] +
	                                                         SVerticalBox::Slot().AutoHeight().Padding(0, 2)
	                                                             [SNew(STextBlock)
	                                                                  .Text_Lambda(
	                                                                      [this]()
	                                                                      {
		                                                                      const UWorld* World = GetWorld();
		                                                                      const ACornucopiaGameState* GS =
		                                                                          World ? World->GetGameState<
		                                                                                      ACornucopiaGameState>()
		                                                                                : nullptr;
		                                                                      return FText::FromString(FString::Printf(
		                                                                          TEXT("ELIMINATIONS:  %d"),
		                                                                          GS ? GS->GetPlayerEliminations()
		                                                                             : 0));
	                                                                      })
	                                                                  .Font(FontStat)
	                                                                  .ColorAndOpacity(HudGold)] +
	                                                         SVerticalBox::Slot().AutoHeight().Padding(0, 2)
	                                                             [SNew(STextBlock)
	                                                                  .Text_Lambda(
	                                                                      [this]()
	                                                                      {
		                                                                      const UWorld* World = GetWorld();
		                                                                      const ACornucopiaGameState* GS =
		                                                                          World ? World->GetGameState<
		                                                                                      ACornucopiaGameState>()
		                                                                                : nullptr;
		                                                                      if (GS && GS->GetMatchPhase() ==
		                                                                                    EMatchPhase::MatchEnded)
		                                                                      {
			                                                                      const int32 VId =
			                                                                          GS->GetVictorTributeId();
			                                                                      const FString VDist =
			                                                                          CornucopiaRoster::
			                                                                              FormatDistrictLabel(
			                                                                                  CornucopiaRoster::
			                                                                                      ResolveDistrictNumber(
			                                                                                          VId));
			                                                                      return FText::FromString(
			                                                                          FString::Printf(
			                                                                              TEXT("FINAL TRIBUTE: TRIBUTE "
			                                                                                   "#%d (%s)%s"),
			                                                                              VId, *VDist,
			                                                                              (VId == 0) ? TEXT(" (YOU)")
			                                                                                         : TEXT("")));
		                                                                      }
		                                                                      return FText::FromString(FString::Printf(
		                                                                          TEXT("FINAL TRIBUTE: %d ALIVE"),
		                                                                          GS ? GS->GetAliveTributeCount() : 0));
	                                                                      })
	                                                                  .Font(FontStat)
	                                                                  .ColorAndOpacity(HudCyan)]]]]

	                                  // Action buttons: PLAY AGAIN (NEW SEED), REPLAY SAME SEED, MAIN MENU
	                                  + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)[MakeCornucopiaMenuButton(
	                                        FText::FromString(TEXT("PLAY AGAIN (NEW SEED)")), HudGold, HudGold,
	                                        FOnClicked::CreateLambda(
	                                            [this]()
	                                            {
		                                            bPauseMenuOpen = false;
		                                            if (ATributePlayerController* PC =
		                                                    Cast<ATributePlayerController>(GetOwningPlayer()))
		                                            {
			                                            PC->SetPauseMenuOpen(false);
		                                            }
		                                            if (UWorld* World = GetWorld())
		                                            {
			                                            UGameplayStatics::SetGamePaused(World, false);
			                                            if (ACornucopiaGameMode* GM =
			                                                    World->GetAuthGameMode<ACornucopiaGameMode>())
			                                            {
				                                            GM->RestartMatch(/*bUseNewRandomSeed=*/true);
				                                            SelectedMenuSeed = GM->GetMatchConfig().MatchSeed;
			                                            }
		                                            }
		                                            return FReply::Handled();
	                                            }),
	                                        44.0f)] +
	                                  SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)[MakeCornucopiaMenuButton(
	                                      FText::FromString(TEXT("REPLAY SAME SEED")), HudBorderHairline, HudTextBright,
	                                      FOnClicked::CreateLambda(
	                                          [this]()
	                                          {
		                                          bPauseMenuOpen = false;
		                                          if (ATributePlayerController* PC =
		                                                  Cast<ATributePlayerController>(GetOwningPlayer()))
		                                          {
			                                          PC->SetPauseMenuOpen(false);
		                                          }
		                                          if (UWorld* World = GetWorld())
		                                          {
			                                          UGameplayStatics::SetGamePaused(World, false);
			                                          if (ACornucopiaGameMode* GM =
			                                                  World->GetAuthGameMode<ACornucopiaGameMode>())
			                                          {
				                                          GM->RestartMatch(/*bUseNewRandomSeed=*/false);
			                                          }
		                                          }
		                                          return FReply::Handled();
	                                          }),
	                                      40.0f)] +
	                                  SVerticalBox::Slot().AutoHeight()[MakeCornucopiaMenuButton(
	                                      FText::FromString(TEXT("MAIN MENU")), HudCrimson, HudCrimson,
	                                      FOnClicked::CreateLambda(
	                                          [this]()
	                                          {
		                                          bPauseMenuOpen = false;
		                                          if (ATributePlayerController* PC =
		                                                  Cast<ATributePlayerController>(GetOwningPlayer()))
		                                          {
			                                          PC->SetPauseMenuOpen(false);
		                                          }
		                                          SyncMenuSelectionFromGameMode();
		                                          if (UWorld* World = GetWorld())
		                                          {
			                                          UGameplayStatics::SetGamePaused(World, false);
			                                          if (ACornucopiaGameMode* GM =
			                                                  World->GetAuthGameMode<ACornucopiaGameMode>())
			                                          {
				                                          GM->ReturnToMainMenu();
			                                          }
		                                          }
		                                          return FReply::Handled();
	                                          }),
	                                      40.0f)]]]]];
}

class SCornucopiaKeyCaptureBorder : public SBorder
{
public:
	DECLARE_DELEGATE_OneParam(FOnKeyCaptured, FKey);

	SLATE_BEGIN_ARGS(SCornucopiaKeyCaptureBorder) {}
	SLATE_DEFAULT_SLOT(FArguments, Content)
	SLATE_EVENT(FOnKeyCaptured, OnKeyCaptured)
	SLATE_ATTRIBUTE(bool, IsCapturing)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		OnKeyCapturedDelegate = InArgs._OnKeyCaptured;
		IsCapturingAttr = InArgs._IsCapturing;
		SBorder::Construct(SBorder::FArguments()
		                       .BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
		                       .BorderBackgroundColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.86f))
		                       .HAlign(HAlign_Center)
		                       .VAlign(VAlign_Center)[InArgs._Content.Widget]);
	}

	virtual bool SupportsKeyboardFocus() const override { return true; }

	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override
	{
		if (IsCapturingAttr.Get(false))
		{
			OnKeyCapturedDelegate.ExecuteIfBound(InKeyEvent.GetKey());
			return FReply::Handled();
		}
		return SBorder::OnKeyDown(MyGeometry, InKeyEvent);
	}

	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override
	{
		if (IsCapturingAttr.Get(false))
		{
			const FKey Btn = MouseEvent.GetEffectingButton();
			if (Btn != EKeys::LeftMouseButton)
			{
				OnKeyCapturedDelegate.ExecuteIfBound(Btn);
				return FReply::Handled();
			}
		}
		return SBorder::OnMouseButtonDown(MyGeometry, MouseEvent);
	}

private:
	FOnKeyCaptured OnKeyCapturedDelegate;
	TAttribute<bool> IsCapturingAttr;
};

TSharedRef<SWidget> UCornucopiaHUDWidget::BuildOptionsOverlay()
{
	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	const FSlateFontInfo FontTitle = FCoreStyle::GetDefaultFontStyle("Mono", 17);
	const FSlateFontInfo FontSub = FCoreStyle::GetDefaultFontStyle("Mono", 9);
	const FSlateFontInfo FontLabel = FCoreStyle::GetDefaultFontStyle("Mono", 10);
	const FSlateFontInfo FontVal = FCoreStyle::GetDefaultFontStyle("Mono", 10);

	auto GetGI = [this]() -> UCornucopiaGameInstance*
	{
		UWorld* W = GetWorld();
		return W ? Cast<UCornucopiaGameInstance>(W->GetGameInstance()) : nullptr;
	};
	auto GetPC = [this]() -> ATributePlayerController* { return Cast<ATributePlayerController>(GetOwningPlayer()); };

	auto MakeSmallBtn = [WhiteBrush, FontVal](TAttribute<FText> Label, FLinearColor Accent, FOnClicked OnClick,
	                                          float MinW = 36.0f) -> TSharedRef<SWidget>
	{
		return SNew(SBox).MinDesiredWidth(MinW).HeightOverride(28.0f)
		    [SNew(SBorder)
		         .BorderImage(WhiteBrush)
		         .BorderBackgroundColor(Accent)
		         .Padding(FMargin(1.0f))
		             [SNew(SButton)
		                  .ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("NoBorder"))
		                  .ClickMethod(EButtonClickMethod::DownAndUp)
		                  .IsFocusable(false)
		                  .OnClicked(OnClick)
		                      [SNew(SBorder)
		                           .Visibility(EVisibility::HitTestInvisible)
		                           .BorderImage(WhiteBrush)
		                           .BorderBackgroundColor(HudBgVoid)
		                           .HAlign(HAlign_Center)
		                           .VAlign(VAlign_Center)
		                           .Padding(FMargin(8.0f, 2.0f))
		                               [SNew(STextBlock).Text(Label).Font(FontVal).ColorAndOpacity(HudTextBright)]]]];
	};

	struct FBindRowDef
	{
		const TCHAR* Id;
		const TCHAR* Label;
	};
	static const FBindRowDef LeftBinds[] = {
	    {TEXT("Jump"), TEXT("JUMP")},
	    {TEXT("Sprint"), TEXT("SPRINT")},
	    {TEXT("CrouchSlide"), TEXT("CROUCH / SLIDE")},
	    {TEXT("WalkToggle"), TEXT("WALK TOGGLE")},
	    {TEXT("EquipInteract"), TEXT("INTERACT / PICKUP")},
	    {TEXT("Parry"), TEXT("PARRY / BLOCK")},
	    {TEXT("HeavyAttack"), TEXT("HEAVY ATTACK")},
	    {TEXT("ThrowWeapon"), TEXT("THROW WEAPON")},
	};
	static const FBindRowDef RightBinds[] = {
	    {TEXT("Dodge"), TEXT("DODGE")},
	    {TEXT("FieldCraft"), TEXT("FIELD CRAFT")},
	    {TEXT("DropItem"), TEXT("DROP ITEM")},
	    {TEXT("TruceToggle"), TEXT("TRUCE / ALLIANCE")},
	    {TEXT("ToggleMinimap"), TEXT("TOGGLE MINIMAP")},
	    {TEXT("SkipCountdown"), TEXT("SKIP COUNTDOWN")},
	    {TEXT("CameraStance"), TEXT("CAMERA STANCE")},
	};

	auto MakeBindRow = [this, FontLabel, MakeSmallBtn, GetPC](const FBindRowDef& Def) -> TSharedRef<SWidget>
	{
		const FName ActionId(Def.Id);
		return SNew(SHorizontalBox) +
		       SHorizontalBox::Slot()
		           .FillWidth(1.0f)
		           .VAlign(VAlign_Center)
		           .Padding(0, 2, 8, 2)[SNew(STextBlock)
		                                    .Text(FText::FromString(Def.Label))
		                                    .Font(FontLabel)
		                                    .ColorAndOpacity(HudTextDim)] +
		       SHorizontalBox::Slot()
		           .AutoWidth()
		           .VAlign(VAlign_Center)
		           .Padding(0, 2, 0, 2)[MakeSmallBtn(TAttribute<FText>::CreateLambda(
		                                                 [this, ActionId, GetPC]()
		                                                 {
			                                                 if (ListeningRebindActionId == ActionId)
			                                                 {
				                                                 return FText::FromString(TEXT("PRESS KEY..."));
			                                                 }
			                                                 if (ATributePlayerController* PC = GetPC())
			                                                 {
				                                                 const FKey K = PC->GetBoundKeyForAction(ActionId);
				                                                 if (K.IsValid())
				                                                 {
					                                                 return K.GetDisplayName();
				                                                 }
			                                                 }
			                                                 return FText::FromString(TEXT("UNBOUND"));
		                                                 }),
		                                             HudGold,
		                                             FOnClicked::CreateLambda(
		                                                 [this, ActionId]()
		                                                 {
			                                                 ListeningRebindActionId = ActionId;
			                                                 if (OptionsKeyCaptureWidget.IsValid())
			                                                 {
				                                                 FSlateApplication::Get().SetKeyboardFocus(
				                                                     OptionsKeyCaptureWidget);
			                                                 }
			                                                 return FReply::Handled();
		                                                 }),
		                                             118.0f)];
	};

	TSharedRef<SVerticalBox> LeftCol = SNew(SVerticalBox);
	for (const FBindRowDef& D : LeftBinds)
	{
		LeftCol->AddSlot().AutoHeight()[MakeBindRow(D)];
	}
	TSharedRef<SVerticalBox> RightCol = SNew(SVerticalBox);
	for (const FBindRowDef& D : RightBinds)
	{
		RightCol->AddSlot().AutoHeight()[MakeBindRow(D)];
	}

	TSharedRef<SCornucopiaKeyCaptureBorder> CaptureRoot =
	    SNew(SCornucopiaKeyCaptureBorder)
	        .Visibility_Lambda([this]() { return bOptionsMenuOpen ? EVisibility::Visible : EVisibility::Collapsed; })
	        .IsCapturing_Lambda([this]() { return bOptionsMenuOpen && !ListeningRebindActionId.IsNone(); })
	        .OnKeyCaptured_Lambda(
	            [this, GetPC](FKey PressedKey)
	            {
		            if (PressedKey != EKeys::Escape && !ListeningRebindActionId.IsNone())
		            {
			            if (ATributePlayerController* PC = GetPC())
			            {
				            PC->RebindActionKey(ListeningRebindActionId, PressedKey);
			            }
		            }
		            ListeningRebindActionId = NAME_None;
	            })[SNew(SBorder)
	                   .BorderImage(WhiteBrush)
	                   .BorderBackgroundColor(HudGold)
	                   .Padding(FMargin(2.0f))
	                       [SNew(SBorder)
	                            .BorderImage(WhiteBrush)
	                            .BorderBackgroundColor(HudBgPanel)
	                            .Padding(FMargin(24.0f, 20.0f))[SNew(SBox).WidthOverride(
	                                640.0f)[SNew(SVerticalBox)
	                                        // Header
	                                        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
	                                              [SNew(STextBlock)
	                                                   .Text(FText::FromString(TEXT("OPTIONS & KEYBINDINGS")))
	                                                   .Font(FontTitle)
	                                                   .ColorAndOpacity(HudGold)] +
	                                        SVerticalBox::Slot()
	                                            .AutoHeight()
	                                            .HAlign(HAlign_Center)
	                                            .Padding(0, 4, 0, 14)
	                                                [SNew(STextBlock)
	                                                     .Text_Lambda(
	                                                         [this]()
	                                                         {
		                                                         return !ListeningRebindActionId.IsNone()
		                                                                    ? FText::FromString(
		                                                                          TEXT("PRESS ANY KEY TO BIND  //  "
		                                                                               "[ESC] TO CANCEL"))
		                                                                    : FText::FromString(
		                                                                          TEXT("CHANGES APPLY IMMEDIATELY AND "
		                                                                               "PERSIST ACROSS MATCHES"));
	                                                         })
	                                                     .Font(FontSub)
	                                                     .ColorAndOpacity(HudTextDim)]
	                                        // Tab Strip
	                                        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 14)
	                                              [SNew(SHorizontalBox) +
	                                               SHorizontalBox::Slot().FillWidth(1.0f).Padding(0, 0, 6, 0)
	                                                   [MakeSmallBtn(FText::FromString(TEXT("OPTIONS")), HudGold,
	                                                                 FOnClicked::CreateLambda(
	                                                                     [this]()
	                                                                     {
		                                                                     ActiveOptionsTab = 0;
		                                                                     ListeningRebindActionId = NAME_None;
		                                                                     return FReply::Handled();
	                                                                     }),
	                                                                 120.0f)] +
	                                               SHorizontalBox::Slot().FillWidth(1.0f).Padding(6, 0, 0, 0)
	                                                   [MakeSmallBtn(FText::FromString(TEXT("KEYBINDINGS")), HudCyan,
	                                                                 FOnClicked::CreateLambda(
	                                                                     [this]()
	                                                                     {
		                                                                     ActiveOptionsTab = 1;
		                                                                     ListeningRebindActionId = NAME_None;
		                                                                     return FReply::Handled();
	                                                                     }),
	                                                                 120.0f)]]
	                                        // TAB 0: OPTIONS
	                                        +
	                                        SVerticalBox::Slot().AutoHeight()
	                                            [SNew(SVerticalBox)
	                                                 .Visibility_Lambda(
	                                                     [this]()
	                                                     {
		                                                     return ActiveOptionsTab == 0 ? EVisibility::Visible
		                                                                                  : EVisibility::Collapsed;
	                                                     })
	                                             // Mouse Sensitivity
	                                             +
	                                             SVerticalBox::Slot().AutoHeight().Padding(0, 4)
	                                                 [SNew(SHorizontalBox) +
	                                                  SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
	                                                      [SNew(STextBlock)
	                                                           .Text(FText::FromString(TEXT("MOUSE SENSITIVITY")))
	                                                           .Font(FontLabel)
	                                                           .ColorAndOpacity(HudTextBright)] +
	                                                  SHorizontalBox::Slot().AutoWidth().Padding(4, 0)[MakeSmallBtn(
	                                                      FText::FromString(TEXT("-")), HudBorderHairline,
	                                                      FOnClicked::CreateLambda(
	                                                          [GetGI, GetPC]()
	                                                          {
		                                                          if (UCornucopiaGameInstance* GI = GetGI())
		                                                          {
			                                                          GI->GetMutableUserSettings().MouseSensitivity =
			                                                              FMath::Clamp(GI->GetMutableUserSettings()
			                                                                                   .MouseSensitivity -
			                                                                               0.25f,
			                                                                           0.25f, 3.0f);
		                                                          }
		                                                          if (ATributePlayerController* PC = GetPC())
		                                                          {
			                                                          PC->ApplyUserSettingsFromGameInstance();
		                                                          }
		                                                          return FReply::Handled();
	                                                          }))] +
	                                                  SHorizontalBox::Slot()
	                                                      .AutoWidth()
	                                                      .VAlign(VAlign_Center)
	                                                      .Padding(8, 0)[SNew(SBox).MinDesiredWidth(64.0f).HAlign(
	                                                          HAlign_Center)[SNew(STextBlock)
	                                                                             .Font(FontVal)
	                                                                             .ColorAndOpacity(HudGold)
	                                                                             .Text_Lambda(
	                                                                                 [GetGI]()
	                                                                                 {
		                                                                                 const UCornucopiaGameInstance*
		                                                                                     GI = GetGI();
		                                                                                 const float S =
		                                                                                     GI ? GI->GetUserSettings()
		                                                                                              .MouseSensitivity
		                                                                                        : 1.0f;
		                                                                                 return FText::FromString(
		                                                                                     FString::Printf(
		                                                                                         TEXT("%.2fx"), S));
	                                                                                 })]] +
	                                                  SHorizontalBox::Slot().AutoWidth().Padding(4, 0)[MakeSmallBtn(
	                                                      FText::FromString(TEXT("+")), HudBorderHairline,
	                                                      FOnClicked::CreateLambda(
	                                                          [GetGI, GetPC]()
	                                                          {
		                                                          if (UCornucopiaGameInstance* GI = GetGI())
		                                                          {
			                                                          GI->GetMutableUserSettings().MouseSensitivity =
			                                                              FMath::Clamp(GI->GetMutableUserSettings()
			                                                                                   .MouseSensitivity +
			                                                                               0.25f,
			                                                                           0.25f, 3.0f);
		                                                          }
		                                                          if (ATributePlayerController* PC = GetPC())
		                                                          {
			                                                          PC->ApplyUserSettingsFromGameInstance();
		                                                          }
		                                                          return FReply::Handled();
	                                                          }))]]
	                                             // Invert Mouse Y
	                                             + SVerticalBox::Slot().AutoHeight().Padding(0, 4)
	                                                   [SNew(SHorizontalBox) +
	                                                    SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
	                                                        [SNew(STextBlock)
	                                                             .Text(FText::FromString(TEXT("INVERT MOUSE Y")))
	                                                             .Font(FontLabel)
	                                                             .ColorAndOpacity(HudTextBright)] +
	                                                    SHorizontalBox::Slot().AutoWidth()[MakeSmallBtn(
	                                                        TAttribute<FText>::CreateLambda(
	                                                            [GetGI]()
	                                                            {
		                                                            const UCornucopiaGameInstance* GI = GetGI();
		                                                            return (GI && GI->GetUserSettings().bInvertMouseY)
		                                                                       ? FText::FromString(TEXT("ON"))
		                                                                       : FText::FromString(TEXT("OFF"));
	                                                            }),
	                                                        HudGold,
	                                                        FOnClicked::CreateLambda(
	                                                            [GetGI, GetPC]()
	                                                            {
		                                                            if (UCornucopiaGameInstance* GI = GetGI())
		                                                            {
			                                                            GI->GetMutableUserSettings().bInvertMouseY =
			                                                                !GI->GetMutableUserSettings().bInvertMouseY;
		                                                            }
		                                                            if (ATributePlayerController* PC = GetPC())
		                                                            {
			                                                            PC->ApplyUserSettingsFromGameInstance();
		                                                            }
		                                                            return FReply::Handled();
	                                                            }),
	                                                        120.0f)]]
	                                             // Master Volume
	                                             +
	                                             SVerticalBox::Slot().AutoHeight().Padding(0, 4)
	                                                 [SNew(SHorizontalBox) +
	                                                  SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
	                                                      [SNew(STextBlock)
	                                                           .Text(FText::FromString(TEXT("MASTER VOLUME")))
	                                                           .Font(FontLabel)
	                                                           .ColorAndOpacity(HudTextBright)] +
	                                                  SHorizontalBox::Slot().AutoWidth().Padding(4, 0)[MakeSmallBtn(
	                                                      FText::FromString(TEXT("-")), HudBorderHairline,
	                                                      FOnClicked::CreateLambda(
	                                                          [GetGI, GetPC]()
	                                                          {
		                                                          if (UCornucopiaGameInstance* GI = GetGI())
		                                                          {
			                                                          GI->GetMutableUserSettings().MasterVolume =
			                                                              FMath::Clamp(GI->GetMutableUserSettings()
			                                                                                   .MasterVolume -
			                                                                               0.1f,
			                                                                           0.0f, 1.0f);
		                                                          }
		                                                          if (ATributePlayerController* PC = GetPC())
		                                                          {
			                                                          PC->ApplyUserSettingsFromGameInstance();
		                                                          }
		                                                          return FReply::Handled();
	                                                          }))] +
	                                                  SHorizontalBox::Slot()
	                                                      .AutoWidth()
	                                                      .VAlign(VAlign_Center)
	                                                      .Padding(8, 0)[SNew(SBox).MinDesiredWidth(64.0f).HAlign(
	                                                          HAlign_Center)[SNew(STextBlock)
	                                                                             .Font(FontVal)
	                                                                             .ColorAndOpacity(HudGold)
	                                                                             .Text_Lambda(
	                                                                                 [GetGI]()
	                                                                                 {
		                                                                                 const UCornucopiaGameInstance*
		                                                                                     GI = GetGI();
		                                                                                 const float V =
		                                                                                     GI ? GI->GetUserSettings()
		                                                                                              .MasterVolume
		                                                                                        : 1.0f;
		                                                                                 return FText::FromString(
		                                                                                     FString::Printf(
		                                                                                         TEXT("%d%%"),
		                                                                                         FMath::RoundToInt(
		                                                                                             V * 100.0f)));
	                                                                                 })]] +
	                                                  SHorizontalBox::Slot().AutoWidth().Padding(4, 0)[MakeSmallBtn(
	                                                      FText::FromString(TEXT("+")), HudBorderHairline,
	                                                      FOnClicked::CreateLambda(
	                                                          [GetGI, GetPC]()
	                                                          {
		                                                          if (UCornucopiaGameInstance* GI = GetGI())
		                                                          {
			                                                          GI->GetMutableUserSettings().MasterVolume =
			                                                              FMath::Clamp(GI->GetMutableUserSettings()
			                                                                                   .MasterVolume +
			                                                                               0.1f,
			                                                                           0.0f, 1.0f);
		                                                          }
		                                                          if (ATributePlayerController* PC = GetPC())
		                                                          {
			                                                          PC->ApplyUserSettingsFromGameInstance();
		                                                          }
		                                                          return FReply::Handled();
	                                                          }))]]
	                                             // Graphics Tier
	                                             + SVerticalBox::Slot().AutoHeight().Padding(0, 4)
	                                                   [SNew(SHorizontalBox) +
	                                                    SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
	                                                        [SNew(STextBlock)
	                                                             .Text(FText::FromString(TEXT("GRAPHICS PRESET")))
	                                                             .Font(FontLabel)
	                                                             .ColorAndOpacity(HudTextBright)] +
	                                                    SHorizontalBox::Slot().AutoWidth()[MakeSmallBtn(
	                                                        TAttribute<FText>::CreateLambda(
	                                                            [GetGI]()
	                                                            {
		                                                            const UCornucopiaGameInstance* GI = GetGI();
		                                                            return (GI && GI->GetUserSettings().RenderTier ==
		                                                                              ERenderTierPreset::Tier_B_NonRT)
		                                                                       ? FText::FromString(
		                                                                             TEXT("TIER B (FAST)"))
		                                                                       : FText::FromString(
		                                                                             TEXT("TIER A (LUMEN)"));
	                                                            }),
	                                                        HudCyan,
	                                                        FOnClicked::CreateLambda(
	                                                            [this, GetGI]()
	                                                            {
		                                                            if (UCornucopiaGameInstance* GI = GetGI())
		                                                            {
			                                                            auto& Tier =
			                                                                GI->GetMutableUserSettings().RenderTier;
			                                                            Tier = (Tier ==
			                                                                    ERenderTierPreset::Tier_A_SoftwareLumen)
			                                                                       ? ERenderTierPreset::Tier_B_NonRT
			                                                                       : ERenderTierPreset::
			                                                                             Tier_A_SoftwareLumen;
			                                                            if (UWorld* W = GetWorld())
			                                                            {
				                                                            if (ACornucopiaGameMode* GM =
				                                                                    W->GetAuthGameMode<
				                                                                        ACornucopiaGameMode>())
				                                                            {
					                                                            GM->ApplyRenderTierPreset(Tier);
				                                                            }
			                                                            }
		                                                            }
		                                                            return FReply::Handled();
	                                                            }),
	                                                        160.0f)]]
	                                             // Tactical Minimap
	                                             + SVerticalBox::Slot().AutoHeight().Padding(0, 4)
	                                                   [SNew(SHorizontalBox) +
	                                                    SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
	                                                        [SNew(STextBlock)
	                                                             .Text(FText::FromString(TEXT("TACTICAL MINIMAP")))
	                                                             .Font(FontLabel)
	                                                             .ColorAndOpacity(HudTextBright)] +
	                                                    SHorizontalBox::Slot().AutoWidth()[MakeSmallBtn(
	                                                        TAttribute<FText>::CreateLambda(
	                                                            [this]()
	                                                            {
		                                                            return bMinimapVisible
		                                                                       ? FText::FromString(TEXT("VISIBLE"))
		                                                                       : FText::FromString(TEXT("HIDDEN"));
	                                                            }),
	                                                        HudGold,
	                                                        FOnClicked::CreateLambda(
	                                                            [this, GetGI]()
	                                                            {
		                                                            bMinimapVisible = !bMinimapVisible;
		                                                            if (UCornucopiaGameInstance* GI = GetGI())
		                                                            {
			                                                            GI->GetMutableUserSettings().bShowMinimap =
			                                                                bMinimapVisible;
		                                                            }
		                                                            return FReply::Handled();
	                                                            }),
	                                                        120.0f)]]]
	                                        // TAB 1: KEYBINDINGS
	                                        + SVerticalBox::Slot().AutoHeight()
	                                              [SNew(SVerticalBox)
	                                                   .Visibility_Lambda(
	                                                       [this]()
	                                                       {
		                                                       return ActiveOptionsTab == 1 ? EVisibility::Visible
		                                                                                    : EVisibility::Collapsed;
	                                                       }) +
	                                               SVerticalBox::Slot()
	                                                   .AutoHeight()[SNew(SHorizontalBox) +
	                                                                 SHorizontalBox::Slot().FillWidth(1.0f).Padding(
	                                                                     0, 0, 12, 0)[LeftCol] +
	                                                                 SHorizontalBox::Slot().FillWidth(1.0f).Padding(
	                                                                     12, 0, 0, 0)[RightCol]] +
	                                               SVerticalBox::Slot()
	                                                   .AutoHeight()
	                                                   .HAlign(HAlign_Right)
	                                                   .Padding(0, 10, 0, 0)[MakeSmallBtn(
	                                                       FText::FromString(TEXT("RESET DEFAULTS")), HudCrimson,
	                                                       FOnClicked::CreateLambda(
	                                                           [this, GetPC]()
	                                                           {
		                                                           ListeningRebindActionId = NAME_None;
		                                                           if (ATributePlayerController* PC = GetPC())
		                                                           {
			                                                           PC->ResetAllKeyBindingsToDefault();
		                                                           }
		                                                           return FReply::Handled();
	                                                           }),
	                                                       150.0f)]]
	                                        // Footer Back Button
	                                        + SVerticalBox::Slot().AutoHeight().Padding(0, 16, 0,
	                                                                                    0)[MakeCornucopiaMenuButton(
	                                              FText::FromString(TEXT("BACK")), HudGold, HudGold,
	                                              FOnClicked::CreateLambda(
	                                                  [this]()
	                                                  {
		                                                  ListeningRebindActionId = NAME_None;
		                                                  bOptionsMenuOpen = false;
		                                                  return FReply::Handled();
	                                                  }))]]]]];

	OptionsKeyCaptureWidget = CaptureRoot;
	return CaptureRoot;
}

TSharedRef<SWidget> UCornucopiaHUDWidget::RebuildWidget()
{
	SyncMenuSelectionFromGameMode();

	HUDCanvas = SNew(SCornucopiaHUDCanvas).OwnerWidget(this);
	HUDCanvas->SetVisibility(EVisibility::HitTestInvisible);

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
	RootOverlay->AddSlot()[BuildMatchEndOverlay()];
	RootOverlay->AddSlot()[BuildPauseMenuOverlay()];
	RootOverlay->AddSlot()[BuildPSOWarmupOverlay()];
	RootOverlay->AddSlot()[BuildMainMenuOverlay()];
	RootOverlay->AddSlot()[BuildOptionsOverlay()];
	return RootOverlay;
}

bool UCornucopiaHUDWidget::IsPSOWarmupVisible() const
{
	if (IsMainMenuVisible() || IsMatchEndVisible())
	{
		return false;
	}
	if (const UWorld* World = GetWorld())
	{
		if (const UCornucopiaGameInstance* GI = Cast<UCornucopiaGameInstance>(World->GetGameInstance()))
		{
			return GI->IsPSOWarmupGateActive();
		}
	}
	return false;
}

TSharedRef<SWidget> UCornucopiaHUDWidget::BuildPSOWarmupOverlay()
{
	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	const FSlateFontInfo FontTitle = FCoreStyle::GetDefaultFontStyle("Mono", 16);
	const FSlateFontInfo FontSub = FCoreStyle::GetDefaultFontStyle("Mono", 10);
	const FSlateFontInfo FontStat = FCoreStyle::GetDefaultFontStyle("Mono", 11);

	return SNew(SBorder)
	    .BorderImage(WhiteBrush)
	    .BorderBackgroundColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.88f))
	    .HAlign(HAlign_Center)
	    .VAlign(VAlign_Center)
	    .Visibility_Lambda(
	        [this]()
	        {
		        return IsPSOWarmupVisible() ? EVisibility::Visible : EVisibility::Collapsed;
	        })[SNew(SBorder)
	               .BorderImage(WhiteBrush)
	               .BorderBackgroundColor(HudGold)
	               .Padding(FMargin(1.5f))
	                   [SNew(SBorder)
	                        .BorderImage(WhiteBrush)
	                        .BorderBackgroundColor(FLinearColor(0.027f, 0.031f, 0.039f, 0.98f))
	                        .Padding(FMargin(32.0f, 24.0f))[SNew(SBox).MinDesiredWidth(480.0f).MaxDesiredWidth(
	                            540.0f)[SNew(SVerticalBox) +
	                                    SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
	                                        [SNew(STextBlock)
	                                             .Text(FText::FromString(TEXT("ARENA SHADER PIPELINE WARM-UP")))
	                                             .Font(FontTitle)
	                                             .ColorAndOpacity(HudGold)] +
	                                    SVerticalBox::Slot()
	                                        .AutoHeight()
	                                        .HAlign(HAlign_Center)
	                                        .Padding(0, 6, 0,
	                                                 16)[SNew(STextBlock)
	                                                         .Text(FText::FromString(TEXT("DX12 SM6 PSO PRECACHE GATE  "
	                                                                                      "//  ZERO-HITCH ENTRY")))
	                                                         .Font(FontSub)
	                                                         .ColorAndOpacity(HudTextDim)] +
	                                    SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
	                                        [SNew(SBorder)
	                                             .BorderImage(WhiteBrush)
	                                             .BorderBackgroundColor(HudBgTrack)
	                                             .Padding(FMargin(1.0f))[SNew(SBox).HeightOverride(
	                                                 10.0f)[SNew(SHorizontalBox) +
	                                                        SHorizontalBox::Slot().FillWidth(
	                                                            TAttribute<float>::CreateLambda(
	                                                                [this]()
	                                                                {
		                                                                if (const UWorld* World = GetWorld())
		                                                                {
			                                                                if (const UCornucopiaGameInstance* GI =
			                                                                        Cast<UCornucopiaGameInstance>(
			                                                                            World->GetGameInstance()))
			                                                                {
				                                                                return FMath::Clamp(
				                                                                    GI->GetPSOWarmupSnapshot()
				                                                                        .Progress01,
				                                                                    0.02f, 1.0f);
			                                                                }
		                                                                }
		                                                                return 1.0f;
	                                                                }))[SNew(SBorder)
	                                                                        .BorderImage(WhiteBrush)
	                                                                        .BorderBackgroundColor(HudGold)] +
	                                                        SHorizontalBox::Slot().FillWidth(
	                                                            TAttribute<float>::CreateLambda(
	                                                                [this]()
	                                                                {
		                                                                if (const UWorld* World = GetWorld())
		                                                                {
			                                                                if (const UCornucopiaGameInstance* GI =
			                                                                        Cast<UCornucopiaGameInstance>(
			                                                                            World->GetGameInstance()))
			                                                                {
				                                                                return FMath::Clamp(
				                                                                    1.0f - GI->GetPSOWarmupSnapshot()
				                                                                               .Progress01,
				                                                                    0.0f, 0.98f);
			                                                                }
		                                                                }
		                                                                return 0.0f;
	                                                                }))[SNew(SSpacer)]]]] +
	                                    SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
	                                        [SNew(STextBlock)
	                                             .Text_Lambda(
	                                                 [this]()
	                                                 {
		                                                 if (const UWorld* World = GetWorld())
		                                                 {
			                                                 if (const UCornucopiaGameInstance* GI =
			                                                         Cast<UCornucopiaGameInstance>(
			                                                             World->GetGameInstance()))
			                                                 {
				                                                 const FPSOWarmupSnapshot Snap =
				                                                     GI->GetPSOWarmupSnapshot();
				                                                 const int32 Pct =
				                                                     FMath::RoundToInt(Snap.Progress01 * 100.0f);
				                                                 return FText::FromString(FString::Printf(
				                                                     TEXT("PIPELINES REMAINING: %d  (%d%%)  //  %.1fs"),
				                                                     Snap.TotalPendingPSOs, Pct, Snap.ElapsedSeconds));
			                                                 }
		                                                 }
		                                                 return FText::FromString(TEXT("WARMING SHADERS..."));
	                                                 })
	                                             .Font(FontStat)
	                                             .ColorAndOpacity(HudTextBright)]]]]];
}

void UCornucopiaHUDWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	HUDCanvas.Reset();
	SeedInputBox.Reset();
}

bool UCornucopiaHUDWidget::ShouldShowPodiumSkipHint(const ACornucopiaGameState* GameState,
                                                    const ATributeCharacter* Tribute, bool bIsPaused)
{
	if (!GameState || !Tribute || bIsPaused)
	{
		return false;
	}
	if (GameState->GetMatchPhase() != EMatchPhase::PodiumCountdown)
	{
		return false;
	}
	if (Tribute->IsDead() || GameState->IsPlayerEliminated())
	{
		return false;
	}
	return GameState->GetCountdownRemainingSeconds() > ACornucopiaGameState::SkipCountdownTargetSeconds;
}

FString UCornucopiaHUDWidget::FormatTributeDistrictReadout(int32 TributeId, int32 DistrictNumber, bool bIsSpectating)
{
	const int32 SafeDistrict = (DistrictNumber >= 1 && DistrictNumber <= CornucopiaRoster::NumDistricts)
	                               ? DistrictNumber
	                               : CornucopiaRoster::ResolveDistrictNumber(TributeId);
	const FString DistStr = CornucopiaRoster::FormatDistrictLabel(SafeDistrict);
	if (bIsSpectating)
	{
		return FString::Printf(TEXT("SPECTATING  //  TRIBUTE #%02d  //  %s"), FMath::Max(0, TributeId), *DistStr);
	}
	return FString::Printf(TEXT("%s  //  TRIBUTE #%02d"), *DistStr, FMath::Max(0, TributeId));
}

FString UCornucopiaHUDWidget::FormatKillfeedEntryText(const FKillfeedEntry& Entry)
{
	const FString VictimDist = CornucopiaRoster::FormatDistrictLabel(
	    Entry.VictimDistrict > 0 ? Entry.VictimDistrict : CornucopiaRoster::ResolveDistrictNumber(Entry.VictimId));
	if (Entry.AttackerId >= 0)
	{
		const FString AttackerDist = CornucopiaRoster::FormatDistrictLabel(
		    Entry.AttackerDistrict > 0 ? Entry.AttackerDistrict
		                               : CornucopiaRoster::ResolveDistrictNumber(Entry.AttackerId));
		return FString::Printf(TEXT("#%02d [%s] ELIMINATED #%02d [%s]"), Entry.AttackerId, *AttackerDist,
		                       Entry.VictimId, *VictimDist);
	}
	const FString Cause = Entry.CauseLabel.IsEmpty() ? TEXT("ARENA ELIMINATION") : Entry.CauseLabel;
	return FString::Printf(TEXT("#%02d [%s] — %s"), Entry.VictimId, *VictimDist, *Cause);
}

FCornucopiaBleedHUDFeedback UCornucopiaHUDWidget::EvaluateBleedingHUDFeedback(const ATributeCharacter* Tribute,
                                                                              float WorldTimeSeconds)
{
	FCornucopiaBleedHUDFeedback Out;
	if (!IsValid(Tribute) || Tribute->IsDead())
	{
		return Out;
	}

	const UTributeAttributeSet* Attrs = Tribute->GetTributeAttributeSet();
	const UTributeAbilitySystemComponent* ASC = Tribute->GetTributeAbilitySystemComponent();
	const UInventoryComponent* InvComp = Tribute->GetInventoryComponent();
	if (!Attrs)
	{
		return Out;
	}

	const float BleedRate = Attrs->GetBleedRate();
	const bool bHasBleedTag = ASC && ASC->HasMatchingGameplayTag(CornucopiaTags::State_Bleeding);
	Out.BleedRate = BleedRate;
	Out.bIsBleeding = (BleedRate > KINDA_SMALL_NUMBER) || bHasBleedTag;

	if (Out.bIsBleeding)
	{
		const float EffectiveRate = FMath::Max(BleedRate, 0.5f);
		const float BleedIntensity = FMath::Clamp(EffectiveRate / 4.0f, 0.30f, 1.0f);
		const float PulseFreq = FMath::Lerp(3.2f, 7.6f, BleedIntensity);
		const float Wave = 0.5f + 0.5f * FMath::Sin(WorldTimeSeconds * PulseFreq);
		const float Pulse = 0.58f + 0.42f * FMath::Pow(Wave, 1.4f);
		Out.BleedVignetteAlpha = FMath::Clamp(BleedIntensity * Pulse, 0.15f, 1.0f);

		int32 BandageQuickSlot = INDEX_NONE;
		if (InvComp)
		{
			for (int32 s = 0; s < InvComp->GetActiveQuickSlotCapacity(); ++s)
			{
				FInventoryItemSlot SlotData;
				if (InvComp->GetQuickSlotData(s, SlotData) && SlotData.ItemId == FName(TEXT("MED_Bandage")) &&
				    SlotData.Quantity > 0)
				{
					BandageQuickSlot = s + 1;
					break;
				}
			}
		}

		if (BandageQuickSlot != INDEX_NONE)
		{
			Out.BleedAlertBannerText = FString::Printf(TEXT("BLEEDING (-%.1f HP/s) — BANDAGE / MEDICAL [%d]"),
			                                           EffectiveRate, BandageQuickSlot);
		}
		else
		{
			Out.BleedAlertBannerText =
			    FString::Printf(TEXT("BLEEDING (-%.1f HP/s) — BANDAGE / MEDICAL"), EffectiveRate);
		}
	}

	// Deeper heartbeat vignette when Health < 35%
	const float HpRatio = Attrs->GetHealth() / FMath::Max(1.0f, Attrs->GetMaxHealth());
	if (HpRatio < 0.35f)
	{
		Out.bIsLowHealth = true;
		const float LowHpSeverity = FMath::Clamp((0.35f - HpRatio) / 0.35f, 0.0f, 1.0f);
		const float BeatRateHz = FMath::Lerp(1.25f, 2.15f, LowHpSeverity);
		const float Phase = FMath::Fmod(FMath::Max(0.0f, WorldTimeSeconds) * BeatRateHz, 1.0f);
		const float Lub = FMath::Exp(-FMath::Square((Phase - 0.14f) / 0.06f));
		const float Dub = 0.72f * FMath::Exp(-FMath::Square((Phase - 0.34f) / 0.07f));
		const float Heartbeat = FMath::Clamp(0.45f + 0.55f * FMath::Max(Lub, Dub), 0.45f, 1.0f);
		Out.LowHealthHeartbeatAlpha = FMath::Clamp(LowHpSeverity * Heartbeat, 0.0f, 1.0f);
	}

	// Brief ~0.35 s red hit-flash border on combat or bleed-triggering damage
	if (ASC)
	{
		constexpr float HitFlashDurationSeconds = 0.35f;
		const float LastFlashTime =
		    FMath::Max(ASC->GetLastInterruptingDamageWorldTime(), ASC->GetLastBleedAppliedWorldTime());
		if (LastFlashTime > -50.0f)
		{
			const float FlashAge = WorldTimeSeconds - LastFlashTime;
			if (FlashAge >= 0.0f && FlashAge < HitFlashDurationSeconds)
			{
				Out.DamageFlashAlpha = FMath::Square(1.0f - (FlashAge / HitFlashDurationSeconds));
			}
		}
	}

	return Out;
}

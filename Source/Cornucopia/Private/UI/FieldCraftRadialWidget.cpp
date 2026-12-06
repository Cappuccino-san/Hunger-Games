#include "UI/FieldCraftRadialWidget.h"
#include "Character/CraftingComponent.h"
#include "Character/InventoryComponent.h"
#include "Character/TributeCharacter.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SLeafWidget.h"

namespace
{
// Ultra-dark high-contrast Cornucopia HUD palette (#000000 / #07080A)
const FLinearColor RadialBgDeep(0.008f, 0.010f, 0.014f, 0.90f);
const FLinearColor RadialBgCard(0.027f, 0.031f, 0.039f, 0.92f);
const FLinearColor RadialBgCardSelected(0.060f, 0.056f, 0.042f, 0.96f);
const FLinearColor RadialBorderSubtle(0.14f, 0.16f, 0.20f, 0.95f);
const FLinearColor RadialGold(0.79f, 0.64f, 0.29f, 1.0f);
const FLinearColor RadialTextPrimary(0.91f, 0.93f, 0.95f, 1.0f);
const FLinearColor RadialTextMuted(0.50f, 0.54f, 0.60f, 1.0f);
const FLinearColor RadialReadyGreen(0.32f, 0.72f, 0.53f, 1.0f);
const FLinearColor RadialBlockedRed(0.75f, 0.24f, 0.25f, 0.95f);

FString FormatShortIngredientName(FName ItemId)
{
	if (ItemId == FName(TEXT("MAT_ClothScrap")))
	{
		return TEXT("CLOTH");
	}
	if (ItemId == FName(TEXT("MAT_MedicinalHerb")))
	{
		return TEXT("HERB");
	}
	if (ItemId == FName(TEXT("CONS_WaterUntreated")))
	{
		return TEXT("RIVER H2O");
	}
	if (ItemId == FName(TEXT("MAT_HardwoodBranch")))
	{
		return TEXT("BRANCH");
	}
	if (ItemId == FName(TEXT("MAT_Cordage")))
	{
		return TEXT("CORD");
	}
	if (ItemId == FName(TEXT("MAT_FlintShard")))
	{
		return TEXT("FLINT");
	}
	return ItemId.ToString().ToUpper();
}

void DrawBoxWithBorder(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& AllottedGeometry,
                       const FVector2D& Pos, const FVector2D& Size, const FLinearColor& FillColor,
                       const FLinearColor& BorderColor, float BorderThickness = 1.0f)
{
	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
	FSlateDrawElement::MakeBox(OutDrawElements, LayerId,
	                           AllottedGeometry.ToPaintGeometry(Size, FSlateLayoutTransform(Pos)), WhiteBrush,
	                           ESlateDrawEffect::None, FillColor);

	if (BorderThickness > 0.0f)
	{
		TArray<FVector2D> BorderPts;
		BorderPts.Reserve(5);
		BorderPts.Add(Pos);
		BorderPts.Add(FVector2D(Pos.X + Size.X, Pos.Y));
		BorderPts.Add(FVector2D(Pos.X + Size.X, Pos.Y + Size.Y));
		BorderPts.Add(FVector2D(Pos.X, Pos.Y + Size.Y));
		BorderPts.Add(Pos);
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, AllottedGeometry.ToPaintGeometry(), BorderPts,
		                             ESlateDrawEffect::None, BorderColor, true, BorderThickness);
	}
}
} // namespace

class SFieldCraftRadialCanvas : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SFieldCraftRadialCanvas) {}
	SLATE_ARGUMENT(TWeakObjectPtr<UFieldCraftRadialWidget>, OwnerWidget)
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
		const UFieldCraftRadialWidget* Widget = OwnerWidget.Get();
		if (!Widget || !Widget->IsRadialOpen())
		{
			return LayerId;
		}

		const ATributeCharacter* Tribute = Widget->GetOwningTribute();
		const UCraftingComponent* CraftComp = Tribute ? Tribute->GetCraftingComponent() : nullptr;
		const UInventoryComponent* InvComp = Tribute ? Tribute->GetInventoryComponent() : nullptr;
		if (!Tribute || !CraftComp || !InvComp)
		{
			return LayerId;
		}

		const TArray<FNamedCraftRecipeEntry>& Recipes = CraftComp->GetAvailableRecipes();
		if (Recipes.IsEmpty())
		{
			return LayerId;
		}

		const FVector2D ViewSize = AllottedGeometry.GetLocalSize();
		const FVector2D Center = ViewSize * 0.5f;
		const FSlateFontInfo FontTitle = FCoreStyle::GetDefaultFontStyle("Mono", 11);
		const FSlateFontInfo FontSub = FCoreStyle::GetDefaultFontStyle("Mono", 9);
		const FSlateFontInfo FontMicro = FCoreStyle::GetDefaultFontStyle("Mono", 8);

		const int32 NumRecipes = Recipes.Num();
		const int32 SelectedIdx = FMath::Clamp(Widget->GetSelectedIndex(), 0, NumRecipes - 1);

		// Draw subtle circular radar ring linking the 6 radial crafting nodes
		const float RingRadius = 178.0f;
		const int32 CircleSegs = 48;
		TArray<FVector2D> OuterRingPts;
		OuterRingPts.Reserve(CircleSegs + 1);
		for (int32 s = 0; s <= CircleSegs; ++s)
		{
			const float A = (static_cast<float>(s) / static_cast<float>(CircleSegs)) * UE_TWO_PI;
			OuterRingPts.Add(Center + FVector2D(FMath::Cos(A) * RingRadius, FMath::Sin(A) * RingRadius));
		}
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), OuterRingPts,
		                             ESlateDrawEffect::None, FLinearColor(0.14f, 0.16f, 0.20f, 0.55f), true, 1.0f);

		// Draw central non-pausing hub card
		const FVector2D HubSize(224.0f, 108.0f);
		const FVector2D HubPos = Center - HubSize * 0.5f;
		DrawBoxWithBorder(OutDrawElements, LayerId + 1, AllottedGeometry, HubPos, HubSize, RadialBgDeep, RadialGold,
		                  1.5f);

		const FNamedCraftRecipeEntry& SelEntry = Recipes[SelectedIdx];
		FString SelBlocked;
		const bool bSelCanCraft = CraftComp->CanCraftRecipe(SelEntry.RecipeId, SelBlocked);
		const float SelDuration = CraftComp->GetEffectiveCraftDuration(SelEntry.RecipeId);

		auto DrawCenteredText = [&](const FString& Str, const FSlateFontInfo& Font, const FVector2D& CenterPos,
		                            const FLinearColor& Color, int32 TextLayer)
		{
			TSharedRef<FSlateFontMeasure> FontMeasure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
			const FVector2D TextSize = FontMeasure->Measure(Str, Font);
			const FVector2D DrawPos(CenterPos.X - TextSize.X * 0.5f, CenterPos.Y - TextSize.Y * 0.5f);
			FSlateDrawElement::MakeText(OutDrawElements, TextLayer,
			                            AllottedGeometry.ToPaintGeometry(TextSize, FSlateLayoutTransform(DrawPos)), Str,
			                            Font, ESlateDrawEffect::None, Color);
		};

		DrawCenteredText(TEXT("FIELD CRAFT // LIVE"), FontMicro, FVector2D(Center.X, HubPos.Y + 14.0f), RadialGold,
		                 LayerId + 3);
		DrawCenteredText(SelEntry.Row.DisplayName.ToUpper(), FontTitle, FVector2D(Center.X, HubPos.Y + 34.0f),
		                 RadialTextPrimary, LayerId + 3);

		const FString MetaLine =
		    FString::Printf(TEXT("TIME %.1fs  |  NOISE %.0fm%s"), SelDuration, SelEntry.Row.NoiseRadiusMeters,
		                    SelEntry.Row.bRequiresFireSource ? TEXT("  |  FIRE") : TEXT(""));
		DrawCenteredText(MetaLine, FontMicro, FVector2D(Center.X, HubPos.Y + 54.0f), RadialTextMuted, LayerId + 3);

		const FString StatusLine = bSelCanCraft ? TEXT("READY  [LMB / 1-6 TO CRAFT]")
		                                        : FString::Printf(TEXT("BLOCKED: %s"), *SelBlocked.ToUpper());
		DrawCenteredText(StatusLine, FontMicro, FVector2D(Center.X, HubPos.Y + 74.0f),
		                 bSelCanCraft ? RadialReadyGreen : RadialBlockedRed, LayerId + 3);
		DrawCenteredText(TEXT("[F / RMB] CLOSE  |  NON-PAUSING"), FontMicro, FVector2D(Center.X, HubPos.Y + 93.0f),
		                 FLinearColor(0.40f, 0.44f, 0.50f, 0.90f), LayerId + 3);

		// Draw 6 radial recipe cards around the ring
		const FVector2D CardSize(196.0f, 64.0f);
		const float CardOrbitX = 258.0f;
		const float CardOrbitY = 186.0f;

		for (int32 i = 0; i < NumRecipes; ++i)
		{
			const FNamedCraftRecipeEntry& Entry = Recipes[i];
			const float AngleRad = -UE_HALF_PI + (static_cast<float>(i) / static_cast<float>(NumRecipes)) * UE_TWO_PI;
			const FVector2D NodeCenter =
			    Center + FVector2D(FMath::Cos(AngleRad) * CardOrbitX, FMath::Sin(AngleRad) * CardOrbitY);
			const FVector2D CardPos = NodeCenter - CardSize * 0.5f;

			FString BlockedReason;
			const bool bCanCraft = CraftComp->CanCraftRecipe(Entry.RecipeId, BlockedReason);
			const bool bSelected = (i == SelectedIdx);
			const float EffDur = CraftComp->GetEffectiveCraftDuration(Entry.RecipeId);

			// Radial spoke connector from inner ring to selected card
			if (bSelected)
			{
				TArray<FVector2D> SpokePts;
				SpokePts.Add(Center + FVector2D(FMath::Cos(AngleRad) * 62.0f, FMath::Sin(AngleRad) * 58.0f));
				SpokePts.Add(NodeCenter);
				FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, AllottedGeometry.ToPaintGeometry(), SpokePts,
				                             ESlateDrawEffect::None, RadialGold, true, 1.5f);
			}

			const FLinearColor FillCol = bSelected ? RadialBgCardSelected : RadialBgCard;
			const FLinearColor BorderCol = bSelected ? RadialGold : (bCanCraft ? RadialReadyGreen : RadialBorderSubtle);
			DrawBoxWithBorder(OutDrawElements, LayerId + 2, AllottedGeometry, CardPos, CardSize, FillCol, BorderCol,
			                  bSelected ? 1.75f : 1.0f);

			// Keycap + Output header
			const FString HeaderStr = FString::Printf(TEXT("[%d] %s"), i + 1, *Entry.Row.DisplayName.ToUpper());
			FSlateDrawElement::MakeText(
			    OutDrawElements, LayerId + 4,
			    AllottedGeometry.ToPaintGeometry(FVector2D(CardSize.X - 12.0f, 16.0f),
			                                     FSlateLayoutTransform(CardPos + FVector2D(7.0f, 6.0f))),
			    HeaderStr.Left(25), FontSub, ESlateDrawEffect::None,
			    bSelected ? RadialGold : (bCanCraft ? RadialTextPrimary : RadialTextMuted));

			// Ingredient 1 & 2 live counts
			const int32 Have1 = InvComp->GetItemCount(Entry.Row.Ingredient1Id);
			const int32 Have2 = InvComp->GetItemCount(Entry.Row.Ingredient2Id);
			const FString IngStr =
			    FString::Printf(TEXT("%d/%d %s  %d/%d %s"), Have1, Entry.Row.Ingredient1Count,
			                    *FormatShortIngredientName(Entry.Row.Ingredient1Id), Have2, Entry.Row.Ingredient2Count,
			                    *FormatShortIngredientName(Entry.Row.Ingredient2Id));
			FSlateDrawElement::MakeText(
			    OutDrawElements, LayerId + 4,
			    AllottedGeometry.ToPaintGeometry(FVector2D(CardSize.X - 12.0f, 14.0f),
			                                     FSlateLayoutTransform(CardPos + FVector2D(7.0f, 26.0f))),
			    IngStr, FontMicro, ESlateDrawEffect::None, bCanCraft ? RadialReadyGreen : RadialTextMuted);

			// Duration + output count footer
			const FString FooterStr = FString::Printf(
			    TEXT("OUT x%d  |  %.1fs%s"), Entry.Row.OutputQuantity, EffDur,
			    Entry.Row.bRequiresFireSource
			        ? (CraftComp->HasAvailableFireSource() ? TEXT("  |  FIRE OK") : TEXT("  |  NEED FIRE/FLINT"))
			        : TEXT(""));
			FSlateDrawElement::MakeText(
			    OutDrawElements, LayerId + 4,
			    AllottedGeometry.ToPaintGeometry(FVector2D(CardSize.X - 12.0f, 14.0f),
			                                     FSlateLayoutTransform(CardPos + FVector2D(7.0f, 44.0f))),
			    FooterStr, FontMicro, ESlateDrawEffect::None,
			    (Entry.Row.bRequiresFireSource && !CraftComp->HasAvailableFireSource()) ? RadialBlockedRed
			                                                                            : RadialTextMuted);
		}

		return LayerId + 5;
	}

private:
	TWeakObjectPtr<UFieldCraftRadialWidget> OwnerWidget;
};

UFieldCraftRadialWidget::UFieldCraftRadialWidget(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UFieldCraftRadialWidget::SetOwningTribute(ATributeCharacter* InTribute)
{
	OwningTribute = InTribute;
}

void UFieldCraftRadialWidget::SetRadialOpen(bool bInOpen)
{
	bIsRadialOpen = bInOpen;
	if (bIsRadialOpen)
	{
		RadialCursorOffset = FVector2D(0.0, -48.0);
	}
}

void UFieldCraftRadialWidget::SetSelectedIndex(int32 NewIndex)
{
	int32 Count = 6;
	if (const ATributeCharacter* Tribute = OwningTribute.Get())
	{
		if (const UCraftingComponent* Craft = Tribute->GetCraftingComponent())
		{
			Count = FMath::Max(1, Craft->GetAvailableRecipes().Num());
		}
	}
	SelectedRecipeIndex = ((NewIndex % Count) + Count) % Count;
}

void UFieldCraftRadialWidget::StepSelection(int32 Delta)
{
	SetSelectedIndex(SelectedRecipeIndex + Delta);
}

void UFieldCraftRadialWidget::UpdateSelectionFromLookDelta(const FVector2D& LookDelta)
{
	if (!bIsRadialOpen || LookDelta.IsNearlyZero())
	{
		return;
	}

	// Accumulate mouse look delta onto a bounded virtual radial disc (Y inverted to screen space: mouse up = -Y)
	RadialCursorOffset.X += LookDelta.X * 14.0;
	RadialCursorOffset.Y += LookDelta.Y * 14.0;
	const double Len = RadialCursorOffset.Size();
	if (Len > 90.0)
	{
		RadialCursorOffset = (RadialCursorOffset / Len) * 90.0;
	}
	if (Len < 16.0)
	{
		return;
	}

	int32 NumRecipes = 6;
	if (const ATributeCharacter* Tribute = OwningTribute.Get())
	{
		if (const UCraftingComponent* Craft = Tribute->GetCraftingComponent())
		{
			NumRecipes = FMath::Max(1, Craft->GetAvailableRecipes().Num());
		}
	}

	// Map angle starting at -PI/2 (top) clockwise into [0, NumRecipes - 1]
	double Angle = FMath::Atan2(RadialCursorOffset.Y, RadialCursorOffset.X) + UE_DOUBLE_HALF_PI;
	while (Angle < 0.0)
	{
		Angle += UE_DOUBLE_TWO_PI;
	}
	const double SectorAngle = UE_DOUBLE_TWO_PI / static_cast<double>(NumRecipes);
	const int32 Sector = FMath::FloorToInt((Angle + SectorAngle * 0.5) / SectorAngle) % NumRecipes;
	SelectedRecipeIndex = FMath::Clamp(Sector, 0, NumRecipes - 1);
}

bool UFieldCraftRadialWidget::ConfirmSelectedRecipe()
{
	ATributeCharacter* Tribute = OwningTribute.Get();
	UCraftingComponent* Craft = Tribute ? Tribute->GetCraftingComponent() : nullptr;
	if (!Craft)
	{
		SetRadialOpen(false);
		return false;
	}

	const bool bStarted = Craft->StartCraftingByIndex(SelectedRecipeIndex);
	SetRadialOpen(false);
	return bStarted;
}

bool UFieldCraftRadialWidget::SelectAndCraftIndex(int32 RecipeIndex)
{
	SetSelectedIndex(RecipeIndex);
	return ConfirmSelectedRecipe();
}

TSharedRef<SWidget> UFieldCraftRadialWidget::RebuildWidget()
{
	RadialCanvas = SNew(SFieldCraftRadialCanvas).OwnerWidget(this);
	return RadialCanvas.ToSharedRef();
}

void UFieldCraftRadialWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	RadialCanvas.Reset();
}

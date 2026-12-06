#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "FieldCraftRadialWidget.generated.h"

class ATributeCharacter;
class SFieldCraftRadialCanvas;

/**
 * Non-Pausing Radial Field Crafting Overlay (§1.1 / [M2.04]):
 *  - Ultra-dark high-contrast (#000000 / #07080A) tabular monospace 6-wedge radial selector for DT_CraftRecipes.
 *  - Strictly non-pausing: tribute keeps moving and remains vulnerable while selecting or crafting.
 *  - Supports mouse-delta directional selection, 1-6 direct selection, and LMB / E confirm.
 */
UCLASS()
class CORNUCOPIA_API UFieldCraftRadialWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFieldCraftRadialWidget(const FObjectInitializer& ObjectInitializer);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|UI")
	void SetOwningTribute(ATributeCharacter* InTribute);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|UI")
	void SetRadialOpen(bool bInOpen);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|UI")
	bool IsRadialOpen() const { return bIsRadialOpen; }

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|UI")
	void SetSelectedIndex(int32 NewIndex);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|UI")
	int32 GetSelectedIndex() const { return SelectedRecipeIndex; }

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|UI")
	void StepSelection(int32 Delta);

	/** Updates selected radial wedge from non-pausing mouse look delta while wheel is open. */
	void UpdateSelectionFromLookDelta(const FVector2D& LookDelta);

	/** Starts crafting the currently highlighted recipe and closes the radial overlay. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|UI")
	bool ConfirmSelectedRecipe();

	/** Directly selects and starts crafting recipe index (0..5) and closes the radial overlay. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|UI")
	bool SelectAndCraftIndex(int32 RecipeIndex);

	ATributeCharacter* GetOwningTribute() const { return OwningTribute.Get(); }
	FVector2D GetRadialCursorOffset() const { return RadialCursorOffset; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

private:
	TWeakObjectPtr<ATributeCharacter> OwningTribute;
	TSharedPtr<SFieldCraftRadialCanvas> RadialCanvas;

	bool bIsRadialOpen = false;
	int32 SelectedRecipeIndex = 0;
	FVector2D RadialCursorOffset = FVector2D(0.0, -40.0);
};

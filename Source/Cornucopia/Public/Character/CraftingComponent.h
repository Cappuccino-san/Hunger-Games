#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Data/CornucopiaDataRows.h"
#include "CraftingComponent.generated.h"

class ATributeCharacter;
class UDataTable;
class UGA_FieldCraft;
class UInventoryComponent;

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FNamedCraftRecipeEntry
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Crafting")
	FName RecipeId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Crafting")
	FCraftRecipeRow Row;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnFieldCraftStarted, FName, RecipeId, float, EffectiveDurationSeconds);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnFieldCraftCompleted, FName, RecipeId, FName, OutputItemId, int32,
                                               OutputQuantity);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnFieldCraftCancelled, FName, RecipeId, FString, Reason);

/**
 * Real-time non-pausing Field Crafting Component (§1.1 / §2.5 / [M2.04]):
 *  - Loads all 6 recipes from /Game/Cornucopia/Data/DT_CraftRecipes with Data/Tables/DT_CraftRecipes.csv & C++
 * fallback.
 *  - Evaluates ingredient availability & fire-source requirements against owner's UInventoryComponent.
 *  - Scales craft duration by UTributeAttributeSet::CraftDurationScale (clamped [0.85, 1.15] for TOK_WovenCord).
 *  - Coordinates with UGA_FieldCraft (State.Crafting) and cancels cleanly on sprint, dodge, or incoming damage.
 */
UCLASS(ClassGroup = (Cornucopia), meta = (BlueprintSpawnableComponent))
class CORNUCOPIA_API UCraftingComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCraftingComponent();

	virtual void BeginPlay() override;

	/** Loads all DT_CraftRecipes rows in canonical deterministic order (DataTable -> CSV -> C++ fallback). */
	static void LoadAllRecipes(TArray<FNamedCraftRecipeEntry>& OutRecipes);

	/** Resolves a recipe by canonical RecipeId or friendly alias (e.g. Bandage, BoiledWater, Snare, Spear, Arrows). */
	static bool ResolveRecipe(FName QueryRecipeId, FNamedCraftRecipeEntry& OutEntry);

	/** Returns all cached craft recipes for radial UI display and AI crafting decisions. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Crafting")
	const TArray<FNamedCraftRecipeEntry>& GetAvailableRecipes() const;

	/** Checks whether the owning tribute currently satisfies ingredients & fire-source requirements for RecipeId. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Crafting")
	bool CanCraftRecipe(FName RecipeId, FString& OutBlockedReason) const;

	/** Computes effective craft duration (s) scaled by UTributeAttributeSet::CraftDurationScale [0.85, 1.15]. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Crafting")
	float GetEffectiveCraftDuration(FName RecipeId) const;

	/** Returns true if a fire source is available (nearby fire warmth OR flint striker in inventory). */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Crafting")
	bool HasAvailableFireSource() const;

	/** Requests non-pausing real-time crafting via UGA_FieldCraft. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Crafting")
	bool StartCraftingRecipe(FName QueryRecipeId);

	/** Requests crafting by radial wheel index (0..N-1). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Crafting")
	bool StartCraftingByIndex(int32 RecipeIndex);

	/** Cancels any active craft cleanly without consuming ingredients. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Crafting")
	void CancelCrafting(const FString& Reason = TEXT("Cancelled"));

	// --- Runtime State Getters (for HUD / Radial Overlay / Anim) ---
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Crafting")
	bool IsCrafting() const { return bIsCrafting; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Crafting")
	FName GetActiveRecipeId() const { return ActiveRecipeId; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Crafting")
	const FCraftRecipeRow& GetActiveRecipeRow() const { return ActiveRecipeRow; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Crafting")
	float GetCraftProgress() const
	{
		return (bIsCrafting && ActiveCraftDuration > KINDA_SMALL_NUMBER)
		           ? FMath::Clamp(ActiveCraftElapsed / ActiveCraftDuration, 0.0f, 1.0f)
		           : 0.0f;
	}

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Crafting")
	float GetCraftRemainingSeconds() const
	{
		return bIsCrafting ? FMath::Max(0.0f, ActiveCraftDuration - ActiveCraftElapsed) : 0.0f;
	}

	// Internal coordination with UGA_FieldCraft
	FName PeekPendingRecipeId() const { return PendingRecipeId; }
	FName ConsumePendingRecipeId();
	void NotifyAbilityCraftStarted(UGA_FieldCraft* InAbility, const FNamedCraftRecipeEntry& Entry,
	                               float EffectiveDurationSec);
	void NotifyAbilityCraftTick(float ElapsedSeconds, float TotalDurationSeconds);
	void NotifyAbilityCraftCompleted(const FNamedCraftRecipeEntry& Entry);
	void NotifyAbilityCraftCancelled(const FString& Reason);

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|Crafting")
	FOnFieldCraftStarted OnCraftStarted;

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|Crafting")
	FOnFieldCraftCompleted OnCraftCompleted;

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|Crafting")
	FOnFieldCraftCancelled OnCraftCancelled;

private:
	ATributeCharacter* GetOwnerTribute() const;
	UInventoryComponent* GetOwnerInventory() const;
	void EnsureRecipesLoaded() const;

	mutable TArray<FNamedCraftRecipeEntry> CachedRecipes;
	mutable bool bRecipesLoaded = false;

	TWeakObjectPtr<UGA_FieldCraft> ActiveCraftAbility;
	FName PendingRecipeId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Crafting",
	          meta = (AllowPrivateAccess = "true"))
	bool bIsCrafting = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Crafting",
	          meta = (AllowPrivateAccess = "true"))
	FName ActiveRecipeId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Crafting",
	          meta = (AllowPrivateAccess = "true"))
	FCraftRecipeRow ActiveRecipeRow;

	float ActiveCraftElapsed = 0.0f;
	float ActiveCraftDuration = 0.0f;
};

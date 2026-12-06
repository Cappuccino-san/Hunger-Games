#include "Character/CraftingComponent.h"
#include "Character/InventoryComponent.h"
#include "Character/TributeCharacter.h"
#include "Core/CornucopiaModule.h"
#include "Engine/DataTable.h"
#include "GAS/Abilities/GA_FieldCraft.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"

namespace
{
struct FFallbackRecipeDef
{
	const TCHAR* Id;
	const TCHAR* DisplayName;
	const TCHAR* OutputItemId;
	int32 OutputQuantity;
	const TCHAR* Ingredient1Id;
	int32 Ingredient1Count;
	const TCHAR* Ingredient2Id;
	int32 Ingredient2Count;
	float CraftDurationSeconds;
	bool bRequiresFireSource;
	float NoiseRadiusMeters;
};

// Verbatim mirror of all 6 rows in Data/Tables/DT_CraftRecipes.csv
const FFallbackRecipeDef GFallbackCraftRecipes[] = {
    {TEXT("RCP_Bandage"), TEXT("Field Cloth Bandage"), TEXT("MED_Bandage"), 1, TEXT("MAT_ClothScrap"), 2,
     TEXT("MAT_MedicinalHerb"), 1, 2.5f, false, 4.0f},
    {TEXT("RCP_BoiledWater"), TEXT("Boiled Purified Water"), TEXT("CONS_WaterPurified"), 1, TEXT("CONS_WaterUntreated"),
     1, TEXT("MAT_HardwoodBranch"), 1, 4.5f, true, 10.0f},
    {TEXT("RCP_SnareTrap"), TEXT("Improvised Snare Trap"), TEXT("TRAP_Snare"), 1, TEXT("MAT_Cordage"), 2,
     TEXT("MAT_HardwoodBranch"), 1, 3.5f, false, 7.0f},
    {TEXT("RCP_ImprovisedSpear"), TEXT("Improvised Wooden Spear"), TEXT("WPN_ImprovisedSpear"), 1,
     TEXT("MAT_HardwoodBranch"), 1, TEXT("MAT_FlintShard"), 1, 4.0f, false, 9.0f},
    {TEXT("RCP_Arrows"), TEXT("Field Broadhead Arrows"), TEXT("AMMO_Arrow"), 3, TEXT("MAT_HardwoodBranch"), 1,
     TEXT("MAT_FlintShard"), 2, 3.5f, false, 7.5f},
    {TEXT("RCP_HerbAntidote"), TEXT("Crushed Bitterroot Poultice"), TEXT("MED_AntidoteVial"), 1,
     TEXT("MAT_MedicinalHerb"), 2, TEXT("MAT_ClothScrap"), 1, 3.0f, false, 4.5f},
};

FName NormalizeRecipeAlias(FName QueryId)
{
	const FString Lower = QueryId.ToString().TrimStartAndEnd().ToLower();
	if (Lower == TEXT("bandage") || Lower == TEXT("med_bandage"))
	{
		return FName(TEXT("RCP_Bandage"));
	}
	if (Lower == TEXT("water") || Lower == TEXT("boiledwater") || Lower == TEXT("boil"))
	{
		return FName(TEXT("RCP_BoiledWater"));
	}
	if (Lower == TEXT("snare") || Lower == TEXT("trap") || Lower == TEXT("snaretrap"))
	{
		return FName(TEXT("RCP_SnareTrap"));
	}
	if (Lower == TEXT("spear") || Lower == TEXT("improvisedspear") || Lower == TEXT("woodenspear"))
	{
		return FName(TEXT("RCP_ImprovisedSpear"));
	}
	if (Lower == TEXT("arrows") || Lower == TEXT("arrow"))
	{
		return FName(TEXT("RCP_Arrows"));
	}
	if (Lower == TEXT("antidote") || Lower == TEXT("poultice") || Lower == TEXT("herbantidote"))
	{
		return FName(TEXT("RCP_HerbAntidote"));
	}
	return QueryId;
}

bool TryParseCraftRecipesCsv(TArray<FNamedCraftRecipeEntry>& OutRecipes)
{
	const FString CsvPath = FPaths::Combine(FPaths::ProjectDir(), TEXT("Data/Tables/DT_CraftRecipes.csv"));
	TArray<FString> Lines;
	if (!FFileHelper::LoadFileToStringArray(Lines, *CsvPath) || Lines.Num() < 2)
	{
		return false;
	}

	for (int32 LineIdx = 1; LineIdx < Lines.Num(); ++LineIdx)
	{
		const FString Trimmed = Lines[LineIdx].TrimStartAndEnd();
		if (Trimmed.IsEmpty())
		{
			continue;
		}
		TArray<FString> Cols;
		Trimmed.ParseIntoArray(Cols, TEXT(","), false);
		if (Cols.Num() < 11)
		{
			continue;
		}

		FNamedCraftRecipeEntry Entry;
		Entry.RecipeId = FName(*Cols[0].TrimStartAndEnd());
		Entry.Row.DisplayName = Cols[1].TrimStartAndEnd();
		Entry.Row.OutputItemId = FName(*Cols[2].TrimStartAndEnd());
		Entry.Row.OutputQuantity = FMath::Max(1, FCString::Atoi(*Cols[3]));
		Entry.Row.Ingredient1Id = FName(*Cols[4].TrimStartAndEnd());
		Entry.Row.Ingredient1Count = FMath::Max(0, FCString::Atoi(*Cols[5]));
		Entry.Row.Ingredient2Id = FName(*Cols[6].TrimStartAndEnd());
		Entry.Row.Ingredient2Count = FMath::Max(0, FCString::Atoi(*Cols[7]));
		Entry.Row.CraftDurationSeconds = FMath::Max(0.25f, FCString::Atof(*Cols[8]));
		Entry.Row.bRequiresFireSource = Cols[9].TrimStartAndEnd().Equals(TEXT("True"), ESearchCase::IgnoreCase);
		Entry.Row.NoiseRadiusMeters = FMath::Max(0.0f, FCString::Atof(*Cols[10]));
		OutRecipes.Add(Entry);
	}

	return !OutRecipes.IsEmpty();
}
} // namespace

UCraftingComponent::UCraftingComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UCraftingComponent::BeginPlay()
{
	Super::BeginPlay();
	EnsureRecipesLoaded();
}

void UCraftingComponent::LoadAllRecipes(TArray<FNamedCraftRecipeEntry>& OutRecipes)
{
	OutRecipes.Reset();

	// 1. Authoritative UDataTable asset (/Game/Cornucopia/Data/DT_CraftRecipes)
	static const FSoftObjectPath RecipeTablePath(TEXT("/Game/Cornucopia/Data/DT_CraftRecipes.DT_CraftRecipes"));
	if (FPackageName::DoesPackageExist(RecipeTablePath.GetLongPackageName()))
	{
		if (const UDataTable* RecipeTable = Cast<UDataTable>(RecipeTablePath.TryLoad()))
		{
			for (const FName& RowName : RecipeTable->GetRowNames())
			{
				if (const FCraftRecipeRow* Row = RecipeTable->FindRow<FCraftRecipeRow>(RowName, TEXT("LoadAllRecipes")))
				{
					FNamedCraftRecipeEntry Entry;
					Entry.RecipeId = RowName;
					Entry.Row = *Row;
					OutRecipes.Add(Entry);
				}
			}
			if (!OutRecipes.IsEmpty())
			{
				return;
			}
		}
	}

	// 2. Raw CSV fallback (Data/Tables/DT_CraftRecipes.csv)
	if (TryParseCraftRecipesCsv(OutRecipes))
	{
		return;
	}

	// 3. Deterministic verbatim C++ fallback
	for (const FFallbackRecipeDef& Def : GFallbackCraftRecipes)
	{
		FNamedCraftRecipeEntry Entry;
		Entry.RecipeId = FName(Def.Id);
		Entry.Row.DisplayName = Def.DisplayName;
		Entry.Row.OutputItemId = FName(Def.OutputItemId);
		Entry.Row.OutputQuantity = Def.OutputQuantity;
		Entry.Row.Ingredient1Id = FName(Def.Ingredient1Id);
		Entry.Row.Ingredient1Count = Def.Ingredient1Count;
		Entry.Row.Ingredient2Id = FName(Def.Ingredient2Id);
		Entry.Row.Ingredient2Count = Def.Ingredient2Count;
		Entry.Row.CraftDurationSeconds = Def.CraftDurationSeconds;
		Entry.Row.bRequiresFireSource = Def.bRequiresFireSource;
		Entry.Row.NoiseRadiusMeters = Def.NoiseRadiusMeters;
		OutRecipes.Add(Entry);
	}
}

bool UCraftingComponent::ResolveRecipe(FName QueryRecipeId, FNamedCraftRecipeEntry& OutEntry)
{
	OutEntry = FNamedCraftRecipeEntry{};
	if (QueryRecipeId.IsNone())
	{
		return false;
	}

	const FName Normalized = NormalizeRecipeAlias(QueryRecipeId);
	TArray<FNamedCraftRecipeEntry> AllRecipes;
	LoadAllRecipes(AllRecipes);

	const FString TargetLower = Normalized.ToString().ToLower();
	for (const FNamedCraftRecipeEntry& Entry : AllRecipes)
	{
		if (Entry.RecipeId == Normalized || Entry.RecipeId.ToString().ToLower() == TargetLower)
		{
			OutEntry = Entry;
			return true;
		}
	}

	return false;
}

void UCraftingComponent::EnsureRecipesLoaded() const
{
	if (!bRecipesLoaded)
	{
		LoadAllRecipes(CachedRecipes);
		bRecipesLoaded = true;
	}
}

const TArray<FNamedCraftRecipeEntry>& UCraftingComponent::GetAvailableRecipes() const
{
	EnsureRecipesLoaded();
	return CachedRecipes;
}

ATributeCharacter* UCraftingComponent::GetOwnerTribute() const
{
	return Cast<ATributeCharacter>(GetOwner());
}

UInventoryComponent* UCraftingComponent::GetOwnerInventory() const
{
	const ATributeCharacter* Tribute = GetOwnerTribute();
	return Tribute ? Tribute->GetInventoryComponent() : nullptr;
}

bool UCraftingComponent::HasAvailableFireSource() const
{
	const ATributeCharacter* Tribute = GetOwnerTribute();
	if (!Tribute)
	{
		return false;
	}
	if (const UTributeAbilitySystemComponent* ASC = Tribute->GetTributeAbilitySystemComponent())
	{
		if (ASC->GetFireProximityThermalModC() > 0.5f)
		{
			return true;
		}
	}
	// Allow field flint-striker spark ignition when carrying MAT_FlintShard (keeps Boiled Water craftable before M3
	// campfires)
	if (const UInventoryComponent* Inv = Tribute->GetInventoryComponent())
	{
		if (Inv->HasItem(FName(TEXT("MAT_FlintShard")), 1))
		{
			return true;
		}
	}
	return false;
}

bool UCraftingComponent::CanCraftRecipe(FName RecipeId, FString& OutBlockedReason) const
{
	OutBlockedReason.Reset();

	FNamedCraftRecipeEntry Entry;
	if (!ResolveRecipe(RecipeId, Entry))
	{
		OutBlockedReason = TEXT("Unknown recipe");
		return false;
	}

	const ATributeCharacter* Tribute = GetOwnerTribute();
	const UInventoryComponent* Inv = GetOwnerInventory();
	if (!Tribute || !Inv)
	{
		OutBlockedReason = TEXT("No inventory");
		return false;
	}
	if (Tribute->IsDead() || Tribute->IsPodiumLocked())
	{
		OutBlockedReason = TEXT("Locked");
		return false;
	}

	if (!Entry.Row.Ingredient1Id.IsNone() && Entry.Row.Ingredient1Count > 0)
	{
		const int32 Have1 = Inv->GetItemCount(Entry.Row.Ingredient1Id);
		if (Have1 < Entry.Row.Ingredient1Count)
		{
			OutBlockedReason = FString::Printf(TEXT("Need %s (%d/%d)"), *Entry.Row.Ingredient1Id.ToString(), Have1,
			                                   Entry.Row.Ingredient1Count);
			return false;
		}
	}

	if (!Entry.Row.Ingredient2Id.IsNone() && Entry.Row.Ingredient2Count > 0)
	{
		const int32 Have2 = Inv->GetItemCount(Entry.Row.Ingredient2Id);
		if (Have2 < Entry.Row.Ingredient2Count)
		{
			OutBlockedReason = FString::Printf(TEXT("Need %s (%d/%d)"), *Entry.Row.Ingredient2Id.ToString(), Have2,
			                                   Entry.Row.Ingredient2Count);
			return false;
		}
	}

	if (Entry.Row.bRequiresFireSource && !HasAvailableFireSource())
	{
		OutBlockedReason = TEXT("Requires Fire or Flint Shard");
		return false;
	}

	return true;
}

float UCraftingComponent::GetEffectiveCraftDuration(FName RecipeId) const
{
	FNamedCraftRecipeEntry Entry;
	if (!ResolveRecipe(RecipeId, Entry))
	{
		return 3.0f;
	}

	float Scale = 1.0f;
	if (const ATributeCharacter* Tribute = GetOwnerTribute())
	{
		if (const UTributeAttributeSet* Attrs = Tribute->GetTributeAttributeSet())
		{
			Scale = FMath::Clamp(Attrs->GetCraftDurationScale(), UTributeAttributeSet::MinTokenScalar,
			                     UTributeAttributeSet::MaxTokenScalar);
		}
	}

	return FMath::Max(0.25f, Entry.Row.CraftDurationSeconds * Scale);
}

bool UCraftingComponent::StartCraftingRecipe(FName QueryRecipeId)
{
	ATributeCharacter* Tribute = GetOwnerTribute();
	UTributeAbilitySystemComponent* ASC = Tribute ? Tribute->GetTributeAbilitySystemComponent() : nullptr;
	if (!Tribute || !ASC || Tribute->IsDead() || Tribute->IsPodiumLocked())
	{
		return false;
	}

	FNamedCraftRecipeEntry Entry;
	if (!ResolveRecipe(QueryRecipeId, Entry))
	{
		return false;
	}

	FString BlockedReason;
	if (!CanCraftRecipe(Entry.RecipeId, BlockedReason))
	{
		Tribute->SetLastCombatEventSummary(
		    FString::Printf(TEXT("CANNOT CRAFT %s: %s"), *Entry.Row.DisplayName, *BlockedReason));
		return false;
	}

	if (bIsCrafting)
	{
		CancelCrafting(TEXT("Switched recipe"));
	}

	PendingRecipeId = Entry.RecipeId;
	const bool bActivated = ASC->TryActivateAbilityByClass(UGA_FieldCraft::StaticClass());
	if (!bActivated)
	{
		PendingRecipeId = NAME_None;
	}
	return bActivated;
}

bool UCraftingComponent::StartCraftingByIndex(int32 RecipeIndex)
{
	EnsureRecipesLoaded();
	if (!CachedRecipes.IsValidIndex(RecipeIndex))
	{
		return false;
	}
	return StartCraftingRecipe(CachedRecipes[RecipeIndex].RecipeId);
}

void UCraftingComponent::CancelCrafting(const FString& Reason)
{
	if (UGA_FieldCraft* Ability = ActiveCraftAbility.Get())
	{
		Ability->CancelFieldCraft(Reason);
		return;
	}

	if (bIsCrafting)
	{
		NotifyAbilityCraftCancelled(Reason);
	}
}

FName UCraftingComponent::ConsumePendingRecipeId()
{
	const FName Out = PendingRecipeId;
	PendingRecipeId = NAME_None;
	return Out;
}

void UCraftingComponent::NotifyAbilityCraftStarted(UGA_FieldCraft* InAbility, const FNamedCraftRecipeEntry& Entry,
                                                   float EffectiveDurationSec)
{
	ActiveCraftAbility = InAbility;
	bIsCrafting = true;
	ActiveRecipeId = Entry.RecipeId;
	ActiveRecipeRow = Entry.Row;
	ActiveCraftElapsed = 0.0f;
	ActiveCraftDuration = FMath::Max(0.1f, EffectiveDurationSec);

	OnCraftStarted.Broadcast(ActiveRecipeId, ActiveCraftDuration);
}

void UCraftingComponent::NotifyAbilityCraftTick(float ElapsedSeconds, float TotalDurationSeconds)
{
	ActiveCraftElapsed = FMath::Max(0.0f, ElapsedSeconds);
	ActiveCraftDuration = FMath::Max(0.1f, TotalDurationSeconds);
}

void UCraftingComponent::NotifyAbilityCraftCompleted(const FNamedCraftRecipeEntry& Entry)
{
	bIsCrafting = false;
	ActiveCraftAbility.Reset();
	ActiveRecipeId = NAME_None;
	ActiveCraftElapsed = 0.0f;
	ActiveCraftDuration = 0.0f;

	OnCraftCompleted.Broadcast(Entry.RecipeId, Entry.Row.OutputItemId, Entry.Row.OutputQuantity);
}

void UCraftingComponent::NotifyAbilityCraftCancelled(const FString& Reason)
{
	const FName CancelledId = ActiveRecipeId;
	bIsCrafting = false;
	ActiveCraftAbility.Reset();
	ActiveRecipeId = NAME_None;
	ActiveCraftElapsed = 0.0f;
	ActiveCraftDuration = 0.0f;

	if (!CancelledId.IsNone())
	{
		OnCraftCancelled.Broadcast(CancelledId, Reason);
	}
}

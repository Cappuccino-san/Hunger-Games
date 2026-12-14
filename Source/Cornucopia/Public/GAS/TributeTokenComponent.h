#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Data/CornucopiaDataRows.h"
#include "GameplayEffectTypes.h"
#include "GameplayTagContainer.h"
#include "TributeTokenComponent.generated.h"

class UDataTable;
class UDynamicMeshComponent;
class UGameplayEffect;
class UMaterialInstanceDynamic;
class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UTributeAbilitySystemComponent;
class UTributeAttributeSet;

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FNamedTributeTokenEntry
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Tokens")
	FName TokenId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Tokens")
	FTributeTokenRow Row;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnTributeTokenChanged, FName, TokenId, FGameplayTag, TokenTag);

/**
 * Manages the equipped Tribute Token for an ATributeCharacter (§1.1 / §1.5 Failure Mode #5 / [M2.02]):
 *  - Loads DT_TributeTokens (sorted deterministically with CSV / hardcoded fallback matching DT_TributeTokens.csv).
 *  - Builds and applies a single infinite-duration passive UGameplayEffect configured with
 *    EGameplayEffectStackingType::AggregateBySource, StackLimitCount = 1, and strict [0.85, 1.15] (5%-15%) bounds.
 *  - Enforces runtime assert TokenTagCount == 0 before applying via ApplyToken() and registers the handle through
 *    UTributeAbilitySystemComponent::RegisterActiveTokenEffect().
 *  - Attaches a lightweight socketed diegetic charm/emblem mesh to the character (SkeletalMesh socket, standard
 *    mannequin bone fallback, or FallbackBodyMesh anatomical anchor) with zero missing-socket warnings.
 */
UCLASS(ClassGroup = (Cornucopia), meta = (BlueprintSpawnableComponent))
class CORNUCOPIA_API UTributeTokenComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	static constexpr float MinModifierAbsMagnitude = 0.05f;
	static constexpr float MaxModifierAbsMagnitude = 0.15f;
	static constexpr float MinTokenScalarBound = 0.85f;
	static constexpr float MaxTokenScalarBound = 1.15f;

	UTributeTokenComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/**
	 * Loads all Tribute Tokens from OverrideTable, /Game/Cornucopia/Data/DT_TributeTokens,
	 * Data/Tables/DT_TributeTokens.csv, or deterministic C++ fallback — always sorted lexicographically by TokenId for
	 * bit-identical RNG selection.
	 */
	static void LoadAllTokenEntries(const UDataTable* OverrideTable, TArray<FNamedTributeTokenEntry>& OutEntries);

	/** Resolves a canonical RowName, short token name, or Token.* tag string into its sorted catalog entry. */
	static bool ResolveTokenEntry(FName QueryTokenId, const UDataTable* OverrideTable,
	                              FNamedTributeTokenEntry& OutEntry);

	/** Clamps raw CSV ModifierMagnitude into strict 5%-15% signed delta and converts Multiply op into [0.85, 1.15]
	 * scalar. */
	static float ComputeClampedModifierScalar(FName ModifierOp, float RawMagnitude);

	/** Clamps raw CSV ModifierMagnitude into strict [0.05, 0.15] magnitude preserving sign. */
	static float ComputeClampedSignedDelta(float RawMagnitude);

	/** Returns all 8 sorted Tribute Token entries for pre-match UI selection and deterministic AI rolls. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Tokens")
	static TArray<FNamedTributeTokenEntry> GetAvailableTokens();

	/**
	 * Applies a Tribute Token's bounded passive GE + Token.* tag + diegetic charm.
	 * Enforces §1.5 Failure Mode #5: asserts TokenTagCount == 0 before applying and refuses duplicate stacking.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Tokens")
	bool ApplyToken(FName TokenRowName);

	/**
	 * Replaces any currently equipped token cleanly (calls RemoveEquippedToken() first so TokenTagCount == 0,
	 * then calls ApplyToken()). Intended for pre-match selection and PIE debug token switching.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Tokens")
	bool EquipToken(FName TokenRowName);

	/** Removes the active token GE, clears its Token.* tag, and removes the diegetic charm visual. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Tokens")
	void RemoveEquippedToken();

	/** Deterministically rolls and equips a token using UCornucopiaRNGSubsystem's isolated Tokens channel. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Tokens")
	bool RollAndEquipSeededToken();

	/** Re-attaches the diegetic charm after character mesh hydration (GASP / TutorialTPP / FallbackBodyMesh). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Tokens")
	void RefreshCharmAttachment();

	// --- Inspection & Telemetry Getters ---
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Tokens")
	bool HasEquippedToken() const { return !EquippedTokenId.IsNone() && ActiveTokenEffectHandle.IsValid(); }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Tokens")
	FName GetEquippedTokenId() const { return EquippedTokenId; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Tokens")
	FGameplayTag GetEquippedTokenTag() const { return EquippedTokenRow.TokenTag; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Tokens")
	const FTributeTokenRow& GetEquippedTokenRow() const { return EquippedTokenRow; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Tokens")
	float GetAppliedModifierScalar() const { return AppliedModifierScalar; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Tokens")
	int32 GetActiveTokenStackCount() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Tokens")
	FName GetResolvedCharmAttachSocket() const { return ResolvedCharmAttachSocket; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Tokens")
	bool IsCharmVisualAttached() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Tokens")
	int32 GetCharmTriangleCount() const { return LastCharmTriangleCount; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Tokens")
	FVector GetCharmRelativeOffset() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Tokens")
	USceneComponent* GetCharmComponent() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Debug")
	FString FormatTokenSummary() const;

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|Tokens")
	FOnTributeTokenChanged OnTokenChanged;

protected:
	/** Optional DataTable override; defaults to /Game/Cornucopia/Data/DT_TributeTokens with deterministic CSV fallback.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Tokens")
	TObjectPtr<UDataTable> TokensDataTable;

	/** Optional authored static mesh overrides per TokenId (fallback is procedural diegetic emblem geometry). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Tokens")
	TMap<FName, TSoftObjectPtr<UStaticMesh>> TokenCharmMeshOverrides;

private:
	UTributeAbilitySystemComponent* ResolveOwnerASC() const;
	const UTributeAttributeSet* ResolveOwnerAttributeSet() const;
	UGameplayEffect* BuildPassiveTokenGameplayEffect(FName TokenId, const FTributeTokenRow& Row,
	                                                 const FGameplayAttribute& TargetAttr, float ClampedScalar,
	                                                 float ClampedDelta);
	void CreateOrUpdateCharmVisual();
	void AttachCharmComponent(USceneComponent* CharmComp);
	void DestroyCharmVisuals();
	void BuildProceduralCharmMesh(UDynamicMeshComponent* TargetMesh, FName TokenId);

	UPROPERTY(Transient)
	TObjectPtr<UGameplayEffect> ActiveTokenEffectTemplate;

	UPROPERTY(Transient)
	TObjectPtr<UDynamicMeshComponent> ProceduralCharmMesh;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> OverrideCharmStaticMesh;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CharmPrimaryMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CharmAccentMaterial;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Tokens", meta = (AllowPrivateAccess = "true"))
	FName EquippedTokenId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Tokens", meta = (AllowPrivateAccess = "true"))
	FTributeTokenRow EquippedTokenRow;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Tokens", meta = (AllowPrivateAccess = "true"))
	float AppliedModifierScalar = 1.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Tokens", meta = (AllowPrivateAccess = "true"))
	FName ResolvedCharmAttachSocket = NAME_None;

	int32 LastCharmTriangleCount = 0;

	FActiveGameplayEffectHandle ActiveTokenEffectHandle;
};

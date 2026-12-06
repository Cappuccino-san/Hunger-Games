#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "Core/CornucopiaTypes.h"
#include "CornucopiaGameMode.generated.h"

class ACornucopiaGenerator;
class UArenaWaypointGraph;

UCLASS()
class CORNUCOPIA_API ACornucopiaGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ACornucopiaGameMode();

	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void StartPlay() override;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Match")
	const FMatchConfiguration& GetMatchConfig() const { return MatchConfig; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	ACornucopiaGenerator* GetCornucopiaGenerator() const { return CornucopiaGenerator; }

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Rendering")
	void ApplyRenderTierPreset(ERenderTierPreset TierPreset);

private:
	UFUNCTION()
	void HandleArenaReady(const FString& ArenaLayoutHash, UArenaWaypointGraph* WaypointGraph);

	UFUNCTION()
	void HandleCornucopiaGenerated(const FString& ArchetypeRowName, const FString& LootManifestHash,
	                               int32 SpawnedLootCount);

	FMatchConfiguration MatchConfig;

	UPROPERTY(Transient)
	TObjectPtr<ACornucopiaGenerator> CornucopiaGenerator;

	FString CachedArenaLayoutHash;
};

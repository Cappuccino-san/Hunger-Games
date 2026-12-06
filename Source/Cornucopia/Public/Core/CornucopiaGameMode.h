#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "Core/CornucopiaTypes.h"
#include "CornucopiaGameMode.generated.h"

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

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Rendering")
	void ApplyRenderTierPreset(ERenderTierPreset TierPreset);

private:
	FMatchConfiguration MatchConfig;
};

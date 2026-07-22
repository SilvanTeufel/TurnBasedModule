// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TBSTurnTransitionWidget.generated.h"

class UTextBlock;

/**
 * Full-screen overlay shown briefly when the turn changes, displaying "YOUR TURN" or
 * "TEAM X TURN". The C++ layer supplies the text and team context, drives an optional bound
 * TextBlock directly, and auto-hides after DisplayDuration so it never gets stuck on screen.
 */
UCLASS()
class TURNBASEDMODULE_API UTBSTurnTransitionWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	/**
	 * Drive the overlay for a turn that just started. Caches the team context, updates the (bound)
	 * text, shows the overlay, fires the Blueprint hooks (OnTurnChanged + PlayTransitionAnimation),
	 * and schedules an auto-hide.
	 */
	UFUNCTION(BlueprintCallable, Category = "TBS")
	void ShowForTeam(int32 TeamId, bool bIsLocalPlayersTurn);

	// How long the overlay stays visible before auto-hiding (seconds). 0 = stay until next turn.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS")
	float DisplayDuration = 1.75f;

	// Hide the overlay now (also called by the auto-hide timer).
	UFUNCTION(BlueprintCallable, Category = "TBS")
	void HideTransition();

	// Optional bound TextBlock (name it "TextBlock" in the WBP): the C++ sets it to GetTransitionText().
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "TBS")
	UTextBlock* TextBlock = nullptr;

	UFUNCTION(BlueprintPure, Category = "TBS")
	FText GetTransitionText() const;

	UFUNCTION(BlueprintPure, Category = "TBS")
	int32 GetTransitionTeamId() const { return CurrentTeamId; }

	UFUNCTION(BlueprintPure, Category = "TBS")
	bool IsLocalPlayersTurn() const { return bIsMyTurn; }

	// Implement the fade-in / hold / fade-out animation here (e.g. PlayAnimation on a UWidgetAnimation).
	UFUNCTION(BlueprintImplementableEvent, Category = "TBS")
	void PlayTransitionAnimation();

	// Fired after the team context is updated so Blueprint can refresh text/colors before animating.
	UFUNCTION(BlueprintImplementableEvent, Category = "TBS")
	void OnTurnChanged(int32 TeamId, bool bIsLocalPlayersTurn);

protected:
	UPROPERTY(BlueprintReadOnly, Category = "TBS")
	int32 CurrentTeamId = -1;

	UPROPERTY(BlueprintReadOnly, Category = "TBS")
	bool bIsMyTurn = false;

private:
	FTimerHandle HideTimerHandle;
};

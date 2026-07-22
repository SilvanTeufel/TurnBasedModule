// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/TBSTurnGameStateComponent.h"
#include "TBSHUDWidget.generated.h"

class UTBSTurnTransitionWidget;
class UTBSActionBarWidget;
class AUnitBase;
class UButton;
class UProgressBar;

/**
 * Primary turn-based HUD. Displays turn information, manages the sub-widgets (turn-transition
 * overlay and action bar), and provides "End Turn" functionality. Listens to the turn
 * game-state component so it can drive the transition overlay and Blueprint feedback hooks.
 */
UCLASS()
class TURNBASEDMODULE_API UTBSHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	// --- Sub-widget classes (optional; created + added to viewport if set) ---

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Widgets")
	TSubclassOf<UTBSTurnTransitionWidget> TransitionWidgetClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Widgets")
	TSubclassOf<UTBSActionBarWidget> ActionBarWidgetClass;

	UPROPERTY(BlueprintReadOnly, Category = "TBS|Widgets")
	UTBSTurnTransitionWidget* TransitionWidget = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "TBS|Widgets")
	UTBSActionBarWidget* ActionBarWidget = nullptr;

	// --- Optional bound widgets (name them "Button" / "ProgressBar" in the WBP) ---
	// The End-Turn button: C++ wires its OnClicked to EndTurn() and disables it when it isn't the
	// local player's turn, so it works without any Blueprint graph wiring.
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "TBS|Widgets")
	UButton* Button = nullptr;

	// The turn-timer bar: C++ drives its Percent from GetTurnTimeNormalized() each tick.
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "TBS|Widgets")
	UProgressBar* ProgressBar = nullptr;

	// --- Turn state queries ---

	UFUNCTION(BlueprintPure, Category = "TBS")
	UTBSTurnGameStateComponent* GetTurnGameStateComponent() const;

	UFUNCTION(BlueprintPure, Category = "TBS")
	float GetTurnTimeRemaining() const;

	// Remaining turn time as a 0..1 fraction of the configured turn duration (for a progress bar).
	UFUNCTION(BlueprintPure, Category = "TBS")
	float GetTurnTimeNormalized() const;

	// Remaining turn time formatted as "M:SS".
	UFUNCTION(BlueprintPure, Category = "TBS")
	FText GetTurnTimeText() const;

	UFUNCTION(BlueprintPure, Category = "TBS")
	int32 GetActiveTeamId() const;

	UFUNCTION(BlueprintPure, Category = "TBS")
	int32 GetTurnCounter() const;

	UFUNCTION(BlueprintPure, Category = "TBS")
	bool IsMyTurn() const;

	UFUNCTION(BlueprintPure, Category = "TBS")
	TArray<AUnitBase*> GetSelectedUnits() const;

	UFUNCTION(BlueprintPure, Category = "TBS")
	float GetSelectedUnitMovementBudget() const;

	UFUNCTION(BlueprintPure, Category = "TBS")
	float GetSelectedUnitMaxMovementBudget() const;

	UFUNCTION(BlueprintPure, Category = "TBS")
	FText GetTurnTransitionText() const;

	// --- Match result ---

	UFUNCTION(BlueprintPure, Category = "TBS|Result")
	bool IsMatchOver() const;

	UFUNCTION(BlueprintPure, Category = "TBS|Result")
	int32 GetWinningTeamId() const;

	UFUNCTION(BlueprintPure, Category = "TBS|Result")
	ETBSMatchResultReason GetMatchResultReason() const;

	// True once the match is over and the local player's team is the winner.
	UFUNCTION(BlueprintPure, Category = "TBS|Result")
	bool DidLocalPlayerWin() const;

	// --- Actions ---

	UFUNCTION(BlueprintCallable, Category = "TBS")
	void EndTurn();

	UFUNCTION(BlueprintCallable, Category = "TBS")
	void Surrender();

	// --- Blueprint feedback hooks ---

	UFUNCTION(BlueprintImplementableEvent, Category = "TBS")
	void OnTurnStartedBP(int32 TeamId, bool bIsLocalPlayersTurn);

	UFUNCTION(BlueprintImplementableEvent, Category = "TBS")
	void OnTurnEndedBP(int32 TeamId);

	// Fired once when the match concludes (build the victory/defeat screen here).
	UFUNCTION(BlueprintImplementableEvent, Category = "TBS|Result")
	void OnMatchOverBP(int32 WinningTeamId, bool bLocalPlayerWon, ETBSMatchResultReason Reason);

protected:
	UFUNCTION()
	void HandleTurnStarted(int32 TeamId);

	UFUNCTION()
	void HandleTurnEnded(int32 TeamId);

	UFUNCTION()
	void HandleMatchOver(int32 WinningTeamId, ETBSMatchResultReason Reason);

private:
	void CreateSubWidgets();
	bool TryBindTurnEvents();
	void UnbindTurnEvents();

	UPROPERTY(Transient)
	TWeakObjectPtr<UTBSTurnGameStateComponent> BoundTurnComponent;

	bool bTurnEventsBound = false;
};

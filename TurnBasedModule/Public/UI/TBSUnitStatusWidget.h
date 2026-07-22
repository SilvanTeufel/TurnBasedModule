// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TBSUnitStatusWidget.generated.h"

class AUnitBase;
class UTBSUnitComponent;
class UProgressBar;

/**
 * Per-unit status widget showing the unit's remaining / max movement budget.
 *
 * Designed to be used either world-space (placed in a UWidgetComponent above the unit, set up
 * automatically by UTBSUnitComponent) or screen-space (driven by the HUD). Bind the actual
 * visuals (a progress bar + text) in a Blueprint subclass and read the BlueprintPure getters.
 */
UCLASS()
class TURNBASEDMODULE_API UTBSUnitStatusWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	// Optional bound progress bar (name it "ProgressBar" in the WBP): C++ drives its Percent from the
	// tracked unit's remaining movement budget each tick, so it updates with no Blueprint graph wiring.
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "TBS")
	UProgressBar* ProgressBar = nullptr;

	// Assign the unit this widget represents. Triggers OnTrackedUnitChanged for Blueprint setup.
	UFUNCTION(BlueprintCallable, Category = "TBS")
	void SetTrackedUnit(AUnitBase* InUnit);

	UFUNCTION(BlueprintPure, Category = "TBS")
	AUnitBase* GetTrackedUnit() const;

	UFUNCTION(BlueprintPure, Category = "TBS")
	UTBSUnitComponent* GetTrackedUnitComponent() const;

	UFUNCTION(BlueprintPure, Category = "TBS")
	float GetCurrentMovementBudget() const;

	UFUNCTION(BlueprintPure, Category = "TBS")
	float GetMaxMovementBudget() const;

	// Remaining budget as a 0..1 fraction (safe against zero max). Bind this to a progress bar.
	UFUNCTION(BlueprintPure, Category = "TBS")
	float GetMovementBudgetPercent() const;

	UFUNCTION(BlueprintPure, Category = "TBS")
	FText GetMovementBudgetText() const;

	// True if the tracked unit has run out of movement budget this turn.
	UFUNCTION(BlueprintPure, Category = "TBS")
	bool IsMovementBudgetDepleted() const;

	// True if the tracked unit belongs to the locally controlled player's team.
	UFUNCTION(BlueprintPure, Category = "TBS")
	bool IsTrackedUnitMine() const;

	// Called whenever SetTrackedUnit assigns a new unit (build/refresh the visuals here).
	UFUNCTION(BlueprintImplementableEvent, Category = "TBS")
	void OnTrackedUnitChanged(AUnitBase* NewUnit);

protected:
	UPROPERTY(BlueprintReadOnly, Category = "TBS")
	TWeakObjectPtr<AUnitBase> TrackedUnit;
};

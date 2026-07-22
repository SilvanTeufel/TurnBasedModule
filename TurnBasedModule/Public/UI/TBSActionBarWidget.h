// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TBSActionBarWidget.generated.h"

class AUnitBase;
class UTBSUnitComponent;
class UGameplayAbilityBase;

/**
 * Action bar for the currently selected unit during turn-based play. Surfaces the unit's
 * remaining movement budget, its selectable abilities, whether actions are currently allowed
 * (it's the local player's turn and the unit has budget), and a passthrough to End Turn.
 * Build the buttons/layout in a Blueprint subclass bound to these getters/events.
 */
UCLASS()
class TURNBASEDMODULE_API UTBSActionBarWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	// The primary (first) selected unit, or null if nothing is selected.
	UFUNCTION(BlueprintPure, Category = "TBS")
	AUnitBase* GetSelectedUnit() const;

	UFUNCTION(BlueprintPure, Category = "TBS")
	bool HasSelection() const;

	UFUNCTION(BlueprintPure, Category = "TBS")
	float GetSelectedUnitBudgetPercent() const;

	UFUNCTION(BlueprintPure, Category = "TBS")
	float GetSelectedUnitBudget() const;

	UFUNCTION(BlueprintPure, Category = "TBS")
	float GetSelectedUnitMaxBudget() const;

	// The selectable abilities of the currently selected unit (for building ability buttons).
	UFUNCTION(BlueprintPure, Category = "TBS")
	TArray<TSubclassOf<UGameplayAbilityBase>> GetSelectedUnitAbilities() const;

	UFUNCTION(BlueprintPure, Category = "TBS")
	bool IsMyTurn() const;

	// True when the selected unit can still act this turn (my turn AND it has movement budget left).
	UFUNCTION(BlueprintPure, Category = "TBS")
	bool CanSelectedUnitAct() const;

	// Request that the player's turn ends (routes through the controller so it works on clients).
	UFUNCTION(BlueprintCallable, Category = "TBS")
	void RequestEndTurn();

	// Fired when the primary selected unit changes, so Blueprint can rebuild the action buttons.
	UFUNCTION(BlueprintImplementableEvent, Category = "TBS")
	void OnSelectionChanged(AUnitBase* NewSelectedUnit);

protected:
	UTBSUnitComponent* GetSelectedUnitComponent() const;

	UPROPERTY(Transient)
	TWeakObjectPtr<AUnitBase> LastSelectedUnit;
};

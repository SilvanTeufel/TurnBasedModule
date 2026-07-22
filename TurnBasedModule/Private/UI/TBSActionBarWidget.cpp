// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "UI/TBSActionBarWidget.h"
#include "Components/TBSUnitComponent.h"
#include "Controller/TBSPlayerController.h"
#include "Hud/HUDBase.h"
#include "Characters/Unit/UnitBase.h"

void UTBSActionBarWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// Prime the selection so the first OnSelectionChanged reflects the real state.
	LastSelectedUnit = GetSelectedUnit();
	OnSelectionChanged(LastSelectedUnit.Get());
}

void UTBSActionBarWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	AUnitBase* CurrentSelected = GetSelectedUnit();
	if (CurrentSelected != LastSelectedUnit.Get())
	{
		LastSelectedUnit = CurrentSelected;
		OnSelectionChanged(CurrentSelected);
	}
}

AUnitBase* UTBSActionBarWidget::GetSelectedUnit() const
{
	if (APlayerController* PC = GetOwningPlayer())
	{
		if (AHUDBase* HUD = Cast<AHUDBase>(PC->GetHUD()))
		{
			for (AUnitBase* Unit : HUD->SelectedUnits)
			{
				if (IsValid(Unit))
				{
					return Unit;
				}
			}
		}
	}
	return nullptr;
}

bool UTBSActionBarWidget::HasSelection() const
{
	return GetSelectedUnit() != nullptr;
}

UTBSUnitComponent* UTBSActionBarWidget::GetSelectedUnitComponent() const
{
	if (AUnitBase* Unit = GetSelectedUnit())
	{
		return Unit->FindComponentByClass<UTBSUnitComponent>();
	}
	return nullptr;
}

float UTBSActionBarWidget::GetSelectedUnitBudgetPercent() const
{
	if (const UTBSUnitComponent* Comp = GetSelectedUnitComponent())
	{
		return Comp->GetMovementBudgetPercent();
	}
	return 0.0f;
}

float UTBSActionBarWidget::GetSelectedUnitBudget() const
{
	if (const UTBSUnitComponent* Comp = GetSelectedUnitComponent())
	{
		return Comp->GetRemainingMovementBudget();
	}
	return 0.0f;
}

float UTBSActionBarWidget::GetSelectedUnitMaxBudget() const
{
	if (const UTBSUnitComponent* Comp = GetSelectedUnitComponent())
	{
		return Comp->GetMaxMovementBudget();
	}
	return 1.0f;
}

TArray<TSubclassOf<UGameplayAbilityBase>> UTBSActionBarWidget::GetSelectedUnitAbilities() const
{
	if (AUnitBase* Unit = GetSelectedUnit())
	{
		return Unit->SelectableAbilities;
	}
	return TArray<TSubclassOf<UGameplayAbilityBase>>();
}

bool UTBSActionBarWidget::IsMyTurn() const
{
	if (const ATBSPlayerController* PC = Cast<ATBSPlayerController>(GetOwningPlayer()))
	{
		return PC->IsMyTurn();
	}
	return false;
}

bool UTBSActionBarWidget::CanSelectedUnitAct() const
{
	if (!IsMyTurn())
	{
		return false;
	}

	if (const UTBSUnitComponent* Comp = GetSelectedUnitComponent())
	{
		return !Comp->IsMovementBudgetDepleted();
	}

	// No TBS component on the unit => no budget restriction.
	return HasSelection();
}

void UTBSActionBarWidget::RequestEndTurn()
{
	if (ATBSPlayerController* PC = Cast<ATBSPlayerController>(GetOwningPlayer()))
	{
		PC->RequestEndTurn();
	}
}

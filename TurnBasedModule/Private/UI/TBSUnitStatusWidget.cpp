// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "UI/TBSUnitStatusWidget.h"
#include "Components/TBSUnitComponent.h"
#include "Controller/TBSPlayerController.h"
#include "Characters/Unit/UnitBase.h"
#include "Components/ProgressBar.h"

void UTBSUnitStatusWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	// Drive the bound bar directly so it reflects the tracked unit's remaining movement budget without
	// any Blueprint binding. GetMovementBudgetPercent() is 0..1 and safe against a zero max.
	if (ProgressBar)
	{
		ProgressBar->SetPercent(GetMovementBudgetPercent());
	}
}

void UTBSUnitStatusWidget::SetTrackedUnit(AUnitBase* InUnit)
{
	if (TrackedUnit.Get() == InUnit)
	{
		return;
	}

	TrackedUnit = InUnit;
	OnTrackedUnitChanged(InUnit);
}

AUnitBase* UTBSUnitStatusWidget::GetTrackedUnit() const
{
	return TrackedUnit.Get();
}

UTBSUnitComponent* UTBSUnitStatusWidget::GetTrackedUnitComponent() const
{
	if (AUnitBase* Unit = TrackedUnit.Get())
	{
		return Unit->FindComponentByClass<UTBSUnitComponent>();
	}
	return nullptr;
}

float UTBSUnitStatusWidget::GetCurrentMovementBudget() const
{
	if (const UTBSUnitComponent* Comp = GetTrackedUnitComponent())
	{
		return Comp->GetRemainingMovementBudget();
	}
	return 0.0f;
}

float UTBSUnitStatusWidget::GetMaxMovementBudget() const
{
	if (const UTBSUnitComponent* Comp = GetTrackedUnitComponent())
	{
		return Comp->GetMaxMovementBudget();
	}
	return 1.0f; // avoid division by zero in the UI
}

float UTBSUnitStatusWidget::GetMovementBudgetPercent() const
{
	if (const UTBSUnitComponent* Comp = GetTrackedUnitComponent())
	{
		return Comp->GetMovementBudgetPercent();
	}
	return 0.0f;
}

FText UTBSUnitStatusWidget::GetMovementBudgetText() const
{
	const int32 Current = FMath::RoundToInt(GetCurrentMovementBudget());
	const int32 Max = FMath::RoundToInt(GetMaxMovementBudget());
	return FText::Format(FText::FromString(TEXT("{0} / {1}")), FText::AsNumber(Current), FText::AsNumber(Max));
}

bool UTBSUnitStatusWidget::IsMovementBudgetDepleted() const
{
	if (const UTBSUnitComponent* Comp = GetTrackedUnitComponent())
	{
		return Comp->IsMovementBudgetDepleted();
	}
	return false;
}

bool UTBSUnitStatusWidget::IsTrackedUnitMine() const
{
	const AUnitBase* Unit = TrackedUnit.Get();
	if (!Unit)
	{
		return false;
	}

	if (const ATBSPlayerController* PC = Cast<ATBSPlayerController>(GetOwningPlayer()))
	{
		return Unit->TeamId == PC->SelectableTeamId;
	}
	return false;
}

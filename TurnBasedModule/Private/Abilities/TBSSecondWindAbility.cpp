// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Abilities/TBSSecondWindAbility.h"
#include "TurnBasedModule.h" // LogTurnBasedModule
#include "Mass/TBSMovementBudgetFragment.h"
#include "Mass/TBSUnitFunctionLibrary.h"
#include "Characters/Unit/UnitBase.h"

UTBSSecondWindAbility::UTBSSecondWindAbility()
{
	AbilityName = TEXT("Second Wind");
	KeyboardKey = TEXT("R");
	// Buying actions must not itself cost actions, otherwise it can never be a net gain.
	BudgetCost = 0.f;
	bConsumesTurn = false;
	// A depleted unit is exactly who needs this, so it must be usable at 0 budget.
	bStopMovementOnActivation = false;
	bRotateUnitsToMouse = false;
	ManaCost = 50.f;
}

void UTBSSecondWindAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	if (!ActorInfo || !ActorInfo->IsNetAuthority())
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
		return;
	}

	AUnitBase* Unit = GetOwningUnit(ActorInfo);
	FTBSMovementBudgetFragment* Frag = GetBudgetFragment(Unit);
	if (!Unit || !Frag)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, /*bWasCancelled*/ true);
		return;
	}

	const float Refill = Frag->MaxBudget * FMath::Clamp(RefillFraction, 0.f, 1.f);
	const float NewBudget = Frag->RemainingBudget + Refill;
	Frag->RemainingBudget = bClampToMaxBudget ? FMath::Min(NewBudget, Frag->MaxBudget) : NewBudget;

	// Re-open the movement/attack gates the depletion path closed. ReactivateUnitForAbility restores
	// CanMove/CanAttack + the detection tag and clears the latch, which is exactly what a unit needs to be
	// usable again; without it the unit would hold budget but stay blind and idle.
	if (Frag->RemainingBudget > 0.f)
	{
		UTBSUnitFunctionLibrary::ReactivateUnitForAbility(Unit);
		Frag->bBudgetDepleted = false;
	}

	UE_LOG(LogTurnBasedModule, Verbose, TEXT("SecondWind: %s regained %.0f budget (now %.0f/%.0f)"),
		*GetNameSafe(Unit), Refill, Frag->RemainingBudget, Frag->MaxBudget);

	EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
}

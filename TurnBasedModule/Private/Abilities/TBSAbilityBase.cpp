// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Abilities/TBSAbilityBase.h"
#include "TurnBasedModule.h" // LogTurnBasedModule
#include "Mass/TBSMovementBudgetFragment.h"
#include "Components/TBSTurnGameStateComponent.h"
#include "Game/TBSGameState.h"
#include "Characters/Unit/UnitBase.h"
#include "Mass/MassActorBindingComponent.h"
#include "MassEntityManager.h"
#include "Engine/World.h"

UTBSAbilityBase::UTBSAbilityBase()
{
	// These abilities resolve immediately and end themselves; they must never enter the Casting state
	// machine (that path is for timed casts and needs the fallback watchdog).
	bUseCastingFallbackProcessor = false;
}

AUnitBase* UTBSAbilityBase::GetOwningUnit(const FGameplayAbilityActorInfo* ActorInfo)
{
	if (!ActorInfo)
	{
		return nullptr;
	}
	return Cast<AUnitBase>(ActorInfo->OwnerActor.Get());
}

FTBSMovementBudgetFragment* UTBSAbilityBase::GetBudgetFragment(AUnitBase* Unit)
{
	if (!IsValid(Unit))
	{
		return nullptr;
	}

	// GetMassEntityData hands back both the manager and the handle, and is the accessor the rest of the
	// plugin uses -- going through MassActorBindingComponent directly can hand back a stale handle.
	FMassEntityManager* EntityManager = nullptr;
	FMassEntityHandle Entity;
	if (!Unit->GetMassEntityData(EntityManager, Entity) || !EntityManager || !Entity.IsValid())
	{
		return nullptr;
	}
	if (!EntityManager->IsEntityValid(Entity))
	{
		return nullptr;
	}

	return EntityManager->GetFragmentDataPtr<FTBSMovementBudgetFragment>(Entity);
}

float UTBSAbilityBase::GetRemainingBudget(AUnitBase* Unit)
{
	if (const FTBSMovementBudgetFragment* Frag = GetBudgetFragment(Unit))
	{
		return Frag->RemainingBudget;
	}
	// No budget fragment -> this unit is not budget-managed, treat it as unlimited rather than blocking it.
	return TNumericLimits<float>::Max();
}

bool UTBSAbilityBase::CanPayBudget(AUnitBase* Unit) const
{
	if (BudgetCost <= 0.f && !bConsumesTurn)
	{
		return true;
	}
	const float Remaining = GetRemainingBudget(Unit);
	// bConsumesTurn alone still needs SOMETHING left, otherwise the unit is already spent this turn.
	return bConsumesTurn ? (Remaining > 0.f) : (Remaining >= BudgetCost);
}

void UTBSAbilityBase::PayBudget(AUnitBase* Unit) const
{
	FTBSMovementBudgetFragment* Frag = GetBudgetFragment(Unit);
	if (!Frag)
	{
		return;
	}

	if (bConsumesTurn)
	{
		Frag->RemainingBudget = 0.f;
	}
	else if (BudgetCost > 0.f)
	{
		Frag->RemainingBudget = FMath::Max(0.f, Frag->RemainingBudget - BudgetCost);
	}

	// Keep the depletion latch honest: the budget processor uses it to decide whether it still has to run
	// its (game-thread) stop transition. Leaving it stale would either strand a unit that still has budget
	// or skip the stop for one that no longer does.
	if (Frag->RemainingBudget <= 0.f)
	{
		Frag->bBudgetDepleted = false; // let the processor perform the stop transition once
	}
}

bool UTBSAbilityBase::IsOwnersTurn(const AUnitBase* Unit)
{
	if (!IsValid(Unit))
	{
		return false;
	}
	const UWorld* World = Unit->GetWorld();
	if (!World)
	{
		return false;
	}
	const ATBSGameState* GS = World->GetGameState<ATBSGameState>();
	if (!GS || !GS->TurnGameStateComponent)
	{
		return true; // no turn director in this world -> plain RTS, never gate
	}
	const UTBSTurnGameStateComponent* TurnComp = GS->TurnGameStateComponent;
	if (TurnComp->IsMatchOver())
	{
		return false;
	}
	if (!TurnComp->bIsTurnBasedGameplayEnabled)
	{
		return true; // master switch off -> plain RTS, no turn gating
	}
	return TurnComp->ActiveTeamId == Unit->TeamId;
}

bool UTBSAbilityBase::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags))
	{
		return false;
	}

	AUnitBase* Unit = GetOwningUnit(ActorInfo);
	if (!Unit)
	{
		return false;
	}

	if (bRequiresOwnTurn && !IsOwnersTurn(Unit))
	{
		return false;
	}

	return CanPayBudget(Unit);
}

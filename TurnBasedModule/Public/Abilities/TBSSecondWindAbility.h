// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/TBSAbilityBase.h"
#include "TBSSecondWindAbility.generated.h"

/**
 * SECOND WIND - the turn-based counterpart of a reload: spend the action POOL (Mana) to buy back action
 * ECONOMY (movement/attack budget).
 *
 * Refills RefillFraction of the unit's MaxBudget, clears the budget-depletion latch and restores the
 * unit's intrinsic CanMove / CanAttack, so a unit that ran itself dry can act again in the same turn.
 * The Mana price is the base class's ManaCost, so the two resources trade against each other -- which is
 * exactly the decision a turn-based game wants the player to make.
 *
 * Set ManaCost high enough that this cannot be spammed; with ManaRegenPerTurnFraction = 1.0 on the
 * GameMode the unit gets its Mana back next turn anyway.
 */
UCLASS()
class TURNBASEDMODULE_API UTBSSecondWindAbility : public UTBSAbilityBase
{
	GENERATED_BODY()

public:
	UTBSSecondWindAbility();

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	/** Fraction of MaxBudget restored. 1.0 = a completely fresh turn's worth of actions. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|SecondWind", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float RefillFraction = 0.5f;

	/** If true the refill is capped at MaxBudget (it never stacks above a full turn). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|SecondWind")
	bool bClampToMaxBudget = true;
};

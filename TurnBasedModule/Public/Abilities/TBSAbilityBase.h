// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GAS/GameplayAbilityBase.h"
#include "TBSAbilityBase.generated.h"

class AUnitBase;
struct FTBSMovementBudgetFragment;

/**
 * Shared base for the turn-based abilities.
 *
 * Adds the one thing every turn-based ability needs and plain GAS does not have: a second cost paid from
 * the unit's PER-TURN ACTION BUDGET (FTBSMovementBudgetFragment::RemainingBudget, the pool that moving and
 * attacking share), on top of the Mana cost the RTSUnitTemplate base already handles via ManaCost.
 *
 * Two knobs:
 *   - BudgetCost      : flat budget spent on activation.
 *   - bConsumesTurn   : drains the whole remaining budget, i.e. the unit is done acting this turn.
 *
 * Both are CHECKED in CanActivateAbility (so the ability greys out / refuses when the unit cannot pay)
 * and PAID in ActivateAbility. Everything is authority-only; clients see the result through the
 * replicated UTBSUnitComponent::CurrentMovementBudget.
 *
 * Note this deliberately does NOT use bUseCastingFallbackProcessor: these abilities resolve instantly and
 * end themselves, so they never enter the Casting state machine at all.
 */
UCLASS(Abstract)
class TURNBASEDMODULE_API UTBSAbilityBase : public UGameplayAbilityBase
{
	GENERATED_BODY()

public:
	UTBSAbilityBase();

	/** Action-budget cost (Unreal units, same pool as movement distance). 0 = free. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Cost", meta = (ClampMin = "0.0"))
	float BudgetCost = 0.f;

	/** If true the unit's entire remaining budget is drained: it cannot move or attack again this turn. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Cost")
	bool bConsumesTurn = false;

	/** If true the ability refuses to activate outside its team's turn. Leave on for anything that acts. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Cost")
	bool bRequiresOwnTurn = true;

	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const override;

protected:
	/** The owning unit, or nullptr. */
	static AUnitBase* GetOwningUnit(const FGameplayAbilityActorInfo* ActorInfo);

	/** The unit's budget fragment, or nullptr when the unit has no live Mass entity. */
	static FTBSMovementBudgetFragment* GetBudgetFragment(AUnitBase* Unit);

	/** Remaining action budget, or a large number when the unit has no budget fragment (= unlimited). */
	static float GetRemainingBudget(AUnitBase* Unit);

	/** True if the unit can pay BudgetCost right now. Units without a budget fragment can always pay. */
	bool CanPayBudget(AUnitBase* Unit) const;

	/**
	 * Pays the budget cost. Call once, on authority, from ActivateAbility. Also clears the depletion latch
	 * so a unit that is left with budget can still act, and re-arms it when the budget hit zero.
	 */
	void PayBudget(AUnitBase* Unit) const;

	/** True when it is the owning unit's team's turn (always true if there is no turn director). */
	static bool IsOwnersTurn(const AUnitBase* Unit);
};

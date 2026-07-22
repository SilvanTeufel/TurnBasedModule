// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "MassEntityTypes.h"
#include "TBSMovementBudgetFragment.generated.h"

/**
 * Fragment to track the movement budget of a unit in a turn-based system.
 */
USTRUCT()
struct FTBSMovementBudgetFragment : public FMassFragment
{
	GENERATED_BODY()

	// Remaining distance the unit can travel this turn (Unreal units). For units that carry a
	// UTBSUnitComponent this is overwritten each server tick by that component's MaxMovementBudget.
	UPROPERTY(EditAnywhere, Category = "TBS")
	float RemainingBudget = 4000.0f;

	// Max distance the unit can travel per turn (Unreal units).
	UPROPERTY(EditAnywhere, Category = "TBS")
	float MaxBudget = 4000.0f;

	// Last recorded position to calculate distance traveled
	UPROPERTY()
	FVector LastPosition = FVector::ZeroVector;

	// Whether the budget has been initialized with the current position
	UPROPERTY()
	bool bIsInitialized = false;

	// Set once the unit has been stopped for running out of budget this turn, so the
	// processor only triggers the (game-thread) idle/stop transition a single time.
	// Reset at the start of the team's next turn by the mana/budget regen processor.
	UPROPERTY()
	bool bBudgetDepleted = false;

	// --- Attacks also spend the budget (shared move/attack action pool) ---

	// Budget (Unreal units) spent per autoattack. Synced from UTBSUnitComponent::AttackBudgetCost.
	// 0 = attacks are free. When the budget hits 0 the unit can neither move nor attack until next turn.
	UPROPERTY(EditAnywhere, Category = "TBS")
	float AttackBudgetCost = 1000.0f;

	// The unit's INTRINSIC CanMove/CanAttack, captured the instant budget depletion disabled them, so the
	// per-turn reset and the freeze snapshot restore the real capability (a worker stays non-attacking, a
	// fighter regains both) rather than the transient false depletion forced.
	UPROPERTY()
	bool bSavedIntrinsicCanMove = true;
	UPROPERTY()
	bool bSavedIntrinsicCanAttack = true;

	// Attack-edge detection baselines: melee = rising edge of FMassAIStateFragment.HasAttacked, ranged =
	// delta of FMassAIStateFragment.ProjectileFireCounter (wrapping uint8). Seeded on first observation.
	UPROPERTY()
	bool bAttackTrackingInitialized = false;
	UPROPERTY()
	bool bPrevHasAttacked = false;
	UPROPERTY()
	uint8 PrevFireCounter = 0;
};

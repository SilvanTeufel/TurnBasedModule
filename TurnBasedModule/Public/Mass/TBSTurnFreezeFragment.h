// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "MassEntityTypes.h"
#include "TBSTurnFreezeFragment.generated.h"

/**
 * Per-unit bookkeeping for the turn-based "inactive-team freeze".
 *
 * In this framework the autonomous Mass AI (detection / chase / attack / movement processors) runs
 * every server tick for EVERY team, gated only by the per-unit FMassAIStateFragment.CanMove /
 * CanAttack switches (which mirror AUnitBase::CanMove / CanAttack). That is what makes the game NOT
 * actually turn-based by default: enemy units keep fighting during your turn.
 *
 * The turn layer therefore freezes every non-active team each turn by forcing CanMove = CanAttack =
 * false on their units, and unfreezes the active team. Because some units are intrinsically
 * non-mobile / non-combatant (workers with CanAttack = false, buildings), we must SAVE each unit's
 * pre-freeze CanMove/CanAttack and RESTORE those exact values on unfreeze rather than blindly
 * setting them true — otherwise unfreezing would wrongly grant a worker the ability to attack.
 *
 * This mirrors the save/restore pattern used by WeaponModule's UCrowdControlStateComponent
 * (bOriginalCanMove / bOriginalCanAttack).
 */
USTRUCT()
struct FTBSTurnFreezeFragment : public FMassFragment
{
	GENERATED_BODY()

	// True while this unit is currently frozen by the turn system (its team is not the active team).
	UPROPERTY()
	bool bFrozen = false;

	// CanMove/CanAttack captured at the moment of freezing, restored verbatim on unfreeze.
	UPROPERTY()
	bool bSavedCanMove = true;

	UPROPERTY()
	bool bSavedCanAttack = true;
};

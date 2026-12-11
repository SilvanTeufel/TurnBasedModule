// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "TBSUnitFunctionLibrary.generated.h"

class AMassUnitBase;
class AUnitBase;

/**
 * Helper functions for the turn-based gameplay loop.
 *
 * The central concern here is the "stuck in Moving animation" bug: RTSUnitTemplate's
 * UUnitAnimationProcessor drives a unit's animation purely from the actor-side
 * UnitState, and its Mass query EXCLUDES entities carrying FMassStateStopMovementTag.
 * So simply freezing a unit with that tag (as the budget processor used to) leaves the
 * unit visually frozen mid-stride.
 *
 * The correct way to stop a unit in this framework is to transition it to the Idle
 * state via AMassUnitBase::SwitchEntityTag(FMassStateIdleTag) — which swaps the Mass
 * state tags AND sets the actor UnitState to Idle so the animation processor blends to
 * Idle — and to cancel its movement explicitly (waypoints, move target, velocity)
 * instead of relying on FMassStateStopMovementTag.
 */
UCLASS()
class TURNBASEDMODULE_API UTBSUnitFunctionLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Forces a single unit into the Idle Mass/animation state and fully cancels its movement.
	 * Authority only (the underlying Mass calls no-op on clients); the resulting state and
	 * tags replicate down to clients so their animation updates too.
	 */
	UFUNCTION(BlueprintCallable, Category = "TBS|Units")
	static void ForceUnitIdleAndStop(AMassUnitBase* Unit);

	/**
	 * Forces every (non-dead, non-building) unit of the given team into Idle and cancels
	 * their movement. Used when a turn ends. Authority only.
	 */
	UFUNCTION(BlueprintCallable, Category = "TBS|Units", meta = (WorldContext = "WorldContextObject"))
	static void ForceTeamIdleAndStop(const UObject* WorldContextObject, int32 TeamId);

	// --- Inactive-team freeze (the core turn-based mechanic) ---

	/**
	 * Freezes a single unit for a turn boundary: saves its current CanMove/CanAttack, forces both
	 * to false (actor property AND FMassAIStateFragment so the Mass movement/detection processors
	 * honour it), clears its AI focus target and any in-flight movement, and blends it to Idle.
	 * Idempotent (a second call while already frozen is a no-op). Authority only.
	 *
	 * Setting CanAttack=false starves the detection/idle/chase pipeline (DetectionProcessor resets
	 * the target when !CanAttack), and CanMove=false stops the movement processors — so the unit
	 * cannot act on its own until unfrozen. This is what actually makes non-active teams sit out.
	 */
	UFUNCTION(BlueprintCallable, Category = "TBS|Units")
	static void FreezeUnit(AUnitBase* Unit);

	/** Restores a previously frozen unit's saved CanMove/CanAttack (never blindly true, so a
	 *  non-combatant is not accidentally granted the ability to attack). Idempotent. Authority only. */
	UFUNCTION(BlueprintCallable, Category = "TBS|Units")
	static void UnfreezeUnit(AUnitBase* Unit);

	// --- Player-commanded attack gating (attacks are opt-in via Space) ---

	/**
	 * Sets a unit's CanAttack on BOTH the actor and the Mass FMassAIStateFragment (so the autonomous
	 * detection/chase processors honour it this tick). With CanAttack=false the DetectionProcessor resets
	 * the unit's target every tick, so the unit will NOT auto-engage — attacks become opt-in. Authority only.
	 */
	UFUNCTION(BlueprintCallable, Category = "TBS|Units")
	static void SetUnitCanAttack(AUnitBase* Unit, bool bCanAttack);

	/**
	 * Turns OFF auto-attack for every (non-dead, non-building) unit of a team: CanAttack=false, clears any
	 * focus target, and resets the per-unit commanded-attack flag. Called at the start of a HUMAN team's turn
	 * so its units sit still until the player explicitly orders an attack (right-click a target, press Space).
	 * Buildings are skipped so defensive structures still fire. Authority only.
	 */
	UFUNCTION(BlueprintCallable, Category = "TBS|Units", meta = (WorldContext = "WorldContextObject"))
	static void DisableTeamAutoAttack(const UObject* WorldContextObject, int32 TeamId);

	/** Freezes every non-dead unit of a team (see FreezeUnit). Authority only. */
	UFUNCTION(BlueprintCallable, Category = "TBS|Units", meta = (WorldContext = "WorldContextObject"))
	static void FreezeTeam(const UObject* WorldContextObject, int32 TeamId);

	/** Unfreezes every unit of a team (see UnfreezeUnit). Authority only. */
	UFUNCTION(BlueprintCallable, Category = "TBS|Units", meta = (WorldContext = "WorldContextObject"))
	static void UnfreezeTeam(const UObject* WorldContextObject, int32 TeamId);

	/**
	 * Re-enables a budget-depleted unit so it can AIM / CAST an ability. Abilities are paid with Mana,
	 * not the movement budget, so a unit that spent its budget must still be usable for abilities. The
	 * budget-depletion path sets CanAttack=false + strips the detection tag + clears the target, which
	 * otherwise leaves the unit "blind" and stuck in Idle: no target acquisition -> the aim/cast/attack
	 * state machine never engages. This restores CanMove/CanAttack + the detection tag and clears the
	 * budget-depletion latch, so the ability works. Because the latch is cleared, any subsequent
	 * auto-move/attack immediately re-depletes (budget is still 0) and re-idles the unit. Authority only.
	 */
	UFUNCTION(BlueprintCallable, Category = "TBS|Units")
	static void ReactivateUnitForAbility(AUnitBase* Unit);

	// --- Win/lose helpers ---

	/**
	 * Counts living (state != Dead) units of a team. Buildings are excluded unless bCountBuildings.
	 * IgnoreUnit is skipped explicitly — the dying unit is NOT yet flagged Dead when its death
	 * handler (and therefore the win-check) runs, so the caller passes it here to avoid over-counting.
	 * Works on any client but is intended for authority-side elimination checks.
	 */
	UFUNCTION(BlueprintCallable, Category = "TBS|Units", meta = (WorldContext = "WorldContextObject"))
	static int32 GetLivingUnitCountForTeam(const UObject* WorldContextObject, int32 TeamId, bool bCountBuildings = false, AUnitBase* IgnoreUnit = nullptr);

	/** Sum of living units' current Health for a team (turn-limit score tiebreak). Authority side. */
	UFUNCTION(BlueprintCallable, Category = "TBS|Units", meta = (WorldContext = "WorldContextObject"))
	static float GetTeamTotalHealth(const UObject* WorldContextObject, int32 TeamId, bool bCountBuildings = false);

	// --- Team / targeting predicates ---

	/**
	 * The single "may this unit be attacked or marked?" test. A unit is hostile only if it is on a
	 * different team, is NOT in the asker's alliance mask, and is NOT on the neutral spectator team
	 * (whose units stay frozen for the whole match and must never be shot at).
	 *
	 * Every targeting path — auto-attack cone, Tab-targeting, right-click marking, the built-in AI —
	 * routes through here so alliances and the spectator team can never be treated inconsistently.
	 * Pass SpectatorTeamId = -1 to disable the spectator exemption.
	 */
	UFUNCTION(BlueprintPure, Category = "TBS|Teams")
	static bool IsHostileTeam(int32 MyTeamId, int64 MyAlliedTeamsMask, const AUnitBase* Other, int32 SpectatorTeamId);

	/** SpectatorTeamId of the active turn director, or -1 if there is no turn director in this world. */
	UFUNCTION(BlueprintPure, Category = "TBS|Teams", meta = (WorldContext = "WorldContextObject"))
	static int32 GetSpectatorTeamId(const UObject* WorldContextObject);

	/**
	 * True only on machines where RTSUnitTemplate's client-side fog-of-war flags are actually computed.
	 *
	 * UUnitVisibilityProcessor runs with EProcessorExecutionFlags::Client | Standalone. A world's flags
	 * come from UE::Mass::Utils::GetProcessorExecutionFlagsForWorld, which maps NM_ListenServer to
	 * Client|Server -- so the processor runs on a listen-server host too, and only a DEDICATED server
	 * leaves AUnitBase::IsVisibleEnemy / ::IsMyTeam at their `false` defaults. Gating UI on them there
	 * would hide everything, so any fog check must be guarded by this first.
	 */
	UFUNCTION(BlueprintPure, Category = "TBS|Teams", meta = (WorldContext = "WorldContextObject"))
	static bool IsFogVisibilityDataAvailable(const UObject* WorldContextObject);
};

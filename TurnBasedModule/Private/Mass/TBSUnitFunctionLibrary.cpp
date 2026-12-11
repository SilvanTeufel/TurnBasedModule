// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Mass/TBSUnitFunctionLibrary.h"
#include "Mass/TBSTurnFreezeFragment.h"
#include "Mass/TBSMovementBudgetFragment.h"
#include "Components/TBSUnitComponent.h"
#include "Components/TBSTurnGameStateComponent.h"
#include "Game/TBSGameState.h"
#include "Characters/Unit/MassUnitBase.h"
#include "Characters/Unit/UnitBase.h"
#include "Mass/UnitMassTag.h"
#include "Core/UnitData.h"
#include "GAS/AttributeSetBase.h"
#include "MassEntityManager.h"
#include "MassMovementFragments.h"
#include "MassCommonFragments.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"

void UTBSUnitFunctionLibrary::ForceUnitIdleAndStop(AMassUnitBase* Unit)
{
	if (!IsValid(Unit))
	{
		return;
	}

	// All of the work below is authority-only. The Mass helpers (StopMassMovement,
	// ClearPathWaypoints) already early-out on clients, but we guard here too so we
	// never touch server-authoritative state on a client.
	if (Unit->GetNetMode() == NM_Client)
	{
		return;
	}

	// Never disturb a dead unit's state/animation.
	if (Unit->GetUnitState() == UnitData::Dead)
	{
		return;
	}

	// 1) Cancel any queued multi-waypoint path and clear the active move target so the
	//    movement processors have nothing left to chase.
	Unit->ClearPathWaypoints();
	Unit->StopMassMovement();

	// 1b) Drop any acquired attack/follow target. Otherwise a unit stopped by budget depletion still has
	//     a valid FMassAITargetFragment, so the moment we switch it to Idle below, UUnitIdleStateProcessor
	//     sees bHasValidTarget and immediately re-chases -> the unit gets stuck back in the Chase/Attack
	//     state/tag instead of standing idle for the rest of the turn. CanAttack=false alone isn't enough
	//     (it stops re-acquisition via detection, but not re-engagement of the target already held).
	Unit->RemoveFocusEntityTarget();

	// 2) Zero the Mass velocity so there is no residual drift after the move target is cleared, and
	//    confirm the entity has FMassAIStateFragment. SwitchEntityTag (in RTSUnitTemplate) dereferences
	//    that fragment without a null-check, so we must not call it on an entity that lacks it.
	FMassEntityManager* EntityManager = nullptr;
	FMassEntityHandle EntityHandle;
	bool bHasAIState = false;
	if (Unit->GetMassEntityData(EntityManager, EntityHandle) && EntityManager && EntityManager->IsEntityValid(EntityHandle))
	{
		if (FMassVelocityFragment* Velocity = EntityManager->GetFragmentDataPtr<FMassVelocityFragment>(EntityHandle))
		{
			Velocity->Value = FVector::ZeroVector;
		}
		if (FMassAIStateFragment* AIState = EntityManager->GetFragmentDataPtr<FMassAIStateFragment>(EntityHandle))
		{
			bHasAIState = true;
			// Anchor the unit's "home" (StoredLocation) to where it is actually stopping. StoredLocation
			// otherwise still points at the original move target, and UUnitIdleStateProcessor runs an idle
			// unit back toward it — so a unit stopped by movement-budget depletion (or a turn ending) would
			// just keep walking to its old destination and ignore the budget cap entirely.
			if (const FTransformFragment* Xf = EntityManager->GetFragmentDataPtr<FTransformFragment>(EntityHandle))
			{
				AIState->StoredLocation = Xf->GetTransform().GetLocation();
			}
		}
	}

	// 3) Transition the Mass + actor state to Idle. SwitchEntityTag sets UnitState = Idle and
	//    swaps the Mass state tags (removing Run/Chase/etc., adding FMassStateIdleTag). It does
	//    NOT add FMassStateStopAnimationTag, so the unit stays visible to UUnitAnimationProcessor
	//    (whose query excludes FMassStateStopAnimationTag / FMassStateFrozenTag since the CanAnimate
	//    refactor, NOT FMassStateStopMovementTag) and correctly blends to the Idle animation. To also
	//    PAUSE animation on a stopped unit you would additionally add FMassStateStopAnimationTag.
	if (bHasAIState)
	{
		Unit->SwitchEntityTag(FMassStateIdleTag::StaticStruct());
	}
}

void UTBSUnitFunctionLibrary::FreezeUnit(AUnitBase* Unit)
{
	if (!IsValid(Unit) || Unit->GetNetMode() == NM_Client)
	{
		return;
	}
	if (Unit->GetUnitState() == UnitData::Dead)
	{
		return;
	}

	FMassEntityManager* EntityManager = nullptr;
	FMassEntityHandle EntityHandle;
	if (!Unit->GetMassEntityData(EntityManager, EntityHandle) || !EntityManager || !EntityManager->IsEntityValid(EntityHandle))
	{
		return;
	}

	FTBSTurnFreezeFragment* FreezeFrag = EntityManager->GetFragmentDataPtr<FTBSTurnFreezeFragment>(EntityHandle);
	if (!FreezeFrag)
	{
		return;
	}

	// Idempotent: don't re-capture a saved state we already hold, or we'd overwrite the real values
	// with the frozen (false/false) ones.
	if (FreezeFrag->bFrozen)
	{
		return;
	}

	// Capture the pre-freeze intent so unfreeze can restore it exactly (workers stay non-attacking).
	// Guard against conflating the budget processor's TRANSIENT depletion state with intrinsic mobility:
	// a unit that spent its whole movement budget this turn has CanMove forced false, but it is really a
	// mobile unit, so save it as movable. Otherwise unfreeze would restore false and leave the unit stuck
	// until the regen processor happens to run (an ordering-dependent one-frame immobility).
	bool bIntrinsicCanMove = Unit->CanMove;
	bool bIntrinsicCanAttack = Unit->CanAttack;
	if (const FTBSMovementBudgetFragment* Budget = EntityManager->GetFragmentDataPtr<FTBSMovementBudgetFragment>(EntityHandle))
	{
		// A unit that exhausted its budget this turn has CanMove/CanAttack forced false; restore the
		// intrinsic capability the budget processor captured at depletion so unfreeze doesn't leave a
		// fighter permanently unable to move/attack.
		if (Budget->bBudgetDepleted)
		{
			bIntrinsicCanMove = Budget->bSavedIntrinsicCanMove;
			bIntrinsicCanAttack = Budget->bSavedIntrinsicCanAttack;
		}
	}
	FreezeFrag->bSavedCanMove = bIntrinsicCanMove;
	FreezeFrag->bSavedCanAttack = bIntrinsicCanAttack;
	FreezeFrag->bFrozen = true;

	Unit->CanMove = false;
	Unit->CanAttack = false;

	if (FMassAIStateFragment* AIState = EntityManager->GetFragmentDataPtr<FMassAIStateFragment>(EntityHandle))
	{
		AIState->CanMove = false;
		AIState->CanAttack = false;
	}

	// Drop any acquired target so the idle/chase pipeline has nothing to re-engage.
	Unit->RemoveFocusEntityTarget();

	// Buildings don't move and shouldn't be re-stated; only cancel movement / re-idle real units.
	if (!Unit->bIsBuilding)
	{
		ForceUnitIdleAndStop(Unit);
	}
}

void UTBSUnitFunctionLibrary::UnfreezeUnit(AUnitBase* Unit)
{
	if (!IsValid(Unit) || Unit->GetNetMode() == NM_Client)
	{
		return;
	}

	FMassEntityManager* EntityManager = nullptr;
	FMassEntityHandle EntityHandle;
	if (!Unit->GetMassEntityData(EntityManager, EntityHandle) || !EntityManager || !EntityManager->IsEntityValid(EntityHandle))
	{
		return;
	}

	FTBSTurnFreezeFragment* FreezeFrag = EntityManager->GetFragmentDataPtr<FTBSTurnFreezeFragment>(EntityHandle);
	if (!FreezeFrag || !FreezeFrag->bFrozen)
	{
		return;
	}

	FreezeFrag->bFrozen = false;

	Unit->CanMove = FreezeFrag->bSavedCanMove;
	Unit->CanAttack = FreezeFrag->bSavedCanAttack;

	if (FMassAIStateFragment* AIState = EntityManager->GetFragmentDataPtr<FMassAIStateFragment>(EntityHandle))
	{
		AIState->CanMove = FreezeFrag->bSavedCanMove;
		AIState->CanAttack = FreezeFrag->bSavedCanAttack;
	}
}

void UTBSUnitFunctionLibrary::SetUnitCanAttack(AUnitBase* Unit, bool bCanAttack)
{
	if (!IsValid(Unit) || Unit->GetNetMode() == NM_Client)
	{
		return;
	}

	Unit->CanAttack = bCanAttack;

	FMassEntityManager* EntityManager = nullptr;
	FMassEntityHandle EntityHandle;
	if (Unit->GetMassEntityData(EntityManager, EntityHandle) && EntityManager && EntityManager->IsEntityValid(EntityHandle))
	{
		// Mirror onto the Mass state so the detection/chase processors honour it this tick, before the
		// actor->fragment sync runs. With CanAttack=false the DetectionProcessor resets the target.
		if (FMassAIStateFragment* AIState = EntityManager->GetFragmentDataPtr<FMassAIStateFragment>(EntityHandle))
		{
			AIState->CanAttack = bCanAttack;
		}
	}
}

void UTBSUnitFunctionLibrary::DisableTeamAutoAttack(const UObject* WorldContextObject, int32 TeamId)
{
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	if (!World)
	{
		return;
	}

	for (TActorIterator<AUnitBase> It(World); It; ++It)
	{
		AUnitBase* Unit = *It;
		if (!IsValid(Unit) || Unit->TeamId != TeamId)
		{
			continue;
		}
		if (Unit->GetUnitState() == UnitData::Dead || Unit->bIsBuilding)
		{
			// Buildings keep firing (a defensive tower shouldn't need a manual order); everything else is
			// silenced until the player commands it.
			continue;
		}

		SetUnitCanAttack(Unit, false);

		// Drop any focus so the fresh turn starts with a clean slate (the player re-marks + confirms).
		if (AMassUnitBase* MassUnit = Cast<AMassUnitBase>(Unit))
		{
			MassUnit->RemoveFocusEntityTarget();
		}
		Unit->UnitToChase = nullptr;

		if (UTBSUnitComponent* Comp = Unit->FindComponentByClass<UTBSUnitComponent>())
		{
			Comp->bCommandedAttack = false;
		}
	}
}

void UTBSUnitFunctionLibrary::FreezeTeam(const UObject* WorldContextObject, int32 TeamId)
{
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	if (!World)
	{
		return;
	}

	for (TActorIterator<AUnitBase> It(World); It; ++It)
	{
		AUnitBase* Unit = *It;
		if (IsValid(Unit) && Unit->TeamId == TeamId)
		{
			FreezeUnit(Unit);
		}
	}
}

void UTBSUnitFunctionLibrary::UnfreezeTeam(const UObject* WorldContextObject, int32 TeamId)
{
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	if (!World)
	{
		return;
	}

	for (TActorIterator<AUnitBase> It(World); It; ++It)
	{
		AUnitBase* Unit = *It;
		if (IsValid(Unit) && Unit->TeamId == TeamId)
		{
			UnfreezeUnit(Unit);
		}
	}
}

void UTBSUnitFunctionLibrary::ReactivateUnitForAbility(AUnitBase* Unit)
{
	if (!IsValid(Unit) || Unit->GetNetMode() == NM_Client)
	{
		return;
	}
	if (Unit->GetUnitState() == UnitData::Dead)
	{
		return;
	}

	// Abilities are paid with Mana, not the movement budget, so budget depletion must not lock a unit
	// out of aiming/casting. Restore the actor-side capability the budget processor cleared on depletion.
	Unit->CanMove = true;
	Unit->CanAttack = true;

	FMassEntityManager* EntityManager = nullptr;
	FMassEntityHandle EntityHandle;
	if (Unit->GetMassEntityData(EntityManager, EntityHandle) && EntityManager && EntityManager->IsEntityValid(EntityHandle))
	{
		// Mirror onto the Mass state so the autonomous processors honour it immediately this tick, before
		// the actor->fragment sync runs next tick.
		if (FMassAIStateFragment* AIState = EntityManager->GetFragmentDataPtr<FMassAIStateFragment>(EntityHandle))
		{
			AIState->CanMove = true;
			AIState->CanAttack = true;
		}
		// Clear the budget-depletion latch so the budget processor tracks the unit again. Its budget is
		// still (near) 0, so any real move/attack it performs immediately re-spends to <=0 and re-depletes
		// -> reactivating for an ability grants the ability's aim/cast but NOT free sustained move/attack.
		if (FTBSMovementBudgetFragment* Budget = EntityManager->GetFragmentDataPtr<FTBSMovementBudgetFragment>(EntityHandle))
		{
			Budget->bBudgetDepleted = false;
		}
	}

	// Re-add the target-detection tag the budget processor stripped on depletion (FMassStateDetectTag),
	// so the unit can acquire/keep a target for the ability's aim/cast/attack state machine. Without it the
	// unit is "blind": no valid target -> UUnitIdleStateProcessor holds it in Idle and the ability never
	// visibly engages. No-op on clients / unbound entities.
	if (AMassUnitBase* MassUnit = Cast<AMassUnitBase>(Unit))
	{
		MassUnit->EditUnitDetection(true);
	}
}

int32 UTBSUnitFunctionLibrary::GetLivingUnitCountForTeam(const UObject* WorldContextObject, int32 TeamId, bool bCountBuildings, AUnitBase* IgnoreUnit)
{
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	if (!World)
	{
		return 0;
	}

	int32 Count = 0;
	for (TActorIterator<AUnitBase> It(World); It; ++It)
	{
		AUnitBase* Unit = *It;
		if (!IsValid(Unit) || Unit == IgnoreUnit || Unit->TeamId != TeamId)
		{
			continue;
		}
		if (Unit->bIsBuilding && !bCountBuildings)
		{
			continue;
		}
		if (Unit->GetUnitState() == UnitData::Dead)
		{
			continue;
		}
		++Count;
	}
	return Count;
}

float UTBSUnitFunctionLibrary::GetTeamTotalHealth(const UObject* WorldContextObject, int32 TeamId, bool bCountBuildings)
{
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	if (!World)
	{
		return 0.f;
	}

	float Total = 0.f;
	for (TActorIterator<AUnitBase> It(World); It; ++It)
	{
		AUnitBase* Unit = *It;
		if (!IsValid(Unit) || Unit->TeamId != TeamId)
		{
			continue;
		}
		if (Unit->bIsBuilding && !bCountBuildings)
		{
			continue;
		}
		if (Unit->GetUnitState() == UnitData::Dead)
		{
			continue;
		}
		if (Unit->Attributes)
		{
			Total += Unit->Attributes->GetHealth();
		}
	}
	return Total;
}

void UTBSUnitFunctionLibrary::ForceTeamIdleAndStop(const UObject* WorldContextObject, int32 TeamId)
{
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	if (!World)
	{
		return;
	}

	// Iterating AUnitBase (every unit IS an AMassUnitBase) lets us read the actor TeamId
	// while still passing the AMassUnitBase up-cast to the stop helper.
	for (TActorIterator<AUnitBase> It(World); It; ++It)
	{
		AUnitBase* Unit = *It;
		if (!IsValid(Unit) || Unit->TeamId != TeamId)
		{
			continue;
		}

		// Leave static buildings untouched; they don't move and shouldn't be re-stated.
		if (Unit->bIsBuilding)
		{
			continue;
		}

		ForceUnitIdleAndStop(Unit);
	}
}

// ---------------------------------------------------------------------------------------------
//  Team / targeting predicates
// ---------------------------------------------------------------------------------------------

bool UTBSUnitFunctionLibrary::IsHostileTeam(int32 MyTeamId, int64 MyAlliedTeamsMask, const AUnitBase* Other, int32 SpectatorTeamId)
{
	if (!IsValid(Other))
	{
		return false;
	}

	const int32 OtherTeamId = Other->TeamId;

	if (OtherTeamId == MyTeamId)
	{
		return false;
	}

	// The spectator team sits out the whole match with its units frozen; shooting at it is never intended.
	if (SpectatorTeamId >= 0 && OtherTeamId == SpectatorTeamId)
	{
		return false;
	}

	// Allied teams are friendly. Guard the shift: TeamId is an arbitrary int32 and only bits 0..63 exist.
	if (OtherTeamId >= 0 && OtherTeamId < 64 && (MyAlliedTeamsMask & (1LL << OtherTeamId)) != 0)
	{
		return false;
	}

	return true;
}

int32 UTBSUnitFunctionLibrary::GetSpectatorTeamId(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	if (!World)
	{
		return -1;
	}

	if (const ATBSGameState* GS = World->GetGameState<ATBSGameState>())
	{
		if (const UTBSTurnGameStateComponent* TurnComp = GS->TurnGameStateComponent)
		{
			return TurnComp->SpectatorTeamId;
		}
	}

	return -1;
}

bool UTBSUnitFunctionLibrary::IsFogVisibilityDataAvailable(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	if (!World)
	{
		return false;
	}

	// UUnitVisibilityProcessor declares ExecutionFlags = Client | Standalone. A world's flags come from
	// UE::Mass::Utils::GetProcessorExecutionFlagsForWorld (MassEntityUtils.cpp:16), which maps
	// NM_ListenServer -> Client|Server, NM_Client -> Client, NM_Standalone -> Standalone,
	// NM_DedicatedServer -> Server. The processor runs wherever those intersect, i.e. everywhere EXCEPT
	// a dedicated server. So a listen-server host DOES have valid IsMyTeam / IsVisibleEnemy and must be
	// fog-gated like any other viewer -- excluding it here would hand the host a wallhack.
	return World->GetNetMode() != NM_DedicatedServer;
}

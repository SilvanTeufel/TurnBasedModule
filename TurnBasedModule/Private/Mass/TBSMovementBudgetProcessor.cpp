// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Mass/TBSMovementBudgetProcessor.h"
#include "Mass/TBSMovementBudgetFragment.h"
#include "Mass/TBSUnitFunctionLibrary.h"
#include "MassCommonFragments.h"
#include "MassActorSubsystem.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "Mass/UnitMassTag.h"
#include "Characters/Unit/MassUnitBase.h"
#include "Characters/Unit/UnitBase.h"
#include "Game/TBSGameState.h"
#include "Components/TBSTurnGameStateComponent.h"

UTBSMovementBudgetProcessor::UTBSMovementBudgetProcessor()
{
	bAutoRegisterWithProcessingPhases = true;
	// Authority only (server + standalone): the movement budget is server-authoritative and
	// replicated to clients through UTBSUnitComponent. Running it on clients would double-count
	// distance. Standalone is included so solo/PIE play still depletes budget (kept consistent
	// with UTBSManaRegenProcessor, which resets it).
	ExecutionFlags = (int32)EProcessorExecutionFlags::Server | (int32)EProcessorExecutionFlags::Standalone;
	// We touch the owning Actor (to transition it to Idle + cancel movement) when a unit runs
	// out of budget, so this must run on the game thread.
	bRequiresGameThreadExecution = true;
	ExecutionOrder.ExecuteInGroup = UE::Mass::ProcessorGroupNames::Movement;
}

void UTBSMovementBudgetProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.Initialize(EntityManager);
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FTBSMovementBudgetFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FMassActorFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FMassCombatStatsFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FMassAIStateFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddTagRequirement<FMassStateDeadTag>(EMassFragmentPresence::None);
	EntityQuery.RegisterWithProcessor(*this);
}

void UTBSMovementBudgetProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	UWorld* World = GetWorld();
	if (!World) return;

	ATBSGameState* GameState = World->GetGameState<ATBSGameState>();
	if (!GameState || !GameState->TurnGameStateComponent || !GameState->TurnGameStateComponent->bIsTurnBasedGameplayEnabled)
	{
		return;
	}

	// Only the ACTIVE team spends budget. Inactive teams are frozen (CanMove=false) and shouldn't
	// have any displacement they might incur (knockback, physics) charged against them.
	const int32 ActiveTeamId = GameState->TurnGameStateComponent->ActiveTeamId;
	if (ActiveTeamId == -1)
	{
		return;
	}

	// Units that just exhausted their budget this frame. We collect them during iteration and
	// run the actual Idle/stop transition afterwards, so we never call the (re-entrant) actor
	// Mass helpers while the entity query is still iterating.
	TArray<AMassUnitBase*> UnitsToStop;

	EntityQuery.ForEachEntityChunk(Context, [&UnitsToStop, ActiveTeamId](FMassExecutionContext& ChunkContext)
	{
		const TConstArrayView<FTransformFragment> TransformList = ChunkContext.GetFragmentView<FTransformFragment>();
		const TArrayView<FTBSMovementBudgetFragment> BudgetList = ChunkContext.GetMutableFragmentView<FTBSMovementBudgetFragment>();
		const TArrayView<FMassActorFragment> ActorList = ChunkContext.GetMutableFragmentView<FMassActorFragment>();
		const TConstArrayView<FMassCombatStatsFragment> StatsList = ChunkContext.GetFragmentView<FMassCombatStatsFragment>();
		const TArrayView<FMassAIStateFragment> AIStateList = ChunkContext.GetMutableFragmentView<FMassAIStateFragment>();
		const int32 NumEntities = ChunkContext.GetNumEntities();

		for (int32 i = 0; i < NumEntities; ++i)
		{
			FTBSMovementBudgetFragment& Budget = BudgetList[i];
			FMassAIStateFragment& AIState = AIStateList[i];
			const FVector CurrentLocation = TransformList[i].GetTransform().GetLocation();

			// Keep LastPosition + attack baselines tracking every entity so a unit that isn't the active
			// team (or is already depleted) doesn't accumulate a huge phantom delta / spurious attack the
			// moment it becomes eligible.
			if (!Budget.bIsInitialized)
			{
				Budget.LastPosition = CurrentLocation;
				Budget.bIsInitialized = true;
				Budget.bPrevHasAttacked = AIState.HasAttacked;
				Budget.PrevFireCounter = AIState.ProjectileFireCounter;
				Budget.bAttackTrackingInitialized = true;
				continue;
			}
			if (!Budget.bAttackTrackingInitialized)
			{
				Budget.bPrevHasAttacked = AIState.HasAttacked;
				Budget.PrevFireCounter = AIState.ProjectileFireCounter;
				Budget.bAttackTrackingInitialized = true;
			}

			// Count autoattacks performed since last tick: melee = rising edge of HasAttacked, ranged =
			// increment(s) of the wrapping ProjectileFireCounter. Baselines are updated every tick (even
			// for inactive/depleted units) so no stale edge is charged when the unit next becomes active.
			int32 AttackCount = 0;
			if (AIState.HasAttacked && !Budget.bPrevHasAttacked)
			{
				++AttackCount;
			}
			AttackCount += static_cast<uint8>(AIState.ProjectileFireCounter - Budget.PrevFireCounter);
			Budget.bPrevHasAttacked = AIState.HasAttacked;
			Budget.PrevFireCounter = AIState.ProjectileFireCounter;

			if (StatsList[i].TeamId != ActiveTeamId || Budget.bBudgetDepleted)
			{
				Budget.LastPosition = CurrentLocation;
				continue;
			}

			// Spend the shared budget on distance moved AND attacks performed this tick.
			float Spend = 0.0f;

			const float DistanceMoved = FVector::Dist(CurrentLocation, Budget.LastPosition);
			Budget.LastPosition = CurrentLocation;
			if (DistanceMoved > 0.0f)
			{
				// Clamp so a single teleport / dash / knockback can't zero the whole budget in one frame.
				Spend += FMath::Min(DistanceMoved, Budget.MaxBudget);
			}
			if (AttackCount > 0 && Budget.AttackBudgetCost > 0.0f)
			{
				Spend += AttackCount * Budget.AttackBudgetCost;
			}

			if (Spend > 0.0f)
			{
				Budget.RemainingBudget -= Spend;

				if (Budget.RemainingBudget <= 0.0f)
				{
					Budget.RemainingBudget = 0.0f;
					Budget.bBudgetDepleted = true;

					// Enforce depletion at the Mass layer so the autonomous processors (not just player
					// commands) stop the unit moving AND attacking. The actor values (set below in
					// UnitsToStop) are the durable source — the fragment mirror here applies immediately
					// within this tick before the actor->fragment sync overwrites it next tick.
					AIState.CanMove = false;
					AIState.CanAttack = false;

					if (AMassUnitBase* Unit = Cast<AMassUnitBase>(ActorList[i].GetMutable()))
					{
						// Capture the unit's intrinsic capability BEFORE disabling it, so the per-turn
						// reset / freeze snapshot restore real values (a worker stays non-attacking).
						if (AUnitBase* UnitBase = Cast<AUnitBase>(Unit))
						{
							Budget.bSavedIntrinsicCanMove = UnitBase->CanMove;
							Budget.bSavedIntrinsicCanAttack = UnitBase->CanAttack;
						}
						UnitsToStop.Add(Unit);
					}
				}
			}
		}
	});

	// Transition each depleted unit to Idle, cancel its movement, and mirror CanMove/CanAttack=false onto
	// the actor. Done outside the query so the actor Mass calls (which use the entity manager's deferred
	// command buffer) run cleanly.
	for (AMassUnitBase* Unit : UnitsToStop)
	{
		if (AUnitBase* UnitBase = Cast<AUnitBase>(Unit))
		{
			UnitBase->CanMove = false;
			UnitBase->CanAttack = false;
		}
		UTBSUnitFunctionLibrary::ForceUnitIdleAndStop(Unit);

		// Pull the depleted unit out of target detection (remove FMassStateDetectTag). Clearing the target
		// + switching to Idle alone is NOT enough: the unit still carries the Detect tag, so the
		// DetectionProcessor immediately re-acquires (or squad-copies) a new target and the Idle/Chase/
		// Attack loop re-engages -> the unit visibly sticks in the Attack/Pause animation. Re-added next
		// turn by UTBSManaRegenProcessor. Done here (not in ForceUnitIdleAndStop) so the freeze path,
		// which shares that helper, is unaffected.
		Unit->EditUnitDetection(false);
	}
}

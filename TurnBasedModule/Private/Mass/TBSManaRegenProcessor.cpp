// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Mass/TBSManaRegenProcessor.h"
#include "Mass/TBSManaRegenFragment.h"
#include "Mass/TBSMovementBudgetFragment.h"
#include "MassCommonFragments.h"
#include "MassActorSubsystem.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "Mass/UnitMassTag.h"
#include "Game/TBSGameState.h"
#include "Components/TBSTurnGameStateComponent.h"
#include "Characters/Unit/UnitBase.h"
#include "GAS/AttributeSetBase.h"

UTBSManaRegenProcessor::UTBSManaRegenProcessor()
{
	bAutoRegisterWithProcessingPhases = true;
	// Authority only (server + standalone) so budget/mana reset runs in solo/PIE as well as in
	// networked play. Kept consistent with UTBSMovementBudgetProcessor.
	ExecutionFlags = (int32)EProcessorExecutionFlags::Server | (int32)EProcessorExecutionFlags::Standalone;
	ExecutionOrder.ExecuteInGroup = UE::Mass::ProcessorGroupNames::Tasks;
	bRequiresGameThreadExecution = true; // Touching Actors and GAS
}

void UTBSManaRegenProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.Initialize(EntityManager);
	EntityQuery.AddRequirement<FMassCombatStatsFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FMassActorFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FTBSManaRegenFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FTBSMovementBudgetFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FMassAIStateFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddTagRequirement<FMassStateDeadTag>(EMassFragmentPresence::None);
	EntityQuery.RegisterWithProcessor(*this);
}

void UTBSManaRegenProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	UWorld* World = GetWorld();
	if (!World) return;

	ATBSGameState* GameState = World->GetGameState<ATBSGameState>();
	if (!GameState || !GameState->TurnGameStateComponent || !GameState->TurnGameStateComponent->bIsTurnBasedGameplayEnabled) return;

	const int32 ActiveTeamId = GameState->TurnGameStateComponent->ActiveTeamId;
	const int32 TurnCounter = GameState->TurnGameStateComponent->TurnCounter;
	const float ManaRegenFraction = FMath::Clamp(GameState->TurnGameStateComponent->ManaRegenFraction, 0.0f, 1.0f);

	// No active team (warmup / teardown window): nothing to reset. Also prevents an entity legitimately
	// carrying TeamId == -1 from being treated as "the active team" — matches the sibling budget processor.
	if (ActiveTeamId == -1)
	{
		return;
	}

	EntityQuery.ForEachEntityChunk(Context, [&](FMassExecutionContext& ChunkContext)
	{
		const TConstArrayView<FMassCombatStatsFragment> StatsList = ChunkContext.GetFragmentView<FMassCombatStatsFragment>();
		const TArrayView<FMassActorFragment> ActorList = ChunkContext.GetMutableFragmentView<FMassActorFragment>();
		const TArrayView<FTBSManaRegenFragment> RegenList = ChunkContext.GetMutableFragmentView<FTBSManaRegenFragment>();
		const TArrayView<FTBSMovementBudgetFragment> BudgetList = ChunkContext.GetMutableFragmentView<FTBSMovementBudgetFragment>();
		const TArrayView<FMassAIStateFragment> AIStateList = ChunkContext.GetMutableFragmentView<FMassAIStateFragment>();
		const int32 NumEntities = ChunkContext.GetNumEntities();

		for (int32 i = 0; i < NumEntities; ++i)
		{
			if (StatsList[i].TeamId != ActiveTeamId)
			{
				continue;
			}

			FTBSManaRegenFragment& Regen = RegenList[i];
			if (Regen.LastRegenTurn == TurnCounter)
			{
				continue; // already reset for this turn
			}

			AActor* Actor = ActorList[i].GetMutable();
			AUnitBase* Unit = Cast<AUnitBase>(Actor);

			// Default policy: buildings do not receive per-turn budget/mana/cooldown resets. They still
			// participate in the CanMove/CanAttack freeze so a defensive tower only fires on its turn.
			if (Unit && Unit->bIsBuilding)
			{
				Regen.LastRegenTurn = TurnCounter;
				continue;
			}

			// If the actor isn't bound yet, defer the ENTIRE per-turn reset (Mass-side and actor-side)
			// to a later tick of this turn instead of doing a partial reset and stamping LastRegenTurn —
			// otherwise the once-per-turn guard above would suppress the actor-side Mana/CanMove reset
			// once the actor binds, and the unit would spend the whole turn without its action pool.
			if (!Unit)
			{
				continue; // retry next tick; LastRegenTurn intentionally left unstamped
			}

			// Reset Movement Budget
			FTBSMovementBudgetFragment& Budget = BudgetList[i];
			const bool bWasDepleted = Budget.bBudgetDepleted;
			Budget.RemainingBudget = Budget.MaxBudget;
			Budget.bIsInitialized = false; // Force re-sync position in MovementProcessor
			Budget.bBudgetDepleted = false; // Allow the unit to move (and deplete) again this turn

			// Only REVERSE the move/attack-disable the budget processor itself applied on depletion, and
			// restore the INTRINSIC values it captured (so a worker stays non-attacking, a fighter regains
			// both) rather than forcing true — which would clobber a unit another system intentionally
			// immobilised (crowd-control root, scripted hold) the moment its team's turn begins.
			if (bWasDepleted)
			{
				AIStateList[i].CanMove = Budget.bSavedIntrinsicCanMove;
				AIStateList[i].CanAttack = Budget.bSavedIntrinsicCanAttack;
				Unit->CanMove = Budget.bSavedIntrinsicCanMove;
				Unit->CanAttack = Budget.bSavedIntrinsicCanAttack;

				// Clear a leftover hard-stop tag only when undoing our own depletion (defensive: the
				// budget processor uses ForceUnitIdleAndStop, which does not add this tag).
				ChunkContext.Defer().RemoveTag<FMassStateStopMovementTag>(ChunkContext.GetEntity(i));

				// Re-enable the target detection the budget processor stripped on depletion (removed the
				// FMassStateDetectTag so the unit stopped re-acquiring). Only for units that can attack, so
				// it can engage again this turn; a non-combatant never used detection meaningfully.
				if (Budget.bSavedIntrinsicCanAttack)
				{
					Unit->EditUnitDetection(true);
				}
			}

			// Regenerate Mana (= the per-turn action-point pool). WeaponModule abilities that set a
			// ManaCost are gated/spent through this same Mana, so they integrate with the turn economy
			// purely via RTSUnitTemplate's GAS — no WeaponModule dependency needed here. The amount is
			// designer-configurable (ManaRegenFraction on the turn component / GameMode): 1.0 = full
			// refill, a fraction = partial (classic action-point economy), 0 = no regen.
			if (Unit->Attributes && ManaRegenFraction > 0.0f)
			{
				const float MaxMana = Unit->Attributes->GetMaxMana();
				if (ManaRegenFraction >= 1.0f)
				{
					Unit->Attributes->SetMana(MaxMana);
				}
				else
				{
					const float NewMana = FMath::Min(MaxMana, Unit->Attributes->GetMana() + MaxMana * ManaRegenFraction);
					Unit->Attributes->SetMana(NewMana);
				}
			}

			Regen.LastRegenTurn = TurnCounter;
		}
	});
}

// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Mass/TBSClientBudgetStopProcessor.h"
#include "Components/TBSUnitComponent.h"
#include "MassCommonFragments.h"
#include "MassActorSubsystem.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "MassMovementFragments.h"
#include "Mass/UnitMassTag.h"
#include "GameFramework/Actor.h"

UTBSClientBudgetStopProcessor::UTBSClientBudgetStopProcessor()
{
	bAutoRegisterWithProcessingPhases = true;
	// CLIENT only: the server has its own budget processor; on a listen-server host / standalone the
	// server path already stops the unit, so we must not double-drive it here.
	ExecutionFlags = (int32)EProcessorExecutionFlags::Client;
	// Reads the owning actor's replicated UTBSUnitComponent, so it must run on the game thread.
	bRequiresGameThreadExecution = true;
	ExecutionOrder.ExecuteInGroup = UE::Mass::ProcessorGroupNames::Movement;
}

void UTBSClientBudgetStopProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.Initialize(EntityManager);
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FMassActorFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FMassAIStateFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FMassVelocityFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FMassClientPredictionFragment>(EMassFragmentAccess::ReadWrite);
	// Only units the client currently thinks are moving. Once idled they drop out of this query.
	EntityQuery.AddTagRequirement<FMassStateRunTag>(EMassFragmentPresence::All);
	EntityQuery.AddTagRequirement<FMassStateDeadTag>(EMassFragmentPresence::None);
	EntityQuery.RegisterWithProcessor(*this);
}

void UTBSClientBudgetStopProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() != NM_Client)
	{
		return;
	}

	EntityQuery.ForEachEntityChunk(Context, [](FMassExecutionContext& ChunkContext)
	{
		const TConstArrayView<FTransformFragment> TransformList = ChunkContext.GetFragmentView<FTransformFragment>();
		const TConstArrayView<FMassActorFragment> ActorList = ChunkContext.GetFragmentView<FMassActorFragment>();
		const TArrayView<FMassAIStateFragment> AIStateList = ChunkContext.GetMutableFragmentView<FMassAIStateFragment>();
		const TArrayView<FMassVelocityFragment> VelocityList = ChunkContext.GetMutableFragmentView<FMassVelocityFragment>();
		const TArrayView<FMassClientPredictionFragment> PredList = ChunkContext.GetMutableFragmentView<FMassClientPredictionFragment>();
		const int32 NumEntities = ChunkContext.GetNumEntities();

		for (int32 i = 0; i < NumEntities; ++i)
		{
			const AActor* Actor = ActorList[i].Get();
			if (!Actor)
			{
				continue;
			}
			const UTBSUnitComponent* Comp = Actor->FindComponentByClass<UTBSUnitComponent>();
			// Only act once the replicated budget says the server stopped this unit.
			if (!Comp || Comp->CurrentMovementBudget > 0.0f)
			{
				continue;
			}

			// Client-safe "stop + go Idle" — mirrors URunStateProcessor::SwitchToIdleState's client branch:
			// collapse the prediction so the mover has nothing to chase, zero velocity, anchor the unit's
			// home to where it stands (so UIdleStateProcessor doesn't run it back to the old target), and
			// swap the movement/combat state tags for Idle.
			const FVector Loc = TransformList[i].GetTransform().GetLocation();

			FMassClientPredictionFragment& Pred = PredList[i];
			Pred.Location = Loc;
			Pred.PredDesiredSpeed = 0.0f;
			Pred.bHasData = true;

			VelocityList[i].Value = FVector::ZeroVector;

			FMassAIStateFragment& AIState = AIStateList[i];
			AIState.StoredLocation = Loc;
			AIState.SwitchingStateClient = true;

			const FMassEntityHandle Entity = ChunkContext.GetEntity(i);
			ChunkContext.Defer().RemoveTag<FMassStateRunTag>(Entity);
			ChunkContext.Defer().RemoveTag<FMassStateChaseTag>(Entity);
			ChunkContext.Defer().RemoveTag<FMassStateAttackTag>(Entity);
			ChunkContext.Defer().RemoveTag<FMassStatePauseTag>(Entity);
			ChunkContext.Defer().AddTag<FMassStateIdleTag>(Entity);
		}
	});
}

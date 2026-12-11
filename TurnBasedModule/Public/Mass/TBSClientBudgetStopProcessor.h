// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "MassProcessor.h"
// MassProcessor.h only forward-declares FMassEntityQuery; the by-value member below needs the
// complete type. Do not rely on it arriving transitively -- it does not in a Shipping build.
#include "MassEntityQuery.h"
#include "TBSClientBudgetStopProcessor.generated.h"

/**
 * CLIENT-side counterpart to UTBSMovementBudgetProcessor.
 *
 * The server stops a unit when its movement budget depletes, but the client runs its own Mass state
 * machine: it only leaves the Run state on ARRIVAL at the predicted destination, never because of
 * CanMove/budget. A unit stopped partway by budget depletion therefore never "arrives" and stays stuck
 * in the Run animation on the client. This processor reads the replicated remaining budget
 * (UTBSUnitComponent::CurrentMovementBudget) and, when it is depleted, applies the framework's own
 * client-safe stop recipe (collapse the client prediction, zero velocity, anchor StoredLocation, and
 * swap the Run tag for Idle) so the client visually matches the server.
 */
UCLASS()
class TURNBASEDMODULE_API UTBSClientBudgetStopProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UTBSClientBudgetStopProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
};

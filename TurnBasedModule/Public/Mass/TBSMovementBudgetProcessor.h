// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "MassProcessor.h"
#include "TBSMovementBudgetProcessor.generated.h"

/**
 * Processor to update the movement budget of units and stop them if they exceed it.
 */
UCLASS()
class TURNBASEDMODULE_API UTBSMovementBudgetProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UTBSMovementBudgetProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
};

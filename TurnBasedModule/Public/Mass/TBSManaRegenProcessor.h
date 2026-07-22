// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "MassProcessor.h"
#include "TBSManaRegenProcessor.generated.h"

/**
 * Processor to handle mana regeneration and movement budget reset at the start of a team's turn.
 */
UCLASS()
class TURNBASEDMODULE_API UTBSManaRegenProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UTBSManaRegenProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
};

// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "MassEntityTypes.h"
#include "TBSManaRegenFragment.generated.h"

/**
 * Fragment to track if a unit has already regenerated mana this turn.
 */
USTRUCT()
struct FTBSManaRegenFragment : public FMassFragment
{
	GENERATED_BODY()

	// The turn number when this unit last regenerated mana
	UPROPERTY()
	int32 LastRegenTurn = -1;
};

// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Game/TBSGameState.h"
#include "Components/TBSTurnGameStateComponent.h"
#include "Components/TBSAITurnComponent.h"

ATBSGameState::ATBSGameState()
{
	TurnGameStateComponent = CreateDefaultSubobject<UTBSTurnGameStateComponent>(TEXT("TurnGameStateComponent"));
	AITurnComponent = CreateDefaultSubobject<UTBSAITurnComponent>(TEXT("AITurnComponent"));
}

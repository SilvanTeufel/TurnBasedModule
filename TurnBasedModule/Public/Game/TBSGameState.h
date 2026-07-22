// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameStates/ResourceGameState.h"
#include "TBSGameState.generated.h"

class UTBSTurnGameStateComponent;
class UTBSAITurnComponent;

/**
 * GameState for the Turn-Based Module. Hosts the authoritative turn director and the built-in AI
 * orchestrator that drives human-less / forced-AI teams.
 */
UCLASS()
class TURNBASEDMODULE_API ATBSGameState : public AResourceGameState
{
	GENERATED_BODY()

public:
	ATBSGameState();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TBS")
	UTBSTurnGameStateComponent* TurnGameStateComponent;

	// Built-in minimal AI for human-less / forced-AI teams (bound to OnAITurnStarted). Toggle it off
	// via its bEnableBuiltInAI to supply your own AI orchestrator instead.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "TBS")
	UTBSAITurnComponent* AITurnComponent;
};

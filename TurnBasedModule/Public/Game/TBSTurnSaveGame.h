// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "TBSTurnSaveGame.generated.h"

/**
 * Serialised snapshot of the turn-director state (UTBSTurnGameStateComponent). Captures WHOSE turn it
 * is, the turn/round counters, the participating team set + round-robin cursor, the eliminated teams,
 * and the final match result. Per-unit freeze bookkeeping (FTBSTurnFreezeFragment) is intentionally NOT
 * stored — it is re-derived from the restored ActiveTeamId on load — so save/restore at a turn boundary.
 */
UCLASS()
class TURNBASEDMODULE_API UTBSTurnSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY()
	bool bMatchStarted = false;

	UPROPERTY()
	bool bMatchOver = false;

	UPROPERTY()
	int32 ActiveTeamId = -1;

	// Round-robin cursor over TeamIds at save time.
	UPROPERTY()
	int32 CurrentTeamIndex = -1;

	UPROPERTY()
	int32 TurnCounter = 0;

	UPROPERTY()
	int32 MaxTurns = 0;

	UPROPERTY()
	int32 SpectatorTeamId = 0;

	UPROPERTY()
	int32 WinningTeamId = -1;

	// ETBSMatchResultReason stored as its underlying integer to avoid a header dependency here.
	UPROPERTY()
	uint8 MatchResultReason = 0;

	UPROPERTY()
	float TurnTimeRemaining = 0.0f;

	UPROPERTY()
	float CurrentTurnDuration = 0.0f;

	UPROPERTY()
	TArray<int32> TeamIds;

	UPROPERTY()
	TArray<int32> EliminatedTeams;
};

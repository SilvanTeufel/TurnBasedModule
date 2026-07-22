// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameModes/ResourceGameMode.h"
#include "TBSGameMode.generated.h"

class UTBSTurnGameStateComponent;
class AUnitBase;

/** What happens to a team when its last human controller disconnects mid-match. */
UENUM(BlueprintType)
enum class ETBSDisconnectPolicy : uint8
{
	// The team plays on as an AI team (its future turns use the AI duration, and the AI orchestrator
	// drives it if one is present). The current turn, if it's theirs, is collapsed to the AI window so
	// remaining players don't wait out a full human timer of dead air. Default.
	ConvertToAI,
	// The team immediately surrenders (is marked eliminated); this may end the match.
	Surrender,
	// Do nothing special — the abandoned team's current human turn simply times out normally.
	Ignore
};

/**
 * Turn-based GameMode. Owns the turn-based configuration (pushed onto the GameState's turn
 * component), enumerates the participating teams, and evaluates the turn-based match RESULT
 * (last team standing) by extending the base win/lose evaluation.
 */
UCLASS()
class TURNBASEDMODULE_API ATBSGameMode : public AResourceGameMode
{
	GENERATED_BODY()

public:
	ATBSGameMode();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS")
	bool bUseTurnBasedGameplay = true;

	// Turn length for human teams (seconds).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS")
	float TurnDuration = 40.0f;

	// Turn length for AI / human-less teams (seconds).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS")
	float AITurnDuration = 4.0f;

	// Max number of full rounds before the match is decided by score. 0 = unlimited (elimination only).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS")
	int32 MaxTurns = 0;

	// Auto-start once the first participating player logs in (good for solo/PIE). Turn false and call
	// UTBSTurnGameStateComponent::StartMatch() from a lobby for staged multiplayer starts.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS")
	bool bAutoStartOnFirstPlayer = true;

	// If set, these are the participating teams (in order). If empty, teams are auto-gathered from
	// the units and controllers present when the match starts.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS")
	TArray<int32> ExplicitTeamIds;

	// Whether a team's buildings count toward keeping it "alive" for elimination. Default: units only.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|WinLose")
	bool bUnitEliminationCountsBuildings = false;

	// The spectator team: never takes a turn, excluded from win/lose, its units are frozen. Default 0
	// ("TeamId 0 = spectator"). Set -1 to disable. The system works with any other team IDs.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS")
	int32 SpectatorTeamId = 0;

	// Fraction of each unit's max Mana (the per-turn action-point pool) restored at the start of its
	// team's turn. 1.0 = full refill (default), 0 = no regen. Pushed onto the turn component and read
	// by the mana-regen Mass processor.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float ManaRegenPerTurnFraction = 1.0f;

	// What happens to a team when its last human controller disconnects mid-match.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS")
	ETBSDisconnectPolicy DisconnectPolicy = ETBSDisconnectPolicy::ConvertToAI;

	// Teams forced to be AI-driven even when a human owns them (short AI turns + built-in AI orchestrator
	// drives them). Human-less teams are AI automatically regardless of this list.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS")
	TArray<int32> ForcedAITeamIds;

	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void Logout(AController* Exiting) override;

	// Extends the base win/lose evaluation with turn-based last-team-standing elimination.
	virtual void CheckWinLoseCondition(AUnitBase* DestroyedUnit = nullptr) override;

protected:
	// Pushes this GameMode's turn-based config onto the turn component (before the first turn).
	void ConfigureTurnComponent(UTBSTurnGameStateComponent* TurnComp);

	// Populates the turn component's participating team set (explicit list, else auto-gathered).
	void GatherAndInitTeams(UTBSTurnGameStateComponent* TurnComp);

	// Authority-only: last-team-standing elimination result. Marks teams that have lost all units,
	// and declares the winner/draw once only one (or zero) team remains.
	void EvaluateTurnBasedResult(AUnitBase* DestroyedUnit);

	// Applies DisconnectPolicy when a controller leaves (authority-only, no-op off-match).
	void HandlePlayerDisconnect(AController* Exiting);

	// True if some human controller OTHER than Excluding still owns TeamId (co-op / shared team).
	bool TeamHasOtherHumanController(int32 TeamId, AController* Excluding) const;

private:
	// Warmup latch: a team only counts as eliminated once it has actually fielded at least one unit.
	UPROPERTY()
	TSet<int32> TeamsEverHadUnits;
};

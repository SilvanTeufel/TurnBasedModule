// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/TimerHandle.h"
#include "TBSTurnGameStateComponent.generated.h"

/** How a turn-based match concluded. */
UENUM(BlueprintType)
enum class ETBSMatchResultReason : uint8
{
	None,
	// A single team remained with living units (everyone else eliminated).
	Elimination,
	// The turn limit was reached; the winner was decided by score (living units, then total health).
	TurnLimit,
	// A player conceded.
	Surrender,
	// No single winner could be determined (e.g. the last teams were eliminated simultaneously).
	Draw
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnTurnStarted, int32, TeamId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnTurnEnded, int32, TeamId);
// TeamId that has no human controller just became active — bind this to drive an AI orchestrator.
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnAITurnStarted, int32, TeamId);
// Match decided. WinningTeamId == -1 means a draw. Second param is the reason.
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnMatchOver, int32, WinningTeamId, ETBSMatchResultReason, Reason);

/**
 * Authoritative turn-based director living on the GameState.
 *
 * Owns: whose turn it is (ActiveTeamId), the turn timer, the participating team set, and the final
 * match result (bMatchOver / WinningTeamId / reason) which is the single replicated source of truth
 * so late-joiners and spectators see the outcome. Drives the actual turn-based mechanic by freezing
 * every inactive team's units (CanMove/CanAttack = false) and unfreezing the active team each turn.
 */
UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class TURNBASEDMODULE_API UTBSTurnGameStateComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UTBSTurnGameStateComponent();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

public:
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "TBS")
	bool bIsTurnBasedGameplayEnabled = false;

	UPROPERTY(ReplicatedUsing = OnRep_ActiveTeamId, BlueprintReadOnly, Category = "TBS")
	int32 ActiveTeamId;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "TBS")
	float TurnTimeRemaining;

	// Duration of the turn currently in progress (== DefaultTurnDuration for human teams, or
	// DefaultAITurnDuration for AI/human-less teams). Replicated so UI can normalise the timer bar.
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "TBS")
	float CurrentTurnDuration = 40.0f;

	// Turn length for a human-controlled team.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS")
	float DefaultTurnDuration = 40.0f;

	// Turn length for an AI / human-less team (kept short so play doesn't stall on dead air). The
	// AI acts autonomously during this window via the always-on Mass processors (its team is the
	// only unfrozen one), then the turn auto-ends.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS")
	float DefaultAITurnDuration = 4.0f;

	// Participating teams, in turn order. Populated from the real teams in play (see InitializeTeams).
	// Excludes SpectatorTeamId.
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "TBS")
	TArray<int32> TeamIds;

	// A team that only watches: it never takes a turn, is excluded from the win/lose census, and its
	// units are frozen for the whole match. Default 0 (the convention "TeamId 0 = spectator"). Set to
	// -1 to disable spectator handling. The turn system otherwise works with ANY team IDs.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated, Category = "TBS")
	int32 SpectatorTeamId = 0;

	UPROPERTY(ReplicatedUsing = OnRep_TurnCounter, BlueprintReadOnly, Category = "TBS")
	int32 TurnCounter = 0;

	// Max number of full rounds before the match is decided by score. 0 = unlimited.
	// Server-authoritative and replicated: BlueprintReadOnly so a client Blueprint can't write a local
	// value that never gets corrected (the server only replicates on change). Configure it on the GameMode.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated, Category = "TBS")
	int32 MaxTurns = 0;

	// If true, the match auto-starts once the first participating player has logged in (good for
	// solo/PIE). If false, the host must call StartMatch() explicitly (e.g. from a lobby).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS")
	bool bAutoStartOnFirstPlayer = true;

	// Seconds between periodic re-assertions of the inactive-team freeze (authority). The turn-boundary
	// freeze sweep only catches units that exist at that instant; this re-freezes inactive/spectator
	// units that spawn mid-turn (reinforcements, summons, production) so they can't act out of turn.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS")
	float FreezeEnforcementInterval = 0.25f;

	// Fraction of MaxMana each unit's action pool (Mana) regenerates at the start of its team's turn.
	// 1.0 = full refill (default), 0 = none. Read by UTBSManaRegenProcessor (server/standalone only).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float ManaRegenFraction = 1.0f;

	// Teams listed here are driven by AI even if a human controller owns them (short AI turns +
	// OnAITurnStarted fires so the AI orchestrator drives them). A human-less team is always AI
	// regardless of this list — see IsAITeam(). Replicated so an owning client's IsMyTurn()/HUD gate
	// (which reads IsAITeam for the LOCAL team) correctly disables commands during its AI turn.
	// Server-authoritative and replicated -> BlueprintReadOnly (see MaxTurns). Configure it on the GameMode.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated, Category = "TBS")
	TArray<int32> ForcedAITeamIds;

	// --- Replicated match result (single source of truth) ---

	UPROPERTY(ReplicatedUsing = OnRep_MatchOver, BlueprintReadOnly, Category = "TBS|Result")
	bool bMatchOver = false;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "TBS|Result")
	int32 WinningTeamId = -1;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "TBS|Result")
	ETBSMatchResultReason MatchResultReason = ETBSMatchResultReason::None;

	// Teams that have been knocked out (no living units, or surrendered). Their turns are skipped.
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "TBS|Result")
	TArray<int32> EliminatedTeams;

	// --- Events ---

	UPROPERTY(BlueprintAssignable, Category = "TBS")
	FOnTurnStarted OnTurnStarted;

	UPROPERTY(BlueprintAssignable, Category = "TBS")
	FOnTurnEnded OnTurnEnded;

	UPROPERTY(BlueprintAssignable, Category = "TBS")
	FOnAITurnStarted OnAITurnStarted;

	UPROPERTY(BlueprintAssignable, Category = "TBS|Result")
	FOnMatchOver OnMatchOver;

	UFUNCTION()
	void OnRep_ActiveTeamId(int32 OldTeamId);

	UFUNCTION()
	void OnRep_MatchOver();

	UFUNCTION()
	void OnRep_TurnCounter();

	void StartTurn(int32 TeamId);

	UFUNCTION(BlueprintCallable, Category = "TBS")
	void SetTurnBasedGameplayEnabled(bool bEnabled);

	// Explicitly populate the participating team set + order (authority). Call before the first turn.
	UFUNCTION(BlueprintCallable, Category = "TBS")
	void InitializeTeams(const TArray<int32>& InTeamIds);

	// Begin the match: freezes everyone, then starts the first non-eliminated team's turn (authority).
	// Safe to call once; subsequent calls are ignored while a match is running / over.
	UFUNCTION(BlueprintCallable, Category = "TBS")
	void StartMatch();

	UFUNCTION(BlueprintCallable, Category = "TBS")
	void EndTurn();

	void NextTurn();

	// --- Result API (authority) ---

	// Records the final result, stops the turn loop and broadcasts OnMatchOver. Idempotent.
	UFUNCTION(BlueprintCallable, Category = "TBS|Result")
	void SetMatchResult(int32 InWinningTeamId, ETBSMatchResultReason Reason);

	// Marks a team eliminated (0 living units or conceded). Skips its future turns. Authority.
	UFUNCTION(BlueprintCallable, Category = "TBS|Result")
	void MarkTeamEliminated(int32 TeamId);

	// --- Save / Load (authority) ---
	// Serialises the turn-director state (whose turn, counters, team set, eliminations, result) to a
	// SaveGame slot. Per-unit freeze state lives in Mass fragments (not serialised) and is re-derived
	// from the restored ActiveTeamId on load, so take/restore the save at a turn boundary.

	UFUNCTION(BlueprintCallable, Category = "TBS|Save")
	bool SaveTurnState(const FString& SlotName, int32 UserIndex = 0);

	UFUNCTION(BlueprintCallable, Category = "TBS|Save")
	bool LoadTurnState(const FString& SlotName, int32 UserIndex = 0);

	UFUNCTION(BlueprintPure, Category = "TBS|Result")
	bool IsTeamEliminated(int32 TeamId) const { return EliminatedTeams.Contains(TeamId); }

	UFUNCTION(BlueprintPure, Category = "TBS|Result")
	bool IsMatchOver() const { return bMatchOver; }

	// True if some human PlayerController currently owns this team (SelectableTeamId == TeamId).
	UFUNCTION(BlueprintPure, Category = "TBS")
	bool HasHumanController(int32 TeamId) const;

	// True if this team is AI-driven this match: it's in ForcedAITeamIds, or it has no human controller.
	UFUNCTION(BlueprintPure, Category = "TBS")
	bool IsAITeam(int32 TeamId) const;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	// Round-robin cursor over TeamIds (server only).
	int32 CurrentTeamIndex = -1;

	// Server-only latches.
	bool bMatchStarted = false;
	bool bTurnTransitionInProgress = false;

	// Countdown to the next freeze re-assertion sweep (server only).
	float FreezeEnforcementTimer = 0.0f;

	// The turn timer + freeze enforcement are driven from a repeating world timer (below) rather than
	// TickComponent — component ticking on the GameState proved unreliable, so the max-turn-duration
	// auto-end never fired. A world timer always fires.
	FTimerHandle TurnDriverTimerHandle;
	float TurnDriverLastTime = 0.0f;
	void TurnDriverTick();

	// Applies the freeze policy for a just-started turn: unfreeze ActiveTeamId, freeze everyone else.
	void ApplyTurnFreezePolicy();

	// Re-freezes inactive + spectator teams (idempotent) so units spawned mid-turn can't act out of turn.
	void EnforceInactiveFreeze();

	// Client-only turn-transition bookkeeping so OnTurnStarted/OnTurnEnded fire exactly once per turn
	// even when ActiveTeamId repeats across turns (single participating team). Keyed on TurnCounter.
	int32 ClientLastTurnCounter = 0;
	int32 ClientLastActiveTeam = -1;
	void ClientBroadcastTurnTransition();
};

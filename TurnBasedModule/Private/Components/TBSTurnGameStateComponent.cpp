// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Components/TBSTurnGameStateComponent.h"
#include "TurnBasedModule.h"
#include "Mass/TBSUnitFunctionLibrary.h"
#include "Game/TBSTurnSaveGame.h"
#include "Controller/PlayerController/CameraControllerBase.h"
#include "Net/UnrealNetwork.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"

UTBSTurnGameStateComponent::UTBSTurnGameStateComponent()
{
	// Tick is not used — the turn timer + freeze enforcement run off a repeating world timer (see
	// BeginPlay / TurnDriverTick) because component ticking on the GameState proved unreliable, so the
	// max-turn-duration auto-end never fired.
	PrimaryComponentTick.bCanEverTick = false;
	bReplicateUsingRegisteredSubObjectList = true;
	SetIsReplicatedByDefault(true);

	ActiveTeamId = -1;
	TurnTimeRemaining = 0.0f;
	CurrentTurnDuration = DefaultTurnDuration;
}

void UTBSTurnGameStateComponent::BeginPlay()
{
	Super::BeginPlay();

	// Drive the turn timer + freeze enforcement from a repeating world timer instead of the component
	// tick (which proved unreliable on the GameState). The callback self-guards on authority + match
	// state, so starting it unconditionally is safe; the initial StartMatch still comes from
	// SetTurnBasedGameplayEnabled() (called by the GameMode in PostLogin, after BeginPlay).
	if (UWorld* World = GetWorld())
	{
		TurnDriverLastTime = World->GetTimeSeconds();
		World->GetTimerManager().SetTimer(TurnDriverTimerHandle, this, &UTBSTurnGameStateComponent::TurnDriverTick, 0.1f, true);
	}
}

void UTBSTurnGameStateComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(TurnDriverTimerHandle);
	}
	Super::EndPlay(EndPlayReason);
}

void UTBSTurnGameStateComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	// Turn timer + freeze enforcement moved to TurnDriverTick() (world timer). Tick is disabled.
}

void UTBSTurnGameStateComponent::TurnDriverTick()
{
	if (GetOwnerRole() != ROLE_Authority)
	{
		return;
	}
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const float Now = World->GetTimeSeconds();
	// Clamp so a single hitch (level stream, GC) can't consume an entire turn in one step.
	const float Delta = FMath::Clamp(Now - TurnDriverLastTime, 0.0f, 0.5f);
	TurnDriverLastTime = Now;

	// The turn timer only runs while a match is actively in progress.
	if (!bIsTurnBasedGameplayEnabled || bMatchOver || !bMatchStarted)
	{
		return;
	}

	// Periodically re-assert the inactive-team freeze so units spawned mid-turn on an inactive (or the
	// spectator) team can't act during the active team's turn — the turn-boundary sweep only froze the
	// units that existed at that instant. Done before the timer so an ending turn transitions cleanly.
	FreezeEnforcementTimer -= Delta;
	if (FreezeEnforcementTimer <= 0.0f)
	{
		FreezeEnforcementTimer = FMath::Max(FreezeEnforcementInterval, 0.05f);
		EnforceInactiveFreeze();
	}

	// Count the active turn down; auto-end at zero.
	if (TurnTimeRemaining > 0.0f)
	{
		TurnTimeRemaining -= Delta;
		if (TurnTimeRemaining <= 0.0f)
		{
			TurnTimeRemaining = 0.0f;
			EndTurn();
		}
	}
}

void UTBSTurnGameStateComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UTBSTurnGameStateComponent, bIsTurnBasedGameplayEnabled);
	DOREPLIFETIME(UTBSTurnGameStateComponent, ActiveTeamId);
	DOREPLIFETIME(UTBSTurnGameStateComponent, TurnTimeRemaining);
	DOREPLIFETIME(UTBSTurnGameStateComponent, CurrentTurnDuration);
	DOREPLIFETIME(UTBSTurnGameStateComponent, TeamIds);
	DOREPLIFETIME(UTBSTurnGameStateComponent, SpectatorTeamId);
	DOREPLIFETIME(UTBSTurnGameStateComponent, TurnCounter);
	DOREPLIFETIME(UTBSTurnGameStateComponent, MaxTurns);
	DOREPLIFETIME(UTBSTurnGameStateComponent, bMatchOver);
	DOREPLIFETIME(UTBSTurnGameStateComponent, WinningTeamId);
	DOREPLIFETIME(UTBSTurnGameStateComponent, MatchResultReason);
	DOREPLIFETIME(UTBSTurnGameStateComponent, EliminatedTeams);
	DOREPLIFETIME(UTBSTurnGameStateComponent, ForcedAITeamIds);
}

void UTBSTurnGameStateComponent::OnRep_ActiveTeamId(int32 OldTeamId)
{
	// Match torn down mid-flight (ActiveTeamId -> -1 without advancing TurnCounter): end the old team's
	// turn. Regular turn changes are delivered through ClientBroadcastTurnTransition (keyed on
	// TurnCounter) so they still fire when ActiveTeamId repeats across turns (single-team match).
	if (ActiveTeamId == -1)
	{
		if (OldTeamId != -1)
		{
			OnTurnEnded.Broadcast(OldTeamId);
		}
		ClientLastActiveTeam = -1;
		return;
	}

	ClientBroadcastTurnTransition();
}

void UTBSTurnGameStateComponent::OnRep_TurnCounter()
{
	ClientBroadcastTurnTransition();
}

void UTBSTurnGameStateComponent::ClientBroadcastTurnTransition()
{
	// Fires exactly once per turn on remote clients. ActiveTeamId's RepNotify alone misses a turn when
	// the same team plays twice in a row (a single participating team), because an unchanged property
	// value is never replicated / never notifies. TurnCounter advances every StartTurn, so we dedup on
	// it: both OnReps route here, but only the first one for a given TurnCounter broadcasts.
	if (TurnCounter == ClientLastTurnCounter)
	{
		return;
	}
	ClientLastTurnCounter = TurnCounter;

	if (ClientLastActiveTeam != -1)
	{
		OnTurnEnded.Broadcast(ClientLastActiveTeam);
	}
	ClientLastActiveTeam = ActiveTeamId;
	if (ActiveTeamId != -1)
	{
		OnTurnStarted.Broadcast(ActiveTeamId);
	}
}

void UTBSTurnGameStateComponent::OnRep_MatchOver()
{
	if (bMatchOver)
	{
		OnMatchOver.Broadcast(WinningTeamId, MatchResultReason);
	}
}

bool UTBSTurnGameStateComponent::HasHumanController(int32 TeamId) const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		if (const ACameraControllerBase* PC = Cast<ACameraControllerBase>(It->Get()))
		{
			// bIsAi is set by the GameMode on AI-spawned controllers; everything else is a human.
			if (!PC->bIsAi && PC->SelectableTeamId == TeamId)
			{
				return true;
			}
		}
	}
	return false;
}

bool UTBSTurnGameStateComponent::IsAITeam(int32 TeamId) const
{
	return ForcedAITeamIds.Contains(TeamId) || !HasHumanController(TeamId);
}

void UTBSTurnGameStateComponent::InitializeTeams(const TArray<int32>& InTeamIds)
{
	if (GetOwnerRole() < ROLE_Authority)
	{
		return;
	}
	// Never re-partition the team set mid-match (would corrupt the round-robin cursor / turn order).
	if (bMatchStarted)
	{
		return;
	}

	// Preserve caller-supplied order (ExplicitTeamIds is documented as the turn order). The
	// auto-gather path in the GameMode sorts its set before calling this for a stable default order.
	// The spectator team never participates in the rotation.
	TeamIds.Reset();
	for (int32 Id : InTeamIds)
	{
		if (Id >= 0 && Id != SpectatorTeamId)
		{
			TeamIds.AddUnique(Id);
		}
	}
	CurrentTeamIndex = -1;
}

void UTBSTurnGameStateComponent::StartMatch()
{
	if (GetOwnerRole() < ROLE_Authority)
	{
		return;
	}
	if (bMatchStarted || bMatchOver || !bIsTurnBasedGameplayEnabled)
	{
		return;
	}

	if (TeamIds.Num() == 0)
	{
		// No participating (non-spectator) teams were found. Don't invent teams (0 may be the
		// spectator); just warn and bail so nothing runs in a broken state.
		UE_LOG(LogTurnBasedModule, Warning, TEXT("[TBS] StartMatch: no participating TeamIds (all spectator/empty). Set ExplicitTeamIds on the GameMode or place team units."));
		return;
	}

	bMatchStarted = true;
	CurrentTeamIndex = -1;

	// Park the spectator team's units for the whole match so neutral/observer units never act.
	if (SpectatorTeamId >= 0)
	{
		UTBSUnitFunctionLibrary::FreezeTeam(this, SpectatorTeamId);
	}

	NextTurn();
}

void UTBSTurnGameStateComponent::StartTurn(int32 TeamId)
{
	ActiveTeamId = TeamId;

	const bool bHuman = !IsAITeam(TeamId);
	// A human-less team has no controller to press End Turn, so its turn can only end via the timer.
	// Guarantee a positive AI turn length even if DefaultAITurnDuration is misconfigured to <= 0 —
	// otherwise TurnTimeRemaining starts at 0, the timer never counts down, and the match hangs on
	// the AI's turn. (Human turns may legitimately be 0 = untimed, since a human can end manually.)
	CurrentTurnDuration = bHuman ? DefaultTurnDuration : FMath::Max(DefaultAITurnDuration, 0.5f);
	TurnTimeRemaining = CurrentTurnDuration;
	TurnCounter++;

	// Core turn-based mechanic: only the active team may act.
	ApplyTurnFreezePolicy();

	// Attacks are opt-in for a HUMAN team: after unfreezing, silence its units' auto-attack so they sit
	// still until the player marks a target (right-click) and confirms with Space. Done ONCE here (not in
	// the periodic freeze sweep) so a mid-turn Space command isn't clobbered a quarter-second later. AI
	// teams keep auto-attack so they fight autonomously during their (short) turn.
	if (bHuman)
	{
		UTBSUnitFunctionLibrary::DisableTeamAutoAttack(this, TeamId);
	}

	OnTurnStarted.Broadcast(ActiveTeamId);

	// Hand off to an AI driver for a human-less team (bind OnAITurnStarted to an orchestrator BT).
	// Even if nothing is bound, the active team's units act autonomously via the always-on Mass
	// processors during the (short) AI turn window, then the timer auto-ends the turn.
	if (!bHuman)
	{
		OnAITurnStarted.Broadcast(ActiveTeamId);
	}
}

void UTBSTurnGameStateComponent::ApplyTurnFreezePolicy()
{
	// Freeze every participating team except the active one; unfreeze the active team.
	for (int32 TeamId : TeamIds)
	{
		if (TeamId == ActiveTeamId)
		{
			UTBSUnitFunctionLibrary::UnfreezeTeam(this, TeamId);
		}
		else
		{
			UTBSUnitFunctionLibrary::FreezeTeam(this, TeamId);
		}
	}
}

void UTBSTurnGameStateComponent::EnforceInactiveFreeze()
{
	// Keep the spectator team parked. It's excluded from TeamIds, so ApplyTurnFreezePolicy never touches
	// it; without this a spectator unit spawned after StartMatch would never be frozen for the match.
	if (SpectatorTeamId >= 0)
	{
		UTBSUnitFunctionLibrary::FreezeTeam(this, SpectatorTeamId);
	}

	// Re-freeze inactive participating teams (and unfreeze the active one). FreezeUnit/UnfreezeUnit are
	// idempotent — they early-out on bFrozen — so this is a cheap no-op for units already in the correct
	// state and only acts on units that appeared since the last sweep. UnfreezeUnit does not re-touch an
	// active-team unit whose CanMove the budget processor set false (that unit isn't frozen), so the
	// periodic sweep never fights per-turn budget depletion.
	ApplyTurnFreezePolicy();
}

void UTBSTurnGameStateComponent::SetTurnBasedGameplayEnabled(bool bEnabled)
{
	if (GetOwnerRole() < ROLE_Authority)
	{
		return;
	}

	const bool bOldEnabled = bIsTurnBasedGameplayEnabled;
	bIsTurnBasedGameplayEnabled = bEnabled;

	if (bEnabled && !bOldEnabled)
	{
		if (bAutoStartOnFirstPlayer)
		{
			StartMatch();
		}
	}
	else if (!bEnabled && bOldEnabled)
	{
		// Tear the match down cleanly: stop the timer, release every frozen unit, reset the cursor.
		const int32 EndingTeamId = ActiveTeamId;
		TurnTimeRemaining = 0.0f;
		ActiveTeamId = -1;
		CurrentTeamIndex = -1;
		bMatchStarted = false;

		for (int32 TeamId : TeamIds)
		{
			UTBSUnitFunctionLibrary::UnfreezeTeam(this, TeamId);
		}

		if (EndingTeamId != -1)
		{
			OnTurnEnded.Broadcast(EndingTeamId);
		}
	}
}

void UTBSTurnGameStateComponent::EndTurn()
{
	if (GetOwnerRole() < ROLE_Authority)
	{
		return;
	}
	if (!bIsTurnBasedGameplayEnabled || bMatchOver || !bMatchStarted)
	{
		return;
	}
	// Re-entrancy guard: a Blueprint EndTurn() or an OnTurnEnded handler must not re-enter mid-transition.
	if (bTurnTransitionInProgress)
	{
		return;
	}
	bTurnTransitionInProgress = true;

	const int32 EndingTeamId = ActiveTeamId;

	// Cancel any in-flight movement and blend the ending team to Idle immediately (the subsequent
	// FreezeTeam in the next StartTurn also does this, but doing it now avoids a one-frame drift).
	if (EndingTeamId != -1)
	{
		UTBSUnitFunctionLibrary::ForceTeamIdleAndStop(this, EndingTeamId);
	}

	OnTurnEnded.Broadcast(EndingTeamId);

	// Turn-limit victory: once every team has taken MaxTurns turns, decide by score.
	if (MaxTurns > 0 && TeamIds.Num() > 0 && TurnCounter >= MaxTurns * TeamIds.Num())
	{
		// Score = living units, tiebreak by total health. Highest wins; exact tie => draw.
		int32 BestTeam = -1;
		int32 BestUnits = -1;
		float BestHealth = -1.0f;
		bool bTie = false;

		for (int32 TeamId : TeamIds)
		{
			if (EliminatedTeams.Contains(TeamId))
			{
				continue;
			}
			const int32 Units = UTBSUnitFunctionLibrary::GetLivingUnitCountForTeam(this, TeamId, false, nullptr);
			const float Health = UTBSUnitFunctionLibrary::GetTeamTotalHealth(this, TeamId, false);

			if (Units > BestUnits || (Units == BestUnits && Health > BestHealth))
			{
				BestTeam = TeamId;
				BestUnits = Units;
				BestHealth = Health;
				bTie = false;
			}
			else if (Units == BestUnits && FMath::IsNearlyEqual(Health, BestHealth))
			{
				bTie = true;
			}
		}

		bTurnTransitionInProgress = false;
		SetMatchResult(bTie ? -1 : BestTeam, bTie ? ETBSMatchResultReason::Draw : ETBSMatchResultReason::TurnLimit);
		return;
	}

	NextTurn();

	bTurnTransitionInProgress = false;
}

void UTBSTurnGameStateComponent::NextTurn()
{
	if (bMatchOver || TeamIds.Num() == 0)
	{
		return;
	}

	// Advance to the next non-eliminated team, scanning at most one full cycle.
	const int32 NumTeams = TeamIds.Num();
	for (int32 Step = 0; Step < NumTeams; ++Step)
	{
		CurrentTeamIndex = (CurrentTeamIndex + 1) % NumTeams;
		const int32 CandidateTeam = TeamIds[CurrentTeamIndex];
		if (!EliminatedTeams.Contains(CandidateTeam))
		{
			StartTurn(CandidateTeam);
			return;
		}
	}

	// No eligible team left — everyone is eliminated. Declare a draw (single-survivor cases are
	// already resolved by the elimination evaluator before we reach here).
	SetMatchResult(-1, ETBSMatchResultReason::Draw);
}

void UTBSTurnGameStateComponent::SetMatchResult(int32 InWinningTeamId, ETBSMatchResultReason Reason)
{
	if (GetOwnerRole() < ROLE_Authority)
	{
		return;
	}
	if (bMatchOver)
	{
		return; // idempotent — first result wins
	}

	bMatchOver = true;
	WinningTeamId = InWinningTeamId;
	MatchResultReason = Reason;
	TurnTimeRemaining = 0.0f;

	// Authority does not receive its own OnRep, so broadcast here; clients broadcast via OnRep_MatchOver.
	OnMatchOver.Broadcast(WinningTeamId, MatchResultReason);
}

void UTBSTurnGameStateComponent::MarkTeamEliminated(int32 TeamId)
{
	if (GetOwnerRole() < ROLE_Authority)
	{
		return;
	}
	if (TeamId >= 0)
	{
		EliminatedTeams.AddUnique(TeamId);
	}
}

bool UTBSTurnGameStateComponent::SaveTurnState(const FString& SlotName, int32 UserIndex)
{
	if (GetOwnerRole() < ROLE_Authority)
	{
		return false;
	}

	UTBSTurnSaveGame* Save = Cast<UTBSTurnSaveGame>(UGameplayStatics::CreateSaveGameObject(UTBSTurnSaveGame::StaticClass()));
	if (!Save)
	{
		return false;
	}

	Save->bMatchStarted = bMatchStarted;
	Save->bMatchOver = bMatchOver;
	Save->ActiveTeamId = ActiveTeamId;
	Save->CurrentTeamIndex = CurrentTeamIndex;
	Save->TurnCounter = TurnCounter;
	Save->MaxTurns = MaxTurns;
	Save->SpectatorTeamId = SpectatorTeamId;
	Save->WinningTeamId = WinningTeamId;
	Save->MatchResultReason = static_cast<uint8>(MatchResultReason);
	Save->TurnTimeRemaining = TurnTimeRemaining;
	Save->CurrentTurnDuration = CurrentTurnDuration;
	Save->TeamIds = TeamIds;
	Save->EliminatedTeams = EliminatedTeams;

	return UGameplayStatics::SaveGameToSlot(Save, SlotName, UserIndex);
}

bool UTBSTurnGameStateComponent::LoadTurnState(const FString& SlotName, int32 UserIndex)
{
	if (GetOwnerRole() < ROLE_Authority)
	{
		return false;
	}
	if (!UGameplayStatics::DoesSaveGameExist(SlotName, UserIndex))
	{
		return false;
	}

	UTBSTurnSaveGame* Save = Cast<UTBSTurnSaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, UserIndex));
	if (!Save)
	{
		return false;
	}

	bMatchStarted = Save->bMatchStarted;
	bMatchOver = Save->bMatchOver;
	ActiveTeamId = Save->ActiveTeamId;
	CurrentTeamIndex = Save->CurrentTeamIndex;
	TurnCounter = Save->TurnCounter;
	MaxTurns = Save->MaxTurns;
	SpectatorTeamId = Save->SpectatorTeamId;
	WinningTeamId = Save->WinningTeamId;
	MatchResultReason = static_cast<ETBSMatchResultReason>(Save->MatchResultReason);
	TurnTimeRemaining = Save->TurnTimeRemaining;
	CurrentTurnDuration = Save->CurrentTurnDuration;
	TeamIds = Save->TeamIds;
	EliminatedTeams = Save->EliminatedTeams;

	// Keep the client-side turn-transition dedup consistent so a post-load turn change still broadcasts.
	ClientLastTurnCounter = TurnCounter;
	ClientLastActiveTeam = ActiveTeamId;

	// Per-unit freeze lives in Mass fragments (not serialised), so re-derive it from the restored active
	// team: park spectators + every inactive team, unfreeze the active team.
	if (SpectatorTeamId >= 0)
	{
		UTBSUnitFunctionLibrary::FreezeTeam(this, SpectatorTeamId);
	}
	ApplyTurnFreezePolicy();

	// Refresh listeners on the authority (clients update via replication + their OnReps).
	if (bMatchOver)
	{
		OnMatchOver.Broadcast(WinningTeamId, MatchResultReason);
	}
	else if (ActiveTeamId != -1)
	{
		OnTurnStarted.Broadcast(ActiveTeamId);
	}

	return true;
}

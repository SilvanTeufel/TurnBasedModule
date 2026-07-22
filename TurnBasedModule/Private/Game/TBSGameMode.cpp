// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Game/TBSGameMode.h"
#include "Game/TBSGameState.h"
#include "Components/TBSTurnGameStateComponent.h"
#include "Mass/TBSUnitFunctionLibrary.h"
#include "Hud/TBSHUD.h"
#include "Characters/Unit/UnitBase.h"
#include "Controller/PlayerController/CameraControllerBase.h"
#include "Actors/WinLoseConfigActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"

ATBSGameMode::ATBSGameMode()
{
	GameStateClass = ATBSGameState::StaticClass();
	// Turn-based HUD (RTST HUD + inline per-unit movement-budget bar). A Blueprint GameMode may still
	// override HUDClass; this is just the C++ default so the movement bar works out of the box.
	HUDClass = ATBSHUD::StaticClass();
}

void ATBSGameMode::PostLogin(APlayerController* NewPlayer)
{
	Super::PostLogin(NewPlayer);

	ATBSGameState* TBSGameState = GetGameState<ATBSGameState>();
	if (TBSGameState && TBSGameState->TurnGameStateComponent)
	{
		UTBSTurnGameStateComponent* TurnComp = TBSGameState->TurnGameStateComponent;
		ConfigureTurnComponent(TurnComp);
		GatherAndInitTeams(TurnComp);
		// Enabling for the first time auto-starts the match (if bAutoStartOnFirstPlayer). Subsequent
		// logins are no-ops for the already-running match.
		TurnComp->SetTurnBasedGameplayEnabled(bUseTurnBasedGameplay);
	}
}

void ATBSGameMode::ConfigureTurnComponent(UTBSTurnGameStateComponent* TurnComp)
{
	if (!TurnComp)
	{
		return;
	}
	TurnComp->DefaultTurnDuration = TurnDuration;
	TurnComp->DefaultAITurnDuration = AITurnDuration;
	TurnComp->MaxTurns = MaxTurns;
	TurnComp->bAutoStartOnFirstPlayer = bAutoStartOnFirstPlayer;
	TurnComp->SpectatorTeamId = SpectatorTeamId;
	TurnComp->ManaRegenFraction = ManaRegenPerTurnFraction;
	TurnComp->ForcedAITeamIds = ForcedAITeamIds;
}

void ATBSGameMode::Logout(AController* Exiting)
{
	HandlePlayerDisconnect(Exiting);
	Super::Logout(Exiting);
}

void ATBSGameMode::HandlePlayerDisconnect(AController* Exiting)
{
	if (!HasAuthority())
	{
		return;
	}

	const ACameraControllerBase* LeavingPC = Cast<ACameraControllerBase>(Exiting);
	if (!LeavingPC || LeavingPC->SelectableTeamId < 0)
	{
		return;
	}
	const int32 TeamId = LeavingPC->SelectableTeamId;

	ATBSGameState* TBSGameState = GetGameState<ATBSGameState>();
	UTBSTurnGameStateComponent* TurnComp = TBSGameState ? TBSGameState->TurnGameStateComponent : nullptr;
	if (!TurnComp || !TurnComp->bIsTurnBasedGameplayEnabled || TurnComp->IsMatchOver())
	{
		return;
	}

	// Another human still owns this team (co-op / shared team) → the team isn't actually abandoned.
	if (TeamHasOtherHumanController(TeamId, Exiting))
	{
		return;
	}

	switch (DisconnectPolicy)
	{
	case ETBSDisconnectPolicy::Surrender:
		TurnComp->MarkTeamEliminated(TeamId);
		// Re-run elimination so a resulting last-team-standing win is declared.
		CheckWinLoseCondition(nullptr);
		// If the abandoning team was mid-turn (and the match didn't just end), hand the turn on.
		if (!TurnComp->IsMatchOver() && TurnComp->ActiveTeamId == TeamId)
		{
			TurnComp->EndTurn();
		}
		break;

	case ETBSDisconnectPolicy::ConvertToAI:
		// The team is now human-less, so future turns are AI automatically (HasHumanController is false).
		// If it's mid-turn on this team, force a guaranteed-positive finite AI window so the turn actually
		// ends: nobody can press End Turn now, OnAITurnStarted already fired (as a human turn) so the AI
		// orchestrator won't drive/end it, and an untimed human turn (DefaultTurnDuration == 0 →
		// TurnTimeRemaining == 0) would otherwise never tick down and would hang the match. Collapse a
		// long remaining timer to the AI window; leave an already-short positive timer alone.
		if (TurnComp->ActiveTeamId == TeamId)
		{
			const float AIWindow = FMath::Max(TurnComp->DefaultAITurnDuration, 0.5f);
			if (TurnComp->TurnTimeRemaining <= 0.0f || TurnComp->TurnTimeRemaining > AIWindow)
			{
				TurnComp->TurnTimeRemaining = AIWindow;
			}
		}
		break;

	case ETBSDisconnectPolicy::Ignore:
	default:
		break;
	}
}

bool ATBSGameMode::TeamHasOtherHumanController(int32 TeamId, AController* Excluding) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	for (FConstControllerIterator It = World->GetControllerIterator(); It; ++It)
	{
		AController* Controller = It->Get();
		if (Controller == Excluding)
		{
			continue;
		}
		if (const ACameraControllerBase* PC = Cast<ACameraControllerBase>(Controller))
		{
			if (!PC->bIsAi && PC->SelectableTeamId == TeamId)
			{
				return true;
			}
		}
	}
	return false;
}

void ATBSGameMode::GatherAndInitTeams(UTBSTurnGameStateComponent* TurnComp)
{
	if (!TurnComp)
	{
		return;
	}

	// Explicit list wins.
	if (ExplicitTeamIds.Num() > 0)
	{
		TurnComp->InitializeTeams(ExplicitTeamIds);
		return;
	}

	// Auto-gather: every team that currently fields a unit, plus every team a controller owns.
	// (InitializeTeams itself no-ops once the match has started, so this can't disturb a live match.)
	TArray<int32> Gathered;

	UWorld* World = GetWorld();
	if (World)
	{
		for (TActorIterator<AUnitBase> It(World); It; ++It)
		{
			AUnitBase* Unit = *It;
			if (IsValid(Unit) && Unit->TeamId >= 0)
			{
				Gathered.AddUnique(Unit->TeamId);
			}
		}

		for (FConstControllerIterator It = World->GetControllerIterator(); It; ++It)
		{
			if (const ACameraControllerBase* PC = Cast<ACameraControllerBase>(It->Get()))
			{
				if (PC->SelectableTeamId >= 0)
				{
					Gathered.AddUnique(PC->SelectableTeamId);
				}
			}
		}
	}

	// Stable, deterministic default order for the auto-gathered set (unit/controller iteration order
	// is otherwise arbitrary). ExplicitTeamIds bypasses this and keeps the designer-specified order.
	// InitializeTeams drops the spectator team, so we don't invent teams here (0 may be spectator).
	Gathered.Sort();

	TurnComp->InitializeTeams(Gathered);
}

void ATBSGameMode::CheckWinLoseCondition(AUnitBase* DestroyedUnit)
{
	// Preserve the base bookkeeping + building/tag/resource/time conditions first. Super early-returns
	// when it has already triggered a result, so calling it is always safe.
	Super::CheckWinLoseCondition(DestroyedUnit);

	EvaluateTurnBasedResult(DestroyedUnit);
}

void ATBSGameMode::EvaluateTurnBasedResult(AUnitBase* DestroyedUnit)
{
	if (!HasAuthority())
	{
		return;
	}

	ATBSGameState* TBSGameState = GetGameState<ATBSGameState>();
	UTBSTurnGameStateComponent* TurnComp = TBSGameState ? TBSGameState->TurnGameStateComponent : nullptr;
	if (!TurnComp || !TurnComp->bIsTurnBasedGameplayEnabled || TurnComp->IsMatchOver())
	{
		return;
	}
	if (TurnComp->TeamIds.Num() == 0 || TurnComp->ActiveTeamId == -1)
	{
		// No participating teams yet, or the first turn hasn't started — nothing to decide (warmup).
		return;
	}

	// Per-team living census. The dying unit is excluded because it is NOT yet flagged Dead when
	// AUnitBase::DeadEffectsAndEvents calls CheckWinLoseCondition (SetUnitState(Dead) happens after).
	int32 AliveTeams = 0;
	int32 LastAliveTeam = -1;

	for (int32 TeamId : TurnComp->TeamIds)
	{
		const int32 Living = UTBSUnitFunctionLibrary::GetLivingUnitCountForTeam(this, TeamId, bUnitEliminationCountsBuildings, DestroyedUnit);

		// Warmup latch: record that this team has fielded units regardless of its elimination state,
		// so a surrendered-but-not-yet-dead team still satisfies the "two teams have played" guard.
		if (Living > 0)
		{
			TeamsEverHadUnits.Add(TeamId);
		}

		// A team flagged eliminated (e.g. via Surrender) is OUT even while its units still stand, so it
		// must not be counted alive — otherwise a concede that leaves units on the field never resolves
		// the match and the opponent never wins.
		if (Living > 0 && !TurnComp->IsTeamEliminated(TeamId))
		{
			++AliveTeams;
			LastAliveTeam = TeamId;
		}
		else if (Living == 0 && TeamsEverHadUnits.Contains(TeamId) && !TurnComp->IsTeamEliminated(TeamId))
		{
			// A team that has fielded units and now has none is eliminated.
			TurnComp->MarkTeamEliminated(TeamId);
		}
	}

	// Don't declare a winner until at least two teams have actually fielded units (warmup guard —
	// prevents an instant "win" at spawn time before the opponent has spawned anything).
	if (TeamsEverHadUnits.Num() < 2)
	{
		return;
	}

	if (AliveTeams == 1)
	{
		// Reuse the base per-player WIN/LOSE overlay unless the base already showed one.
		if (!bWinLoseTriggered)
		{
			if (UWorld* World = GetWorld())
			{
				for (FConstControllerIterator It = World->GetControllerIterator(); It; ++It)
				{
					if (ACameraControllerBase* PC = Cast<ACameraControllerBase>(It->Get()))
					{
						const bool bWon = (PC->SelectableTeamId == LastAliveTeam);
						TriggerWinLoseForPlayer(PC, bWon, AWinLoseConfigActor::GetWinLoseConfigForTeam(this, PC->SelectableTeamId));
					}
				}
			}
			bWinLoseTriggered = true;
		}
		TurnComp->SetMatchResult(LastAliveTeam, ETBSMatchResultReason::Elimination);
	}
	else if (AliveTeams == 0)
	{
		// The last surviving teams were wiped out on the same event.
		TurnComp->SetMatchResult(-1, ETBSMatchResultReason::Draw);
	}
}

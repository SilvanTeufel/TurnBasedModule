// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "UI/TBSHUDWidget.h"
#include "UI/TBSTurnTransitionWidget.h"
#include "UI/TBSActionBarWidget.h"
#include "Game/TBSGameState.h"
#include "Components/TBSTurnGameStateComponent.h"
#include "Controller/TBSPlayerController.h"
#include "Hud/HUDBase.h"
#include "Characters/Unit/UnitBase.h"
#include "Components/TBSUnitComponent.h"
#include "Components/Button.h"
#include "Components/ProgressBar.h"
#include "Engine/World.h"

#define LOCTEXT_NAMESPACE "TurnBasedModule"

namespace
{
	// Z-orders so the transition overlay sits above the action bar / main HUD.
	constexpr int32 ActionBarZOrder = 5;
	constexpr int32 TransitionZOrder = 50;
}

void UTBSHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();

	CreateSubWidgets();
	TryBindTurnEvents();

	// Wire the End-Turn button directly so it works without any Blueprint graph. EndTurn -> RequestEndTurn
	// re-checks IsMyTurn on the server, so a stray extra click after the turn passes is a safe no-op.
	// Remove-then-add is idempotent if NativeConstruct runs again on a widget rebuild.
	if (Button)
	{
		Button->OnClicked.RemoveDynamic(this, &UTBSHUDWidget::EndTurn);
		Button->OnClicked.AddDynamic(this, &UTBSHUDWidget::EndTurn);
	}
}

void UTBSHUDWidget::NativeDestruct()
{
	UnbindTurnEvents();

	// Pair CreateSubWidgets' AddToViewport with a viewport remove. The game viewport (not this widget's
	// UPROPERTY) is what keeps the sub-widgets alive, so without this they orphan and keep ticking across
	// HUD rebuilds / seamless travel, and a fresh pair gets stacked on top each time.
	if (ActionBarWidget)
	{
		ActionBarWidget->RemoveFromParent();
		ActionBarWidget = nullptr;
	}
	if (TransitionWidget)
	{
		TransitionWidget->RemoveFromParent();
		TransitionWidget = nullptr;
	}

	Super::NativeDestruct();
}

void UTBSHUDWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	// The turn component may not exist yet at construction time on clients; keep retrying.
	if (!bTurnEventsBound)
	{
		TryBindTurnEvents();
	}

	// Drive the bound turn-timer bar and gate the End-Turn button to the local player's turn.
	if (ProgressBar)
	{
		ProgressBar->SetPercent(GetTurnTimeNormalized());
	}
	if (Button)
	{
		Button->SetIsEnabled(IsMyTurn() && !IsMatchOver());
	}
}

void UTBSHUDWidget::CreateSubWidgets()
{
	APlayerController* PC = GetOwningPlayer();
	if (!PC)
	{
		return;
	}

	if (ActionBarWidgetClass && !ActionBarWidget)
	{
		ActionBarWidget = CreateWidget<UTBSActionBarWidget>(PC, ActionBarWidgetClass);
		if (ActionBarWidget)
		{
			ActionBarWidget->AddToViewport(ActionBarZOrder);
		}
	}

	if (TransitionWidgetClass && !TransitionWidget)
	{
		TransitionWidget = CreateWidget<UTBSTurnTransitionWidget>(PC, TransitionWidgetClass);
		if (TransitionWidget)
		{
			TransitionWidget->AddToViewport(TransitionZOrder);
		}
	}
}

bool UTBSHUDWidget::TryBindTurnEvents()
{
	if (bTurnEventsBound)
	{
		return true;
	}

	UTBSTurnGameStateComponent* TurnComp = GetTurnGameStateComponent();
	if (!TurnComp)
	{
		return false;
	}

	TurnComp->OnTurnStarted.AddDynamic(this, &UTBSHUDWidget::HandleTurnStarted);
	TurnComp->OnTurnEnded.AddDynamic(this, &UTBSHUDWidget::HandleTurnEnded);
	TurnComp->OnMatchOver.AddDynamic(this, &UTBSHUDWidget::HandleMatchOver);
	BoundTurnComponent = TurnComp;
	bTurnEventsBound = true;

	// If a turn is already in progress when we bind (e.g. late-joining client), reflect it now.
	if (TurnComp->ActiveTeamId != -1)
	{
		HandleTurnStarted(TurnComp->ActiveTeamId);
	}
	// If the match was already decided before we bound (late join / spectator), reflect the result.
	if (TurnComp->bMatchOver)
	{
		HandleMatchOver(TurnComp->WinningTeamId, TurnComp->MatchResultReason);
	}
	return true;
}

void UTBSHUDWidget::UnbindTurnEvents()
{
	if (UTBSTurnGameStateComponent* TurnComp = BoundTurnComponent.Get())
	{
		TurnComp->OnTurnStarted.RemoveDynamic(this, &UTBSHUDWidget::HandleTurnStarted);
		TurnComp->OnTurnEnded.RemoveDynamic(this, &UTBSHUDWidget::HandleTurnEnded);
		TurnComp->OnMatchOver.RemoveDynamic(this, &UTBSHUDWidget::HandleMatchOver);
	}
	BoundTurnComponent.Reset();
	bTurnEventsBound = false;
}

void UTBSHUDWidget::HandleTurnStarted(int32 TeamId)
{
	const bool bMine = IsMyTurn();

	if (TransitionWidget)
	{
		TransitionWidget->ShowForTeam(TeamId, bMine);
	}

	OnTurnStartedBP(TeamId, bMine);
}

void UTBSHUDWidget::HandleTurnEnded(int32 TeamId)
{
	OnTurnEndedBP(TeamId);
}

void UTBSHUDWidget::HandleMatchOver(int32 WinningTeamId, ETBSMatchResultReason Reason)
{
	OnMatchOverBP(WinningTeamId, DidLocalPlayerWin(), Reason);
}

UTBSTurnGameStateComponent* UTBSHUDWidget::GetTurnGameStateComponent() const
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	ATBSGameState* GS = World->GetGameState<ATBSGameState>();
	if (GS)
	{
		return GS->TurnGameStateComponent;
	}
	return nullptr;
}

float UTBSHUDWidget::GetTurnTimeRemaining() const
{
	if (const UTBSTurnGameStateComponent* TurnComp = GetTurnGameStateComponent())
	{
		return TurnComp->TurnTimeRemaining;
	}
	return 0.0f;
}

float UTBSHUDWidget::GetTurnTimeNormalized() const
{
	if (const UTBSTurnGameStateComponent* TurnComp = GetTurnGameStateComponent())
	{
		// Normalise against the CURRENT turn's duration (human vs AI turns differ) so the bar is correct.
		if (TurnComp->CurrentTurnDuration > 0.0f)
		{
			return FMath::Clamp(TurnComp->TurnTimeRemaining / TurnComp->CurrentTurnDuration, 0.0f, 1.0f);
		}
	}
	return 0.0f;
}

FText UTBSHUDWidget::GetTurnTimeText() const
{
	const int32 TotalSeconds = FMath::Max(0, FMath::CeilToInt(GetTurnTimeRemaining()));
	const int32 Minutes = TotalSeconds / 60;
	const int32 Seconds = TotalSeconds % 60;
	return FText::FromString(FString::Printf(TEXT("%d:%02d"), Minutes, Seconds));
}

int32 UTBSHUDWidget::GetActiveTeamId() const
{
	if (const UTBSTurnGameStateComponent* TurnComp = GetTurnGameStateComponent())
	{
		return TurnComp->ActiveTeamId;
	}
	return -1;
}

int32 UTBSHUDWidget::GetTurnCounter() const
{
	if (const UTBSTurnGameStateComponent* TurnComp = GetTurnGameStateComponent())
	{
		return TurnComp->TurnCounter;
	}
	return 0;
}

bool UTBSHUDWidget::IsMyTurn() const
{
	if (const ATBSPlayerController* PC = Cast<ATBSPlayerController>(GetOwningPlayer()))
	{
		return PC->IsMyTurn();
	}
	return false;
}

TArray<AUnitBase*> UTBSHUDWidget::GetSelectedUnits() const
{
	if (APlayerController* PC = GetOwningPlayer())
	{
		if (AHUDBase* HUD = Cast<AHUDBase>(PC->GetHUD()))
		{
			return HUD->SelectedUnits;
		}
	}
	return TArray<AUnitBase*>();
}

float UTBSHUDWidget::GetSelectedUnitMovementBudget() const
{
	TArray<AUnitBase*> Selected = GetSelectedUnits();
	if (Selected.Num() > 0 && IsValid(Selected[0]))
	{
		if (const UTBSUnitComponent* UnitComp = Selected[0]->FindComponentByClass<UTBSUnitComponent>())
		{
			return UnitComp->CurrentMovementBudget;
		}
	}
	return 0.0f;
}

float UTBSHUDWidget::GetSelectedUnitMaxMovementBudget() const
{
	TArray<AUnitBase*> Selected = GetSelectedUnits();
	if (Selected.Num() > 0 && IsValid(Selected[0]))
	{
		if (const UTBSUnitComponent* UnitComp = Selected[0]->FindComponentByClass<UTBSUnitComponent>())
		{
			return UnitComp->MaxMovementBudget;
		}
	}
	return 1.0f; // Prevent division by zero in UI
}

FText UTBSHUDWidget::GetTurnTransitionText() const
{
	const int32 TeamId = GetActiveTeamId();
	// Shared LOCTEXT keys with UTBSTurnTransitionWidget (same namespace/key/source) so both turn-text
	// paths resolve to one translation entry and cannot diverge.
	if (IsMyTurn())
	{
		return LOCTEXT("YourTurn", "YOUR TURN");
	}

	if (TeamId == -1)
	{
		return LOCTEXT("WaitingForStart", "WAITING FOR START...");
	}
	return FText::Format(LOCTEXT("TeamTurn", "TEAM {0}'S TURN"), FText::AsNumber(TeamId));
}

bool UTBSHUDWidget::IsMatchOver() const
{
	if (const UTBSTurnGameStateComponent* TurnComp = GetTurnGameStateComponent())
	{
		return TurnComp->bMatchOver;
	}
	return false;
}

int32 UTBSHUDWidget::GetWinningTeamId() const
{
	if (const UTBSTurnGameStateComponent* TurnComp = GetTurnGameStateComponent())
	{
		return TurnComp->WinningTeamId;
	}
	return -1;
}

ETBSMatchResultReason UTBSHUDWidget::GetMatchResultReason() const
{
	if (const UTBSTurnGameStateComponent* TurnComp = GetTurnGameStateComponent())
	{
		return TurnComp->MatchResultReason;
	}
	return ETBSMatchResultReason::None;
}

bool UTBSHUDWidget::DidLocalPlayerWin() const
{
	const UTBSTurnGameStateComponent* TurnComp = GetTurnGameStateComponent();
	if (!TurnComp || !TurnComp->bMatchOver || TurnComp->WinningTeamId == -1)
	{
		return false;
	}
	if (const ATBSPlayerController* PC = Cast<ATBSPlayerController>(GetOwningPlayer()))
	{
		return PC->SelectableTeamId == TurnComp->WinningTeamId;
	}
	return false;
}

void UTBSHUDWidget::EndTurn()
{
	if (ATBSPlayerController* PC = Cast<ATBSPlayerController>(GetOwningPlayer()))
	{
		PC->RequestEndTurn();
	}
}

void UTBSHUDWidget::Surrender()
{
	if (ATBSPlayerController* PC = Cast<ATBSPlayerController>(GetOwningPlayer()))
	{
		PC->RequestSurrender();
	}
}

#undef LOCTEXT_NAMESPACE

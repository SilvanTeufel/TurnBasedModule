// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "UI/TBSTurnTransitionWidget.h"
#include "Components/TextBlock.h"
#include "TimerManager.h"
#include "Engine/World.h"

#define LOCTEXT_NAMESPACE "TurnBasedModule"

void UTBSTurnTransitionWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// Start hidden; ShowForTeam reveals it on each turn change. (Prevents the overlay from being
	// stuck on screen when no animation is implemented in the Blueprint.)
	SetVisibility(ESlateVisibility::Collapsed);
}

void UTBSTurnTransitionWidget::NativeDestruct()
{
	// Bound the auto-hide timer's lifetime explicitly to the widget (it's a UObject-bound timer, so the
	// engine wouldn't fire it on a stale object, but leaving a registered timer on teardown is the exact
	// FTimerHandle-not-cleared pattern to avoid in a shipped plugin).
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(HideTimerHandle);
	}

	Super::NativeDestruct();
}

void UTBSTurnTransitionWidget::ShowForTeam(int32 TeamId, bool bIsLocalPlayersTurn)
{
	CurrentTeamId = TeamId;
	bIsMyTurn = bIsLocalPlayersTurn;

	// Drive the bound text directly so it always reflects THIS client's perspective ("YOUR TURN" only
	// for the local active player, otherwise "TEAM X'S TURN"). Without this, a static designer text
	// shows the same string for everyone.
	if (TextBlock)
	{
		TextBlock->SetText(GetTransitionText());
	}

	SetVisibility(ESlateVisibility::HitTestInvisible);

	OnTurnChanged(TeamId, bIsLocalPlayersTurn);
	PlayTransitionAnimation();

	// Auto-hide so the overlay flashes and disappears even if no UMG animation is authored.
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(HideTimerHandle);
		if (DisplayDuration > 0.0f)
		{
			World->GetTimerManager().SetTimer(HideTimerHandle, this, &UTBSTurnTransitionWidget::HideTransition, DisplayDuration, false);
		}
	}
}

void UTBSTurnTransitionWidget::HideTransition()
{
	SetVisibility(ESlateVisibility::Collapsed);
}

FText UTBSTurnTransitionWidget::GetTransitionText() const
{
	// Shared LOCTEXT keys with UTBSHUDWidget (same namespace/key/source) so both turn-text paths resolve
	// to one translation entry and cannot diverge.
	if (bIsMyTurn)
	{
		return LOCTEXT("YourTurn", "YOUR TURN");
	}

	if (CurrentTeamId == -1)
	{
		return LOCTEXT("WaitingForStart", "WAITING FOR START...");
	}

	return FText::Format(LOCTEXT("TeamTurn", "TEAM {0}'S TURN"), FText::AsNumber(CurrentTeamId));
}

#undef LOCTEXT_NAMESPACE

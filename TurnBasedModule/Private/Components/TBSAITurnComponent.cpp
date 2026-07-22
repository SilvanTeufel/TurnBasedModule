// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Components/TBSAITurnComponent.h"
#include "Components/TBSTurnGameStateComponent.h"
#include "Characters/Unit/UnitBase.h"
#include "Characters/Unit/MassUnitBase.h" // FocusEntityTarget / EditUnitDetection are declared here
#include "Core/UnitData.h"
#include "Engine/World.h"
#include "EngineUtils.h"

UTBSAITurnComponent::UTBSAITurnComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(false); // Server-only logic; nothing to replicate.
}

void UTBSAITurnComponent::BeginPlay()
{
	Super::BeginPlay();

	// AI decisions are server-authoritative. Bind lazily (the turn component is a sibling subobject and
	// exists, but we still guard) — HandleAITurnStarted only ever runs on authority.
	if (GetOwnerRole() == ROLE_Authority && bEnableBuiltInAI)
	{
		TryBind();
	}
}

void UTBSAITurnComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UTBSTurnGameStateComponent* TurnComp = BoundTurnComponent.Get())
	{
		TurnComp->OnAITurnStarted.RemoveDynamic(this, &UTBSAITurnComponent::HandleAITurnStarted);
	}
	BoundTurnComponent.Reset();
	bBound = false;

	Super::EndPlay(EndPlayReason);
}

UTBSTurnGameStateComponent* UTBSAITurnComponent::GetTurnComponent() const
{
	if (const AActor* Owner = GetOwner())
	{
		return Owner->FindComponentByClass<UTBSTurnGameStateComponent>();
	}
	return nullptr;
}

bool UTBSAITurnComponent::TryBind()
{
	if (bBound)
	{
		return true;
	}
	UTBSTurnGameStateComponent* TurnComp = GetTurnComponent();
	if (!TurnComp)
	{
		return false;
	}
	TurnComp->OnAITurnStarted.AddDynamic(this, &UTBSAITurnComponent::HandleAITurnStarted);
	BoundTurnComponent = TurnComp;
	bBound = true;

	// Catch up if an AI team's turn is already in progress when we bind (component BeginPlay ran after the
	// GameMode auto-started the match in PostLogin) — otherwise that first AI turn would pass with no
	// orders. ActiveTeamId != -1 means a turn is live; if it were still the human turn or match-over the
	// condition is false, and if we bound before the match started the real broadcast covers it.
	if (TurnComp->bIsTurnBasedGameplayEnabled && !TurnComp->IsMatchOver() &&
		TurnComp->ActiveTeamId != -1 && TurnComp->IsAITeam(TurnComp->ActiveTeamId))
	{
		HandleAITurnStarted(TurnComp->ActiveTeamId);
	}
	return true;
}

void UTBSAITurnComponent::HandleAITurnStarted(int32 TeamId)
{
	UWorld* World = GetWorld();
	if (!World || GetOwnerRole() != ROLE_Authority)
	{
		return;
	}

	// Command every living combat unit of the AI team to engage the nearest enemy. Setting the Mass
	// target fragment is enough — RTSUnitTemplate's always-on state machine then drives the unit to
	// chase + attack for the (short) AI turn window.
	for (TActorIterator<AUnitBase> It(World); It; ++It)
	{
		AUnitBase* Unit = *It;
		if (!IsValid(Unit) || Unit->TeamId != TeamId)
		{
			continue;
		}
		if (Unit->bIsBuilding || !Unit->CanAttack)
		{
			continue; // skip buildings and non-combatants (e.g. workers)
		}
		if (Unit->GetUnitState() == UnitData::Dead)
		{
			continue;
		}

		if (AUnitBase* Enemy = FindNearestEnemy(Unit))
		{
			// FocusEntityTarget writes this unit's FMassAITargetFragment (server-side). The Idle/Chase/
			// Attack processors take it from there. It returns false if the target has no Mass binding.
			Unit->FocusEntityTarget(Enemy);
			// Keep detection on so the unit re-acquires if its focused target dies mid-turn.
			Unit->EditUnitDetection(true);
		}
	}
}

AUnitBase* UTBSAITurnComponent::FindNearestEnemy(const AUnitBase* Self) const
{
	UWorld* World = GetWorld();
	if (!World || !Self)
	{
		return nullptr;
	}

	int32 SpectatorTeamId = -1;
	if (const UTBSTurnGameStateComponent* TurnComp = BoundTurnComponent.Get())
	{
		SpectatorTeamId = TurnComp->SpectatorTeamId;
	}

	const FVector Origin = Self->GetActorLocation();
	const int32 MyTeamId = Self->TeamId;
	const int64 AllyMask = Self->AlliedTeamsMask;

	AUnitBase* Best = nullptr;
	float BestDistSq = TNumericLimits<float>::Max();

	for (TActorIterator<AUnitBase> It(World); It; ++It)
	{
		AUnitBase* Other = *It;
		if (!IsValid(Other) || Other == Self || Other->TeamId == MyTeamId)
		{
			continue;
		}
		if (SpectatorTeamId >= 0 && Other->TeamId == SpectatorTeamId)
		{
			continue; // never attack the neutral spectator team
		}
		if (Other->GetUnitState() == UnitData::Dead)
		{
			continue;
		}
		if (!bTargetEnemyBuildings && Other->bIsBuilding)
		{
			continue;
		}
		// Respect team alliances (guard the shift against out-of-range team IDs).
		if (Other->TeamId >= 0 && Other->TeamId < 64 && (AllyMask & (1LL << Other->TeamId)) != 0)
		{
			continue;
		}

		const float DistSq = FVector::DistSquared(Origin, Other->GetActorLocation());
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			Best = Other;
		}
	}

	return Best;
}

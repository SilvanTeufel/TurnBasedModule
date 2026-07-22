// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "TBSAITurnComponent.generated.h"

class UTBSTurnGameStateComponent;
class AUnitBase;

/**
 * Minimal built-in AI for human-less (or forced-AI) teams. Lives on the GameState alongside the turn
 * director and binds to its OnAITurnStarted event. On each AI turn it points every one of that team's
 * living combat units at the nearest enemy via AUnitBase's public Mass targeting API (FocusEntityTarget);
 * the always-on RTSUnitTemplate Mass state machine then advances the unit and attacks. Runs on the
 * server only.
 *
 * This is a deliberately simple "advance and engage" opponent so a turn-based match is playable
 * out of the box. For smarter behaviour, set bEnableBuiltInAI = false and bind OnAITurnStarted to your
 * own orchestrator / Behavior Tree instead.
 */
UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class TURNBASEDMODULE_API UTBSAITurnComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UTBSAITurnComponent();

	// Master switch. If false the component binds nothing (drive OnAITurnStarted yourself).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|AI")
	bool bEnableBuiltInAI = true;

	// Whether an AI unit may also target enemy BUILDINGS (not just units) when picking the nearest foe.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|AI")
	bool bTargetEnemyBuildings = true;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// Bound to UTBSTurnGameStateComponent::OnAITurnStarted (authority).
	UFUNCTION()
	void HandleAITurnStarted(int32 TeamId);

private:
	UTBSTurnGameStateComponent* GetTurnComponent() const;
	bool TryBind();

	// Nearest living, non-allied unit to the querying unit (respecting AlliedTeamsMask + spectator team).
	AUnitBase* FindNearestEnemy(const AUnitBase* Self) const;

	UPROPERTY(Transient)
	TWeakObjectPtr<UTBSTurnGameStateComponent> BoundTurnComponent;

	bool bBound = false;
};

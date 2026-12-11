// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "TBSUnitComponent.generated.h"

class UWidgetComponent;
class UTBSUnitStatusWidget;

/**
 * Component to bridge TBS data between Mass and the Actor.
 *
 * The authoritative movement budget lives in the Mass FTBSMovementBudgetFragment, which only
 * runs on the server. This component mirrors the fragment's RemainingBudget into a *replicated*
 * property each server tick so clients always have an accurate value for their UI — Mass
 * fragments are not replicated by the engine, so a plain replicated UPROPERTY is the simplest,
 * network-safe channel.
 */
UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class TURNBASEDMODULE_API UTBSUnitComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UTBSUnitComponent();

protected:
	virtual void BeginPlay() override;

public:
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// Max distance this unit can travel per turn (Unreal units). Replicated so clients use the correct
	// denominator. Tune per-unit here or in the unit Blueprint; the value is synced onto the Mass budget
	// fragment each server tick.
	// BlueprintReadOnly at runtime because it is replicated from the server: a client-side write would
	// stick forever (the server only re-sends on change). Use SetMaxMovementBudget() to change it.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated, Category = "TBS", meta = (ClampMin = "0.0"))
	float MaxMovementBudget = 4000.0f;

	// Budget (Unreal units) spent per autoattack. Synced onto the Mass budget fragment. 0 = attacks are
	// free. Lets a unit trade its per-turn budget between moving and attacking; when it hits 0 the unit
	// goes idle for the rest of the turn.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS")
	float AttackBudgetCost = 1000.0f;

	// Current remaining distance for this turn. Written from Mass on the server, replicated to clients.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Replicated, Category = "TBS")
	float CurrentMovementBudget;

	// --- Tab-targeting attack-mode intent (drives the per-unit HUD symbol) ---

	// Player-commanded attack intent (set via the tab-targeting Space-confirm on the server). True =
	// this unit was ordered to attack a target ("attack mode"); false = stopped/holding. Replicated so
	// the client HUD can draw the correct symbol above the unit. This tracks PLAYER INTENT, which is more
	// stable for a HUD indicator than the gameplay-derived UnitToChase/state (those flip as combat resolves).
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Replicated, Category = "TBS")
	bool bCommandedAttack = false;

	UFUNCTION(BlueprintPure, Category = "TBS")
	bool IsInCommandedAttackMode() const { return bCommandedAttack; }

	// --- Optional world-space status widget (budget bar over the unit) ---

	// If true (and a widget class is set), this component spawns a world-space widget above the
	// unit showing its remaining movement budget. Skipped on a dedicated server.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|UI")
	bool bShowWorldStatusWidget = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|UI")
	TSubclassOf<UTBSUnitStatusWidget> WorldStatusWidgetClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|UI")
	float WorldStatusWidgetHeight = 120.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|UI")
	FVector2D WorldStatusWidgetDrawSize = FVector2D(220.0f, 28.0f);

	UFUNCTION(BlueprintPure, Category = "TBS")
	float GetRemainingMovementBudget() const { return CurrentMovementBudget; }

	UFUNCTION(BlueprintPure, Category = "TBS")
	float GetMaxMovementBudget() const { return MaxMovementBudget; }

	/**
	 * Changes this unit's per-turn movement allowance (for buffs/debuffs/upgrades). Authority only —
	 * the new value replicates to clients. Clamped at 0. The Mass budget fragment picks the new maximum
	 * up on the next server tick; the remaining budget for the CURRENT turn is left untouched.
	 */
	UFUNCTION(BlueprintCallable, Category = "TBS")
	void SetMaxMovementBudget(float NewMaxMovementBudget);

	// Remaining budget as a 0..1 fraction, safe against a zero max.
	UFUNCTION(BlueprintPure, Category = "TBS")
	float GetMovementBudgetPercent() const;

	// True once the unit has no movement budget left this turn.
	UFUNCTION(BlueprintPure, Category = "TBS")
	bool IsMovementBudgetDepleted() const { return CurrentMovementBudget <= 0.0f; }

	// --- Overwatch (reaction fire during the OTHER teams' turns) ---

	// True while this unit is holding fire. Replicated so the HUD can draw an overwatch marker.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Replicated, Category = "TBS|Overwatch")
	bool bOverwatchArmed = false;

	UFUNCTION(BlueprintPure, Category = "TBS|Overwatch")
	bool IsOverwatchArmed() const { return bOverwatchArmed; }

	/**
	 * Arms reaction fire. Authority only. While armed, and only while it is NOT this unit's team's turn,
	 * the unit shoots the nearest visible hostile that comes within InRange, at most once every
	 * InShotInterval seconds and at most InShots times. Disarms itself when the shots run out or when its
	 * own team's turn comes round again. Called by UTBSOverwatchAbility.
	 */
	UFUNCTION(BlueprintCallable, Category = "TBS|Overwatch")
	void ArmOverwatch(float InRange, int32 InShots, float InShotInterval);

	/** Cancels reaction fire. Authority only. */
	UFUNCTION(BlueprintCallable, Category = "TBS|Overwatch")
	void DisarmOverwatch();

protected:
	UPROPERTY(Transient)
	UWidgetComponent* WorldStatusWidgetComp = nullptr;

private:
	// Has the Mass fragment been seeded from this component's configured Max yet (server only)?
	bool bBudgetInitialized = false;

	void CreateWorldStatusWidget();

	// --- Overwatch runtime state (server only; only bOverwatchArmed is replicated) ---
	float OverwatchRange = 0.f;
	int32 OverwatchShotsRemaining = 0;
	float OverwatchShotInterval = 0.75f;
	float OverwatchCooldown = 0.f;
	// The turn counter at arming time, so we can disarm when the owner's own turn comes round again
	// rather than firing during it.
	int32 OverwatchArmedOnTurn = -1;

	/** Per-tick reaction-fire evaluation. Authority only, no-op unless armed. */
	void TickOverwatch(float DeltaTime);
};

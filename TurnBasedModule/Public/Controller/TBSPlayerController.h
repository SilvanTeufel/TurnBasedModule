// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Controller/PlayerController/CameraControllerBase.h"
#include "TBSPlayerController.generated.h"

class UTBSHUDWidget;
class UTBSTurnGameStateComponent;
class USoundBase;
class UInputAction;
class UInputMappingContext;
class AUnitBase;

/**
 * Player Controller for the Turn-Based Module.
 * - Blocks EVERY server-authoritative unit command when it's not the player's turn, the match is
 *   over, or (for movement) the unit is out of movement budget. Because the base game issues orders
 *   through many RPC entry points, each is overridden here (not just the single-unit move path).
 * - Creates the turn-based HUD overlay on the local client.
 * - Routes End-Turn / Surrender requests to the server.
 * - Optionally focuses the camera on the player's units when their turn begins.
 */
UCLASS()
class TURNBASEDMODULE_API ATBSPlayerController : public ACameraControllerBase
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupInputComponent() override;

	// False when the match is over, turn-based play is active and it isn't this player's turn.
	UFUNCTION(BlueprintPure, Category = "TBS")
	bool IsMyTurn() const;

	// Request that this player's turn ends. Safe to call from clients (routes through Server_EndTurn).
	UFUNCTION(BlueprintCallable, Category = "TBS")
	void RequestEndTurn();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_EndTurn();

	// Concede the match for this player's team. Safe to call from clients.
	UFUNCTION(BlueprintCallable, Category = "TBS")
	void RequestSurrender();

	// KEINE eigene UFUNCTION()-Zeile: Server_Surrender ist bereits in AControllerBase als
	// UFUNCTION(Server, Reliable, BlueprintCallable) deklariert. Eine zweite Deklaration bricht
	// den Build ("Override of UFUNCTION 'Server_Surrender' ... cannot have a UFUNCTION()
	// declaration above it"). Der rundenbasierte Ablauf haengt sich stattdessen in die von UHT
	// erzeugte _Implementation. Die Basis hat kein WithValidation, also entfaellt _Validate.
	virtual void Server_Surrender_Implementation() override;

	// --- HUD ---

	// Optional turn-based HUD overlay class. If set, it is created and added to the viewport on the
	// local client. This is additive to (and independent of) the base RTS main HUD.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|UI")
	TSubclassOf<UTBSHUDWidget> TBSHUDWidgetClass;

	UPROPERTY(BlueprintReadOnly, Category = "TBS|UI")
	UTBSHUDWidget* TBSHUDWidgetInstance = nullptr;

	// --- Camera focus ---

	// When true, the camera pans to the player's units at the start of their turn.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Camera")
	bool bFocusCameraOnTurnStart = true;

	// How long (seconds) the auto-focus pan is allowed to run before it releases control back.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Camera")
	float CameraFocusMaxDuration = 2.5f;

	// Pan the camera to the average location of the given team's living units (local controller only).
	UFUNCTION(BlueprintCallable, Category = "TBS|Camera")
	void FocusCameraOnTeam(int32 TeamId);

	// --- Tab-targeting (aim with Tab, confirm/stop attack with Space) ---

	// Input mapping context pushed on the local player when the controller is set up. Give it a higher
	// priority than the camera pawn's context so Tab/Space are routed to targeting, not the camera. Assign
	// IMC_TBS_Targeting (created as content) in the Blueprint.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Targeting")
	UInputMappingContext* TBSTargetingContext = nullptr;

	// Priority of TBSTargetingContext. Higher than the camera pawn's context (which is added at a low
	// priority) so the targeting Tab/Space consume the key first.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Targeting")
	int32 TBSTargetingContextPriority = 100;

	// Cycle to the next enemy (aim). Bind Tab. Assign IA_TBS_TabTarget.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Targeting")
	UInputAction* TabTargetAction = nullptr;

	// Confirm the attack on the aimed enemy, or stop the attack if already attacking. Bind Space.
	// Assign IA_TBS_ConfirmAttack.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Targeting")
	UInputAction* ConfirmAttackAction = nullptr;

	// The enemy currently MARKED as the attack target. Set server-authoritatively (right-click on an enemy,
	// or Tab) and replicated to the owning client so the HUD marker is visible in networked play too.
	// Space then attacks it; the mark is cleared on stop.
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "TBS|Targeting")
	AUnitBase* AimedTarget = nullptr;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// True if any currently selected unit is in player-commanded attack mode (drives Space toggle + HUD).
	UFUNCTION(BlueprintPure, Category = "TBS|Targeting")
	bool AnySelectedInAttackMode() const;

	// Server: set the marked target (used by Tab; right-click marks directly inside LeftClickAttackMass).
	UFUNCTION(Server, Reliable)
	void Server_SetAimedTarget(AUnitBase* NewTarget);

	// --- Command gating: server-authoritative order RPCs (each blocked when not commandable) ---

	// Single-unit move (mouse-follow path).
	virtual void CorrectSetUnitMoveTarget_Implementation(
		UObject* WorldContextObject,
		AUnitBase* Unit,
		const FVector& NewTargetLocation,
		float DesiredSpeed = 300.0f,
		float AcceptanceRadius = 50.0f,
		bool AttackT = false) override;

	// Primary group right-click move path (filters the parallel arrays element-wise).
	virtual void Server_Batch_CorrectSetUnitMoveTargets_Implementation(
		UObject* WorldContextObject,
		const TArray<AUnitBase*>& Units,
		const TArray<FVector>& NewTargetLocations,
		const TArray<float>& DesiredSpeeds,
		const TArray<float>& AcceptanceRadii,
		bool AttackT = false,
		bool bResetHoldPosition = true,
		bool bResetFollowTarget = true,
		bool bOriginatorPredictsLocally = false) override;

	// Ability-driven single-unit reposition (dash/charge/teleport).
	virtual void CorrectSetUnitMoveTargetForAbility_Implementation(
		UObject* WorldContextObject,
		AUnitBase* Unit,
		const FVector& NewTargetLocation,
		float DesiredSpeed = 300.0f,
		float AcceptanceRadius = 50.0f,
		bool AttackT = false) override;

	// Attack-move / A-move.
	virtual void LeftClickAttackMass_Implementation(const TArray<AUnitBase*>& Units, const TArray<FVector>& Locations, bool AttackT, AActor* CursorHitActor = nullptr) override;
	virtual void LeftClickAMoveUEPFMass_Implementation(const TArray<AUnitBase*>& Units, const TArray<FVector>& Locations, bool AttackT) override;

	// Right-click: MARK an enemy under the cursor (no move/attack); ground/friendly -> normal handling.
	// Runs client-side (before any turn gate) so marking a target is always allowed; the mark then goes
	// to the server (Server_SetAimedTarget) and replicates back for the HUD.
	virtual void RightClickPressedMass() override;

	// Follow / transport load.
	virtual void Server_SetUnitsFollowTarget_Implementation(const TArray<AUnitBase*>& Units, AUnitBase* FollowTarget, bool AttackT = false) override;
	virtual void LoadUnitsMass_Implementation(const TArray<AUnitBase*>& UnitsToLoad, AUnitBase* Transporter) override;
	virtual void LoadUnits_Implementation(const TArray<AUnitBase*>& UnitsToLoad, AUnitBase* Transporter) override;

	// Hold position.
	virtual void SetHoldPositionOnUnit_Implementation(AUnitBase* Unit) override;

	// Ability activation (all authority entry points).
	virtual void ActivateAbilities_Implementation(AGASUnit* UnitBase, EGASAbilityInputID InputID, const TArray<TSubclassOf<UGameplayAbilityBase>>& Abilities) override;
	virtual void ActivateDefaultAbilities_Implementation(AGASUnit* UnitBase, EGASAbilityInputID InputID, const FHitResult& HitResult) override;
	virtual void ActivateSecondAbilities_Implementation(AGASUnit* UnitBase, EGASAbilityInputID InputID, const FHitResult& HitResult) override;
	virtual void ActivateThirdAbilities_Implementation(AGASUnit* UnitBase, EGASAbilityInputID InputID, const FHitResult& HitResult) override;
	virtual void ActivateFourthAbilities_Implementation(AGASUnit* UnitBase, EGASAbilityInputID InputID, const FHitResult& HitResult) override;
	virtual void ActivateAbilitiesByIndex_Implementation(AGASUnit* UnitBase, EGASAbilityInputID InputID, int32 InAbilityArrayIndex, const FHitResult& HitResult) override;
	virtual void FireAbilityMouseHit_Implementation(AUnitBase* Unit, const FHitResult& InHitResult) override;
	virtual void Server_HandleAbilityUnderCursor_Implementation(const TArray<AUnitBase*>& Units, const FHitResult& HitPawn, bool bWorkAreaIsSnapped, USoundBase* InDropWorkAreaFailedSound, bool bHasClientWorkAreaTransform, FTransform ClientWorkAreaTransform, int32 InAbilityIndex) override;

	// --- Gating helpers (public so free helpers / Blueprint can query command availability) ---

	// This player may issue commands right now (turn-based off, or its turn and match not over).
	UFUNCTION(BlueprintPure, Category = "TBS")
	bool CanIssueCommands() const;

	// The given unit belongs to this player's team and CanIssueCommands() (turn + ownership gate).
	UFUNCTION(BlueprintPure, Category = "TBS")
	bool CanControlUnit(const AUnitBase* Unit) const;

	// CanControlUnit AND the unit still has movement budget this turn (movement gate).
	UFUNCTION(BlueprintPure, Category = "TBS")
	bool CanMoveUnit(const AUnitBase* Unit) const;

protected:
	// Bound to UTBSTurnGameStateComponent::OnTurnStarted.
	UFUNCTION()
	void HandleTurnStarted(int32 TeamId);

	// --- Targeting input handlers (local controller) ---

	// Tab: advance AimedTarget to the next living enemy (nearest-first ordering around the selection).
	// Secondary to right-click marking; routes through Server_SetAimedTarget so the mark is authoritative.
	void OnTabTarget();

	// Space: if any selected unit is attacking, stop; otherwise confirm the attack on the marked target.
	void OnConfirmAttack();

	// Server: order the given owned units to attack the current server-side AimedTarget (gated +
	// budget-checked), through the target-entity path so they stop at AttackRange. Flags them attack-mode.
	UFUNCTION(Server, Reliable)
	void Server_ConfirmAttackOnTarget(const TArray<AUnitBase*>& Units);

	// Server: stop the given owned units attacking (clear target, hold, idle), clear their attack-mode flag.
	UFUNCTION(Server, Reliable)
	void Server_StopAttack(const TArray<AUnitBase*>& Units);

private:
	UTBSTurnGameStateComponent* GetTurnComponent() const;

	void CreateTBSHUD();
	bool TryBindTurnEvents();
	void TickCameraFocus(float DeltaSeconds);

	UPROPERTY(Transient)
	TWeakObjectPtr<UTBSTurnGameStateComponent> BoundTurnComponent;

	bool bTurnEventsBound = false;

	bool bCameraFocusActive = false;
	FVector CameraFocusTarget = FVector::ZeroVector;
	float CameraFocusTimeRemaining = 0.0f;
};

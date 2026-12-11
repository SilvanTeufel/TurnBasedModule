// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Controller/TBSPlayerController.h"
#include "TurnBasedModule.h" // LogTurnBasedModule
#include "Game/TBSGameState.h"
#include "Game/TBSGameMode.h"
#include "Components/TBSTurnGameStateComponent.h"
#include "Components/TBSUnitComponent.h"
#include "Mass/TBSUnitFunctionLibrary.h"
#include "UI/TBSHUDWidget.h"
#include "Characters/Unit/UnitBase.h"
#include "Characters/Unit/MassUnitBase.h"
#include "Characters/Camera/CameraBase.h"
#include "Core/UnitData.h"
#include "Blueprint/UserWidget.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Net/UnrealNetwork.h"

void ATBSPlayerController::BeginPlay()
{
	Super::BeginPlay();

	if (IsLocalController())
	{
		CreateTBSHUD();
	}

	// Turn events may not be available yet (GameState/component still replicating); Tick retries.
	TryBindTurnEvents();
}

void ATBSPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UTBSTurnGameStateComponent* TurnComp = BoundTurnComponent.Get())
	{
		TurnComp->OnTurnStarted.RemoveDynamic(this, &ATBSPlayerController::HandleTurnStarted);
	}
	BoundTurnComponent.Reset();
	bTurnEventsBound = false;

	// Pair the BeginPlay AddToViewport with a viewport remove so the HUD (and, via its NativeDestruct,
	// its sub-widgets) doesn't leak/orphan across controller replacement or seamless travel.
	if (TBSHUDWidgetInstance)
	{
		TBSHUDWidgetInstance->RemoveFromParent();
		TBSHUDWidgetInstance = nullptr;
	}

	Super::EndPlay(EndPlayReason);
}

void ATBSPlayerController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bTurnEventsBound)
	{
		TryBindTurnEvents();
	}

	TickCameraFocus(DeltaSeconds);
}

UTBSTurnGameStateComponent* ATBSPlayerController::GetTurnComponent() const
{
	if (const UWorld* World = GetWorld())
	{
		if (ATBSGameState* GS = World->GetGameState<ATBSGameState>())
		{
			return GS->TurnGameStateComponent;
		}
	}
	return nullptr;
}

bool ATBSPlayerController::IsMyTurn() const
{
	if (const UTBSTurnGameStateComponent* TurnComp = GetTurnComponent())
	{
		if (TurnComp->bIsTurnBasedGameplayEnabled)
		{
			if (TurnComp->bMatchOver)
			{
				return false;
			}
			// A team driven by AI (human-less or in ForcedAITeamIds) is played by the AI orchestrator, so
			// its human owner cannot issue commands or end its turn. Gating here flows into
			// CanIssueCommands/CanControlUnit (server RPC re-checks) and the HUD's End-Turn button.
			if (TurnComp->IsAITeam(SelectableTeamId))
			{
				return false;
			}
			return TurnComp->ActiveTeamId == SelectableTeamId;
		}
	}

	// Fallback for non-TBS games or if the GameState is not yet ready.
	return true;
}

bool ATBSPlayerController::CanIssueCommands() const
{
	return IsMyTurn();
}

bool ATBSPlayerController::CanControlUnit(const AUnitBase* Unit) const
{
	if (!IsMyTurn() || !IsValid(Unit))
	{
		return false;
	}

	// When turn-based play is active, a player may only command their own team's units.
	if (const UTBSTurnGameStateComponent* TurnComp = GetTurnComponent())
	{
		if (TurnComp->bIsTurnBasedGameplayEnabled && Unit->TeamId != SelectableTeamId)
		{
			return false;
		}
	}
	return true;
}

bool ATBSPlayerController::CanMoveUnit(const AUnitBase* Unit) const
{
	if (!CanControlUnit(Unit))
	{
		return false;
	}
	if (const UTBSUnitComponent* TBSComp = Unit->FindComponentByClass<UTBSUnitComponent>())
	{
		if (TBSComp->IsMovementBudgetDepleted())
		{
			return false;
		}
	}
	return true;
}

void ATBSPlayerController::RequestEndTurn()
{
	if (!IsMyTurn())
	{
		return;
	}

	if (HasAuthority())
	{
		if (UTBSTurnGameStateComponent* TurnComp = GetTurnComponent())
		{
			TurnComp->EndTurn();
		}
	}
	else
	{
		Server_EndTurn();
	}
}

bool ATBSPlayerController::Server_EndTurn_Validate()
{
	return true;
}

void ATBSPlayerController::Server_EndTurn_Implementation()
{
	// Re-validate on the server: only the active team's player may end the turn.
	if (!IsMyTurn())
	{
		return;
	}

	if (UTBSTurnGameStateComponent* TurnComp = GetTurnComponent())
	{
		TurnComp->EndTurn();
	}
}

void ATBSPlayerController::RequestSurrender()
{
	if (HasAuthority())
	{
		Server_Surrender_Implementation();
	}
	else
	{
		Server_Surrender();
	}
}

void ATBSPlayerController::Server_Surrender_Implementation()
{
	UTBSTurnGameStateComponent* TurnComp = GetTurnComponent();
	if (!TurnComp || !TurnComp->bIsTurnBasedGameplayEnabled || TurnComp->bMatchOver)
	{
		return;
	}

	TurnComp->MarkTeamEliminated(SelectableTeamId);

	// Re-run the elimination evaluation so a resulting last-team-standing win is declared.
	if (ATBSGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<ATBSGameMode>() : nullptr)
	{
		GM->CheckWinLoseCondition(nullptr);
	}

	// If the conceding player was mid-turn, hand the turn on (unless the match just ended).
	if (!TurnComp->bMatchOver && TurnComp->ActiveTeamId == SelectableTeamId)
	{
		TurnComp->EndTurn();
	}
}

void ATBSPlayerController::CreateTBSHUD()
{
	if (TBSHUDWidgetInstance || !TBSHUDWidgetClass)
	{
		return;
	}

	TBSHUDWidgetInstance = CreateWidget<UTBSHUDWidget>(this, TBSHUDWidgetClass);
	if (TBSHUDWidgetInstance)
	{
		TBSHUDWidgetInstance->AddToViewport();
	}
}

bool ATBSPlayerController::TryBindTurnEvents()
{
	if (bTurnEventsBound)
	{
		return true;
	}

	UTBSTurnGameStateComponent* TurnComp = GetTurnComponent();
	if (!TurnComp)
	{
		return false;
	}

	TurnComp->OnTurnStarted.AddDynamic(this, &ATBSPlayerController::HandleTurnStarted);
	BoundTurnComponent = TurnComp;
	bTurnEventsBound = true;

	// Catch up on a turn that is already in progress when we bind (e.g. late-joining client, or the
	// match started before this controller finished BeginPlay) — otherwise the first turn's camera
	// focus is missed entirely.
	if (TurnComp->ActiveTeamId != -1)
	{
		HandleTurnStarted(TurnComp->ActiveTeamId);
	}
	return true;
}

void ATBSPlayerController::HandleTurnStarted(int32 TeamId)
{
	if (bFocusCameraOnTurnStart && IsLocalController() && TeamId == SelectableTeamId)
	{
		FocusCameraOnTeam(TeamId);
	}
}

void ATBSPlayerController::FocusCameraOnTeam(int32 TeamId)
{
	UWorld* World = GetWorld();
	if (!World || !IsLocalController())
	{
		return;
	}

	FVector Sum = FVector::ZeroVector;
	int32 Count = 0;
	for (TActorIterator<AUnitBase> It(World); It; ++It)
	{
		AUnitBase* Unit = *It;
		if (!IsValid(Unit) || Unit->TeamId != TeamId)
		{
			continue;
		}
		if (Unit->GetUnitState() == UnitData::Dead)
		{
			continue;
		}
		Sum += Unit->GetActorLocation();
		++Count;
	}

	if (Count == 0)
	{
		return;
	}

	CameraFocusTarget = Sum / static_cast<float>(Count);
	CameraFocusTimeRemaining = CameraFocusMaxDuration;
	bCameraFocusActive = true;
}

void ATBSPlayerController::TickCameraFocus(float DeltaSeconds)
{
	if (!bCameraFocusActive)
	{
		return;
	}

	if (!IsLocalController() || !CameraBase)
	{
		bCameraFocusActive = false;
		return;
	}

	// MoveCamToPosition interpolates the camera pawn toward the target (preserving Z) and hands
	// control back to the camera state machine (OrbitAtPosition) once it arrives.
	MoveCamToPosition(DeltaSeconds, CameraFocusTarget);

	CameraFocusTimeRemaining -= DeltaSeconds;

	const float Distance2D = FVector::Dist2D(CameraBase->GetActorLocation(), CameraFocusTarget);
	if (Distance2D <= 75.0f || CameraFocusTimeRemaining <= 0.0f)
	{
		bCameraFocusActive = false;
	}
}

// ---------------------------------------------------------------------------------------------
// Command gating overrides. Each authoritative order RPC is blocked when the player cannot act.
// ---------------------------------------------------------------------------------------------

void ATBSPlayerController::CorrectSetUnitMoveTarget_Implementation(
	UObject* WorldContextObject,
	AUnitBase* Unit,
	const FVector& NewTargetLocation,
	float DesiredSpeed,
	float AcceptanceRadius,
	bool AttackT)
{
	if (!CanMoveUnit(Unit))
	{
		return;
	}
	Super::CorrectSetUnitMoveTarget_Implementation(WorldContextObject, Unit, NewTargetLocation, DesiredSpeed, AcceptanceRadius, AttackT);
}

void ATBSPlayerController::Server_Batch_CorrectSetUnitMoveTargets_Implementation(
	UObject* WorldContextObject,
	const TArray<AUnitBase*>& Units,
	const TArray<FVector>& NewTargetLocations,
	const TArray<float>& DesiredSpeeds,
	const TArray<float>& AcceptanceRadii,
	bool AttackT,
	bool bResetHoldPosition,
	bool bResetFollowTarget,
	bool bOriginatorPredictsLocally)
{
	if (!CanIssueCommands())
	{
		return;
	}

	// Element-wise filter: a mixed selection can contain both commandable and depleted/enemy units.
	// Drop the ones this player can't move and forward only the survivors, keeping the parallel
	// arrays aligned.
	const bool bArraysAligned =
		NewTargetLocations.Num() == Units.Num() &&
		DesiredSpeeds.Num() == Units.Num() &&
		AcceptanceRadii.Num() == Units.Num();

	if (!bArraysAligned)
	{
		// Mismatched parallel-array lengths can only come from a malformed / malicious client: the base
		// impl indexes the companion arrays (DesiredSpeeds/AcceptanceRadii and the location fallback)
		// over Units.Num() with no bounds check, so forwarding an under-sized set drives an out-of-bounds
		// read on the server (a hard crash in Shipping where the range check is compiled out). Drop the
		// packet outright — a batch that can't be validated per-unit must never be executed.
		return;
	}

	TArray<AUnitBase*> FilteredUnits;
	TArray<FVector> FilteredLocations;
	TArray<float> FilteredSpeeds;
	TArray<float> FilteredRadii;
	FilteredUnits.Reserve(Units.Num());
	FilteredLocations.Reserve(Units.Num());
	FilteredSpeeds.Reserve(Units.Num());
	FilteredRadii.Reserve(Units.Num());

	for (int32 i = 0; i < Units.Num(); ++i)
	{
		if (CanMoveUnit(Units[i]))
		{
			FilteredUnits.Add(Units[i]);
			FilteredLocations.Add(NewTargetLocations[i]);
			FilteredSpeeds.Add(DesiredSpeeds[i]);
			FilteredRadii.Add(AcceptanceRadii[i]);
		}
	}

	if (FilteredUnits.Num() == 0)
	{
		return;
	}

	Super::Server_Batch_CorrectSetUnitMoveTargets_Implementation(WorldContextObject, FilteredUnits, FilteredLocations, FilteredSpeeds, FilteredRadii, AttackT, bResetHoldPosition, bResetFollowTarget, bOriginatorPredictsLocally);
}

void ATBSPlayerController::CorrectSetUnitMoveTargetForAbility_Implementation(
	UObject* WorldContextObject,
	AUnitBase* Unit,
	const FVector& NewTargetLocation,
	float DesiredSpeed,
	float AcceptanceRadius,
	bool AttackT)
{
	// Ability repositions are gated by turn ownership (not movement budget — they're paid with mana).
	if (!CanControlUnit(Unit))
	{
		return;
	}
	Super::CorrectSetUnitMoveTargetForAbility_Implementation(WorldContextObject, Unit, NewTargetLocation, DesiredSpeed, AcceptanceRadius, AttackT);
}

void ATBSPlayerController::LeftClickAttackMass_Implementation(const TArray<AUnitBase*>& Units, const TArray<FVector>& Locations, bool AttackT, AActor* CursorHitActor)
{
	if (!CanIssueCommands())
	{
		return;
	}

	// Locations is a parallel array to Units in the base impl. Filter both in lockstep so each
	// surviving unit keeps its own target (a mismatched pairing would send units to the wrong spot).
	TArray<AUnitBase*> FilteredUnits;
	TArray<FVector> FilteredLocations;
	FilteredUnits.Reserve(Units.Num());
	FilteredLocations.Reserve(Units.Num());
	for (int32 i = 0; i < Units.Num() && i < Locations.Num(); ++i)
	{
		if (CanMoveUnit(Units[i]))
		{
			FilteredUnits.Add(Units[i]);
			FilteredLocations.Add(Locations[i]);
		}
	}
	if (FilteredUnits.Num() == 0)
	{
		return;
	}

	Super::LeftClickAttackMass_Implementation(FilteredUnits, FilteredLocations, AttackT, CursorHitActor);
}

void ATBSPlayerController::LeftClickAMoveUEPFMass_Implementation(const TArray<AUnitBase*>& Units, const TArray<FVector>& Locations, bool AttackT)
{
	if (!CanIssueCommands())
	{
		return;
	}

	TArray<AUnitBase*> FilteredUnits;
	TArray<FVector> FilteredLocations;
	FilteredUnits.Reserve(Units.Num());
	FilteredLocations.Reserve(Units.Num());
	for (int32 i = 0; i < Units.Num() && i < Locations.Num(); ++i)
	{
		if (CanMoveUnit(Units[i]))
		{
			FilteredUnits.Add(Units[i]);
			FilteredLocations.Add(Locations[i]);
		}
	}
	if (FilteredUnits.Num() == 0)
	{
		return;
	}

	Super::LeftClickAMoveUEPFMass_Implementation(FilteredUnits, FilteredLocations, AttackT);
}

void ATBSPlayerController::Server_SetUnitsFollowTarget_Implementation(const TArray<AUnitBase*>& Units, AUnitBase* FollowTarget, bool AttackT)
{
	if (!CanIssueCommands())
	{
		return;
	}

	TArray<AUnitBase*> FilteredUnits;
	FilteredUnits.Reserve(Units.Num());
	for (AUnitBase* Unit : Units)
	{
		if (CanMoveUnit(Unit))
		{
			FilteredUnits.Add(Unit);
		}
	}
	if (FilteredUnits.Num() == 0)
	{
		return;
	}

	Super::Server_SetUnitsFollowTarget_Implementation(FilteredUnits, FollowTarget, AttackT);
}

void ATBSPlayerController::LoadUnitsMass_Implementation(const TArray<AUnitBase*>& UnitsToLoad, AUnitBase* Transporter)
{
	if (!CanIssueCommands())
	{
		return;
	}
	Super::LoadUnitsMass_Implementation(UnitsToLoad, Transporter);
}

void ATBSPlayerController::LoadUnits_Implementation(const TArray<AUnitBase*>& UnitsToLoad, AUnitBase* Transporter)
{
	if (!CanIssueCommands())
	{
		return;
	}
	Super::LoadUnits_Implementation(UnitsToLoad, Transporter);
}

void ATBSPlayerController::SetHoldPositionOnUnit_Implementation(AUnitBase* Unit)
{
	if (!CanControlUnit(Unit))
	{
		return;
	}
	Super::SetHoldPositionOnUnit_Implementation(Unit);
}

// Ability gate: if the caster resolves to a unit, require turn + ownership; otherwise (non-unit GAS
// caster) fall back to the turn gate only so a legitimate ability isn't blocked on the player's turn.
static bool TBS_AbilityBlocked(const ATBSPlayerController* PC, AGASUnit* UnitBase)
{
	const AUnitBase* Unit = Cast<AUnitBase>(UnitBase);
	return Unit ? !PC->CanControlUnit(Unit) : !PC->CanIssueCommands();
}

// Before running an allowed ability, undo any movement-budget lockout on the caster so a unit that
// spent its budget this turn can still AIM/CAST (abilities are Mana-paid, not budget-paid). Without
// this the depleted caster is left "blind" (no detection tag, CanAttack=false) and stays in Idle.
static void TBS_ReactivateForAbility(AGASUnit* UnitBase)
{
	if (AUnitBase* Unit = Cast<AUnitBase>(UnitBase))
	{
		UTBSUnitFunctionLibrary::ReactivateUnitForAbility(Unit);
	}
}

void ATBSPlayerController::ActivateAbilities_Implementation(AGASUnit* UnitBase, EGASAbilityInputID InputID, const TArray<TSubclassOf<UGameplayAbilityBase>>& Abilities)
{
	if (TBS_AbilityBlocked(this, UnitBase))
	{
		return;
	}
	TBS_ReactivateForAbility(UnitBase);
	Super::ActivateAbilities_Implementation(UnitBase, InputID, Abilities);
}

void ATBSPlayerController::ActivateDefaultAbilities_Implementation(AGASUnit* UnitBase, EGASAbilityInputID InputID, const FHitResult& HitResult)
{
	if (TBS_AbilityBlocked(this, UnitBase))
	{
		return;
	}
	TBS_ReactivateForAbility(UnitBase);
	Super::ActivateDefaultAbilities_Implementation(UnitBase, InputID, HitResult);
}

void ATBSPlayerController::ActivateSecondAbilities_Implementation(AGASUnit* UnitBase, EGASAbilityInputID InputID, const FHitResult& HitResult)
{
	if (TBS_AbilityBlocked(this, UnitBase))
	{
		return;
	}
	TBS_ReactivateForAbility(UnitBase);
	Super::ActivateSecondAbilities_Implementation(UnitBase, InputID, HitResult);
}

void ATBSPlayerController::ActivateThirdAbilities_Implementation(AGASUnit* UnitBase, EGASAbilityInputID InputID, const FHitResult& HitResult)
{
	if (TBS_AbilityBlocked(this, UnitBase))
	{
		return;
	}
	TBS_ReactivateForAbility(UnitBase);
	Super::ActivateThirdAbilities_Implementation(UnitBase, InputID, HitResult);
}

void ATBSPlayerController::ActivateFourthAbilities_Implementation(AGASUnit* UnitBase, EGASAbilityInputID InputID, const FHitResult& HitResult)
{
	if (TBS_AbilityBlocked(this, UnitBase))
	{
		return;
	}
	TBS_ReactivateForAbility(UnitBase);
	Super::ActivateFourthAbilities_Implementation(UnitBase, InputID, HitResult);
}

void ATBSPlayerController::ActivateAbilitiesByIndex_Implementation(AGASUnit* UnitBase, EGASAbilityInputID InputID, int32 InAbilityArrayIndex, const FHitResult& HitResult)
{
	if (TBS_AbilityBlocked(this, UnitBase))
	{
		return;
	}
	TBS_ReactivateForAbility(UnitBase);
	Super::ActivateAbilitiesByIndex_Implementation(UnitBase, InputID, InAbilityArrayIndex, HitResult);
}

void ATBSPlayerController::FireAbilityMouseHit_Implementation(AUnitBase* Unit, const FHitResult& InHitResult)
{
	if (!CanControlUnit(Unit))
	{
		return;
	}
	UTBSUnitFunctionLibrary::ReactivateUnitForAbility(Unit);
	Super::FireAbilityMouseHit_Implementation(Unit, InHitResult);
}

void ATBSPlayerController::Server_HandleAbilityUnderCursor_Implementation(const TArray<AUnitBase*>& Units, const FHitResult& HitPawn, bool bWorkAreaIsSnapped, USoundBase* InDropWorkAreaFailedSound, bool bHasClientWorkAreaTransform, FTransform ClientWorkAreaTransform, int32 InAbilityIndex)
{
	if (!CanIssueCommands())
	{
		return;
	}
	Super::Server_HandleAbilityUnderCursor_Implementation(Units, HitPawn, bWorkAreaIsSnapped, InDropWorkAreaFailedSound, bHasClientWorkAreaTransform, ClientWorkAreaTransform, InAbilityIndex);
}

// ---------------------------------------------------------------------------------------------------
// Tab-targeting: aim with Tab, confirm/stop attack with Space.
//
// Input is bound here (on the controller) via a dedicated Enhanced Input mapping context added at a
// HIGHER priority than the camera pawn's context, so Tab/Space are consumed for targeting instead of
// the pawn's camera/UI handlers. All three assets (IMC + 2 IAs) are assigned in the BP_TBSPlayerController.
// ---------------------------------------------------------------------------------------------------

void ATBSPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	// Push the targeting mapping context onto the local player (higher priority beats the pawn's Tab/Space).
	if (ULocalPlayer* LP = GetLocalPlayer())
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
		{
			if (TBSTargetingContext)
			{
				Subsystem->AddMappingContext(TBSTargetingContext, TBSTargetingContextPriority);
			}
			else
			{
				// Without the context, Tab-targeting and the Space attack confirm are silently dead —
				// which looks like "the plugin doesn't work". Say so instead of failing quietly.
				UE_LOG(LogTurnBasedModule, Warning,
					TEXT("%s: TBSTargetingContext is unset. Tab-targeting and the Space attack confirm will not work. "
						 "Set it to IMC_TBS_Targeting (or your own mapping context) on the PlayerController Blueprint."),
					*GetName());
			}
		}
	}

	// The project's DefaultInputComponentClass is an EnhancedInputComponent (the RTS pawn relies on it),
	// so this cast succeeds; guarded anyway so a non-Enhanced setup simply skips the bindings.
	if (UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(InputComponent))
	{
		if (TabTargetAction)
		{
			EIC->BindAction(TabTargetAction, ETriggerEvent::Started, this, &ATBSPlayerController::OnTabTarget);
		}
		if (ConfirmAttackAction)
		{
			EIC->BindAction(ConfirmAttackAction, ETriggerEvent::Started, this, &ATBSPlayerController::OnConfirmAttack);
		}
	}
}

void ATBSPlayerController::OnTabTarget()
{
	UWorld* World = GetWorld();
	if (!World || SelectedUnits.Num() == 0)
	{
		return;
	}

	// Reference point = centroid of the current (valid) selection; enemies are ordered nearest-first
	// around it so repeated Tab presses walk outward through the threats.
	FVector Ref = FVector::ZeroVector;
	int32 SelCount = 0;
	for (AUnitBase* U : SelectedUnits)
	{
		if (IsValid(U))
		{
			Ref += U->GetActorLocation();
			++SelCount;
		}
	}
	if (SelCount == 0)
	{
		return;
	}
	Ref /= SelCount;

	const int32 SpectatorTeamId = UTBSUnitFunctionLibrary::GetSpectatorTeamId(this);
	const bool bFogKnown = UTBSUnitFunctionLibrary::IsFogVisibilityDataAvailable(this);

	TArray<AUnitBase*> Enemies;
	for (TActorIterator<AUnitBase> It(World); It; ++It)
	{
		AUnitBase* U = *It;
		if (!UTBSUnitFunctionLibrary::IsHostileTeam(SelectableTeamId, AlliedTeamsMask, U, SpectatorTeamId))
		{
			continue; // self / allied / spectator team
		}
		if (U->GetUnitState() == UnitData::Dead)
		{
			continue;
		}
		// Tab must not cycle onto enemies the fog is hiding — that would turn it into a wallhack.
		if (bFogKnown && !U->ComputeInherentVisibility())
		{
			continue;
		}
		Enemies.Add(U);
	}
	if (Enemies.Num() == 0)
	{
		Server_SetAimedTarget(nullptr);
		return;
	}

	Enemies.Sort([Ref](const AUnitBase& A, const AUnitBase& B)
	{
		return FVector::DistSquared(A.GetActorLocation(), Ref) < FVector::DistSquared(B.GetActorLocation(), Ref);
	});

	// Advance to the enemy after the currently aimed one (wrapping); start at the nearest if none/stale.
	const int32 CurIdx = IsValid(AimedTarget) ? Enemies.IndexOfByKey(AimedTarget) : INDEX_NONE;
	const int32 NextIdx = (CurIdx == INDEX_NONE) ? 0 : (CurIdx + 1) % Enemies.Num();
	Server_SetAimedTarget(Enemies[NextIdx]);
}

void ATBSPlayerController::Server_SetAimedTarget_Implementation(AUnitBase* NewTarget)
{
	// Only enemies can be marked; anything else clears the mark. Server-authoritative -> replicates to the HUD.
	// NOTE: deliberately no fog check here. IsVisibleEnemy / IsMyTeam are only computed by
	// UUnitVisibilityProcessor on Client|Standalone, so on a dedicated server every unit would look
	// invisible and marking would break entirely. The fog gate lives on the requesting client.
	if (IsValid(NewTarget) && NewTarget->GetUnitState() != UnitData::Dead
		&& UTBSUnitFunctionLibrary::IsHostileTeam(SelectableTeamId, AlliedTeamsMask, NewTarget,
			UTBSUnitFunctionLibrary::GetSpectatorTeamId(this)))
	{
		AimedTarget = NewTarget;
	}
	else
	{
		AimedTarget = nullptr;
	}
}

void ATBSPlayerController::OnConfirmAttack()
{
	if (SelectedUnits.Num() == 0)
	{
		return;
	}

	// Space toggles: if any selected unit is already in commanded-attack mode, the press STOPS them;
	// otherwise it confirms an attack on the marked enemy. The server uses its authoritative AimedTarget
	// (so it can't go stale between the mark's replication and the keypress).
	if (AnySelectedInAttackMode())
	{
		Server_StopAttack(SelectedUnits);
		return;
	}

	Server_ConfirmAttackOnTarget(SelectedUnits);
}

bool ATBSPlayerController::AnySelectedInAttackMode() const
{
	for (AUnitBase* U : SelectedUnits)
	{
		if (!IsValid(U))
		{
			continue;
		}
		if (const UTBSUnitComponent* Comp = U->FindComponentByClass<UTBSUnitComponent>())
		{
			if (Comp->bCommandedAttack)
			{
				return true;
			}
		}
	}
	return false;
}

void ATBSPlayerController::Server_ConfirmAttackOnTarget_Implementation(const TArray<AUnitBase*>& Units)
{
	AUnitBase* Target = AimedTarget; // server-authoritative mark
	if (!IsValid(Target) || Target->GetUnitState() == UnitData::Dead)
	{
		return;
	}
	const FVector TargetLoc = Target->GetActorLocation();

	// Only units this player may command AND that still have budget for an attack this turn are ordered
	// (an attack spends AttackBudgetCost). Mark exactly those attack-mode so the HUD symbol matches.
	TArray<AUnitBase*> Filtered;
	TArray<FVector> Locations;
	for (AUnitBase* U : Units)
	{
		if (!CanMoveUnit(U))
		{
			continue;
		}
		Filtered.Add(U);
		Locations.Add(TargetLoc);

		// Arm the attack (attacks are opt-in — CanAttack was left false at turn start) and LOCK focus onto
		// the marked target so the detection processor won't auto-switch the unit to a nearer enemy: the
		// unit engages exactly the target the player marked.
		UTBSUnitFunctionLibrary::SetUnitCanAttack(U, true);
		if (AMassUnitBase* MU = Cast<AMassUnitBase>(U))
		{
			MU->FocusEntityTarget(Target);
		}

		if (UTBSUnitComponent* Comp = U->FindComponentByClass<UTBSUnitComponent>())
		{
			Comp->bCommandedAttack = true;
		}
	}
	if (Filtered.Num() == 0)
	{
		return;
	}

	// Reuse the (already turn-gated) attack path so the units chase + engage the target through the
	// normal Mass pipeline. Called directly on the server (we are authority here).
	LeftClickAttackMass_Implementation(Filtered, Locations, true, Target);
}

void ATBSPlayerController::Server_StopAttack_Implementation(const TArray<AUnitBase*>& Units)
{
	for (AUnitBase* U : Units)
	{
		if (!CanControlUnit(U))
		{
			continue;
		}

		// Drop the target + cancel movement + blend to Idle, then hold position so it doesn't re-chase.
		// Disarm the attack (CanAttack=false) and drop focus so the unit is fully passive again — this is
		// the opt-in gate: a later Space re-arms it. (A re-command via Tab+Space works cleanly.)
		if (AMassUnitBase* MU = Cast<AMassUnitBase>(U))
		{
			MU->RemoveFocusEntityTarget();
			UTBSUnitFunctionLibrary::ForceUnitIdleAndStop(MU);
		}
		UTBSUnitFunctionLibrary::SetUnitCanAttack(U, false);
		U->UnitToChase = nullptr;
		U->bHoldPosition = true;
		SetUnitState_Replication(U, 0); // Idle -> replicate to clients so their animation blends out of Attack.

		if (UTBSUnitComponent* Comp = U->FindComponentByClass<UTBSUnitComponent>())
		{
			Comp->bCommandedAttack = false;
		}
	}

	// Stopping clears the mark (server-authoritative -> the HUD marker disappears on the owning client too).
	AimedTarget = nullptr;
}

void ATBSPlayerController::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ATBSPlayerController, AimedTarget);
}

void ATBSPlayerController::RightClickPressedMass()
{
	// Right-click on an ENEMY -> MARK it as the attack target. This runs client-side and BEFORE any turn
	// gate, so marking is always allowed (you can plan a target even when it isn't your turn). The mark is
	// set authoritatively via Server_SetAimedTarget (replicates back to the HUD). The actual attack is still
	// turn-gated and happens on Space. Right-click on ground / a friendly unit falls through to the base
	// (normal group move / follow), so those controls are unchanged.
	FHitResult HitPawn;
	if (GetHitResultUnderCursor(ECollisionChannel::ECC_Pawn, false, HitPawn))
	{
		if (AUnitBase* Hit = GetUnitFromHitResult(HitPawn))
		{
			// Allies / the neutral spectator team are NOT markable and must fall through to the base
			// right-click (follow / move), otherwise right-clicking a friend becomes a dead click.
			const bool bHostile = UTBSUnitFunctionLibrary::IsHostileTeam(
				SelectableTeamId, AlliedTeamsMask, Hit, UTBSUnitFunctionLibrary::GetSpectatorTeamId(this));
			// Don't let the mark reveal a fogged enemy: the ECC_Pawn trace still hits units the fog hides.
			const bool bVisible = !UTBSUnitFunctionLibrary::IsFogVisibilityDataAvailable(this)
				|| Hit->ComputeInherentVisibility();
			if (bHostile && bVisible && Hit->GetUnitState() != UnitData::Dead)
			{
				Server_SetAimedTarget(Hit);
				return; // marked -> suppress the default right-click action
			}
		}
	}

	Super::RightClickPressedMass();
}

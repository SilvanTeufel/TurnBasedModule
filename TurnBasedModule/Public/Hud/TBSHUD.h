// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Hud/PathProviderHUD.h"
#include "TBSHUD.generated.h"

class AUnitBase;

/**
 * One configurable style for a TBS on-screen icon (hover frame, aim reticle, attack/stop symbol…).
 * Bundling colour/size/thickness/pulse into a struct means every new icon is tuned from a single
 * expandable entry in the HUD's Details panel instead of a sprawl of loose properties.
 */
USTRUCT(BlueprintType)
struct FTBSHUDIconStyle
{
	GENERATED_BODY()

	FTBSHUDIconStyle() {}
	FTBSHUDIconStyle(bool bInEnabled, FColor InColor, float InSize, float InLineThickness, float InPulseSpeed)
		: bEnabled(bInEnabled), Color(InColor), Size(InSize), LineThickness(InLineThickness), PulseSpeed(InPulseSpeed) {}

	// Master on/off switch for this icon.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|HUD")
	bool bEnabled = true;

	// Draw colour (RGBA; C++ FColor order is R,G,B,A).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|HUD")
	FColor Color = FColor(255, 255, 255, 255);

	// Nominal screen size in pixels. Meaning depends on the icon (bracket span, chevron size, symbol side…).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|HUD", meta = (ClampMin = "1.0"))
	float Size = 24.0f;

	// Line thickness in pixels for the line-drawn parts of the icon.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|HUD", meta = (ClampMin = "0.25"))
	float LineThickness = 2.0f;

	// Pulse rate. 0 = static; >0 animates size/thickness (and, where supported, alpha) so the icon reads instantly.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|HUD", meta = (ClampMin = "0.0"))
	float PulseSpeed = 0.0f;
};

/**
 * Turn-based HUD. Extends the RTSUnitTemplate HUD (keeping selection + Health/Mana/Shield bars and the
 * path provider) and draws a per-unit MOVEMENT-BUDGET bar inline, directly below the health/mana/shield
 * stack, styled like the other bars. Only the local player's OWN units get one, so you never see the
 * enemy's remaining movement. This replaces the world-space budget widget (which was too big and
 * showed for every team).
 *
 * It also owns the tab-targeting / attack-command feedback layer: a mouse-over frame, the marked-target
 * reticle, the per-unit attack-ON / attack-OFF symbols, and the contextual "press Space" action hint.
 * Every one of those is styled through an FTBSHUDIconStyle entry below.
 */
UCLASS()
class TURNBASEDMODULE_API ATBSHUD : public APathProviderHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

	// Draw the per-unit movement-budget bar. Turn off to hide it entirely.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|HUD")
	bool bDrawMovementBar = true;

	// Fill colour of the movement-budget bar (amber by default, distinct from health/mana/shield).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|HUD")
	FColor MovementBarColor = FColor(255, 200, 40, 255);

	// --- Icon styles (every tab-targeting / command-feedback icon is tuned from here) ---

	// Mouse-over frame when the cursor is over an ENEMY (right-click would mark it). Respects fog of war.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|HUD|Icons")
	FTBSHUDIconStyle HoverEnemyStyle = FTBSHUDIconStyle(true, FColor(255, 70, 70, 255), 24.0f, 2.0f, 0.0f);

	// Mouse-over frame when the cursor is over a FRIENDLY unit (right-click would follow it).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|HUD|Icons")
	FTBSHUDIconStyle HoverFriendlyStyle = FTBSHUDIconStyle(true, FColor(70, 200, 90, 255), 24.0f, 2.0f, 0.0f);

	// Reticle around the currently MARKED (right-click / Tab) enemy. Blue, thin, gently pulsing.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|HUD|Icons")
	FTBSHUDIconStyle AimReticleStyle = FTBSHUDIconStyle(true, FColor(40, 40, 255, 255), 24.0f, 1.5f, 4.0f);

	// Per-unit symbol shown above a SELECTED own unit whose attack is ARMED (will strike on its turn).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|HUD|Icons")
	FTBSHUDIconStyle AttackOnStyle = FTBSHUDIconStyle(true, FColor(230, 40, 40, 255), 24.0f, 2.5f, 0.0f);

	// Per-unit symbol shown above a SELECTED own unit whose attack is OFF — i.e. "press Space to attack".
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|HUD|Icons")
	FTBSHUDIconStyle AttackOffStyle = FTBSHUDIconStyle(true, FColor(255, 200, 40, 255), 22.0f, 2.5f, 3.0f);

	// Per-unit symbol for a unit that is holding / stopped (grey square).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|HUD|Icons")
	FTBSHUDIconStyle HoldStyle = FTBSHUDIconStyle(true, FColor(170, 170, 170, 255), 22.0f, 2.0f, 0.0f);

	// --- Contextual action hint (teaches the right-click -> Space attack flow) ---

	// Show a bottom-centre prompt telling the player which key advances the current action.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|HUD|Hint")
	bool bShowActionHint = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|HUD|Hint")
	FColor ActionHintColor = FColor(255, 225, 120, 255);

	// Scale of the hint text.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|HUD|Hint", meta = (ClampMin = "0.5"))
	float ActionHintTextScale = 1.35f;

	// Shown when own units are selected but no target is marked yet.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|HUD|Hint")
	FString HintMarkTarget = TEXT("Right-click an enemy to mark it as target");

	// Shown when a target is marked and the selection is NOT yet attacking (press Space to strike).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|HUD|Hint")
	FString HintPressSpaceToAttack = TEXT("Space: attack the marked target");

	// Shown when the selection is currently attacking (press Space to call it off).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|HUD|Hint")
	FString HintPressSpaceToStop = TEXT("Space: stop attacking");

	// Label prefixed to the health tag on the hovered unit's frame.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|HUD|Hover")
	FString HoverEnemyLabel = TEXT("Enemy");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|HUD|Hover")
	FString HoverFriendlyLabel = TEXT("Ally");

	/**
	 * Fixes the health-bar / selection STYLE on turn-locked units.
	 *
	 * RTSUnitTemplate decides which settings bucket a unit gets from `!Unit->CanMove`
	 * (HUDBase.cpp:1741 for the bars, :1044 for the selection ring) -- i.e. it treats "cannot move" as
	 * "is a building". Our turn lock sets exactly that flag (TBSUnitFunctionLibrary.cpp:145, and
	 * TBSMovementBudgetProcessor.cpp:172 on budget depletion), so EVERY unit of an inactive team is drawn
	 * with BuildingHealthBarSettings (default Style = Stacked) instead of Ground/FlyingHealthBarSettings.
	 * The configured SemiCircle / SideBrackets then only ever appears on the team that is currently
	 * active, which looks like "the setting only applies on one machine".
	 *
	 * With this on, CanMove is lent back to genuine NON-buildings for the duration of Super::DrawHUD()
	 * and restored immediately afterwards, so the bucket is chosen by unit TYPE again. Turn off to keep
	 * the stock behaviour (turn-locked units styled like buildings).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|HUD")
	bool bFixTurnLockBarStyle = true;

protected:
	// Draws the movement-budget bar for every visible own-team unit that carries a UTBSUnitComponent.
	void DrawMovementBudgetBars();

	// Draws the per-unit attack-ARMED / attack-OFF (press-Space) / holding symbol above own units.
	void DrawAttackStateSymbols();

	// Draws a reticle around the controller's currently marked enemy.
	void DrawAimReticle();

	// Draws a team-coloured frame + health tag around the unit under the cursor (fog-of-war aware).
	void DrawHoverMarker();

	// Draws the contextual "press Space" action hint at the bottom of the screen.
	void DrawActionHint();

	// Shared corner-bracket frame around a unit's projected screen box. Returns false if off-screen.
	bool DrawUnitBracketFrame(class APlayerController* PC, AUnitBase* Unit, const FTBSHUDIconStyle& Style,
		bool bDrawHealthTag, const FString& TagPrefix);

	// --- Turn-lock style fix (see bFixTurnLockBarStyle) ---

	// Units whose CanMove was temporarily lent back to true for the base draw. Always restored to false.
	TArray<TWeakObjectPtr<AUnitBase>> LentCanMoveUnits;

	void BeginLendCanMoveForBarStyle();
	void EndLendCanMoveForBarStyle();
};

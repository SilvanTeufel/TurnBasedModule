// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Hud/TBSHUD.h"
#include "Hud/HUDBase.h"
#include "Controller/TBSPlayerController.h"
#include "Characters/Unit/UnitBase.h"
#include "GAS/AttributeSetBase.h"
#include "Components/TBSUnitComponent.h"
#include "Mass/TBSUnitFunctionLibrary.h"
#include "Core/UnitData.h"
#include "GameFramework/Character.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/Canvas.h"
#include "CanvasItem.h"
#include "Engine/Engine.h"

void ATBSHUD::BeginLendCanMoveForBarStyle()
{
	LentCanMoveUnits.Reset();
	if (!bFixTurnLockBarStyle)
	{
		return;
	}

	auto Lend = [this](const TArray<AUnitBase*>& Units)
	{
		for (AUnitBase* Unit : Units)
		{
			if (!IsValid(Unit) || Unit->CanMove)
			{
				continue;
			}
			// Genuine buildings / construction sites keep their own bucket. Both flags are constructor
			// defaults of their classes, so they read identically on host and client.
			if (Unit->bIsBuilding || Unit->bIsConstructionUnit)
			{
				continue;
			}
			Unit->CanMove = true;
			LentCanMoveUnits.Add(Unit);
		}
	};

	Lend(FriendlyUnits);
	Lend(EnemyUnitBases);
}

void ATBSHUD::EndLendCanMoveForBarStyle()
{
	// We only ever lend units whose CanMove WAS false, so restoring to false is exact.
	for (const TWeakObjectPtr<AUnitBase>& Weak : LentCanMoveUnits)
	{
		if (AUnitBase* Unit = Weak.Get())
		{
			Unit->CanMove = false;
		}
	}
	LentCanMoveUnits.Reset();
}

void ATBSHUD::DrawHUD()
{
	// The base HUD picks the health-bar / selection settings bucket from !CanMove, which our turn lock
	// also uses -- see bFixTurnLockBarStyle. Lend CanMove back to real non-buildings across the base draw
	// and restore it immediately, so the bucket follows unit TYPE instead of the turn lock. The value is
	// back to false long before the next replication flush, so nothing is ever serialised as true.
	BeginLendCanMoveForBarStyle();
	Super::DrawHUD();
	EndLendCanMoveForBarStyle();

	if (bDrawMovementBar)
	{
		DrawMovementBudgetBars();
	}
	// Each of these self-gates on its own icon style's bEnabled, so no separate master toggles are needed.
	DrawAttackStateSymbols();
	DrawHoverMarker();
	DrawAimReticle();
	if (bShowActionHint)
	{
		DrawActionHint();
	}
}

void ATBSHUD::DrawMovementBudgetBars()
{
	if (!Canvas)
	{
		return;
	}
	APlayerController* PC = GetOwningPlayerController();
	if (!PC || !PC->PlayerCameraManager)
	{
		return;
	}

	const FVector RightV = PC->PlayerCameraManager->GetCameraRotation().RotateVector(FVector::RightVector);
	int32 ViewX = 0, ViewY = 0;
	PC->GetViewportSize(ViewX, ViewY);

	// Reuse the ground unit bar style so the movement bar matches the health/mana/shield stack.
	const FHealthBarSettings& S = GroundHealthBarSettings;
	const float Thickness = S.Thickness * S.Scale;
	const float Outline = S.bShowOutline ? (S.OutlineThickness * S.Scale) : 0.f;
	const float RowHeight = Thickness + (S.BarPadding * S.Scale) + (Outline * 2.f);

	auto DrawOne = [&](AUnitBase* Unit)
	{
		// OWN team only (IsMyTeam is computed local-player-relative by the Mass visibility processor),
		// so the enemy's remaining movement is never revealed.
		if (!IsValid(Unit) || !Unit->IsMyTeam)
		{
			return;
		}
		if (!Unit->IsOnViewport || !Unit->Attributes || Unit->Attributes->GetHealth() <= 0.f)
		{
			return;
		}
		const UTBSUnitComponent* Comp = Unit->FindComponentByClass<UTBSUnitComponent>();
		if (!Comp)
		{
			return;
		}

		FVector BaseLoc = Unit->GetActorLocation();
		BaseLoc.Z += S.HeightOffset;

		FVector2D ScreenPos;
		if (!PC->ProjectWorldLocationToScreen(BaseLoc, ScreenPos))
		{
			return;
		}
		if (ScreenPos.X < 0.f || ScreenPos.X > (float)ViewX || ScreenPos.Y < 0.f || ScreenPos.Y > (float)ViewY)
		{
			return;
		}

		float WorldRadius = 60.f;
		if (ACharacter* Ch = Cast<ACharacter>(Unit))
		{
			if (UCapsuleComponent* Cap = Ch->GetCapsuleComponent())
			{
				WorldRadius = Cap->GetScaledCapsuleRadius();
			}
		}

		// Match the health bar width by projecting the same world radius to screen.
		float ProjectedSize = 60.f;
		FVector2D Edge;
		if (PC->ProjectWorldLocationToScreen(BaseLoc + RightV * WorldRadius, Edge))
		{
			ProjectedSize = (Edge - ScreenPos).Size() * 2.f;
		}
		ProjectedSize = FMath::Clamp(ProjectedSize * S.Scale, S.MinScreenSize, S.MaxScreenSize);

		// Place the movement bar directly below the existing stack (shield? + health + mana?).
		const float MaxShield = Unit->Attributes->GetMaxShield();
		const float MaxMana = Unit->Attributes->GetMaxMana();
		const int32 RowsBefore = 1 + (MaxShield > 0.f ? 1 : 0) + ((MaxMana > 0.f && !S.bDisableManaBar) ? 1 : 0);

		FVector2D Pos;
		Pos.X = ScreenPos.X - ProjectedSize * 0.5f;
		Pos.Y = (ScreenPos.Y - 60.f) + RowsBefore * RowHeight;

		const float Pct = FMath::Clamp(Comp->GetMovementBudgetPercent(), 0.f, 1.f);

		if (S.bShowOutline)
		{
			FCanvasTileItem OutlineItem(Pos - FVector2D(Outline, Outline), FVector2D(ProjectedSize + Outline * 2.f, Thickness + Outline * 2.f), FLinearColor(S.OutlineColor));
			OutlineItem.BlendMode = SE_BLEND_Translucent;
			Canvas->DrawItem(OutlineItem);
		}

		FCanvasTileItem BackgroundItem(Pos, FVector2D(ProjectedSize, Thickness), FLinearColor(S.BackgroundColor));
		BackgroundItem.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(BackgroundItem);

		if (Pct > 0.f)
		{
			// Use the same shared BarMaterial as the inherited health/shield/mana bars so the movement
			// bar matches them (fill fraction in vertex alpha). Falls back to the flat tile when unset.
			if (BarMaterial)
			{
				DrawMaterialBar(Pos, FVector2D(ProjectedSize, Thickness), Pct, FLinearColor(MovementBarColor), false);
			}
			else
			{
				FCanvasTileItem FillItem(Pos, FVector2D(ProjectedSize * Pct, Thickness), FLinearColor(MovementBarColor));
				FillItem.BlendMode = SE_BLEND_Translucent;
				Canvas->DrawItem(FillItem);
			}
		}
	};

	// FriendlyUnits/EnemyUnitBases are populated by TeamId>0 (not local-relative); the IsMyTeam filter in
	// DrawOne guarantees only the local player's units are drawn, whichever array they landed in.
	for (AUnitBase* Unit : FriendlyUnits)
	{
		DrawOne(Unit);
	}
	for (AUnitBase* Unit : EnemyUnitBases)
	{
		DrawOne(Unit);
	}
}

bool ATBSHUD::DrawUnitBracketFrame(APlayerController* PC, AUnitBase* Unit, const FTBSHUDIconStyle& Style,
	bool bDrawHealthTag, const FString& TagPrefix)
{
	if (!Canvas || !PC || !IsValid(Unit))
	{
		return false;
	}

	int32 ViewX = 0, ViewY = 0;
	PC->GetViewportSize(ViewX, ViewY);

	float CapHalf = 88.f, CapRad = 60.f;
	if (const ACharacter* Ch = Cast<ACharacter>(Unit))
	{
		if (const UCapsuleComponent* Cap = Ch->GetCapsuleComponent())
		{
			CapHalf = Cap->GetScaledCapsuleHalfHeight();
			CapRad = Cap->GetScaledCapsuleRadius();
		}
	}

	const FVector Centre = Unit->GetActorLocation();
	FVector2D CentreSP;
	if (!PC->ProjectWorldLocationToScreen(Centre, CentreSP))
	{
		return false;
	}
	if (CentreSP.X < 0.f || CentreSP.X > (float)ViewX || CentreSP.Y < 0.f || CentreSP.Y > (float)ViewY)
	{
		return false;
	}

	// Screen-space box hugging the unit: half-height from the capsule top, half-width from the capsule
	// radius projected along the camera's right vector.
	float HalfH = 40.f, HalfW = 26.f;
	FVector2D EdgeSP;
	if (PC->ProjectWorldLocationToScreen(Centre + FVector(0.f, 0.f, CapHalf), EdgeSP))
	{
		HalfH = FMath::Max(18.f, FMath::Abs(EdgeSP.Y - CentreSP.Y));
	}
	const FVector RightV = PC->PlayerCameraManager
		? PC->PlayerCameraManager->GetCameraRotation().RotateVector(FVector::RightVector)
		: FVector::RightVector;
	if (PC->ProjectWorldLocationToScreen(Centre + RightV * CapRad, EdgeSP))
	{
		HalfW = FMath::Max(14.f, (EdgeSP - CentreSP).Size());
	}

	const float L = CentreSP.X - HalfW;
	const float R = CentreSP.X + HalfW;
	const float T = CentreSP.Y - HalfH;
	const float B = CentreSP.Y + HalfH;
	const float Len = FMath::Clamp(FMath::Min(HalfW, HalfH) * 0.6f, 8.f, 24.f);
	const FLinearColor Col(Style.Color);
	const float Th = FMath::Max(0.25f, Style.LineThickness);

	auto Line = [&](float Ax, float Ay, float Bx, float By)
	{
		FCanvasLineItem Ln(FVector2D(Ax, Ay), FVector2D(Bx, By));
		Ln.SetColor(Col);
		Ln.LineThickness = Th;
		Ln.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Ln);
	};

	// Four corner brackets — a clean "targetable" frame, distinct from the aim reticle's ground ring.
	Line(L, T, L + Len, T); Line(L, T, L, T + Len);
	Line(R, T, R - Len, T); Line(R, T, R, T + Len);
	Line(L, B, L + Len, B); Line(L, B, L, B - Len);
	Line(R, B, R - Len, B); Line(R, B, R, B - Len);

	if (bDrawHealthTag && Unit->Attributes)
	{
		const int32 HP = FMath::RoundToInt(Unit->Attributes->GetHealth());
		const int32 MaxHP = FMath::RoundToInt(Unit->Attributes->GetMaxHealth());
		const FString Label = FString::Printf(TEXT("%s  %d/%d"), *TagPrefix, HP, MaxHP);
		UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
		float TW = 0.f, TH = 0.f;
		GetTextSize(Label, TW, TH, Font, 1.f);
		DrawText(Label, Col, CentreSP.X - TW * 0.5f, T - TH - 4.f, Font, 1.f, false);
	}

	return true;
}

void ATBSHUD::DrawHoverMarker()
{
	if (!Canvas)
	{
		return;
	}
	ATBSPlayerController* PC = Cast<ATBSPlayerController>(GetOwningPlayerController());
	if (!PC)
	{
		return;
	}

	// What is the cursor over right now? (Pawn channel = units.) Pure local feedback — runs every frame
	// regardless of whose turn it is.
	FHitResult HitPawn;
	if (!PC->GetHitResultUnderCursor(ECollisionChannel::ECC_Pawn, false, HitPawn))
	{
		return;
	}
	AUnitBase* Hovered = PC->GetUnitFromHitResult(HitPawn);
	if (!IsValid(Hovered) || Hovered->GetUnitState() == UnitData::Dead)
	{
		return;
	}
	// The MARKED target already carries the aim reticle; don't stack a second highlight on it.
	if (Hovered == PC->AimedTarget)
	{
		return;
	}

	const bool bEnemy = !Hovered->IsMyTeam;

	// FOG OF WAR: never reveal a hidden enemy through the hover frame. Reuse the unit's own visibility
	// predicate rather than re-deriving it, so stealth (bIsInvisible) is covered too.
	if (UTBSUnitFunctionLibrary::IsFogVisibilityDataAvailable(this) && bEnemy && !Hovered->ComputeInherentVisibility())
	{
		return;
	}

	const FTBSHUDIconStyle& Style = bEnemy ? HoverEnemyStyle : HoverFriendlyStyle;
	if (!Style.bEnabled)
	{
		return;
	}

	DrawUnitBracketFrame(PC, Hovered, Style, /*bDrawHealthTag*/ true, bEnemy ? HoverEnemyLabel : HoverFriendlyLabel);
}

void ATBSHUD::DrawAimReticle()
{
	if (!Canvas || !AimReticleStyle.bEnabled)
	{
		return;
	}
	ATBSPlayerController* PC = Cast<ATBSPlayerController>(GetOwningPlayerController());
	if (!PC || !PC->PlayerCameraManager)
	{
		return;
	}
	AUnitBase* Target = PC->AimedTarget;
	if (!IsValid(Target) || Target->GetUnitState() == UnitData::Dead)
	{
		return;
	}

	// FOG OF WAR: the reticle is a bright, pulsing ground ring at the target's exact position. A marked
	// enemy that walks back into the fog must not keep broadcasting where it is.
	if (UTBSUnitFunctionLibrary::IsFogVisibilityDataAvailable(this) && !Target->IsMyTeam && !Target->ComputeInherentVisibility())
	{
		return;
	}

	int32 ViewX = 0, ViewY = 0;
	PC->GetViewportSize(ViewX, ViewY);

	const float Time = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	const float Pulse = 0.5f + 0.5f * FMath::Sin(Time * AimReticleStyle.PulseSpeed); // 0..1
	const FLinearColor Col(AimReticleStyle.Color);
	const float BaseTh = FMath::Max(0.25f, AimReticleStyle.LineThickness);
	const float SizeScale = AimReticleStyle.Size / 24.0f;

	float CapHalf = 88.f, CapRad = 60.f;
	if (const ACharacter* Ch = Cast<ACharacter>(Target))
	{
		if (const UCapsuleComponent* Cap = Ch->GetCapsuleComponent())
		{
			CapHalf = Cap->GetScaledCapsuleHalfHeight();
			CapRad = Cap->GetScaledCapsuleRadius();
		}
	}

	// A) Perspective-correct pulsing ground ring at the target's feet (thin — driven by the style).
	FVector Feet = Target->GetActorLocation();
	Feet.Z -= CapHalf;
	const float WorldR = CapRad * (1.55f + 0.20f * Pulse);
	const int32 Segs = 32;
	FVector2D Prev(0.f, 0.f);
	bool bHavePrev = false;
	for (int32 i = 0; i <= Segs; ++i)
	{
		const float Ang = (2.f * PI * i) / Segs;
		const FVector WP = Feet + FVector(FMath::Cos(Ang) * WorldR, FMath::Sin(Ang) * WorldR, 0.f);
		FVector2D SP;
		if (PC->ProjectWorldLocationToScreen(WP, SP))
		{
			if (bHavePrev)
			{
				FCanvasLineItem Ln(Prev, SP);
				Ln.SetColor(Col);
				Ln.LineThickness = BaseTh * (1.0f + 0.5f * Pulse);
				Ln.BlendMode = SE_BLEND_Translucent;
				Canvas->DrawItem(Ln);
			}
			Prev = SP;
			bHavePrev = true;
		}
		else
		{
			bHavePrev = false;
		}
	}

	// B) Bobbing downward chevron above the head (draws the eye onto the marked unit).
	FVector Head = Target->GetActorLocation();
	Head.Z += CapHalf + 60.f;
	FVector2D HP;
	if (PC->ProjectWorldLocationToScreen(Head, HP) &&
		HP.X >= 0.f && HP.X <= (float)ViewX && HP.Y >= 0.f && HP.Y <= (float)ViewY)
	{
		HP.Y -= 10.f * FMath::Sin(Time * AimReticleStyle.PulseSpeed); // vertical bob
		const float W = 26.f * SizeScale, H = 30.f * SizeScale;
		const FVector2D Tip(HP.X, HP.Y + H); // apex points down at the unit
		auto Thick = [&](const FVector2D& P0, const FVector2D& P1)
		{
			FCanvasLineItem Ln(P0, P1);
			Ln.SetColor(Col);
			Ln.LineThickness = BaseTh * 2.0f;
			Ln.BlendMode = SE_BLEND_Translucent;
			Canvas->DrawItem(Ln);
		};
		Thick(FVector2D(HP.X - W, HP.Y), Tip);
		Thick(FVector2D(HP.X + W, HP.Y), Tip);
	}
}

void ATBSHUD::DrawAttackStateSymbols()
{
	if (!Canvas)
	{
		return;
	}
	ATBSPlayerController* PC = Cast<ATBSPlayerController>(GetOwningPlayerController());
	if (!PC || !PC->PlayerCameraManager)
	{
		return;
	}
	int32 ViewX = 0, ViewY = 0;
	PC->GetViewportSize(ViewX, ViewY);

	const float Time = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;

	auto ProjectHead = [&](AUnitBase* Unit, FVector2D& Out) -> bool
	{
		FVector HeadLoc = Unit->GetActorLocation();
		float CapsuleHalf = 88.f;
		if (const ACharacter* Ch = Cast<ACharacter>(Unit))
		{
			if (const UCapsuleComponent* Cap = Ch->GetCapsuleComponent())
			{
				CapsuleHalf = Cap->GetScaledCapsuleHalfHeight();
			}
		}
		HeadLoc.Z += CapsuleHalf + 70.f; // above the health/mana/budget stack
		if (!PC->ProjectWorldLocationToScreen(HeadLoc, Out))
		{
			return false;
		}
		return (Out.X >= 0.f && Out.X <= (float)ViewX && Out.Y >= 0.f && Out.Y <= (float)ViewY);
	};

	auto DrawLine = [&](const FVector2D& A, const FVector2D& B, const FLinearColor& C, float Th)
	{
		FCanvasLineItem Ln(A, B);
		Ln.SetColor(C);
		Ln.LineThickness = Th;
		Ln.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Ln);
	};

	// ARMED symbol: an aggressive upward chevron.
	auto DrawArmed = [&](const FVector2D& C)
	{
		const float Half = FMath::Max(6.f, AttackOnStyle.Size) * 0.5f;
		const FLinearColor Col(AttackOnStyle.Color);
		const float Th = FMath::Max(0.25f, AttackOnStyle.LineThickness);
		DrawLine(FVector2D(C.X, C.Y - Half), FVector2D(C.X - Half, C.Y + Half), Col, Th);
		DrawLine(FVector2D(C.X - Half, C.Y + Half), FVector2D(C.X + Half, C.Y + Half), Col, Th);
		DrawLine(FVector2D(C.X + Half, C.Y + Half), FVector2D(C.X, C.Y - Half), Col, Th);
	};

	// OFF symbol: a pulsing "spacebar" keycap — reads as "press Space to attack".
	auto DrawPressSpace = [&](const FVector2D& C)
	{
		const float Pulse = 0.5f + 0.5f * FMath::Sin(Time * AttackOffStyle.PulseSpeed);
		const FLinearColor Col(AttackOffStyle.Color);
		const float Th = FMath::Max(0.25f, AttackOffStyle.LineThickness) * (0.85f + 0.5f * Pulse);
		const float KW = FMath::Max(6.f, AttackOffStyle.Size) * 1.3f;
		const float KH = FMath::Max(6.f, AttackOffStyle.Size) * 0.55f;
		const float L = C.X - KW * 0.5f, R = C.X + KW * 0.5f, T = C.Y - KH * 0.5f, B = C.Y + KH * 0.5f;
		// Keycap outline.
		DrawLine(FVector2D(L, T), FVector2D(R, T), Col, Th);
		DrawLine(FVector2D(R, T), FVector2D(R, B), Col, Th);
		DrawLine(FVector2D(R, B), FVector2D(L, B), Col, Th);
		DrawLine(FVector2D(L, B), FVector2D(L, T), Col, Th);
		// Inner space-bar mark.
		DrawLine(FVector2D(L + KW * 0.25f, B - KH * 0.28f), FVector2D(R - KW * 0.25f, B - KH * 0.28f), Col, Th);
	};

	// HOLD symbol: grey square.
	auto DrawHold = [&](const FVector2D& C)
	{
		const float Size = FMath::Max(6.f, HoldStyle.Size);
		const float Half = Size * 0.5f;
		FCanvasTileItem Sq(FVector2D(C.X - Half, C.Y - Half), FVector2D(Size, Size), FLinearColor(HoldStyle.Color));
		Sq.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Sq);
	};

	auto DrawOne = [&](AUnitBase* Unit)
	{
		if (!IsValid(Unit) || !Unit->IsMyTeam || !Unit->IsOnViewport)
		{
			return;
		}
		if (!Unit->Attributes || Unit->Attributes->GetHealth() <= 0.f)
		{
			return;
		}
		const UTBSUnitComponent* Comp = Unit->FindComponentByClass<UTBSUnitComponent>();
		if (!Comp)
		{
			return;
		}

		const bool bArmed = Comp->bCommandedAttack;
		const bool bSelected = PC->SelectedUnits.Contains(Unit);

		// An ARMED unit always shows the attack symbol (so you can see which units will strike). A SELECTED
		// idle unit shows the "press Space" keycap or the hold square, so you know whether Space is needed.
		if (!bArmed && !bSelected)
		{
			return;
		}

		FVector2D SP;
		if (!ProjectHead(Unit, SP))
		{
			return;
		}

		if (bArmed)
		{
			if (AttackOnStyle.bEnabled)
			{
				DrawArmed(SP);
			}
		}
		else if (Unit->bHoldPosition)
		{
			if (HoldStyle.bEnabled)
			{
				DrawHold(SP);
			}
		}
		else if (AttackOffStyle.bEnabled)
		{
			DrawPressSpace(SP);
		}
	};

	for (AUnitBase* Unit : FriendlyUnits)
	{
		DrawOne(Unit);
	}
	for (AUnitBase* Unit : EnemyUnitBases)
	{
		DrawOne(Unit);
	}
}

void ATBSHUD::DrawActionHint()
{
	ATBSPlayerController* PC = Cast<ATBSPlayerController>(GetOwningPlayerController());
	if (!PC)
	{
		return;
	}

	// Only meaningful when the player actually has own units selected.
	int32 OwnSelected = 0;
	for (AUnitBase* U : PC->SelectedUnits)
	{
		if (IsValid(U) && U->IsMyTeam && U->GetUnitState() != UnitData::Dead)
		{
			++OwnSelected;
		}
	}
	if (OwnSelected == 0)
	{
		return;
	}

	const bool bAttacking = PC->AnySelectedInAttackMode();
	const bool bHasTarget = IsValid(PC->AimedTarget) && PC->AimedTarget->GetUnitState() != UnitData::Dead;

	// Contextual next-step prompt: mark a target -> press Space to attack -> press Space to stop.
	FString Text;
	if (bAttacking)
	{
		Text = HintPressSpaceToStop;
	}
	else if (bHasTarget)
	{
		Text = HintPressSpaceToAttack;
	}
	else
	{
		Text = HintMarkTarget;
	}
	if (Text.IsEmpty())
	{
		return;
	}

	int32 ViewX = 0, ViewY = 0;
	PC->GetViewportSize(ViewX, ViewY);
	UFont* Font = GEngine ? GEngine->GetLargeFont() : nullptr;
	float TW = 0.f, TH = 0.f;
	GetTextSize(Text, TW, TH, Font, ActionHintTextScale);
	const float X = ViewX * 0.5f - TW * 0.5f;
	const float Y = ViewY * 0.80f - TH * 0.5f;

	// Shadow for legibility over any background, then the coloured hint.
	DrawText(Text, FLinearColor(0.f, 0.f, 0.f, 0.7f), X + 2.f, Y + 2.f, Font, ActionHintTextScale, false);
	DrawText(Text, FLinearColor(ActionHintColor), X, Y, Font, ActionHintTextScale, false);
}

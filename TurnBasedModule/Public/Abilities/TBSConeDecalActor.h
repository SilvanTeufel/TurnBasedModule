// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TBSConeDecalActor.generated.h"

class UDecalComponent;
class USceneComponent;
class UMaterialInterface;
class AUnitBase;

/**
 * Replicated cone "field" for the cone-attack ability. It has two jobs:
 *
 *  1) VISUAL (all machines): projects a coloured wedge decal on the ground that stays fully IN FRONT of
 *     the owning unit, along the unit's current facing. It ticks every frame and re-derives the decal
 *     transform from the unit's live location + forward, so while the ability's rotate-to-mouse is turning
 *     the unit the cone tracks the aim; once the aim is locked the cone freezes with it.
 *
 *  2) PERSISTENT FIRE (server, only once ARMED): after the player commits the aim with a left-click, the
 *     ability arms this field and ends itself. From then on the field detects enemy units inside the cone
 *     each FireInterval and makes the owner fire its projectile at them via AUnitBase::SpawnProjectile —
 *     which bypasses the turn-based CanAttack freeze, so it "always shoots whatever enters the cone",
 *     regardless of whose turn it is. Outlives the GameplayAbility (mirrors WeaponModule's ACrowdControlMarker
 *     field pattern). Destroyed on owner death, on re-cast, or after the optional FieldDuration.
 *
 * The decal transform recipe (UE5.8): a UDecalComponent projects along local -X; DecalSize is a HALF-extent
 * (X = projection depth, Y = footprint half-width, Z = footprint half-length; texture U->localY, V->localZ).
 * We place it at L + D*(R/2), rotate with MakeFromXZ(Up, D) (project straight down, texture V aligned to D),
 * size (depth, R*tan(A), R/2). The wedge silhouette itself comes from the material's triangular opacity mask.
 */
UCLASS()
class TURNBASEDMODULE_API ATBSConeDecalActor : public AActor
{
	GENERATED_BODY()

public:
	ATBSConeDecalActor();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// --- Replicated so the visual can be rebuilt + followed on every machine ---

	// The unit the cone is mounted on. Replicated so clients can follow its facing.
	UPROPERTY(Replicated)
	AUnitBase* OwnerUnit = nullptr;

	UPROPERTY(ReplicatedUsing = OnRep_Params)
	float ConeRange = 1200.f;

	UPROPERTY(ReplicatedUsing = OnRep_Params)
	float ConeHalfAngleDeg = 30.f;

	UPROPERTY(ReplicatedUsing = OnRep_Params)
	FLinearColor ConeColor = FLinearColor(1.f, 0.15f, 0.15f, 1.f);

	UPROPERTY(ReplicatedUsing = OnRep_Params)
	UMaterialInterface* DecalMaterial = nullptr;

	UPROPERTY(Replicated)
	FName ColorParamName = FName("Color");

	// Vertical half-depth of the decal projection box (absorbs ground-height variation).
	UPROPERTY(Replicated)
	float ProjectionDepth = 512.f;

	// Extra Z offset applied to the decal centre after grounding it to the unit's feet (fine-tune).
	UPROPERTY(Replicated)
	float GroundZOffset = 0.f;

	// If true the cone texture's length axis is flipped (apex<->far). Use if the wedge renders backwards.
	UPROPERTY(Replicated)
	bool bReverseConeTexture = false;

	// --- Server-only firing config (set before FinishSpawning) ---

	float FireInterval = 0.5f;
	int32 MaxTargetsPerVolley = 0; // 0 = no limit
	bool bAffectsBuildings = false;
	float FieldDuration = 0.f;      // 0 = persist until owner dies / re-cast

	// Server: begin the persistent kill-zone (called by the ability on the confirming left-click).
	void ArmField();

protected:
	UFUNCTION()
	void OnRep_Params();

	// Builds the local decal component + its (constant) size. Idempotent.
	void BuildDecal();

	// Re-derives the decal world transform from the owner's live location + forward (called each tick).
	void UpdateDecalTransform();

	// Server: detect enemy units inside the cone and fire the owner's projectile at each.
	void FireAtConeTargets();

	// Fills OutTargets with living enemy units inside the cone (team/range/angle test).
	void DetectConeTargets(TArray<AUnitBase*>& OutTargets) const;

	UPROPERTY(Transient)
	USceneComponent* SceneRoot = nullptr;

	UPROPERTY(Transient)
	UDecalComponent* Decal = nullptr;

	bool bDecalBuilt = false;
	bool bArmed = false;
	float FireAccumulator = 0.f;
	float ArmedElapsed = 0.f;
};

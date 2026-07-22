// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GAS/GameplayAbilityBase.h"
#include "TBSConeAttackAbility.generated.h"

class AUnitBase;
class ATBSConeDecalActor;
class UMaterialInterface;

/**
 * Cone-attack ability with an aim-then-commit flow:
 *
 *  1) ACTIVATE: the unit enters continuous rotate-to-mouse (bRotateUnitsToMouse -> the base ability adds
 *     FMassRotateToMouseTag; UMassRotateToMouseProcessor turns the unit to the cursor every frame). A
 *     coloured wedge decal (ATBSConeDecalActor) is spawned and tracks the unit's facing, sitting fully IN
 *     FRONT of the unit in the aim direction. The ability instance STAYS ALIVE (it does not end here), so
 *     the unit's replicated CurrentSnapshot.AbilityClass routes the next left-click to this ability.
 *
 *  2) LEFT-CLICK (OnAbilityMouseHit, server): commit. The aim locks (EndAbility removes the rotate tag, so
 *     the unit keeps its last facing), the decal stays, the field is ARMED, and the ability ends.
 *
 *  3) AFTER COMMIT: the (now persistent) ATBSConeDecalActor field always fires the unit's projectile at any
 *     enemy inside the cone, out-of-turn, until the owner dies / re-casts / an optional FieldDuration.
 *
 * Everything lives in TurnBasedModule; it only calls public RTSUnitTemplate APIs.
 */
UCLASS()
class TURNBASEDMODULE_API UTBSConeAttackAbility : public UGameplayAbilityBase
{
	GENERATED_BODY()

public:
	UTBSConeAttackAbility();

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	// Server confirm hook: the left-click while aiming commits + ends the ability.
	virtual void OnAbilityMouseHit_Implementation(const FHitResult& InHitResult) override;

	// --- Cone shape (size + form) ---

	// Cone reach (Unreal units) from the caster.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Cone")
	float ConeRange = 1200.f;

	// Half-angle of the cone (degrees). 30 => a 60-degree wide cone.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Cone")
	float ConeHalfAngleDeg = 30.f;

	// Vertical half-depth of the decal projection box (bigger = tolerates more ground-height variation).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Cone")
	float DecalProjectionDepth = 512.f;

	// Extra Z offset for the decal after grounding it to the unit's feet (fine-tune floor contact).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Cone")
	float DecalGroundZOffset = 0.f;

	// Flip the cone texture's length axis if the wedge renders backwards (apex at the far end).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Cone")
	bool bReverseConeTexture = false;

	// Also hit enemy buildings inside the cone.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Cone")
	bool bAffectsBuildings = false;

	// --- Persistent field (after commit) ---

	// Seconds between firing volleys of the committed field.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Cone")
	float FireInterval = 0.5f;

	// Max enemies fired at per volley (0 = no limit).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Cone")
	int32 MaxTargetsPerVolley = 0;

	// How long the committed field keeps firing (0 = until the owner dies or re-casts).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Cone")
	float FieldDuration = 0.f;

	// --- Decal visual ---

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Cone")
	TSubclassOf<ATBSConeDecalActor> ConeDecalActorClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Cone")
	UMaterialInterface* ConeDecalMaterial = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Cone")
	FName ConeColorParamName = FName("Color");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Cone")
	FLinearColor ConeColor = FLinearColor(1.f, 0.15f, 0.15f, 1.f);

protected:
	// Spawns the cone field mounted on the caster (authority only). Not armed yet.
	void SpawnDecalMarker();

private:
	TWeakObjectPtr<AUnitBase> CachedCaster;
	TWeakObjectPtr<ATBSConeDecalActor> SpawnedDecal;

	// Set true once the left-click has committed the aim (so EndAbility keeps the field instead of clearing).
	bool bCommitted = false;
};

// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/TBSAbilityBase.h"
#include "TBSAimedShotAbility.generated.h"

class AUnitBase;

/**
 * AIMED SHOT - the big single-target commitment of a turn.
 *
 * Fires a volley of the unit's own projectiles at one target and, by default, ends the unit's turn
 * (bConsumesTurn). Target selection, in order:
 *   1) the target the player marked with right-click / Tab (ATBSPlayerController::AimedTarget),
 *   2) otherwise the nearest hostile unit inside Range.
 * "Hostile" always goes through UTBSUnitFunctionLibrary::IsHostileTeam, so alliances and the neutral
 * spectator team are respected, and a fogged target is refused on machines that have fog data.
 *
 * Damage comes from the unit's normal projectile: the shot is fired with AUnitBase::AttackDamage
 * temporarily multiplied by DamageMultiplier and restored immediately afterwards, so the ability needs no
 * projectile asset of its own and automatically scales with the unit's upgrades.
 */
UCLASS()
class TURNBASEDMODULE_API UTBSAimedShotAbility : public UTBSAbilityBase
{
	GENERATED_BODY()

public:
	UTBSAimedShotAbility();

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	/** Max engagement distance. 0 = use the unit's own attack Range attribute. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|AimedShot", meta = (ClampMin = "0.0"))
	float MaxRange = 0.f;

	/** Projectiles fired in the volley. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|AimedShot", meta = (ClampMin = "1", ClampMax = "20"))
	int32 ShotCount = 1;

	/** AttackDamage multiplier applied for the duration of the volley. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|AimedShot", meta = (ClampMin = "0.1"))
	float DamageMultiplier = 2.5f;

	/** Also allow buildings to be picked as the fallback target. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|AimedShot")
	bool bCanTargetBuildings = true;

protected:
	/**
	 * Marked target if valid and legal, else nearest legal hostile within range, else nullptr.
	 * InstigatorPC may be null (AI-driven units have no PlayerController) -- then only the nearest-hostile
	 * fallback applies.
	 */
	AUnitBase* ResolveTarget(AUnitBase* Shooter, const class ATBSPlayerController* InstigatorPC) const;
};

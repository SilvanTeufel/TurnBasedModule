// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/TBSAbilityBase.h"
#include "TBSOverwatchAbility.generated.h"

/**
 * OVERWATCH - the signature turn-based reaction: spend the rest of your turn to hold fire, then shoot the
 * first enemy that shows itself during someone ELSE's turn.
 *
 * Arms UTBSUnitComponent's overwatch state (that component owns the runtime scan, so the hold survives
 * this ability instance ending). While armed and out of turn, the unit fires at the nearest visible
 * hostile inside OverwatchRange, at most ShotCount times, no faster than ShotInterval. It disarms when
 * the shots run out, when the unit dies, or when its own turn comes round again.
 *
 * REQUIREMENT: the unit needs a UTBSUnitComponent. Units without one cannot hold overwatch and the
 * ability refuses to activate (CanActivateAbility), so it greys out instead of silently doing nothing.
 */
UCLASS()
class TURNBASEDMODULE_API UTBSOverwatchAbility : public UTBSAbilityBase
{
	GENERATED_BODY()

public:
	UTBSOverwatchAbility();

	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const override;
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	/** Reaction radius. 0 = use the unit's own attack Range attribute. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Overwatch", meta = (ClampMin = "0.0"))
	float OverwatchRange = 0.f;

	/** How many reaction shots the hold is worth. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Overwatch", meta = (ClampMin = "1", ClampMax = "10"))
	int32 ShotCount = 1;

	/** Minimum seconds between two reaction shots, so a multi-shot hold does not become a machine gun. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|Overwatch", meta = (ClampMin = "0.05"))
	float ShotInterval = 0.75f;
};

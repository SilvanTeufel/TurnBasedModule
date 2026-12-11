// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Abilities/TBSOverwatchAbility.h"
#include "TurnBasedModule.h" // LogTurnBasedModule
#include "Components/TBSUnitComponent.h"
#include "Characters/Unit/UnitBase.h"
#include "GAS/AttributeSetBase.h"

UTBSOverwatchAbility::UTBSOverwatchAbility()
{
	AbilityName = TEXT("Overwatch");
	KeyboardKey = TEXT("T");
	// Holding fire IS the unit's action for this turn.
	bConsumesTurn = true;
	bStopMovementOnActivation = true;
	bRotateUnitsToMouse = false;
	ManaCost = 0.f;
}

bool UTBSOverwatchAbility::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags))
	{
		return false;
	}
	// The hold lives on UTBSUnitComponent; without it there is nothing to arm.
	const AUnitBase* Unit = GetOwningUnit(ActorInfo);
	return Unit && Unit->FindComponentByClass<UTBSUnitComponent>() != nullptr;
}

void UTBSOverwatchAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	if (!ActorInfo || !ActorInfo->IsNetAuthority())
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
		return;
	}

	AUnitBase* Unit = GetOwningUnit(ActorInfo);
	UTBSUnitComponent* Comp = Unit ? Unit->FindComponentByClass<UTBSUnitComponent>() : nullptr;
	if (!Unit || !Comp)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, /*bWasCancelled*/ true);
		return;
	}

	float EffectiveRange = OverwatchRange;
	if (EffectiveRange <= 0.f && Unit->Attributes)
	{
		EffectiveRange = Unit->Attributes->GetRange();
	}
	if (EffectiveRange <= 0.f)
	{
		EffectiveRange = 2000.f;
	}

	Comp->ArmOverwatch(EffectiveRange, ShotCount, ShotInterval);
	PayBudget(Unit);

	UE_LOG(LogTurnBasedModule, Verbose, TEXT("Overwatch: %s holding fire (range %.0f, %d shot(s))"),
		*GetNameSafe(Unit), EffectiveRange, ShotCount);

	EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
}

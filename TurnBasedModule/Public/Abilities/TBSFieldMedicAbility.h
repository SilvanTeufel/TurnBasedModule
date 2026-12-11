// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/TBSAbilityBase.h"
#include "TBSFieldMedicAbility.generated.h"

class AUnitBase;

/**
 * FIELD MEDIC - heals the most wounded friendly unit in range (including the caster).
 *
 * Turn-based flavour: it costs a slice of the action budget AND Mana, so healing competes with shooting
 * and moving in the same turn. Healing is capped at MaxHealth; the optional shield top-up lets it act as
 * a pre-emptive buff on an already-healthy unit instead of being wasted.
 *
 * "Friendly" is the exact complement of UTBSUnitFunctionLibrary::IsHostileTeam, so allied teams count as
 * valid patients and the neutral spectator team never does.
 */
UCLASS()
class TURNBASEDMODULE_API UTBSFieldMedicAbility : public UTBSAbilityBase
{
	GENERATED_BODY()

public:
	UTBSFieldMedicAbility();

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	/** Search radius for a patient. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|FieldMedic", meta = (ClampMin = "0.0"))
	float HealRadius = 900.f;

	/** Flat health restored. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|FieldMedic", meta = (ClampMin = "0.0"))
	float HealAmount = 150.f;

	/** Shield granted on top (capped at MaxShield). 0 = none. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|FieldMedic", meta = (ClampMin = "0.0"))
	float ShieldAmount = 0.f;

	/** If false the caster will not heal itself (it only supports others). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|FieldMedic")
	bool bCanHealSelf = true;

	/** If false, buildings are not valid patients. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "TBS|FieldMedic")
	bool bCanHealBuildings = false;

protected:
	/** The friendly unit in range with the largest missing-health amount, or nullptr. */
	AUnitBase* FindPatient(AUnitBase* Medic) const;
};

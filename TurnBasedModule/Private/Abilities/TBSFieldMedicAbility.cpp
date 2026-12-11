// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Abilities/TBSFieldMedicAbility.h"
#include "TurnBasedModule.h" // LogTurnBasedModule
#include "Mass/TBSUnitFunctionLibrary.h"
#include "Characters/Unit/UnitBase.h"
#include "GAS/AttributeSetBase.h"
#include "Core/UnitData.h"
#include "Engine/World.h"
#include "EngineUtils.h"

UTBSFieldMedicAbility::UTBSFieldMedicAbility()
{
	AbilityName = TEXT("Field Medic");
	KeyboardKey = TEXT("E");
	BudgetCost = 1000.f;
	bConsumesTurn = false;
	bStopMovementOnActivation = true;
	bRotateUnitsToMouse = false;
	ManaCost = 40.f;
}

AUnitBase* UTBSFieldMedicAbility::FindPatient(AUnitBase* Medic) const
{
	UWorld* World = Medic ? Medic->GetWorld() : nullptr;
	if (!World)
	{
		return nullptr;
	}

	const int32 SpectatorTeamId = UTBSUnitFunctionLibrary::GetSpectatorTeamId(Medic);
	const float RadiusSq = HealRadius * HealRadius;
	const FVector Origin = Medic->GetActorLocation();

	AUnitBase* Best = nullptr;
	float BestMissing = 0.f;

	for (TActorIterator<AUnitBase> It(World); It; ++It)
	{
		AUnitBase* Candidate = *It;
		if (!IsValid(Candidate) || !Candidate->Attributes)
		{
			continue;
		}
		if (Candidate == Medic && !bCanHealSelf)
		{
			continue;
		}
		// Friendly = NOT hostile. This automatically includes own team and allies and excludes the
		// neutral spectator team (IsHostileTeam returns false for it, so test the team id explicitly).
		if (UTBSUnitFunctionLibrary::IsHostileTeam(Medic->TeamId, Medic->AlliedTeamsMask, Candidate, SpectatorTeamId))
		{
			continue;
		}
		if (SpectatorTeamId >= 0 && Candidate->TeamId == SpectatorTeamId)
		{
			continue; // frozen bystanders are not patients
		}
		if (Candidate->GetUnitState() == UnitData::Dead)
		{
			continue;
		}
		if (Candidate->bIsBuilding && !bCanHealBuildings)
		{
			continue;
		}
		if (FVector::DistSquared(Origin, Candidate->GetActorLocation()) > RadiusSq)
		{
			continue;
		}

		const float Missing = Candidate->Attributes->GetMaxHealth() - Candidate->Attributes->GetHealth();
		if (Missing > BestMissing)
		{
			BestMissing = Missing;
			Best = Candidate;
		}
	}

	// Nobody is hurt: fall back to the caster so a pure shield top-up is still possible.
	if (!Best && ShieldAmount > 0.f && bCanHealSelf)
	{
		Best = Medic;
	}
	return Best;
}

void UTBSFieldMedicAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	if (!ActorInfo || !ActorInfo->IsNetAuthority())
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
		return;
	}

	AUnitBase* Medic = GetOwningUnit(ActorInfo);
	AUnitBase* Patient = FindPatient(Medic);
	if (!Medic || !Patient || !Patient->Attributes)
	{
		UE_LOG(LogTurnBasedModule, Verbose, TEXT("FieldMedic: no patient in range for %s"), *GetNameSafe(Medic));
		EndAbility(Handle, ActorInfo, ActivationInfo, true, /*bWasCancelled*/ true);
		return;
	}

	if (HealAmount > 0.f)
	{
		const float NewHealth = FMath::Min(Patient->Attributes->GetHealth() + HealAmount, Patient->Attributes->GetMaxHealth());
		Patient->Attributes->SetAttributeHealth(NewHealth);
	}
	if (ShieldAmount > 0.f)
	{
		const float NewShield = FMath::Min(Patient->Attributes->GetShield() + ShieldAmount, Patient->Attributes->GetMaxShield());
		Patient->Attributes->SetAttributeShield(NewShield);
	}

	PayBudget(Medic);

	UE_LOG(LogTurnBasedModule, Verbose, TEXT("FieldMedic: %s healed %s"), *GetNameSafe(Medic), *GetNameSafe(Patient));

	EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
}

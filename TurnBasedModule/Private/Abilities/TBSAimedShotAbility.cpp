// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Abilities/TBSAimedShotAbility.h"
#include "TurnBasedModule.h" // LogTurnBasedModule
#include "Mass/TBSUnitFunctionLibrary.h"
#include "Controller/TBSPlayerController.h"
#include "Characters/Unit/UnitBase.h"
#include "GAS/AttributeSetBase.h"
#include "Core/UnitData.h"
#include "MassEntityManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"

UTBSAimedShotAbility::UTBSAimedShotAbility()
{
	AbilityName = TEXT("Aimed Shot");
	KeyboardKey = TEXT("Q");
	bConsumesTurn = true;      // a precise shot is the unit's action for this turn
	bStopMovementOnActivation = true;
	bRotateUnitsToMouse = false;
}

AUnitBase* UTBSAimedShotAbility::ResolveTarget(AUnitBase* Shooter, const ATBSPlayerController* InstigatorPC) const
{
	UWorld* World = Shooter ? Shooter->GetWorld() : nullptr;
	if (!World)
	{
		return nullptr;
	}

	const int32 SpectatorTeamId = UTBSUnitFunctionLibrary::GetSpectatorTeamId(Shooter);
	const bool bFogKnown = UTBSUnitFunctionLibrary::IsFogVisibilityDataAvailable(Shooter);

	// Effective engagement range: the ability's own override, else the unit's attack range attribute.
	float RangeLimit = MaxRange;
	if (RangeLimit <= 0.f && Shooter->Attributes)
	{
		RangeLimit = Shooter->Attributes->GetRange();
	}
	if (RangeLimit <= 0.f)
	{
		RangeLimit = 2000.f; // last-resort default so the ability is never a silent no-op
	}
	const float RangeSq = RangeLimit * RangeLimit;
	const FVector Origin = Shooter->GetActorLocation();

	auto IsLegalTarget = [&](AUnitBase* Candidate) -> bool
	{
		if (!UTBSUnitFunctionLibrary::IsHostileTeam(Shooter->TeamId, Shooter->AlliedTeamsMask, Candidate, SpectatorTeamId))
		{
			return false;
		}
		if (Candidate->GetUnitState() == UnitData::Dead)
		{
			return false;
		}
		if (Candidate->bIsBuilding && !bCanTargetBuildings)
		{
			return false;
		}
		// Never let the shot reach through the fog on machines where fog is actually evaluated.
		if (bFogKnown && !Candidate->ComputeInherentVisibility())
		{
			return false;
		}
		return FVector::DistSquared(Origin, Candidate->GetActorLocation()) <= RangeSq;
	};

	// 1) The player's marked target wins, if it is still a legal shot.
	if (InstigatorPC)
	{
		if (AUnitBase* Marked = InstigatorPC->AimedTarget)
		{
			if (IsLegalTarget(Marked))
			{
				return Marked;
			}
		}
	}

	// 2) Otherwise the nearest legal hostile.
	AUnitBase* Best = nullptr;
	float BestDistSq = TNumericLimits<float>::Max();
	for (TActorIterator<AUnitBase> It(World); It; ++It)
	{
		AUnitBase* Candidate = *It;
		if (Candidate == Shooter || !IsLegalTarget(Candidate))
		{
			continue;
		}
		const float DistSq = FVector::DistSquared(Origin, Candidate->GetActorLocation());
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			Best = Candidate;
		}
	}
	return Best;
}

void UTBSAimedShotAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	// Everything below is authority-only: it deals damage and spends the action budget.
	if (!ActorInfo || !ActorInfo->IsNetAuthority())
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, /*bReplicateEndAbility*/ true, /*bWasCancelled*/ false);
		return;
	}

	AUnitBase* Shooter = GetOwningUnit(ActorInfo);
	const ATBSPlayerController* InstigatorPC = Cast<ATBSPlayerController>(ActorInfo->PlayerController.Get());
	AUnitBase* Target = ResolveTarget(Shooter, InstigatorPC);
	if (!Shooter || !Target)
	{
		// No legal target: refund by simply not paying the budget, and end without side effects.
		UE_LOG(LogTurnBasedModule, Verbose, TEXT("AimedShot: no legal target for %s"), *GetNameSafe(Shooter));
		EndAbility(Handle, ActorInfo, ActivationInfo, true, /*bWasCancelled*/ true);
		return;
	}

	// The shot has to come from the SAME path the engine's auto-attack uses: SpawnProjectileWithEntities
	// with real Mass handles for shooter AND target. AUnitBase::SpawnProjectile forwards with EMPTY
	// handles, which spawns a Mass projectile that never registers the target and deals NO damage.
	FMassEntityManager* ShooterEM = nullptr;
	FMassEntityHandle ShooterEntity;
	FMassEntityManager* TargetEM = nullptr;
	FMassEntityHandle TargetEntity;
	Shooter->GetMassEntityData(ShooterEM, ShooterEntity);
	Target->GetMassEntityData(TargetEM, TargetEntity);

	// Temporarily scale the unit's own attack damage so the volley scales with its upgrades and needs no
	// projectile asset of its own. Restored below in all cases.
	const bool bScale = (DamageMultiplier != 1.f) && Shooter->Attributes != nullptr;
	const float SavedDamage = bScale ? Shooter->Attributes->GetAttackDamage() : 0.f;
	if (bScale)
	{
		Shooter->Attributes->SetAttributeAttackDamage(SavedDamage * DamageMultiplier);
	}

	const int32 Shots = FMath::Clamp(ShotCount, 1, 20);
	for (int32 i = 0; i < Shots; ++i)
	{
		Shooter->SpawnProjectileWithEntities(Target, Shooter, ShooterEntity, TargetEntity);
	}

	if (bScale)
	{
		Shooter->Attributes->SetAttributeAttackDamage(SavedDamage);
	}

	// Pay only now that the shot actually happened.
	PayBudget(Shooter);

	UE_LOG(LogTurnBasedModule, Verbose, TEXT("AimedShot: %s fired %d shot(s) at %s"),
		*GetNameSafe(Shooter), Shots, *GetNameSafe(Target));

	EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
}

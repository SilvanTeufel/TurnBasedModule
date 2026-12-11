// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Abilities/TBSConeAttackAbility.h"
#include "TurnBasedModule.h" // LogTurnBasedModule
#include "Abilities/TBSConeDecalActor.h"
#include "Mass/TBSUnitFunctionLibrary.h"
#include "Characters/Unit/UnitBase.h"
#include "Characters/Unit/MassUnitBase.h"
#include "Core/UnitData.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"

UTBSConeAttackAbility::UTBSConeAttackAbility()
{
	// Instanced per actor so the instance persists between activation and the confirming click, and its
	// members (SpawnedDecal, bCommitted) stay valid.
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;

	// The unit turns to the cursor for as long as the ability is active (the base adds FMassRotateToMouseTag;
	// the always-on rotate processor does the per-frame turning). Locking happens when the tag is removed in
	// EndAbility. UnitAnimOnRotateFinished leaves the committed unit in an attack pose.
	bRotateUnitsToMouse = true;
	bStopMovementOnActivation = true;
	// MUST be < 16: this value travels to clients through the 4-bit packed AnimState field
	// (UnitReplicationPayload.h:52-53, Packed_AnimStateMask = 0x003C). UnitData::Aim is index 18 and
	// truncates to 2 (EvasionChase) on the client, which has no animation row -> the client keeps the
	// previous pose while FRunAnimationTag also excludes the unit from movement and transform sync.
	// UnitData::Attack is index 14 and survives the wire intact.
	UnitAnimOnRotateFinished = UnitData::Attack;

	// Range 0 => the confirming left-click is accepted anywhere (FireMouseHitAbility does not cancel on
	// click distance).
	Range = 0.f;
}

void UTBSConeAttackAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	// Base handles cost, rotate-to-mouse (adds the tag), stop-movement.
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	AActor* Owner = GetAvatarActorFromActorInfo();
	AUnitBase* Caster = Cast<AUnitBase>(Owner);

	// Server drives the field spawn (replicated to clients). On clients we do nothing here.
	if (!Caster || !Owner->HasAuthority())
	{
		return;
	}

	CachedCaster = Caster;

	// Re-cast: tear down a previous still-running field before starting a new aim.
	if (ATBSConeDecalActor* Old = SpawnedDecal.Get())
	{
		Old->Destroy();
	}
	SpawnedDecal = nullptr;
	bCommitted = false;

	// Spawn the aiming decal mounted on the caster. It tracks the unit's facing but does NOT fire yet.
	// The ability instance intentionally stays alive (no EndAbility here) so the next left-click routes to
	// OnAbilityMouseHit for the commit.
	SpawnDecalMarker();
}

void UTBSConeAttackAbility::OnAbilityMouseHit_Implementation(const FHitResult& InHitResult)
{
	AActor* Owner = GetAvatarActorFromActorInfo();
	if (!Owner || !Owner->HasAuthority() || bCommitted)
	{
		return;
	}

	// Commit: arm the persistent kill-zone, then end the ability. EndAbility (base) removes the
	// rotate-to-mouse tag so the unit stays locked on the committed facing; our EndAbility keeps the field.
	bCommitted = true;
	if (ATBSConeDecalActor* Field = SpawnedDecal.Get())
	{
		Field->ArmField();
	}

	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, /*bReplicateEndAbility=*/true, /*bWasCancelled=*/false);
}

void UTBSConeAttackAbility::SpawnDecalMarker()
{
	UWorld* World = GetWorld();
	AActor* Owner = GetAvatarActorFromActorInfo();
	AUnitBase* Caster = Cast<AUnitBase>(Owner);
	if (!World || !Caster || !Owner->HasAuthority())
	{
		return;
	}

	UClass* DecalClass = ConeDecalActorClass ? ConeDecalActorClass.Get() : ATBSConeDecalActor::StaticClass();
	const FTransform SpawnTM = Caster->GetActorTransform();

	if (!ConeDecalMaterial)
	{
		UE_LOG(LogTurnBasedModule, Warning, TEXT("UTBSConeAttackAbility: ConeDecalMaterial is unset -> the cone field will fire but show no decal."));
	}

	ATBSConeDecalActor* Field = World->SpawnActorDeferred<ATBSConeDecalActor>(
		DecalClass, SpawnTM, Owner, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Field)
	{
		return;
	}

	// Replicated (visual + follow) params.
	Field->OwnerUnit = Caster;
	Field->ConeRange = ConeRange;
	Field->ConeHalfAngleDeg = ConeHalfAngleDeg;
	Field->ConeColor = ConeColor;
	Field->DecalMaterial = ConeDecalMaterial;
	Field->ColorParamName = ConeColorParamName;
	Field->ProjectionDepth = DecalProjectionDepth;
	Field->GroundZOffset = DecalGroundZOffset;
	Field->bReverseConeTexture = bReverseConeTexture;
	// Server-only firing params.
	Field->FireInterval = FireInterval;
	Field->MaxTargetsPerVolley = MaxTargetsPerVolley;
	Field->bAffectsBuildings = bAffectsBuildings;
	Field->FieldDuration = FieldDuration;

	UGameplayStatics::FinishSpawningActor(Field, SpawnTM);
	SpawnedDecal = Field;
}

void UTBSConeAttackAbility::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	// Guard against a redundant end re-running the teardown (which could destroy a live committed field);
	// mirrors the base UGameplayAbilityBase::EndAbility guard.
	if (!IsEndAbilityValid(Handle, ActorInfo))
	{
		return;
	}

	// Once the aim is committed the kill-zone is permanent: keep it no matter HOW the ability ends
	// (including a later cancel). Only an aborted/uncommitted aim tears the aiming decal down + idles.
	const bool bKeepField = bCommitted;
	if (!bKeepField)
	{
		if (ATBSConeDecalActor* Field = SpawnedDecal.Get())
		{
			Field->Destroy();
		}
		SpawnedDecal = nullptr;

		if (AMassUnitBase* Caster = Cast<AMassUnitBase>(CachedCaster.Get()))
		{
			if (Caster->HasAuthority() && Caster->GetUnitState() != UnitData::Dead)
			{
				UTBSUnitFunctionLibrary::ForceUnitIdleAndStop(Caster);
			}
		}
	}

	// Base removes the rotate-to-mouse tag (locks the facing) and, when not cancelled, leaves the unit in
	// UnitAnimOnRotateFinished (Aim).
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

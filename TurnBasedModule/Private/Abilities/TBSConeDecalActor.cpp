// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Abilities/TBSConeDecalActor.h"
#include "Components/DecalComponent.h"
#include "Components/SceneComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/Character.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Characters/Unit/UnitBase.h"
#include "Mass/TBSUnitFunctionLibrary.h"
#include "Core/UnitData.h"
#include "MassEntityManager.h"
#include "MassEntityTypes.h"
#include "Net/UnrealNetwork.h"
#include "EngineUtils.h"

ATBSConeDecalActor::ATBSConeDecalActor()
{
	// Ticks on every machine to keep the decal glued to the owner's live facing; also drives server firing.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	bReplicates = true;
	SetReplicateMovement(false);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);
}

void ATBSConeDecalActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ATBSConeDecalActor, OwnerUnit);
	DOREPLIFETIME(ATBSConeDecalActor, ConeRange);
	DOREPLIFETIME(ATBSConeDecalActor, ConeHalfAngleDeg);
	DOREPLIFETIME(ATBSConeDecalActor, ConeColor);
	DOREPLIFETIME(ATBSConeDecalActor, DecalMaterial);
	DOREPLIFETIME(ATBSConeDecalActor, ColorParamName);
	DOREPLIFETIME(ATBSConeDecalActor, ProjectionDepth);
	DOREPLIFETIME(ATBSConeDecalActor, GroundZOffset);
	DOREPLIFETIME(ATBSConeDecalActor, bReverseConeTexture);
}

void ATBSConeDecalActor::BeginPlay()
{
	Super::BeginPlay();
	BuildDecal();
}

void ATBSConeDecalActor::OnRep_Params()
{
	BuildDecal();
	UpdateDecalTransform();
}

void ATBSConeDecalActor::BuildDecal()
{
	if (bDecalBuilt || !DecalMaterial)
	{
		return; // wait for the material to replicate; OnRep re-enters
	}
	if (GetNetMode() == NM_DedicatedServer)
	{
		return; // no rendering on a dedicated server; the field only needs the fire path
	}
	bDecalBuilt = true;

	UMaterialInterface* MatToUse = DecalMaterial;
	if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(DecalMaterial, this))
	{
		MID->SetVectorParameterValue(ColorParamName, ConeColor);
		MatToUse = MID;
	}

	Decal = NewObject<UDecalComponent>(this);
	if (!Decal)
	{
		return;
	}
	Decal->SetupAttachment(SceneRoot);
	Decal->SetDecalMaterial(MatToUse);
	// Half-extents: X = projection depth, Y = footprint half-width (R*tan A), Z = footprint half-length (R/2).
	const float A = FMath::DegreesToRadians(FMath::Clamp(ConeHalfAngleDeg, 1.f, 89.f));
	Decal->DecalSize = FVector(ProjectionDepth, ConeRange * FMath::Tan(A), ConeRange * 0.5f);
	Decal->RegisterComponent();

	UpdateDecalTransform();
}

void ATBSConeDecalActor::UpdateDecalTransform()
{
	if (!Decal || !IsValid(OwnerUnit))
	{
		return;
	}

	FVector Fwd = OwnerUnit->GetActorForwardVector();
	Fwd.Z = 0.f;
	if (!Fwd.Normalize())
	{
		return;
	}

	// Ground the origin to the unit's feet so the projection sits on the floor.
	float FootZ = OwnerUnit->GetActorLocation().Z;
	if (const ACharacter* Ch = Cast<ACharacter>(OwnerUnit))
	{
		if (const UCapsuleComponent* Cap = Ch->GetCapsuleComponent())
		{
			FootZ -= Cap->GetScaledCapsuleHalfHeight();
		}
	}

	// Centre of the wedge's bounding rectangle = apex(at unit) + half the length forward, so the near
	// edge sits at the unit and it extends ConeRange in front along the TRUE forward. (Location always uses
	// the true forward; the reverse flag only swaps which end of the texture is the apex.)
	FVector DecalLoc = OwnerUnit->GetActorLocation() + Fwd * (ConeRange * 0.5f);
	DecalLoc.Z = FootZ + GroundZOffset;

	// Project straight down (local +X = world Up) and align the texture length axis (local +Z) with the
	// aim. Flipping the length axis to -Fwd swaps the texture apex<->far edge without moving the box.
	const FVector TexDir = bReverseConeTexture ? -Fwd : Fwd;
	const FRotator DecalRot = FRotationMatrix::MakeFromXZ(FVector::UpVector, TexDir).Rotator();

	Decal->SetWorldLocationAndRotation(DecalLoc, DecalRot);
}

void ATBSConeDecalActor::ArmField()
{
	if (!HasAuthority())
	{
		return;
	}
	bArmed = true;
	FireAccumulator = 0.f;
	ArmedElapsed = 0.f;
}

void ATBSConeDecalActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// Owner gone -> the field has nothing to mount on; the authority tears it down (replicates to clients).
	if (!IsValid(OwnerUnit) || OwnerUnit->GetUnitState() == UnitData::Dead)
	{
		if (HasAuthority())
		{
			Destroy();
		}
		return;
	}

	// Keep the actor root on the owner so a committed field that follows the unit across the map stays
	// inside net-relevancy range of remote clients (the decal component is world-positioned just below).
	if (HasAuthority())
	{
		SetActorLocation(OwnerUnit->GetActorLocation());
	}

	// Visual only: keep the decal glued to the owner's current facing (tracks the aim, freezes when it
	// locks). Skipped on a dedicated server, which never renders it.
	if (GetNetMode() != NM_DedicatedServer)
	{
		UpdateDecalTransform();
	}

	if (!HasAuthority() || !bArmed)
	{
		return;
	}

	// Optional lifetime cap on the committed field.
	if (FieldDuration > 0.f)
	{
		ArmedElapsed += DeltaSeconds;
		if (ArmedElapsed >= FieldDuration)
		{
			Destroy();
			return;
		}
	}

	// Fire at whatever is in the cone, paced by FireInterval. Direct SpawnProjectile bypasses the turn
	// freeze (CanAttack) so it fires regardless of whose turn it is.
	if (FireInterval > 0.f)
	{
		FireAccumulator += DeltaSeconds;
		if (FireAccumulator >= FireInterval)
		{
			FireAccumulator -= FireInterval; // preserve sub-interval remainder for a stable cadence
			FireAtConeTargets();
		}
	}
}

void ATBSConeDecalActor::FireAtConeTargets()
{
	AUnitBase* Unit = OwnerUnit;
	if (!IsValid(Unit))
	{
		return;
	}

	TArray<AUnitBase*> Targets;
	DetectConeTargets(Targets);

	// Fetch the shooter's Mass entity handle once. We fire via SpawnProjectileWithEntities passing the
	// shooter + target Mass handles, exactly like the engine's auto-attack fallback (UnitStateProcessor
	// SpawnProjectileWithEntities(Target, Attacker, Entity, TargetEntity)). AUnitBase::SpawnProjectile
	// forwards to SpawnProjectileWithEntities with EMPTY handles, which spawns a Mass projectile that
	// never registers the target and deals NO damage -> the handles are what make the shot actually hit.
	FMassEntityManager* ShooterEM = nullptr;
	FMassEntityHandle ShooterEntity;
	Unit->GetMassEntityData(ShooterEM, ShooterEntity);

	int32 Fired = 0;
	for (AUnitBase* Target : Targets)
	{
		if (MaxTargetsPerVolley > 0 && Fired >= MaxTargetsPerVolley)
		{
			break;
		}
		FMassEntityManager* TargetEM = nullptr;
		FMassEntityHandle TargetEntity;
		Target->GetMassEntityData(TargetEM, TargetEntity);
		Unit->SpawnProjectileWithEntities(Target, Unit, ShooterEntity, TargetEntity);
		++Fired;
	}
}

void ATBSConeDecalActor::DetectConeTargets(TArray<AUnitBase*>& OutTargets) const
{
	OutTargets.Reset();

	AUnitBase* Unit = OwnerUnit;
	UWorld* World = GetWorld();
	if (!IsValid(Unit) || !World)
	{
		return;
	}

	const FVector Origin = Unit->GetActorLocation();
	FVector D = Unit->GetActorForwardVector();
	D.Z = 0.f;
	if (!D.Normalize())
	{
		return;
	}

	// Match the DRAWN wedge exactly: bound by FORWARD distance (the decal box length), not radial distance,
	// and use the SAME [1,89] half-angle clamp as BuildDecal so the kill-zone never exceeds the visible cone.
	const float CosHalfAngle = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(ConeHalfAngleDeg, 1.f, 89.f)));

	// This field deals real damage without any further player confirmation, so it must honour the same
	// alliance / spectator rules as every other targeting path (a bare TeamId compare shot allies and the
	// frozen spectator team).
	const int32 SpectatorTeamId = UTBSUnitFunctionLibrary::GetSpectatorTeamId(this);

	for (TActorIterator<AUnitBase> It(World); It; ++It)
	{
		AUnitBase* U = *It;
		if (!IsValid(U) || U == Unit)
		{
			continue;
		}
		if (!UTBSUnitFunctionLibrary::IsHostileTeam(Unit->TeamId, Unit->AlliedTeamsMask, U, SpectatorTeamId))
		{
			continue; // own team / allied / neutral spectator
		}
		if (U->GetUnitState() == UnitData::Dead)
		{
			continue;
		}
		if (U->bIsBuilding && !bAffectsBuildings)
		{
			continue;
		}

		FVector ToTarget = U->GetActorLocation() - Origin;
		ToTarget.Z = 0.f;
		const float ForwardDist = FVector::DotProduct(ToTarget, D);
		if (ForwardDist <= 0.f || ForwardDist > ConeRange)
		{
			continue; // behind the unit, or past the wedge's flat far edge
		}
		const float DistSq = ToTarget.SizeSquared();
		if (DistSq < 1.f)
		{
			continue;
		}
		const FVector ToTargetDir = ToTarget * FMath::InvSqrt(DistSq);
		if (FVector::DotProduct(D, ToTargetDir) < CosHalfAngle)
		{
			continue;
		}

		OutTargets.Add(U);
	}
}

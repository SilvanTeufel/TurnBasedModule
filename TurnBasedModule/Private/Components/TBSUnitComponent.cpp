// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Components/TBSUnitComponent.h"
#include "UI/TBSUnitStatusWidget.h"
#include "Mass/MassActorBindingComponent.h"
#include "MassEntitySubsystem.h"
#include "MassEntityManager.h"
#include "MassEntityUtils.h"
#include "Mass/TBSMovementBudgetFragment.h"
#include "Mass/TBSUnitFunctionLibrary.h"
#include "Components/TBSTurnGameStateComponent.h"
#include "Game/TBSGameState.h"
#include "Characters/Unit/UnitBase.h"
#include "Core/UnitData.h"
#include "EngineUtils.h"
#include "Components/WidgetComponent.h"
#include "Net/UnrealNetwork.h"
#include "Engine/World.h"

UTBSUnitComponent::UTBSUnitComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	SetIsReplicatedByDefault(true);
	CurrentMovementBudget = MaxMovementBudget;
}

void UTBSUnitComponent::BeginPlay()
{
	Super::BeginPlay();
	CurrentMovementBudget = MaxMovementBudget;

	if (bShowWorldStatusWidget && WorldStatusWidgetClass && GetNetMode() != NM_DedicatedServer)
	{
		CreateWorldStatusWidget();
	}

	// The tick only mirrors the Mass budget fragment onto the replicated property, which is authority
	// work. Clients get CurrentMovementBudget by replication, so their tick would run once per unit per
	// frame purely to hit the early-out. Switch it off there instead. (Done after the widget block: the
	// widget must still be created on the very machines whose tick we are disabling.)
	if (GetOwnerRole() != ROLE_Authority)
	{
		SetComponentTickEnabled(false);
	}
}

void UTBSUnitComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UTBSUnitComponent, MaxMovementBudget);
	DOREPLIFETIME(UTBSUnitComponent, CurrentMovementBudget);
	DOREPLIFETIME(UTBSUnitComponent, bCommandedAttack);
	DOREPLIFETIME(UTBSUnitComponent, bOverwatchArmed);
}

void UTBSUnitComponent::ArmOverwatch(float InRange, int32 InShots, float InShotInterval)
{
	if (GetOwnerRole() != ROLE_Authority)
	{
		return;
	}

	OverwatchRange = FMath::Max(0.f, InRange);
	OverwatchShotsRemaining = FMath::Max(1, InShots);
	OverwatchShotInterval = FMath::Max(0.05f, InShotInterval);
	OverwatchCooldown = 0.f;
	bOverwatchArmed = true;

	OverwatchArmedOnTurn = -1;
	if (const UWorld* World = GetWorld())
	{
		if (const ATBSGameState* GS = World->GetGameState<ATBSGameState>())
		{
			if (const UTBSTurnGameStateComponent* TurnComp = GS->TurnGameStateComponent)
			{
				OverwatchArmedOnTurn = TurnComp->TurnCounter;
			}
		}
	}
}

void UTBSUnitComponent::DisarmOverwatch()
{
	if (GetOwnerRole() != ROLE_Authority)
	{
		return;
	}
	bOverwatchArmed = false;
	OverwatchShotsRemaining = 0;
	OverwatchCooldown = 0.f;
	OverwatchArmedOnTurn = -1;
}

void UTBSUnitComponent::TickOverwatch(float DeltaTime)
{
	if (!bOverwatchArmed)
	{
		return;
	}

	AUnitBase* Owner = Cast<AUnitBase>(GetOwner());
	UWorld* World = GetWorld();
	if (!IsValid(Owner) || !World || Owner->GetUnitState() == UnitData::Dead)
	{
		DisarmOverwatch();
		return;
	}

	const ATBSGameState* GS = World->GetGameState<ATBSGameState>();
	const UTBSTurnGameStateComponent* TurnComp = GS ? GS->TurnGameStateComponent : nullptr;
	if (TurnComp)
	{
		if (TurnComp->IsMatchOver())
		{
			DisarmOverwatch();
			return;
		}
		// Reaction fire is an OUT-OF-TURN mechanic: while the owner's own team is active it must not fire,
		// and once a full round has brought the turn back to the owner the hold expires.
		if (TurnComp->ActiveTeamId == Owner->TeamId)
		{
			if (OverwatchArmedOnTurn >= 0 && TurnComp->TurnCounter > OverwatchArmedOnTurn)
			{
				DisarmOverwatch();
			}
			return;
		}
	}

	OverwatchCooldown -= DeltaTime;
	if (OverwatchCooldown > 0.f)
	{
		return;
	}

	// Nearest legal hostile in range. Alliances, the spectator team and fog all go through the shared
	// predicate, so overwatch can never snipe an ally or reveal a fogged unit.
	const int32 SpectatorTeamId = UTBSUnitFunctionLibrary::GetSpectatorTeamId(this);
	const bool bFogKnown = UTBSUnitFunctionLibrary::IsFogVisibilityDataAvailable(this);
	const FVector Origin = Owner->GetActorLocation();
	const float RangeSq = OverwatchRange * OverwatchRange;

	AUnitBase* Best = nullptr;
	float BestDistSq = TNumericLimits<float>::Max();
	for (TActorIterator<AUnitBase> It(World); It; ++It)
	{
		AUnitBase* Candidate = *It;
		if (Candidate == Owner)
		{
			continue;
		}
		if (!UTBSUnitFunctionLibrary::IsHostileTeam(Owner->TeamId, Owner->AlliedTeamsMask, Candidate, SpectatorTeamId))
		{
			continue;
		}
		if (Candidate->GetUnitState() == UnitData::Dead)
		{
			continue;
		}
		if (bFogKnown && !Candidate->ComputeInherentVisibility())
		{
			continue;
		}
		const float DistSq = FVector::DistSquared(Origin, Candidate->GetActorLocation());
		if (DistSq <= RangeSq && DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			Best = Candidate;
		}
	}

	if (!Best)
	{
		return;
	}

	// Fire through the engine's own auto-attack path: real Mass handles for shooter AND target, otherwise
	// the projectile never registers the target and deals no damage.
	FMassEntityManager* ShooterEM = nullptr;
	FMassEntityHandle ShooterEntity;
	FMassEntityManager* TargetEM = nullptr;
	FMassEntityHandle TargetEntity;
	Owner->GetMassEntityData(ShooterEM, ShooterEntity);
	Best->GetMassEntityData(TargetEM, TargetEntity);
	Owner->SpawnProjectileWithEntities(Best, Owner, ShooterEntity, TargetEntity);

	OverwatchCooldown = OverwatchShotInterval;
	if (--OverwatchShotsRemaining <= 0)
	{
		DisarmOverwatch();
	}
}

void UTBSUnitComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// Clients receive CurrentMovementBudget via replication; only the server mirrors it from Mass.
	if (GetOwnerRole() != ROLE_Authority)
	{
		return;
	}

	AActor* Owner = GetOwner();
	if (!Owner) return;

	UMassActorBindingComponent* BindingComp = Owner->FindComponentByClass<UMassActorBindingComponent>();
	if (!BindingComp) return;

	FMassEntityHandle EntityHandle = BindingComp->GetEntityHandle();
	if (!EntityHandle.IsValid()) return;

	UWorld* World = GetWorld();
	if (!World) return;

	FMassEntityManager& EM = UE::Mass::Utils::GetEntityManagerChecked(*World);
	if (!EM.IsEntityValid(EntityHandle)) return;

	if (FTBSMovementBudgetFragment* BudgetFrag = EM.GetFragmentDataPtr<FTBSMovementBudgetFragment>(EntityHandle))
	{
		// Keep the Mass fragment's MaxBudget + per-attack cost authoritative-synced with this component.
		BudgetFrag->MaxBudget = MaxMovementBudget;
		BudgetFrag->AttackBudgetCost = AttackBudgetCost;

		// Seed the fragment's remaining budget from the component once, on first valid access.
		if (!bBudgetInitialized)
		{
			BudgetFrag->RemainingBudget = MaxMovementBudget;
			BudgetFrag->bIsInitialized = false;   // let the budget processor re-sync LastPosition
			BudgetFrag->bBudgetDepleted = false;
			bBudgetInitialized = true;
		}

		// Mirror the authoritative remaining budget out to the replicated property.
		CurrentMovementBudget = BudgetFrag->RemainingBudget;
	}

	TickOverwatch(DeltaTime);
}

float UTBSUnitComponent::GetMovementBudgetPercent() const
{
	if (MaxMovementBudget <= 0.0f)
	{
		return 0.0f;
	}
	return FMath::Clamp(CurrentMovementBudget / MaxMovementBudget, 0.0f, 1.0f);
}

void UTBSUnitComponent::SetMaxMovementBudget(float NewMaxMovementBudget)
{
	// Authority only: the property is replicated, so a client-side write would desync and never be
	// corrected (replication only pushes on change).
	if (GetOwnerRole() != ROLE_Authority)
	{
		return;
	}
	MaxMovementBudget = FMath::Max(0.0f, NewMaxMovementBudget);
	// The server tick syncs this onto the Mass budget fragment; the current turn's remaining budget is
	// intentionally not refilled here (a mid-turn buff shouldn't hand out a free extra move).
}

void UTBSUnitComponent::CreateWorldStatusWidget()
{
	AActor* Owner = GetOwner();
	if (!Owner || !Owner->GetRootComponent() || !WorldStatusWidgetClass)
	{
		return;
	}

	WorldStatusWidgetComp = NewObject<UWidgetComponent>(Owner, UWidgetComponent::StaticClass(), TEXT("TBSWorldStatusWidget"));
	if (!WorldStatusWidgetComp)
	{
		return;
	}

	WorldStatusWidgetComp->SetupAttachment(Owner->GetRootComponent());
	WorldStatusWidgetComp->RegisterComponent();
	// Screen space: the bar always faces the camera and keeps a constant, readable pixel size as the
	// RTS camera orbits/zooms. World space rendered the bar edge-on ("doesn't point to the viewport").
	WorldStatusWidgetComp->SetWidgetSpace(EWidgetSpace::Screen);
	WorldStatusWidgetComp->SetDrawAtDesiredSize(false);
	WorldStatusWidgetComp->SetDrawSize(WorldStatusWidgetDrawSize);
	WorldStatusWidgetComp->SetPivot(FVector2D(0.5f, 1.0f));
	WorldStatusWidgetComp->SetRelativeLocation(FVector(0.0f, 0.0f, WorldStatusWidgetHeight));
	WorldStatusWidgetComp->SetWidgetClass(WorldStatusWidgetClass);
	WorldStatusWidgetComp->InitWidget();

	if (UTBSUnitStatusWidget* StatusWidget = Cast<UTBSUnitStatusWidget>(WorldStatusWidgetComp->GetUserWidgetObject()))
	{
		StatusWidget->SetTrackedUnit(Cast<AUnitBase>(Owner));
	}
}

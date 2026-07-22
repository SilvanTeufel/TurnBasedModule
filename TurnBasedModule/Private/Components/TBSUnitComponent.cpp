// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Components/TBSUnitComponent.h"
#include "UI/TBSUnitStatusWidget.h"
#include "Mass/MassActorBindingComponent.h"
#include "MassEntitySubsystem.h"
#include "MassEntityManager.h"
#include "MassEntityUtils.h"
#include "Mass/TBSMovementBudgetFragment.h"
#include "Characters/Unit/UnitBase.h"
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
}

void UTBSUnitComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UTBSUnitComponent, MaxMovementBudget);
	DOREPLIFETIME(UTBSUnitComponent, CurrentMovementBudget);
	DOREPLIFETIME(UTBSUnitComponent, bCommandedAttack);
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
}

float UTBSUnitComponent::GetMovementBudgetPercent() const
{
	if (MaxMovementBudget <= 0.0f)
	{
		return 0.0f;
	}
	return FMath::Clamp(CurrentMovementBudget / MaxMovementBudget, 0.0f, 1.0f);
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

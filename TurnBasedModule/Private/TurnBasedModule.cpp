// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "TurnBasedModule.h"
#include "Mass/MassActorBindingComponent.h"
#include "Mass/TBSMovementBudgetFragment.h"
#include "Mass/TBSManaRegenFragment.h"
#include "Mass/TBSTurnFreezeFragment.h"
#include "Characters/Unit/UnitBase.h"

DEFINE_LOG_CATEGORY(LogTurnBasedModule);

#define LOCTEXT_NAMESPACE "FTurnBasedModuleModule"

void FTurnBasedModuleModule::StartupModule()
{
	// Hook into Mass archetype building to add our TBS fragments to units
	UMassActorBindingComponent::OnMassArchetypeBuilding.AddRaw(this, &FTurnBasedModuleModule::OnMassArchetypeBuilding);
}

void FTurnBasedModuleModule::ShutdownModule()
{
	// Cleanup the delegate
	UMassActorBindingComponent::OnMassArchetypeBuilding.RemoveAll(this);
}

void FTurnBasedModuleModule::OnMassArchetypeBuilding(AActor* Owner, TArray<const UScriptStruct*>& FragmentsAndTags)
{
	if (Cast<AUnitBase>(Owner))
	{
		FragmentsAndTags.Add(FTBSMovementBudgetFragment::StaticStruct());
		FragmentsAndTags.Add(FTBSManaRegenFragment::StaticStruct());
		FragmentsAndTags.Add(FTBSTurnFreezeFragment::StaticStruct());
	}
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FTurnBasedModuleModule, TurnBasedModule)
// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

class AActor;
class UScriptStruct;

// Dedicated log category so the plugin's output is attributable/filterable instead of using the
// engine-generic LogTemp catch-all.
TURNBASEDMODULE_API DECLARE_LOG_CATEGORY_EXTERN(LogTurnBasedModule, Log, All);

class FTurnBasedModuleModule : public IModuleInterface
{
public:

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	void OnMassArchetypeBuilding(AActor* Owner, TArray<const UScriptStruct*>& FragmentsAndTags);
};

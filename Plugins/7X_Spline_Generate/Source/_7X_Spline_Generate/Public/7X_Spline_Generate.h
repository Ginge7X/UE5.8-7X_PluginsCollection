#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

class F7X_Spline_GenerateModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};


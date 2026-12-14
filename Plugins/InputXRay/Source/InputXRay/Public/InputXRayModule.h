// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

DECLARE_LOG_CATEGORY_EXTERN(LogInputXRay, Log, All);

/**
 * Runtime half of Input X-Ray. It watches input inside each play-in-editor client
 * and records, step by step, where every key press went. The editor module only shows it.
 * This module is never built for Shipping.
 */
class INPUTXRAY_API FInputXRayModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	static bool IsAvailable();
	static FInputXRayModule& Get();
};

// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

#include "InputXRayModule.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogInputXRay);

void FInputXRayModule::StartupModule()
{
}

void FInputXRayModule::ShutdownModule()
{
}

bool FInputXRayModule::IsAvailable()
{
	return FModuleManager::Get().IsModuleLoaded(TEXT("InputXRay"));
}

FInputXRayModule& FInputXRayModule::Get()
{
	return FModuleManager::LoadModuleChecked<FInputXRayModule>(TEXT("InputXRay"));
}

IMPLEMENT_MODULE(FInputXRayModule, InputXRay)

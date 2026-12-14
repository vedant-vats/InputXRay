// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

#include "Modules/ModuleManager.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "Styling/AppStyle.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"
#include "SInputXRayPanel.h"

#define LOCTEXT_NAMESPACE "InputXRayEditor"

namespace InputXRayEditor
{
	static const FName TabName(TEXT("InputXRay"));
}

class FInputXRayEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		// Tools > Debug > Input X-Ray
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
				InputXRayEditor::TabName,
				FOnSpawnTab::CreateRaw(this, &FInputXRayEditorModule::SpawnTab))
			.SetDisplayName(LOCTEXT("TabTitle", "Input X-Ray"))
			.SetTooltipText(LOCTEXT("TabTooltip", "Shows in plain words why a key press did not fire an Enhanced Input action."))
			.SetGroup(WorkspaceMenu::GetMenuStructure().GetDeveloperToolsDebugCategory())
			.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "Debug"));
	}

	virtual void ShutdownModule() override
	{
		if (FSlateApplication::IsInitialized())
		{
			FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(InputXRayEditor::TabName);
		}
	}

private:
	TSharedRef<SDockTab> SpawnTab(const FSpawnTabArgs& Args)
	{
		return SNew(SDockTab)
			.TabRole(ETabRole::NomadTab)
			[
				SNew(SInputXRayPanel)
			];
	}
};

IMPLEMENT_MODULE(FInputXRayEditorModule, InputXRayEditor)

#undef LOCTEXT_NAMESPACE

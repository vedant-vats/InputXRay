// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

using UnrealBuildTool;

public class InputXRayEditor : ModuleRules
{
	public InputXRayEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"ApplicationCore",
			"Slate",
			"SlateCore",
			"UnrealEd",
			"WorkspaceMenuStructure",
			"InputXRay",
		});
	}
}

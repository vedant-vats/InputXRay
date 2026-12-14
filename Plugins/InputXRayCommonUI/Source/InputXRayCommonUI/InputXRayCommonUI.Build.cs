// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

using UnrealBuildTool;

public class InputXRayCommonUI : ModuleRules
{
	public InputXRayCommonUI(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"SlateCore",
			"UMG",
			"GameplayTags",
			"EnhancedInput",
			"CommonInput",
			"CommonUI",
			"InputXRay",
		});
	}
}

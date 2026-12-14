// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

using UnrealBuildTool;

public class InputXRay : ModuleRules
{
	public InputXRay(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Slate",
			"SlateCore",
			"ApplicationCore",
			"UMG",
			"GameplayTags",
			"DeveloperSettings",
		});
	}
}

using UnrealBuildTool;

public class _7X_SplineSurfaceScatter : ModuleRules
{
	public _7X_SplineSurfaceScatter(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine"
			}
		);

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"AssetRegistry",
					"MeshMergeUtilities",
					"UnrealEd"
				}
			);
		}
	}
}

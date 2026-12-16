using UnrealBuildTool;

public class _7X_Spline_Generate : ModuleRules
{
	public _7X_Spline_Generate(ReadOnlyTargetRules Target) : base(Target)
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



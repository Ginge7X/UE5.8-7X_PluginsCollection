using UnrealBuildTool;

public class _7X_MESH_Generate : ModuleRules
{
	public _7X_MESH_Generate(ReadOnlyTargetRules Target) : base(Target)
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
					"MeshDescription",
					"StaticMeshDescription",
					"UnrealEd"
				}
			);
		}
	}
}

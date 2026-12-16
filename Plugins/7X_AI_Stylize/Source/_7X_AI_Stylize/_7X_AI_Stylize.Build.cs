using UnrealBuildTool;

public class _7X_AI_Stylize : ModuleRules
{
	public _7X_AI_Stylize(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"InputCore"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Slate",
				"UMG",
				"SlateCore",
				"ApplicationCore",
				"Projects",
				"DeveloperSettings",
				"HTTP",
				"Json",
				"JsonUtilities",
				"ImageWrapper",
				"ImageCore",
				"RenderCore",
				"RHI",
				"UnrealEd",
				"EditorFramework",
				"EditorWidgets",
				"ToolMenus",
				"WorkspaceMenuStructure",
				"AssetTools",
				"AssetRegistry",
				"ContentBrowser",
				"MaterialEditor",
				"PropertyEditor",
				"DesktopPlatform"
			}
		);
	}
}

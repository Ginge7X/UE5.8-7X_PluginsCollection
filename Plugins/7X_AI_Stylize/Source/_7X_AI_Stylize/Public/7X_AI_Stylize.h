#pragma once

#include "CoreMinimal.h"
#include "ContentBrowserDelegates.h"
#include "Modules/ModuleInterface.h"
#include "Templates/SharedPointer.h"

class SDockTab;
class FSpawnTabArgs;
class FExtender;
class UTexture2D;
class S7X_AIStylizePanel;
struct FAssetData;

/**
 * 7X AI 贴图风格化插件模块（编辑器模块）。
 * 注册停靠页签与内容浏览器右键菜单。
 */
class F7X_AI_StylizeModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	static F7X_AI_StylizeModule& Get();
	static FName GetTabName();

	/** 打开面板，可顺带指定源贴图。 */
	static void OpenPanel(UTexture2D* TextureToStylize);

private:
	TSharedRef<SDockTab> SpawnPanelTab(const FSpawnTabArgs& Args);
	void RegisterContentBrowserMenu();
	void UnregisterContentBrowserMenu();
	TSharedRef<FExtender> OnExtendAssetContextMenu(const TArray<FAssetData>& SelectedAssets);
	void OpenPanelFromAssets(TArray<FAssetData> Assets);

	FContentBrowserMenuExtender_SelectedAssets ContentBrowserMenuExtender;
	bool bTabRegistered = false;
};

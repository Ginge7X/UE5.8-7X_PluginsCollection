#include "7X_AI_Stylize.h"

#include "7X_AI_StylizeLog.h"
#include "7X_AI_StylizeSettings.h"
#include "S7X_AIStylizePanel.h"

#include "AssetRegistry/AssetData.h"
#include "ContentBrowserModule.h"
#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Modules/ModuleManager.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateIconFinder.h"
#include "Widgets/Docking/SDockTab.h"

#define LOCTEXT_NAMESPACE "7X_AI_StylizeModule"

IMPLEMENT_MODULE(F7X_AI_StylizeModule, _7X_AI_Stylize)

F7X_AI_StylizeModule& F7X_AI_StylizeModule::Get()
{
	return FModuleManager::GetModuleChecked<F7X_AI_StylizeModule>(TEXT("7X_AI_Stylize"));
}

FName F7X_AI_StylizeModule::GetTabName()
{
	return FName(TEXT("7X_AIStylizePanel"));
}

void F7X_AI_StylizeModule::StartupModule()
{
	UE_LOG(Log7X_AIStylize, Log, TEXT("7X AI 贴图风格化插件启动。"));

	FGlobalTabmanager::Get()
		->RegisterNomadTabSpawner(GetTabName(),
			FOnSpawnTab::CreateRaw(this, &F7X_AI_StylizeModule::SpawnPanelTab))
		.SetDisplayName(LOCTEXT("TabTitle", "7X AI 贴图风格化"))
		.SetTooltipText(LOCTEXT("TabTooltip", "选择贴图，生成 3渲2 手绘风格化贴图与完整 PBR 材质"))
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Photo"))
		.SetMenuType(ETabSpawnerMenuType::Enabled);

	bTabRegistered = true;
	RegisterContentBrowserMenu();
}

void F7X_AI_StylizeModule::ShutdownModule()
{
	UnregisterContentBrowserMenu();

	if (bTabRegistered)
	{
		if (FSlateApplication::IsInitialized())
		{
			FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(GetTabName());
		}
		bTabRegistered = false;
	}
}

TSharedRef<SDockTab> F7X_AI_StylizeModule::SpawnPanelTab(const FSpawnTabArgs& Args)
{
	return SNew(SDockTab)
		.TabRole(ETabRole::NomadTab)
		.Label(LOCTEXT("TabLabel", "7X AI 贴图风格化"))
		[
			SNew(S7X_AIStylizePanel)
		];
}

void F7X_AI_StylizeModule::OpenPanel(UTexture2D* TextureToStylize)
{
	TSharedPtr<SDockTab> Tab = FGlobalTabmanager::Get()->TryInvokeTab(GetTabName());
	if (!Tab.IsValid())
	{
		return;
	}

	TSharedPtr<SWidget> Content = Tab->GetContent();
	TSharedPtr<S7X_AIStylizePanel> Panel = StaticCastSharedPtr<S7X_AIStylizePanel>(Content);
	if (Panel.IsValid() && TextureToStylize)
	{
		Panel->SetSourceTexture(TextureToStylize);
	}
}

void F7X_AI_StylizeModule::RegisterContentBrowserMenu()
{
	FContentBrowserModule& ContentBrowserModule =
		FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser"));

	ContentBrowserMenuExtender = FContentBrowserMenuExtender_SelectedAssets::CreateRaw(
		this, &F7X_AI_StylizeModule::OnExtendAssetContextMenu);

	ContentBrowserModule.GetAllAssetViewContextMenuExtenders().Add(ContentBrowserMenuExtender);
}

void F7X_AI_StylizeModule::UnregisterContentBrowserMenu()
{
	if (ContentBrowserMenuExtender.IsBound() && FModuleManager::Get().IsModuleLoaded(TEXT("ContentBrowser")))
	{
		FContentBrowserModule& ContentBrowserModule =
			FModuleManager::GetModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser"));

		const FDelegateHandle Handle = ContentBrowserMenuExtender.GetHandle();
		ContentBrowserModule.GetAllAssetViewContextMenuExtenders().RemoveAll(
			[Handle](const FContentBrowserMenuExtender_SelectedAssets& Delegate)
			{
				return Delegate.GetHandle() == Handle;
			});
	}
	ContentBrowserMenuExtender.Unbind();
}

TSharedRef<FExtender> F7X_AI_StylizeModule::OnExtendAssetContextMenu(const TArray<FAssetData>& SelectedAssets)
{
	TSharedRef<FExtender> Extender = MakeShared<FExtender>();

	bool bHasTexture = false;
	for (const FAssetData& Asset : SelectedAssets)
	{
		if (Asset.AssetClassPath == UTexture2D::StaticClass()->GetClassPathName())
		{
			bHasTexture = true;
			break;
		}
	}

	if (!bHasTexture)
	{
		return Extender;
	}

	TArray<FAssetData> AssetsCopy = SelectedAssets;

	Extender->AddMenuExtension(
		TEXT("GetAssetActions"),
		EExtensionHook::After,
		nullptr,
		FMenuExtensionDelegate::CreateLambda([this, AssetsCopy](FMenuBuilder& MenuBuilder)
		{
			MenuBuilder.AddSubMenu(
				LOCTEXT("AIStylizeSubMenu", "7X AI 风格化"),
				LOCTEXT("AIStylizeSubMenuTip", "调用图像生成模型做 3渲2 手绘风格化并生成 PBR 材质"),
				FNewMenuDelegate::CreateLambda([this, AssetsCopy](FMenuBuilder& SubMenuBuilder)
				{
					SubMenuBuilder.AddMenuEntry(
						LOCTEXT("AIStylizeEntry", "风格化并生成 PBR 材质…"),
						LOCTEXT("AIStylizeEntryTip", "打开 7X AI 贴图风格化面板并载入所选贴图"),
						FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Photo"),
						FUIAction(FExecuteAction::CreateLambda([this, AssetsCopy]()
						{
							OpenPanelFromAssets(AssetsCopy);
						})));
				}));
		}));

	return Extender;
}

void F7X_AI_StylizeModule::OpenPanelFromAssets(TArray<FAssetData> Assets)
{
	// 多选时把选中的贴图全部带进面板列表。
	TArray<UTexture2D*> Textures;
	for (const FAssetData& Asset : Assets)
	{
		if (Asset.AssetClassPath == UTexture2D::StaticClass()->GetClassPathName())
		{
			if (UTexture2D* Texture = Cast<UTexture2D>(Asset.GetAsset()))
			{
				Textures.Add(Texture);
			}
		}
	}

	if (Textures.Num() == 0)
	{
		return;
	}

	TSharedPtr<SDockTab> Tab = FGlobalTabmanager::Get()->TryInvokeTab(GetTabName());
	if (!Tab.IsValid())
	{
		return;
	}

	TSharedPtr<SWidget> Content = Tab->GetContent();
	TSharedPtr<S7X_AIStylizePanel> Panel = StaticCastSharedPtr<S7X_AIStylizePanel>(Content);
	if (Panel.IsValid())
	{
		Panel->SetSourceTextures(Textures);
	}
}

#undef LOCTEXT_NAMESPACE

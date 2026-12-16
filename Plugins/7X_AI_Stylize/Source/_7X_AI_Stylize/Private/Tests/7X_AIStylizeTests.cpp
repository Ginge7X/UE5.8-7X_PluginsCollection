#include "Misc/AutomationTest.h"

#include "7X_AI_StylizeAssets.h"
#include "7X_AI_StylizeImage.h"
#include "7X_AI_StylizePBR.h"
#include "7X_AI_StylizeTypes.h"
#include "S7X_AIStylizePanel.h"

#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Slate/WidgetRenderer.h"
#include "HAL/FileManager.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "FileHelpers.h"
#include "Framework/Application/SlateApplication.h"
#include "RenderingThread.h"
#include "Rendering/SlateRenderer.h"
#include "Slate/DeferredCleanupSlateBrush.h"
#include "Misc/CommandLine.h"
#include "UObject/GarbageCollection.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "MaterialShared.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionDesaturation.h"
#include "Materials/MaterialExpressionRotator.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionStaticSwitchParameter.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialInstanceConstant.h"
#include "ObjectTools.h"

#include "Framework/Docking/TabManager.h"
#include "Interfaces/IPluginManager.h"
#include "Widgets/Docking/SDockTab.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	F7X_RawImage MakeTestImage(int32 Width, int32 Height)
	{
		F7X_RawImage Image;
		Image.Allocate(Width, Height);
		for (int32 Y = 0; Y < Height; ++Y)
		{
			for (int32 X = 0; X < Width; ++X)
			{
				const float U = static_cast<float>(X) / FMath::Max(1, Width - 1);
				const float V = static_cast<float>(Y) / FMath::Max(1, Height - 1);
				const uint8 R = static_cast<uint8>(FMath::Clamp(U * 255.0f, 0.0f, 255.0f));
				const uint8 G = static_cast<uint8>(FMath::Clamp(V * 255.0f, 0.0f, 255.0f));
				const uint8 B = static_cast<uint8>(FMath::Clamp((1.0f - U * V) * 255.0f, 0.0f, 255.0f));
				Image.Pixels[Y * Width + X] = FColor(R, G, B, 255);
			}
		}
		return Image;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_ImagePNGRoundTripTest, "7X.AI.ImagePNGRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_ImagePNGRoundTripTest::RunTest(const FString& Parameters)
{
	const F7X_RawImage Source = MakeTestImage(16, 16);

	TArray<uint8> PNG;
	FString Error;
	TestTrue(TEXT("PNG 编码成功"), _7X_AI_Image::EncodePNG(Source, PNG, Error));
	TestTrue(TEXT("PNG 数据非空"), PNG.Num() > 0);

	F7X_RawImage Decoded;
	TestTrue(TEXT("PNG 解码成功"), _7X_AI_Image::DecodePNG(PNG, Decoded, Error));
	TestEqual(TEXT("宽度一致"), Decoded.Width, 16);
	TestEqual(TEXT("高度一致"), Decoded.Height, 16);

	bool bPixelsMatch = true;
	for (int32 Index = 0; Index < Source.Pixels.Num(); ++Index)
	{
		const FColor& A = Source.Pixels[Index];
		const FColor& B = Decoded.Pixels[Index];
		if (FMath::Abs<int32>(A.R - B.R) > 2 || FMath::Abs<int32>(A.G - B.G) > 2 || FMath::Abs<int32>(A.B - B.B) > 2)
		{
			bPixelsMatch = false;
			break;
		}
	}
	TestTrue(TEXT("像素往返一致"), bPixelsMatch);

	const F7X_RawImage Resized = _7X_AI_Image::Resize(Source, 8, 24);
	TestEqual(TEXT("缩放宽度"), Resized.Width, 8);
	TestEqual(TEXT("缩放高度"), Resized.Height, 24);
	TestTrue(TEXT("缩放结果有效"), Resized.IsValid());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_SplitQuadrantsTest, "7X.AI.SplitQuadrants",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_SplitQuadrantsTest::RunTest(const FString& Parameters)
{
	F7X_RawImage Atlas;
	Atlas.Allocate(8, 8);
	for (int32 Y = 0; Y < 8; ++Y)
	{
		for (int32 X = 0; X < 8; ++X)
		{
			const bool bRight = X >= 4;
			const bool bBottom = Y >= 4;
			uint8 Value = 0;
			if (!bRight && !bBottom) { Value = 10; }
			else if (bRight && !bBottom) { Value = 60; }
			else if (!bRight && bBottom) { Value = 120; }
			else { Value = 240; }
			Atlas.Pixels[Y * 8 + X] = FColor(Value, Value, Value, 255);
		}
	}

	F7X_RawImage TL, TR, BL, BR;
	TestTrue(TEXT("切分成功"), _7X_AI_Image::SplitQuadrants(Atlas, TL, TR, BL, BR));
	TestEqual(TEXT("左上尺寸"), TL.Width, 4);
	TestEqual(TEXT("左上像素"), static_cast<int32>(TL.Pixels[0].R), 10);
	TestEqual(TEXT("右上像素"), static_cast<int32>(TR.Pixels[0].R), 60);
	TestEqual(TEXT("左下像素"), static_cast<int32>(BL.Pixels[0].R), 120);
	TestEqual(TEXT("右下像素"), static_cast<int32>(BR.Pixels[0].R), 240);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_PBRDeriveTest, "7X.AI.PBRDerive",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_PBRDeriveTest::RunTest(const FString& Parameters)
{
	const F7X_RawImage BaseColor = MakeTestImage(32, 32);

	F7X_AIStylizeRequest Request;
	Request.NormalStrength = 1.6f;
	Request.RoughnessBase = 0.6f;
	Request.RoughnessContrast = 0.4f;
	Request.Metallic = 0.0f;
	Request.AOStrength = 1.0f;

	F7X_RawImage Normal, Roughness, Metallic, AO;
	_7X_AI_PBR::DeriveFromBaseColor(BaseColor, Request, Normal, Roughness, Metallic, AO);

	TestTrue(TEXT("法线图有效"), Normal.IsValid());
	TestTrue(TEXT("粗糙度图有效"), Roughness.IsValid());
	TestTrue(TEXT("金属度图有效"), Metallic.IsValid());
	TestTrue(TEXT("AO 图有效"), AO.IsValid());

	TestEqual(TEXT("法线尺寸"), Normal.Width, 32);
	TestEqual(TEXT("粗糙度尺寸"), Roughness.Height, 32);

	// 法线 Z 分量应占主导（编码后 B 通道 > 128）。
	int32 NormalZCandidates = 0;
	for (const FColor& Pixel : Normal.Pixels)
	{
		if (Pixel.B > 128) { ++NormalZCandidates; }
	}
	TestTrue(TEXT("法线 Z 分量主导"), NormalZCandidates > Normal.Pixels.Num() / 2);

	// 金属度为 0 时全部接近黑。
	bool bMetallicZero = true;
	for (const FColor& Pixel : Metallic.Pixels)
	{
		if (Pixel.R > 2) { bMetallicZero = false; break; }
	}
	TestTrue(TEXT("金属度全局为 0"), bMetallicZero);

	// AO 应该落在合理范围（0.2~1.0）。
	bool bAOInRange = true;
	for (const FColor& Pixel : AO.Pixels)
	{
		if (Pixel.R < 40) { bAOInRange = false; break; }
	}
	TestTrue(TEXT("AO 数值范围合理"), bAOInRange);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_AssetPipelineTest, "7X.AI.AssetPipeline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_AssetPipelineTest::RunTest(const FString& Parameters)
{
	const FString TestFolder = TEXT("/Game/AI_Stylize/_AutomationTest");
	const F7X_RawImage BaseColor = MakeTestImage(64, 64);

	F7X_AIStylizeRequest Request;
	F7X_RawImage Normal, Roughness, Metallic, AO;
	_7X_AI_PBR::DeriveFromBaseColor(BaseColor, Request, Normal, Roughness, Metallic, AO);
	TestTrue(TEXT("PBR 推导结果有效"), Normal.IsValid() && Roughness.IsValid() && Metallic.IsValid() && AO.IsValid());

	FString Error;
	UTexture2D* BaseColorTexture = _7X_AI_Assets::CreateTextureAsset(TestFolder, TEXT("T_AutoTest_BaseColor"),
		BaseColor, E7X_AITextureUsage::BaseColor, true, Error);
	TestNotNull(TEXT("基础色贴图创建"), BaseColorTexture);

	UTexture2D* NormalTexture = _7X_AI_Assets::CreateTextureAsset(TestFolder, TEXT("T_AutoTest_Normal"),
		Normal, E7X_AITextureUsage::Normal, true, Error);
	TestNotNull(TEXT("法线贴图创建"), NormalTexture);

	UTexture2D* RoughnessTexture = _7X_AI_Assets::CreateTextureAsset(TestFolder, TEXT("T_AutoTest_Roughness"),
		Roughness, E7X_AITextureUsage::Mask, true, Error);
	TestNotNull(TEXT("粗糙度贴图创建"), RoughnessTexture);

	UTexture2D* MetallicTexture = _7X_AI_Assets::CreateTextureAsset(TestFolder, TEXT("T_AutoTest_Metallic"),
		Metallic, E7X_AITextureUsage::Mask, true, Error);
	TestNotNull(TEXT("金属度贴图创建"), MetallicTexture);

	UTexture2D* AOTexture = _7X_AI_Assets::CreateTextureAsset(TestFolder, TEXT("T_AutoTest_AO"),
		AO, E7X_AITextureUsage::Mask, true, Error);
	TestNotNull(TEXT("AO 贴图创建"), AOTexture);

	if (BaseColorTexture)
	{
		TestEqual(TEXT("基础色为 sRGB"), static_cast<int32>(BaseColorTexture->SRGB), 1);
		TestEqual(TEXT("基础色尺寸"), static_cast<int32>(BaseColorTexture->Source.GetSizeX()), 64);
	}
	if (NormalTexture)
	{
		TestEqual(TEXT("法线压缩设置为 Normalmap"), static_cast<int32>(NormalTexture->CompressionSettings), static_cast<int32>(TC_Normalmap));
	}

	UMaterial* Material = _7X_AI_Assets::CreateMaterialAsset(TestFolder, TEXT("M_AutoTest_AIS"),
		BaseColorTexture, NormalTexture, RoughnessTexture, MetallicTexture, AOTexture, true, Error);
	TestNotNull(TEXT("材质创建"), Material);

	if (Material)
	{
		const EMaterialProperty Properties[] =
		{
			MP_BaseColor, MP_Normal, MP_Roughness, MP_Metallic, MP_AmbientOcclusion
		};

		int32 ConnectedCount = 0;
		for (const EMaterialProperty Property : Properties)
		{
			FExpressionInput* Input = Material->GetExpressionInputForProperty(Property);
			if (Input && Input->Expression)
			{
				++ConnectedCount;
			}
		}
		TestEqual(TEXT("五个 PBR 引脚已连接"), ConnectedCount, 5);
	}

	// 清理测试资产，避免污染工程内容。
	TArray<UObject*> TestObjects;
	for (UObject* Object : { static_cast<UObject*>(BaseColorTexture), static_cast<UObject*>(NormalTexture),
		static_cast<UObject*>(RoughnessTexture), static_cast<UObject*>(MetallicTexture),
		static_cast<UObject*>(AOTexture), static_cast<UObject*>(Material) })
	{
		if (Object)
		{
			TestObjects.Add(Object);
		}
	}

	if (TestObjects.Num() > 0)
	{
		ObjectTools::DeleteObjects(TestObjects, false);
	}

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_StylePresetsTest, "7X.AI.StylePresets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_StylePresetsTest::RunTest(const FString& Parameters)
{
	const E7X_AIStylePreset Presets[] =
	{
		E7X_AIStylePreset::ToonJoJo,
		E7X_AIStylePreset::Impasto,
		E7X_AIStylePreset::Shinkai,
		E7X_AIStylePreset::AmericanComic,
		E7X_AIStylePreset::Embroidery,
		E7X_AIStylePreset::Relief,
		E7X_AIStylePreset::Lacquer,
		E7X_AIStylePreset::GildedEmboss,
		E7X_AIStylePreset::LayeredPaper
	};
	const FString Extra = TEXT("减少暗部排线，保留原图的小花纹。");
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("7X_AI_Stylize"));
	TestTrue(TEXT("插件可以被资源系统定位"), Plugin.IsValid());

	TSet<FString> UniqueBasePrompts;
	for (const E7X_AIStylePreset Preset : Presets)
	{
		const FString DisplayName = _7X_AIStylizePrompt::GetPresetDisplayName(Preset);
		TestTrue(FString::Printf(TEXT("预设名称非空：%s"), *DisplayName), !DisplayName.IsEmpty());
		TestTrue(FString::Printf(TEXT("预设说明非空：%s"), *DisplayName),
			!_7X_AIStylizePrompt::GetPresetDescription(Preset).IsEmpty());

		if (Plugin.IsValid())
		{
			const FString ThumbnailPath = FPaths::Combine(Plugin->GetBaseDir(), TEXT("Resources/StylePresets"),
				_7X_AIStylizePrompt::GetPresetThumbnailFileName(Preset));
			TestTrue(FString::Printf(TEXT("缩略图存在：%s"), *DisplayName), FPaths::FileExists(ThumbnailPath));
		}

		const FString BasePrompt = _7X_AIStylizePrompt::BuildStylePrompt(Preset, FString());
		UniqueBasePrompts.Add(BasePrompt);
		TestTrue(FString::Printf(TEXT("内置提示词包含保真约束：%s"), *DisplayName), BasePrompt.Contains(TEXT("严格保留原图的构图")));
		TestTrue(FString::Printf(TEXT("内置提示词包含平铺约束：%s"), *DisplayName), BasePrompt.Contains(TEXT("左右边缘与上下边缘")));
		TestFalse(FString::Printf(TEXT("空白追加内容不产生追加段落：%s"), *DisplayName), BasePrompt.Contains(TEXT("【用户追加要求】")));

		const FString CombinedPrompt = _7X_AIStylizePrompt::BuildStylePrompt(Preset, Extra);
		TestTrue(FString::Printf(TEXT("追加提示词被合并：%s"), *DisplayName), CombinedPrompt.Contains(Extra));
		TestTrue(FString::Printf(TEXT("追加提示词保留预设正文：%s"), *DisplayName), CombinedPrompt.StartsWith(BasePrompt.Left(120)));
		TestTrue(FString::Printf(TEXT("追加提示词位于英文关键词之前：%s"), *DisplayName),
			CombinedPrompt.Find(Extra) < CombinedPrompt.Find(TEXT("Style keywords:")));
	}
	TestEqual(TEXT("九种预设正文互不相同"), UniqueBasePrompts.Num(), int32(E7X_AIStylePreset::Count));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_OpenPanelTest, "7X.AI.OpenPanel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_OpenPanelTest::RunTest(const FString& Parameters)
{
	TSharedPtr<SDockTab> Tab = FGlobalTabmanager::Get()->TryInvokeTab(FName(TEXT("7X_AIStylizePanel")));
	TestTrue(TEXT("面板页签可以打开"), Tab.IsValid());

	if (Tab.IsValid())
	{
		TSharedPtr<SWidget> Content = Tab->GetContent();
		TestTrue(TEXT("面板内容构建成功"), Content.IsValid());
		Tab->RequestCloseTab();
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_PreviewLifetimeTest, "7X.AI.PreviewLifetime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_PreviewLifetimeTest::RunTest(const FString& Parameters)
{
	const TSharedPtr<SDockTab> Tab = FGlobalTabmanager::Get()->TryInvokeTab(FName(TEXT("7X_AIStylizePanel")));
	if (!TestTrue(TEXT("打开风格化面板"), Tab.IsValid())) { return false; }
	const auto Panel = StaticCastSharedRef<S7X_AIStylizePanel>(Tab->GetContent());
	const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("7X_AI_Stylize"));
	if (!Plugin.IsValid()) { return false; }
	const FString File = FPaths::Combine(Plugin->GetBaseDir(), TEXT("Resources/StylePresets"),
		_7X_AIStylizePrompt::GetPresetThumbnailFileName(E7X_AIStylePreset::ToonJoJo));
	Panel->AddExternalFiles({File});
	TArray<TWeakObjectPtr<UObject>> Previews;
	for (const auto& Brush : Panel->StylePreviewBrushes)
	{
		Previews.Add(Brush->GetSlateBrush()->GetResourceObject());
	}
	TestEqual(TEXT("全部风格的缩略图"), Previews.Num(), int32(E7X_AIStylePreset::Count));
	for (const auto& Item : Panel->SourceItems)
	{
		if (Item->FilePath == FPaths::ConvertRelativePathToFull(File))
		{
			Previews.Add(Item->PreviewTexture.Get());
			break;
		}
	}
	TestEqual(TEXT("包含外部图片预览"), Previews.Num(), int32(E7X_AIStylePreset::Count) + 1);
	// 只在明确指定的后台回归运行中加载测试地图。
	if (FApp::IsUnattended() && FParse::Param(FCommandLine::Get(), TEXT("7XTestMapReload")))
	{
		const FString Map = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("LEVEL/L_Test.umap"));
		TestTrue(TEXT("保持面板打开并加载 L_Test"), FEditorFileUtils::LoadMap(Map, false, false));
	}
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		CollectGarbage(RF_NoFlags, true);
		for (const auto& Texture : Previews)
		{
			if (!TestTrue(TEXT("GC 后预览纹理仍然有效"), Texture.IsValid())) { return false; }
		}
		Panel->Invalidate(EInvalidateWidgetReason::Paint);
		const auto Window = FSlateApplication::Get().FindWidgetWindow(Panel);
		if (!TestTrue(TEXT("面板附着在可重绘的窗口"), Window.IsValid())) { return false; }
		FSlateApplication::Get().ForceRedrawWindow(Window.ToSharedRef());
		FlushRenderingCommands();
	}
	Tab->RequestCloseTab();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_PanelLayoutTest, "7X.AI.PanelLayout",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)



bool F7X_AI_PanelLayoutTest::RunTest(const FString& Parameters)
{
 const auto Panel=SNew(S7X_AIStylizePanel);
 Panel->PromptText=TEXT("保留原图花纹");
 for(int32 Index=0;Index<int32(E7X_AIStylePreset::Count);++Index)
 {
  Panel->SetStylePreset(static_cast<E7X_AIStylePreset>(Index));
  TestEqual(TEXT("预设分类"),Panel->bSpecialEffectsTab,Index>=4);
  F7X_AIStylizeRequest Request; Panel->BuildRequestForTest(Request);
  TestEqual(TEXT("预设传参"),int32(Request.StylePreset),Index);
  TestTrue(TEXT("保留追加提示词"),Request.Prompt.Contains(Panel->PromptText));
 }
 const auto Plugin=IPluginManager::Get().FindPlugin(TEXT("7X_AI_Stylize"));
 if(!Plugin.IsValid()) return false;
 Panel->AddExternalFiles({FPaths::Combine(Plugin->GetBaseDir(),TEXT("Resources/StylePresets/010_BlueMountainPaperCut.png"))});
 if(FApp::CanEverRender())
 {
 ADD_LATENT_AUTOMATION_COMMAND(FDelayedFunctionLatentCommand(([this,Panel]()
 {
  FWidgetRenderer* Renderer=new FWidgetRenderer(false);
  const FString Folder=FPaths::Combine(FPaths::ProjectSavedDir(),TEXT("7X_LayoutV23"));
  IFileManager::Get().MakeDirectory(*Folder,true);
  const FVector2D Sizes[]={FVector2D(600,900),FVector2D(580,850),FVector2D(600,900),FVector2D(400,820),FVector2D(320,700),FVector2D(1280,950),FVector2D(600,900),FVector2D(600,900)};
  const float Scales[]={1.0f,1.0f,1.5f,1.0f,1.0f,1.0f,1.5f,1.0f};
  const TCHAR* Names[]={TEXT("016_NarrowStylizedColumns.png"),TEXT("017_NarrowCraftColumns.png"),
   TEXT("018_HighDpiDualColumns.png"),TEXT("019_CompactDualColumns.png"),TEXT("020_SmallDualColumns.png"),
   TEXT("021_WideDualColumns.png"),TEXT("022_HighDpiServiceSettings.png"),TEXT("023_NarrowDecalSettings.png")};
  TFunction<void(TSharedRef<SWidget>)> TickVisible;
  TickVisible=[&TickVisible](TSharedRef<SWidget> Widget)
  {
   if(!Widget->GetVisibility().IsVisible()) return;
   Widget->Tick(Widget->GetCachedGeometry(),FPlatformTime::Seconds(),1.0f/60.0f);
   auto* Children=Widget->GetChildren();
   for(int32 Index=0;Index<Children->Num();++Index) TickVisible(Children->GetChildAt(Index));
  };
  TFunction<TSharedPtr<SWidget>(TSharedRef<SWidget>,FName)> FindTag;
  FindTag=[&FindTag](TSharedRef<SWidget> Widget,FName Tag)->TSharedPtr<SWidget>
  {
   if(Widget->GetTag()==Tag) return Widget;
   auto* Children=Widget->GetChildren();
   for(int32 Index=0;Index<Children->Num();++Index)
   {
    auto Found=FindTag(Children->GetChildAt(Index),Tag);
    if(Found.IsValid()) return Found;
   }
   return nullptr;
  };
  TFunction<void(TSharedRef<SWidget>,bool)> ExpandAreas;
  ExpandAreas=[&ExpandAreas](TSharedRef<SWidget> Widget,bool bExpand)
  {
   if(Widget->GetType()==FName("SExpandableArea"))
    StaticCastSharedRef<SExpandableArea>(Widget)->SetExpanded(bExpand);
   auto* Children=Widget->GetChildren();
   for(int32 Index=0;Index<Children->Num();++Index) ExpandAreas(Children->GetChildAt(Index),bExpand);
  };
  for(int32 Pass=0;Pass<8;++Pass)
  {
   Panel->UpdateResponsiveLayout(Sizes[Pass].X/Scales[Pass]);
   Panel->SetStylePreset(Pass==0||Pass==4?E7X_AIStylePreset::ToonJoJo:E7X_AIStylePreset::Embroidery);
   Panel->SetGenerationMode(Pass==7?E7X_AIGenerationMode::TileSingleAxis:E7X_AIGenerationMode::Original);
   Panel->SetTileAxis(E7X_AITileAxis::Vertical);
   Panel->SetMaterialMode(Pass==7?E7X_AIMaterialMode::Decal:E7X_AIMaterialMode::Surface);
   Panel->SetResolutionPreset(Pass==7?E7X_AIResolutionPreset::Custom:E7X_AIResolutionPreset::R1K);
   if(Pass==7){Panel->RequestedWidth=1536;Panel->RequestedHeight=768;}
   Panel->SettingsScroll->SetScrollOffset(0); Panel->PresetScroll->SetScrollOffset(0);
   UTextureRenderTarget2D* Target=FWidgetRenderer::CreateTargetFor(Sizes[Pass],TF_Bilinear,false);
   Target->AddToRoot();
   auto DrawFrames=[&](int32 Count)
   {
    for(int32 Frame=0;Frame<Count;++Frame)
    {
     Renderer->DrawWidget(Target,Panel,Scales[Pass],Sizes[Pass],1.0f/60.0f);
     // WidgetRenderer updates fonts; normal Slate drawing also uploads SVG icon atlases
     // at each tested DPI scale. Both run offscreen in the unattended editor.
     {
      auto SlateRenderer=FSlateApplication::Get().GetRenderer();
      FSlateRenderer::FScopedAcquireDrawBuffer Upload(*SlateRenderer);
      SlateRenderer->DrawWindows(Upload.GetDrawBuffer());
     }
     FlushRenderingCommands(); TickVisible(Panel);
    }
   };
   DrawFrames(12);
   TestEqual(TEXT("窄窗口仍为两列卡片"),Panel->GetPresetColumnCount(),2);
   const FSlateRect Left=Panel->SettingsScroll->GetCachedGeometry().GetLayoutBoundingRect();
   const FSlateRect Right=Panel->PresetScroll->GetCachedGeometry().GetLayoutBoundingRect();
   TestTrue(TEXT("左右栏同时可见且不重叠"),Left.Left>=0 && Left.Right<=Right.Left+1 && Right.Right<=Sizes[Pass].X+1);
   TestTrue(TEXT("左右栏并排，不上下排列"),FMath::Abs(Left.Top-Right.Top)<2);
   TestTrue(TEXT("左栏保留合理显示宽度"),Left.Right-Left.Left>Sizes[Pass].X*0.35);
   for(const FName Tag:{FName("7X.Generate"),FName("7X.LocalDecal"),FName("7X.Cancel"),FName("7X.Output")})
   {
    const auto Widget=FindTag(Panel,Tag);
    if(TestTrue(TEXT("底部操作存在"),Widget.IsValid()))
    {
     const FSlateRect Rect=Widget->GetCachedGeometry().GetLayoutBoundingRect();
     TestTrue(TEXT("底部操作在窗口内"),Rect.Left>=0 && Rect.Right<=Sizes[Pass].X+1 && Rect.Bottom<=Sizes[Pass].Y+1);
    }
   }
   const int32 FirstPreset=Panel->bSpecialEffectsTab?4:0;
   const int32 LastPreset=Panel->bSpecialEffectsTab?9:4;
   FSlateRect FirstCard;
   for(int32 Preset=FirstPreset;Preset<LastPreset;++Preset)
   {
    const auto Card=FindTag(Panel,FName(*FString::Printf(TEXT("7X.Preset.%d"),Preset)));
    if(!TestTrue(TEXT("预设卡片存在"),Card.IsValid())) continue;
    Panel->PresetScroll->ScrollDescendantIntoView(Card,false,EDescendantScrollDestination::Center);
    DrawFrames(4);
    const FSlateRect Rect=Card->GetCachedGeometry().GetLayoutBoundingRect();
    TestTrue(TEXT("卡片保持在右侧栏内"),Rect.Left>=Right.Left-1 && Rect.Right<=Right.Right+1);
    if(Preset==FirstPreset) FirstCard=Rect;
    if(Preset==FirstPreset+1)
     TestTrue(TEXT("预设前两张确实横向并排"),Rect.Left>FirstCard.Left+10);
   }
   Panel->PresetScroll->SetScrollOffset(0);
   DrawFrames(4);
   const float PresetOffset=Panel->PresetScroll->GetScrollOffset();
   // Verify every left-side control, including lower advanced sections, at each narrow width.
   ExpandAreas(Panel->SettingsBody.ToSharedRef(),true);
   DrawFrames(6);
   const TCHAR* Fields[]={TEXT("生成模式"),TEXT("材质模式"),TEXT("输出规格"),TEXT("视差深度"),
    TEXT("PBR 方式"),TEXT("法线强度"),TEXT("输出目录"),TEXT("API 地址"),TEXT("API Key"),TEXT("模型")};
   for(const TCHAR* Field:Fields)
   {
    const auto Control=FindTag(Panel,FName(*(FString(TEXT("7X.Control."))+Field)));
    if(!TestTrue(TEXT("保留左侧选项"),Control.IsValid())) continue;
    Panel->SettingsScroll->ScrollDescendantIntoView(Control,false,EDescendantScrollDestination::Center);
    DrawFrames(4);
    const FSlateRect Rect=Control->GetCachedGeometry().GetLayoutBoundingRect();
    TestTrue(*FString::Printf(TEXT("左侧选项不超出左栏：%s / %g / DPI %g"),Field,Sizes[Pass].X,Scales[Pass]),
     Rect.Left>=Left.Left-1 && Rect.Right<=Left.Right+1);
    TestTrue(TEXT("滚动左栏不影响右侧预设"),FMath::IsNearlyEqual(PresetOffset,Panel->PresetScroll->GetScrollOffset(),0.1f));
   }
   // Restore the ordinary collapsed advanced groups for the delivered screenshots.
   for(const TCHAR* Section:{TEXT("深度与工艺"),TEXT("PBR 贴图"),TEXT("输出与保存"),TEXT("接口配置")})
   {
    const auto Area=FindTag(Panel,FName(*(FString(TEXT("7X.Section."))+Section)));
    if(Area.IsValid()) ExpandAreas(Area.ToSharedRef(),Pass==6 && FString(Section)==TEXT("接口配置"));
   }
   Panel->SettingsScroll->SetScrollOffset(0);
   DrawFrames(6);
   if(Pass==6)
   {
    const auto Control=FindTag(Panel,FName(TEXT("7X.Control.API Key")));
    Panel->SettingsScroll->ScrollDescendantIntoView(Control,false,EDescendantScrollDestination::Center);
    DrawFrames(6);
   }
   TestEqual(TEXT("调整窗口不丢失源图片"),Panel->SourceItems.Num(),1);
   F7X_AIStylizeRequest Request; Panel->BuildRequestForTest(Request);
   TestTrue(TEXT("调整窗口不丢失追加要求"),Request.Prompt.Contains(Panel->PromptText));
   TestFalse(TEXT("表面深度保持默认关闭"),Panel->bEnableDepth);
   F7X_RawImage Capture; Capture.Width=int32(Sizes[Pass].X); Capture.Height=int32(Sizes[Pass].Y);
   FReadSurfaceDataFlags Flags(RCM_UNorm); Flags.SetLinearToGamma(false);
   TestTrue(TEXT("读回真实 Slate 界面"),Target->GameThread_GetRenderTargetResource()->ReadPixels(Capture.Pixels,Flags));
   for(FColor& Pixel:Capture.Pixels)
    Pixel=FLinearColor(Pixel.R/255.0f,Pixel.G/255.0f,Pixel.B/255.0f,Pixel.A/255.0f).ToFColorSRGB();
   TArray<uint8> PNG; FString Error;
   if(_7X_AI_Image::EncodePNG(Capture,PNG,Error))
    TestTrue(TEXT("保存界面预览"),FFileHelper::SaveArrayToFile(PNG,*FPaths::Combine(Folder,Names[Pass])));
   else AddError(Error);
   Target->RemoveFromRoot();
  }
  BeginCleanup(Renderer); FlushRenderingCommands();
 }),2.0f));
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_ExternalImageTest, "7X.AI.ExternalImage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_ExternalImageTest::RunTest(const FString& Parameters)
{
	const F7X_RawImage Source = MakeTestImage(32, 24);

	TArray<uint8> PNG;
	FString Error;
	if (!TestTrue(TEXT("编码源 PNG"), _7X_AI_Image::EncodePNG(Source, PNG, Error)))
	{
		return false;
	}

	// 写到临时目录，用磁盘图片入口读回来（模拟「从磁盘添加图片」）。
	const FString TempFile = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("7X_AIStylize_TestExternal.png"));
	if (!TestTrue(TEXT("写入临时图片"), FFileHelper::SaveArrayToFile(PNG, *TempFile)))
	{
		return false;
	}

	F7X_RawImage Loaded;
	const bool bLoaded = _7X_AI_Image::LoadImageFileToRaw(TempFile, Loaded, Error);
	TestTrue(TEXT("磁盘图片读取成功"), bLoaded);
	TestEqual(TEXT("读取宽度"), Loaded.Width, 32);
	TestEqual(TEXT("读取高度"), Loaded.Height, 24);

	FString MissingError;
	TestFalse(TEXT("不存在的文件应失败"),
		_7X_AI_Image::LoadImageFileToRaw(TempFile + TEXT(".nope.png"), Loaded, MissingError));

	IFileManager::Get().Delete(*TempFile, false, true, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_PreviewTextureTest, "7X.AI.PreviewTexture",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_PreviewTextureTest::RunTest(const FString& Parameters)
{
	const F7X_RawImage Thumb = MakeTestImage(48, 48);
	UTexture2D* Preview = _7X_AI_Assets::CreateTransientPreviewTexture(Thumb);
	TestTrue(TEXT("缩略图贴图创建成功"), Preview != nullptr);

	if (Preview)
	{
		// -nullrhi 下没有平台数据，GetSizeX() 会是 0，所以断言 Source 尺寸。
		TestTrue(TEXT("缩略图 Source 有效"), Preview->Source.IsValid());
		TestEqual(TEXT("缩略图宽度"), static_cast<int32>(Preview->Source.GetSizeX()), 48);
		TestEqual(TEXT("缩略图高度"), static_cast<int32>(Preview->Source.GetSizeY()), 48);
		TestTrue(TEXT("缩略图不是可保存资产"), Preview->HasAnyFlags(RF_Transient));
		Preview->MarkAsGarbage();
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_PanelSourceListTest, "7X.AI.PanelSourceList",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_PanelSourceListTest::RunTest(const FString& Parameters)
{
	TSharedPtr<SDockTab> Tab = FGlobalTabmanager::Get()->TryInvokeTab(FName(TEXT("7X_AIStylizePanel")));
	if (!TestTrue(TEXT("面板页签可以打开"), Tab.IsValid()))
	{
		return false;
	}

	TSharedPtr<SWidget> Content = Tab->GetContent();
	TSharedPtr<S7X_AIStylizePanel> Panel = StaticCastSharedPtr<S7X_AIStylizePanel>(Content);
	if (!TestTrue(TEXT("面板控件类型正确"), Panel.IsValid()))
	{
		return false;
	}

	F7X_RawImage Image = MakeTestImage(64, 64);
	UTexture2D* Preview = _7X_AI_Assets::CreateTransientPreviewTexture(Image);
	if (!TestNotNull(TEXT("测试贴图创建成功"), Preview))
	{
		return false;
	}

	TArray<UTexture2D*> Textures;
	Textures.Add(Preview);

	// 走一遍列表接口：加入、重复加入（应去重）、清空。不崩即通过。
	Panel->SetSourceTextures(Textures);
	Panel->AddTextureAsset(Preview);
	Panel->SetSourceTextures(TArray<UTexture2D*>());

	// 「当前贴图」槽位：设置/清空都不能崩（箭头赋予走的就是这个入口）。
	Panel->SetPickedTexture(Preview);
	Panel->SetPickedTexture(nullptr);

	Preview->MarkAsGarbage();
	Tab->RequestCloseTab();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_MaterialFrameworkTest, "7X.AI.MaterialFramework",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_MaterialFrameworkTest::RunTest(const FString& Parameters)
{
	const FString TestFolder = TEXT("/Game/AI_Stylize/_AutomationTest");
	const F7X_RawImage BaseColor = MakeTestImage(32, 32);

	F7X_AIStylizeRequest Request;
	F7X_RawImage Normal, Roughness, Metallic, AO;
	_7X_AI_PBR::DeriveFromBaseColor(BaseColor, Request, Normal, Roughness, Metallic, AO);

	FString Error;
	UTexture2D* BaseColorTexture = _7X_AI_Assets::CreateTextureAsset(TestFolder, TEXT("T_AutoMat_BaseColor"),
		BaseColor, E7X_AITextureUsage::BaseColor, true, Error);
	UTexture2D* NormalTexture = _7X_AI_Assets::CreateTextureAsset(TestFolder, TEXT("T_AutoMat_Normal"),
		Normal, E7X_AITextureUsage::Normal, true, Error);
	UTexture2D* RoughnessTexture = _7X_AI_Assets::CreateTextureAsset(TestFolder, TEXT("T_AutoMat_Roughness"),
		Roughness, E7X_AITextureUsage::Mask, true, Error);
	UTexture2D* MetallicTexture = _7X_AI_Assets::CreateTextureAsset(TestFolder, TEXT("T_AutoMat_Metallic"),
		Metallic, E7X_AITextureUsage::Mask, true, Error);
	UTexture2D* AOTexture = _7X_AI_Assets::CreateTextureAsset(TestFolder, TEXT("T_AutoMat_AO"),
		AO, E7X_AITextureUsage::Mask, true, Error);

	UMaterial* Material = _7X_AI_Assets::CreateMaterialAsset(TestFolder, TEXT("M_AutoMat_AIS"),
		BaseColorTexture, NormalTexture, RoughnessTexture, MetallicTexture, AOTexture, true, Error);

	if (!TestNotNull(TEXT("材质创建"), Material))
	{
		return false;
	}

	// 参数框架：分组名带两位序号，MI 面板里的分组顺序和 Fab 材质实例一致；
	// 贴图全部是可替换的贴图参数；参数名里的空格必须能正常注册（MI 面板里靠名字找参数）。
	TArray<FString> ScalarNames;
	TArray<FString> VectorNames;
	TArray<FString> TextureNames;
	TArray<FString> GroupNames;
	TArray<FString> StaticSwitchNames;
	for (UMaterialExpression* Expression : Material->GetExpressions())
	{
		if (const UMaterialExpressionScalarParameter* Scalar = Cast<UMaterialExpressionScalarParameter>(Expression))
		{
			ScalarNames.Add(Scalar->ParameterName.ToString());
			GroupNames.AddUnique(Scalar->Group.ToString());
		}
		else if (const UMaterialExpressionVectorParameter* Vector = Cast<UMaterialExpressionVectorParameter>(Expression))
		{
			VectorNames.Add(Vector->ParameterName.ToString());
			GroupNames.AddUnique(Vector->Group.ToString());
		}
		else if (const UMaterialExpressionTextureSampleParameter2D* TextureParam = Cast<UMaterialExpressionTextureSampleParameter2D>(Expression))
		{
			TextureNames.Add(TextureParam->ParameterName.ToString());
			GroupNames.AddUnique(TextureParam->Group.ToString());
		}
		else if (const UMaterialExpressionStaticSwitchParameter* Switch = Cast<UMaterialExpressionStaticSwitchParameter>(Expression))
		{
			StaticSwitchNames.Add(Switch->ParameterName.ToString());
			GroupNames.AddUnique(Switch->Group.ToString());
		}
	}

	const TCHAR* ExpectedScalars[] =
	{
		TEXT("UV Scale U"), TEXT("UV Scale V"), TEXT("UV Rotation"), TEXT("UV Offset U"), TEXT("UV Offset V"),
		TEXT("Brightness"), TEXT("Saturation"), TEXT("Contrast"),
		TEXT("Normal Intensity"),
		TEXT("Min Roughness"), TEXT("Max Roughness"),
		TEXT("Metallic Strength"),
		TEXT("Occlusion Strength"),
		TEXT("Specular")
	};
	for (const TCHAR* Name : ExpectedScalars)
	{
		TestTrue(FString::Printf(TEXT("标量参数存在：%s"), Name), ScalarNames.Contains(Name));
	}

	TestTrue(TEXT("颜色参数 BaseColor Tint 存在"), VectorNames.Contains(TEXT("BaseColor Tint")));

	const TCHAR* ExpectedTextures[] = { TEXT("BaseColor"), TEXT("Normal"), TEXT("Roughness"), TEXT("Metallic"), TEXT("Occlusion") };
	for (const TCHAR* Name : ExpectedTextures)
	{
		TestTrue(FString::Printf(TEXT("贴图参数存在（MI 可换图）：%s"), Name), TextureNames.Contains(Name));
	}

	TestTrue(TEXT("静态开关 Nonmetal Surface 存在"), StaticSwitchNames.Contains(TEXT("Nonmetal Surface")));

	const TCHAR* ExpectedGroups[] =
	{
		TEXT("01 UV"), TEXT("02 Base Color"), TEXT("03 Normal"),
		TEXT("04 Roughness"), TEXT("05 Metallic"), TEXT("06 Specular"), TEXT("07 Occlusion")
	};
	for (const TCHAR* GroupName : ExpectedGroups)
	{
		TestTrue(FString::Printf(TEXT("参数分组存在：%s"), GroupName), GroupNames.Contains(GroupName));
	}

	// 带空格的参数名要真的进参数表，MI 面板才能按名字调；这里用引擎自己的枚举接口验证。
	TArray<FMaterialParameterInfo> ScalarInfos;
	TArray<FGuid> ScalarIds;
	Material->GetAllScalarParameterInfo(ScalarInfos, ScalarIds);
	TestTrue(TEXT("带空格的参数名已注册：Min Roughness"),
		ScalarInfos.ContainsByPredicate([](const FMaterialParameterInfo& Info)
		{
			return Info.Name == FName(TEXT("Min Roughness"));
		}));

	FExpressionInput* SpecularInput = Material->GetExpressionInputForProperty(MP_Specular);
	TestTrue(TEXT("高光引脚已连接"), SpecularInput && SpecularInput->Expression);

	// 连线校验：光有参数名不够，引脚名字写错会“参数在、但没接线”，这种静默断链只能靠连接状态查出来。
	auto FindFirst = [Material](UClass* NodeClass) -> UMaterialExpression*
	{
		for (UMaterialExpression* Expression : Material->GetExpressions())
		{
			if (Expression && Expression->IsA(NodeClass))
			{
				return Expression;
			}
		}
		return nullptr;
	};

	if (UMaterialExpressionRotator* Rotator = Cast<UMaterialExpressionRotator>(
		FindFirst(UMaterialExpressionRotator::StaticClass())))
	{
		TestTrue(TEXT("Rotator 的 Coordinate / Time 都已接线（UV 旋转生效）"),
			Rotator->Coordinate.IsConnected() && Rotator->Time.IsConnected());
	}
	else
	{
		TestTrue(TEXT("UV 旋转节点存在"), false);
	}

	if (UMaterialExpressionDesaturation* Desaturation = Cast<UMaterialExpressionDesaturation>(
		FindFirst(UMaterialExpressionDesaturation::StaticClass())))
	{
		TestTrue(TEXT("Desaturation 的 Input / Fraction 都已接线（饱和度生效）"),
			Desaturation->Input.IsConnected() && Desaturation->Fraction.IsConnected());
	}
	else
	{
		TestTrue(TEXT("饱和度节点存在"), false);
	}

	if (UMaterialExpressionStaticSwitchParameter* Switch = Cast<UMaterialExpressionStaticSwitchParameter>(
		FindFirst(UMaterialExpressionStaticSwitchParameter::StaticClass())))
	{
		TestTrue(TEXT("Nonmetal Surface 的 True / False 两路都已接线"),
			Switch->A.IsConnected() && Switch->B.IsConnected());
	}
	else
	{
		TestTrue(TEXT("Nonmetal Surface 静态开关节点存在"), false);
	}

	// 基础色链路末端应该是「对比度 + 0.5」的 Add 节点，说明 Brightness→Saturation→Contrast 整条链没断。
	FExpressionInput* BaseColorInput = Material->GetExpressionInputForProperty(MP_BaseColor);
	TestTrue(TEXT("基础色引脚已连接"), BaseColorInput && BaseColorInput->Expression);
	if (BaseColorInput && BaseColorInput->Expression)
	{
		TestNotNull(TEXT("基础色末端是对比度补偿的 Add 节点"),
			Cast<UMaterialExpressionAdd>(BaseColorInput->Expression));
	}

	// 五个贴图参数都应该挂在同一套 UV 上。
	int32 TexturesWithUV = 0;
	for (UMaterialExpression* Expression : Material->GetExpressions())
	{
		if (UMaterialExpressionTextureSampleParameter2D* TextureParam = Cast<UMaterialExpressionTextureSampleParameter2D>(Expression))
		{
			if (TextureParam->Coordinates.IsConnected())
			{
				++TexturesWithUV;
			}
		}
	}
	TestEqual(TEXT("颜色、PBR 和高度贴图参数都接了 UV"), TexturesWithUV, 6);

	// 材质实例（Fab 的 主材质 + MI 用法）
	UMaterialInstanceConstant* Instance = _7X_AI_Assets::CreateMaterialInstanceAsset(
		TestFolder, TEXT("MI_AutoMat_AIS"), Material, true, Error);
	TestNotNull(TEXT("材质实例创建"), Instance);
	if (Instance)
	{
		TestEqual(TEXT("实例的父材质"), Instance->Parent.Get(), static_cast<UMaterialInterface*>(Material));
	}

	TArray<UObject*> TestObjects;
	for (UObject* Object : { static_cast<UObject*>(BaseColorTexture), static_cast<UObject*>(NormalTexture),
		static_cast<UObject*>(RoughnessTexture), static_cast<UObject*>(MetallicTexture),
		static_cast<UObject*>(AOTexture), static_cast<UObject*>(Material), static_cast<UObject*>(Instance) })
	{
		if (Object)
		{
			TestObjects.Add(Object);
		}
	}

	if (TestObjects.Num() > 0)
	{
		ObjectTools::DeleteObjects(TestObjects, false);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_LoadUAssetFileTest, "7X.AI.LoadUAssetFile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_LoadUAssetFileTest::RunTest(const FString& Parameters)
{
	const FString TestFolder = TEXT("/Game/AI_Stylize/_AutomationTest");
	const F7X_RawImage Image = MakeTestImage(16, 16);

	FString Error;
	UTexture2D* Texture = _7X_AI_Assets::CreateTextureAsset(TestFolder, TEXT("T_AutoUAsset"),
		Image, E7X_AITextureUsage::BaseColor, true, Error);

	if (!TestNotNull(TEXT("测试贴图创建"), Texture))
	{
		return false;
	}

	if (!TestTrue(TEXT("测试贴图保存到磁盘"), _7X_AI_Assets::SaveAssetPackage(Texture, Error)))
	{
		return false;
	}

	const FString AssetFile = FPaths::Combine(FPaths::ProjectContentDir(),
		TEXT("AI_Stylize/_AutomationTest/T_AutoUAsset.uasset"));
	if (!TestTrue(TEXT("磁盘上存在 .uasset"), FPaths::FileExists(AssetFile)))
	{
		return false;
	}

	FString LoadError;
	UTexture2D* Loaded = _7X_AI_Assets::LoadTextureFromAssetFile(AssetFile, LoadError);
	TestNotNull(TEXT("从 .uasset 加载出贴图"), Loaded);
	if (Loaded)
	{
		TestEqual(TEXT("加载到的资产名"), Loaded->GetName(), FString(TEXT("T_AutoUAsset")));
		TestTrue(TEXT("加载到的贴图有 Source 数据"), Loaded->Source.IsValid());
	}

	// 非法输入应该给出错误而不是崩
	FString BadError;
	TestNull(TEXT("不存在的 uasset 返回空"), _7X_AI_Assets::LoadTextureFromAssetFile(
		FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("NoSuchFile.uasset")), BadError));
	TestTrue(TEXT("不存在的文件带错误信息"), !BadError.IsEmpty());

	FString WrongTypeError;
	TestNull(TEXT("非 uasset 后缀被拒绝"), _7X_AI_Assets::LoadTextureFromAssetFile(
		FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("NoSuchFile.png")), WrongTypeError));

	TArray<UObject*> TestObjects;
	TestObjects.Add(Texture);
	ObjectTools::DeleteObjects(TestObjects, false);
	IFileManager::Get().Delete(*AssetFile, false, true, true);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_OverwriteSaveTest, "7X.AI.OverwriteSave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_OverwriteSaveTest::RunTest(const FString& Parameters)
{
	const FString TestFolder = TEXT("/Game/AI_Stylize/_AutomationTest");
	const F7X_RawImage First = MakeTestImage(24, 24);
	const F7X_RawImage Second = MakeTestImage(40, 32);

	FString Error;
	UTexture2D* Texture = _7X_AI_Assets::CreateTextureAsset(TestFolder, TEXT("T_AutoOverwrite"),
		First, E7X_AITextureUsage::BaseColor, true, Error);
	if (!TestNotNull(TEXT("首次创建贴图"), Texture))
	{
		return false;
	}
	if (!TestTrue(TEXT("首次保存成功"), _7X_AI_Assets::SaveAssetPackage(Texture, Error)))
	{
		AddError(FString::Printf(TEXT("首次保存失败：%s"), *Error));
		return false;
	}

	const FString AssetFile = FPaths::Combine(FPaths::ProjectContentDir(),
		TEXT("AI_Stylize/_AutomationTest/T_AutoOverwrite.uasset"));
	TestTrue(TEXT("磁盘上出现 .uasset"), FPaths::FileExists(AssetFile));
	const FDateTime FirstTime = IFileManager::Get().GetTimeStamp(*AssetFile);

	// 同名覆盖：这正是之前静默失败的那条路径。
	UTexture2D* Overwritten = _7X_AI_Assets::CreateTextureAsset(TestFolder, TEXT("T_AutoOverwrite"),
		Second, E7X_AITextureUsage::BaseColor, true, Error);
	TestNotNull(TEXT("覆盖创建贴图"), Overwritten);
	if (Overwritten)
	{
		TestTrue(TEXT("覆盖后仍是同一个对象"), Overwritten == Texture);
		TestTrue(TEXT("覆盖保存成功"), _7X_AI_Assets::SaveAssetPackage(Overwritten, Error));
		TestEqual(TEXT("覆盖后尺寸已更新"), static_cast<int32>(Overwritten->Source.GetSizeX()), 40);
		TestEqual(TEXT("覆盖后高度已更新"), static_cast<int32>(Overwritten->Source.GetSizeY()), 32);

		const FDateTime SecondTime = IFileManager::Get().GetTimeStamp(*AssetFile);
		TestTrue(TEXT("文件时间戳被刷新（说明真的写了盘）"), SecondTime >= FirstTime);
	}

	TArray<UObject*> TestObjects;
	TestObjects.Add(Texture);
	ObjectTools::DeleteObjects(TestObjects, false);
	IFileManager::Get().Delete(*AssetFile, false, true, true);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "7X_AI_StylizeAssets.h"
#include "7X_AI_StylizeImage.h"
#include "7X_AI_StylizePBR.h"
#include "7X_AI_StylizeRunner.h"
#include "7X_AI_StylizeSeamless.h"
#include "7X_AI_StylizeTypes.h"
#include "S7X_AIStylizePanel.h"

#include "Engine/Texture2D.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Framework/Docking/TabManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionStaticSwitchParameter.h"
#include "Materials/MaterialInstanceConstant.h"
#include "ObjectTools.h"
#include "Widgets/Docking/SDockTab.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/**
	 * 左右、上下都带硬接缝的测试图：
	 *   R 沿 X 从 30 线性升到 230（最左列与最右列差 200）；
	 *   G 沿 Y 从 30 线性升到 230（最上行与最下行差 200）；
	 *   B 是周期性起伏，让画面不是纯色条。
	 */
	F7X_RawImage MakeSeamedImage(int32 Width, int32 Height)
	{
		F7X_RawImage Image;
		Image.Allocate(Width, Height);
		for (int32 Y = 0; Y < Height; ++Y)
		{
			for (int32 X = 0; X < Width; ++X)
			{
				const float RampX = static_cast<float>(X) / (Width - 1);
				const float RampY = static_cast<float>(Y) / (Height - 1);
				const float U = static_cast<float>(X) / Width;
				const float V = static_cast<float>(Y) / Height;
				const float Wave = FMath::Sin(U * 2.0f * PI) * FMath::Cos(V * 2.0f * PI);
				Image.Pixels[Y * Width + X] = FColor(
					static_cast<uint8>(30.0f + 200.0f * RampX),
					static_cast<uint8>(30.0f + 200.0f * RampY),
					static_cast<uint8>(FMath::Clamp(128.0f + 60.0f * Wave, 0.0f, 255.0f)),
					255);
			}
		}
		return Image;
	}

	/** 任意两列（含首尾相接）之间的最大单像素差，用来确认处理后的图没有任何一处新的硬跳变。 */
	float MaxColumnStep(const F7X_RawImage& Image, int32 Row)
	{
		float MaxStep = 0.0f;
		for (int32 X = 0; X < Image.Width; ++X)
		{
			const FColor& A = Image.Pixels[Row * Image.Width + X];
			const FColor& B = Image.Pixels[Row * Image.Width + ((X + 1) % Image.Width)];
			const float Step = (
				FMath::Abs(static_cast<int32>(A.R) - static_cast<int32>(B.R))
				+ FMath::Abs(static_cast<int32>(A.G) - static_cast<int32>(B.G))
				+ FMath::Abs(static_cast<int32>(A.B) - static_cast<int32>(B.B))) / 3.0f;
			MaxStep = FMath::Max(MaxStep, Step);
		}
		return MaxStep;
	}

	/** 亮度随 X、Y 周期变化的图：本身已经无缝，用来单独检验 PBR 推导在边缘处的采样方式。 */
	F7X_RawImage MakePeriodicImage(int32 Width, int32 Height)
	{
		F7X_RawImage Image;
		Image.Allocate(Width, Height);
		for (int32 Y = 0; Y < Height; ++Y)
		{
			for (int32 X = 0; X < Width; ++X)
			{
				const float U = static_cast<float>(X) / Width;
				const float V = static_cast<float>(Y) / Height;
				const float Value = FMath::Clamp(128.0f + 100.0f * FMath::Sin(U * 2.0f * PI) * FMath::Cos(V * 2.0f * PI), 0.0f, 255.0f);
				const uint8 Gray = static_cast<uint8>(Value);
				Image.Pixels[Y * Width + X] = FColor(Gray, Gray, Gray, 255);
			}
		}
		return Image;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_SeamlessTest, "7X.AI.Seamless",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_SeamlessTest::RunTest(const FString& Parameters)
{
	const F7X_RawImage Source = MakeSeamedImage(64, 64);

	// 处理前：左右、上下都是硬接缝。
	TestTrue(TEXT("处理前左右存在硬接缝"), _7X_AI_Seamless::MeasureHorizontalSeam(Source) > 50.0f);
	TestTrue(TEXT("处理前上下存在硬接缝"), _7X_AI_Seamless::MeasureVerticalSeam(Source) > 50.0f);

	// 强度 0 = 不处理，必须原样返回。
	const F7X_RawImage Untouched = _7X_AI_Seamless::MakeSeamless(Source, true, true, 0.0f);
	TestEqual(TEXT("强度 0 时左列不变"), Untouched.Pixels[0], Source.Pixels[0]);
	TestEqual(TEXT("强度 0 时右列不变"), Untouched.Pixels[63], Source.Pixels[63]);

	// 只处理左右：左右接缝消失，上下接缝保持不动。
	const F7X_RawImage HorizontalOnly = _7X_AI_Seamless::MakeSeamless(Source, true, false, 0.6f);
	const float HorizontalSeamAfter = _7X_AI_Seamless::MeasureHorizontalSeam(HorizontalOnly);
	TestTrue(TEXT("只处理左右后，左右接缝降到正常起伏量级"), HorizontalSeamAfter < 4.0f);
	TestTrue(TEXT("只处理左右后，左右接缝比处理前小一个数量级以上"),
		HorizontalSeamAfter < _7X_AI_Seamless::MeasureHorizontalSeam(Source) * 0.1f);
	TestTrue(TEXT("只处理左右时，上下接缝没有被处理"),
		_7X_AI_Seamless::MeasureVerticalSeam(HorizontalOnly) > 50.0f);

	// 过渡带里不能出现新的硬跳变：R 通道每列只涨约 3.2，任何相邻两列（含首尾）的差都不应该超过它的两倍。
	TestTrue(TEXT("处理后整行没有新的硬跳变"), MaxColumnStep(HorizontalOnly, 0) < 7.0f);

	// 只处理上下。
	const F7X_RawImage VerticalOnly = _7X_AI_Seamless::MakeSeamless(Source, false, true, 0.6f);
	TestTrue(TEXT("只处理上下后，上下接缝降到正常起伏量级"),
		_7X_AI_Seamless::MeasureVerticalSeam(VerticalOnly) < 4.0f);
	TestTrue(TEXT("只处理上下时，左右接缝没有被处理"),
		_7X_AI_Seamless::MeasureHorizontalSeam(VerticalOnly) > 50.0f);

	// 四方连续：两个方向都处理。
	const F7X_RawImage Both = _7X_AI_Seamless::MakeSeamless(Source, true, true, 0.6f);
	TestTrue(TEXT("四方连续后左右无缝"), _7X_AI_Seamless::MeasureHorizontalSeam(Both) < 4.0f);
	TestTrue(TEXT("四方连续后上下无缝"), _7X_AI_Seamless::MeasureVerticalSeam(Both) < 4.0f);

	// 尺寸保护：太小或无效的图不能崩。
	const F7X_RawImage Tiny = MakeSeamedImage(4, 4);
	TestTrue(TEXT("过小的图返回有效结果"), _7X_AI_Seamless::MakeSeamless(Tiny, true, true, 1.0f).IsValid());
	TestFalse(TEXT("空图不会变成有效图"), _7X_AI_Seamless::MakeSeamless(F7X_RawImage(), true, true, 1.0f).IsValid());
	const F7X_RawImage Odd = MakeSeamedImage(65, 33);
	const F7X_RawImage OddHealed = _7X_AI_Seamless::MakeSeamless(Odd, true, true, 0.5f);
	TestEqual(TEXT("奇数非正方形保留宽度"), OddHealed.Width, 65);
	TestEqual(TEXT("奇数非正方形保留高度"), OddHealed.Height, 33);
	TestEqual(TEXT("奇数图左右边缘一致"), _7X_AI_Seamless::MeasureHorizontalSeam(OddHealed), 0.0f);
	TestEqual(TEXT("奇数图上下边缘一致"), _7X_AI_Seamless::MeasureVerticalSeam(OddHealed), 0.0f);
	TestEqual(TEXT("过渡带外中心像素不变"), OddHealed.Pixels[16 * 65 + 32], Odd.Pixels[16 * 65 + 32]);
	TestEqual(TEXT("原始图像没有被写入"), Odd.Pixels[0], MakeSeamedImage(65, 33).Pixels[0]);

	// Alpha 检测：贴花材质靠它决定默认用 Alpha 还是亮度。
	F7X_RawImage WithAlpha = MakeSeamedImage(32, 32);
	for (FColor& Pixel : WithAlpha.Pixels)
	{
		Pixel.A = 0;
	}
	for (int32 Y = 8; Y < 24; ++Y)
	{
		for (int32 X = 8; X < 24; ++X)
		{
			WithAlpha.Pixels[Y * 32 + X].A = 255;
		}
	}
	for (FColor& Pixel : WithAlpha.Pixels)
	{
		if (Pixel.A != 255)
		{
			Pixel.A = 0;
		}
	}
	TestTrue(TEXT("带透明背景的图识别出有效 Alpha"), _7X_AI_Seamless::HasMeaningfulAlpha(WithAlpha));
	TestFalse(TEXT("全不透明的图没有有效 Alpha"), _7X_AI_Seamless::HasMeaningfulAlpha(Source));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_PBRSeamlessTest, "7X.AI.PBRSeamless",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_PBRSeamlessTest::RunTest(const FString& Parameters)
{
	const F7X_RawImage BaseColor = MakePeriodicImage(128, 128);

	F7X_AIStylizeRequest PlainRequest;
	PlainRequest.GenerationMode = E7X_AIGenerationMode::Original;

	F7X_AIStylizeRequest TiledRequest;
	TiledRequest.GenerationMode = E7X_AIGenerationMode::TileBoth;

	F7X_RawImage PlainNormal, PlainRoughness, PlainMetallic, PlainAO;
	_7X_AI_PBR::DeriveFromBaseColor(BaseColor, PlainRequest, PlainNormal, PlainRoughness, PlainMetallic, PlainAO);

	F7X_RawImage TiledNormal, TiledRoughness, TiledMetallic, TiledAO;
	_7X_AI_PBR::DeriveFromBaseColor(BaseColor, TiledRequest, TiledNormal, TiledRoughness, TiledMetallic, TiledAO);

	TestTrue(TEXT("原图模式推导结果有效"), PlainNormal.IsValid() && PlainAO.IsValid());
	TestTrue(TEXT("四方连续模式推导结果有效"), TiledNormal.IsValid() && TiledAO.IsValid());

	// 基础色本身是周期性的；差别只来自推导时边缘的采样方式。
	// 原图模式按“边缘夹紧”采样，AO / 法线在首尾相接处会出现落差；四方连续模式按环形采样，落差应接近 0。
	const float PlainAOSeam = _7X_AI_Seamless::MeasureHorizontalSeam(PlainAO);
	const float TiledAOSeam = _7X_AI_Seamless::MeasureHorizontalSeam(TiledAO);
	TestTrue(FString::Printf(TEXT("四方连续模式的 AO 左右落差(%f) 远小于原图模式(%f)"), TiledAOSeam, PlainAOSeam),
		TiledAOSeam < PlainAOSeam * 0.25f);

	// 周期图的首尾是两个不同采样位置，法线差不应被假定为零。
	// 平移半幅后再推导，边缘与内部必须得到相同结果；这能直接发现错误的 clamp 采样。
	F7X_RawImage Shifted = BaseColor;
	for (int32 Y = 0; Y < BaseColor.Height; ++Y)
	{
		for (int32 X = 0; X < BaseColor.Width; ++X)
		{
			Shifted.Pixels[Y * BaseColor.Width + X] = BaseColor.Pixels[
				((Y + 64) % BaseColor.Height) * BaseColor.Width + (X + 64) % BaseColor.Width];
		}
	}
	F7X_RawImage ShiftNormal, ShiftRoughness, ShiftMetallic, ShiftAO;
	_7X_AI_PBR::DeriveFromBaseColor(Shifted, TiledRequest, ShiftNormal, ShiftRoughness, ShiftMetallic, ShiftAO);
	int32 MaxNormalError = 0;
	for (int32 Y = 0; Y < BaseColor.Height; ++Y)
	{
		for (int32 X = 0; X < BaseColor.Width; ++X)
		{
			const FColor& Expected = TiledNormal.Pixels[((Y + 64) % BaseColor.Height) * BaseColor.Width + (X + 64) % BaseColor.Width];
			const FColor& Actual = ShiftNormal.Pixels[Y * BaseColor.Width + X];
			MaxNormalError = FMath::Max(MaxNormalError, FMath::Max3(
				FMath::Abs(int32(Expected.R) - Actual.R), FMath::Abs(int32(Expected.G) - Actual.G), FMath::Abs(int32(Expected.B) - Actual.B)));
		}
	}
	TestTrue(TEXT("周期法线在平移后保持一致（量化误差不超过 1）"), MaxNormalError <= 1);

	// 只在一个方向衔接时，另一个方向保持原图模式的采样结果（逐像素一致）。
	F7X_AIStylizeRequest HorizontalRequest;
	HorizontalRequest.GenerationMode = E7X_AIGenerationMode::TileSingleAxis;
	HorizontalRequest.TileAxis = E7X_AITileAxis::Horizontal;
	F7X_RawImage HorizontalNormal, HorizontalRoughness, HorizontalMetallic, HorizontalAO;
	_7X_AI_PBR::DeriveFromBaseColor(BaseColor, HorizontalRequest, HorizontalNormal, HorizontalRoughness, HorizontalMetallic, HorizontalAO);
	TestTrue(TEXT("二方连续（左右）模式的 AO 上下落差与原图模式一致"),
		FMath::IsNearlyEqual(_7X_AI_Seamless::MeasureVerticalSeam(HorizontalAO),
			_7X_AI_Seamless::MeasureVerticalSeam(PlainAO), 0.01f));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_GenerationModesTest, "7X.AI.GenerationModes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_GenerationModesTest::RunTest(const FString& Parameters)
{
	using namespace _7X_AIStylizePrompt;

	const E7X_AIStylePreset Preset = E7X_AIStylePreset::ToonJoJo;
	const TCHAR* SeamlessKeyword = TEXT("seamless");

	// 三种生成模式 + 两个衔接方向的名称都要有。
	TestFalse(TEXT("原图模式名称"), GetGenerationModeDisplayName(E7X_AIGenerationMode::Original).IsEmpty());
	TestFalse(TEXT("四方连续名称"), GetGenerationModeDisplayName(E7X_AIGenerationMode::TileBoth).IsEmpty());
	TestFalse(TEXT("二方连续名称"), GetGenerationModeDisplayName(E7X_AIGenerationMode::TileSingleAxis).IsEmpty());
	TestFalse(TEXT("左右衔接名称"), GetTileAxisDisplayName(E7X_AITileAxis::Horizontal).IsEmpty());
	TestFalse(TEXT("上下衔接名称"), GetTileAxisDisplayName(E7X_AITileAxis::Vertical).IsEmpty());
	TestFalse(TEXT("表面材质名称"), GetMaterialModeDisplayName(E7X_AIMaterialMode::Surface).IsEmpty());
	TestFalse(TEXT("贴花材质名称"), GetMaterialModeDisplayName(E7X_AIMaterialMode::Decal).IsEmpty());

	const FString Original = BuildStylePrompt(Preset, FString(),
		E7X_AIGenerationMode::Original, E7X_AITileAxis::Horizontal, E7X_AIMaterialMode::Surface);
	TestFalse(TEXT("原图模式不要求无缝"), Original.Contains(SeamlessKeyword));
	TestTrue(TEXT("原图模式说明这是一张完整图片"), Original.Contains(TEXT("完整的图")));
	TestTrue(TEXT("原图模式仍保留风格正文"), Original.Contains(TEXT("JoJo")));
	TestFalse(TEXT("原图 + 表面材质不含贴花要求"), Original.Contains(TEXT("贴花材质")));

	const FString TileBoth = BuildStylePrompt(Preset, FString(),
		E7X_AIGenerationMode::TileBoth, E7X_AITileAxis::Horizontal, E7X_AIMaterialMode::Surface);
	TestTrue(TEXT("四方连续要求左右、上下都衔接"), TileBoth.Contains(TEXT("左右边缘与上下边缘")));
	TestTrue(TEXT("四方连续带无缝关键词"), TileBoth.Contains(SeamlessKeyword));

	const FString TileHorizontal = BuildStylePrompt(Preset, FString(),
		E7X_AIGenerationMode::TileSingleAxis, E7X_AITileAxis::Horizontal, E7X_AIMaterialMode::Surface);
	TestTrue(TEXT("二方连续（左右）要求左边缘与右边缘衔接"), TileHorizontal.Contains(TEXT("左边缘与右边缘")));
	TestTrue(TEXT("二方连续（左右）不要求上下衔接"), !TileHorizontal.Contains(TEXT("上边缘与下边缘")));

	const FString TileVertical = BuildStylePrompt(Preset, FString(),
		E7X_AIGenerationMode::TileSingleAxis, E7X_AITileAxis::Vertical, E7X_AIMaterialMode::Surface);
	TestTrue(TEXT("二方连续（上下）要求上边缘与下边缘衔接"), TileVertical.Contains(TEXT("上边缘与下边缘")));
	TestTrue(TEXT("二方连续（上下）不要求左右衔接"), !TileVertical.Contains(TEXT("左边缘与右边缘")));

	// 旧的两参数写法保持原有行为：四方连续 + 表面材质。
	TestEqual(TEXT("两参数写法等价于 四方连续 + 表面材质"),
		BuildStylePrompt(Preset, FString()), TileBoth);

	const FString Decal = BuildStylePrompt(Preset, FString(),
		E7X_AIGenerationMode::Original, E7X_AITileAxis::Horizontal, E7X_AIMaterialMode::Decal);
	TestTrue(TEXT("贴花材质要求纯白背景"), Decal.Contains(TEXT("纯白色")));
	TestTrue(TEXT("贴花材质说明用途"), Decal.Contains(TEXT("贴花材质")));
	TestTrue(TEXT("贴花材质仍保留风格正文"), Decal.Contains(TEXT("JoJo")));

	const FString Extra = TEXT("颜色再鲜艳一点。");
	TestTrue(TEXT("用户追加要求仍然合并进各种模式"),
		BuildStylePrompt(Preset, Extra, E7X_AIGenerationMode::TileSingleAxis,
			E7X_AITileAxis::Vertical, E7X_AIMaterialMode::Decal).Contains(Extra));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_DecalMaterialTest, "7X.AI.DecalMaterial",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_DecalMaterialTest::RunTest(const FString& Parameters)
{
	const FString TestFolder = TEXT("/Game/7X_AI_Automation/") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const F7X_RawImage BaseColor = MakeSeamedImage(32, 32);

	F7X_AIStylizeRequest Request;
	F7X_RawImage Normal, Roughness, Metallic, AO;
	_7X_AI_PBR::DeriveFromBaseColor(BaseColor, Request, Normal, Roughness, Metallic, AO);

	FString Error;
	UTexture2D* BaseColorTexture = _7X_AI_Assets::CreateTextureAsset(TestFolder, TEXT("T_AutoDecal_BaseColor"),
		BaseColor, E7X_AITextureUsage::BaseColor, true, Error);
	UTexture2D* NormalTexture = _7X_AI_Assets::CreateTextureAsset(TestFolder, TEXT("T_AutoDecal_Normal"),
		Normal, E7X_AITextureUsage::Normal, true, Error);
	UTexture2D* RoughnessTexture = _7X_AI_Assets::CreateTextureAsset(TestFolder, TEXT("T_AutoDecal_Roughness"),
		Roughness, E7X_AITextureUsage::Mask, true, Error);

	UMaterial* Material = _7X_AI_Assets::CreateDecalMaterialAsset(TestFolder, TEXT("M_AutoDecal_AIS"),
		BaseColorTexture, NormalTexture, RoughnessTexture, E7X_AIDecalOpacitySource::LuminanceDark, true, Error);

	if (!TestNotNull(TEXT("贴花材质创建"), Material))
	{
		return false;
	}

	// UDecalComponent 的实际准入条件。
	TestEqual(TEXT("贴花材质是 Deferred Decal 域"), static_cast<int32>(Material->MaterialDomain), static_cast<int32>(MD_DeferredDecal));
	TestEqual(TEXT("贴花材质是半透明混合"), static_cast<int32>(Material->BlendMode), static_cast<int32>(BLEND_Translucent));

	const EMaterialProperty ConnectedProperties[] = { MP_BaseColor, MP_Opacity, MP_Normal, MP_Roughness, MP_Specular };
	for (const EMaterialProperty Property : ConnectedProperties)
	{
		FExpressionInput* Input = Material->GetExpressionInputForProperty(Property);
		TestTrue(FString::Printf(TEXT("贴花引脚已连接：%d"), static_cast<int32>(Property)), Input && Input->Expression);
	}

	// 金属度由标量控制（鎏金工艺需要），贴花不额外采样一张金属度贴图；AO 不单独写入。
	FExpressionInput* MetallicInput = Material->GetExpressionInputForProperty(MP_Metallic);
	FExpressionInput* AOInput = Material->GetExpressionInputForProperty(MP_AmbientOcclusion);
	TestTrue(TEXT("贴花金属度标量已连接"), MetallicInput && MetallicInput->Expression);
	TestTrue(TEXT("贴花材质不接 AO"), !AOInput || !AOInput->Expression);

	// 不透明度的三个静态开关，默认值对应“纯白底上的深色图案”。
	int32 FoundSwitches = 0;
	int32 FromAlphaDefault = -1;
	int32 InvertDefault = -1;
	int32 UniformDefault = -1;
	for (UMaterialExpression* Expression : Material->GetExpressions())
	{
		const UMaterialExpressionStaticSwitchParameter* Switch = Cast<UMaterialExpressionStaticSwitchParameter>(Expression);
		if (!Switch)
		{
			continue;
		}
		const FString Name = Switch->ParameterName.ToString();
		if (Name.StartsWith(TEXT("Opacity "))) { ++FoundSwitches; }
		if (Name == TEXT("Opacity From Alpha")) { FromAlphaDefault = Switch->DefaultValue; }
		else if (Name == TEXT("Opacity Invert")) { InvertDefault = Switch->DefaultValue; }
		else if (Name == TEXT("Opacity Uniform")) { UniformDefault = Switch->DefaultValue; }
	}
	TestEqual(TEXT("贴花材质有 3 个不透明度静态开关"), FoundSwitches, 3);
	TestEqual(TEXT("深色不透明：不用 Alpha"), FromAlphaDefault, 0);
	TestEqual(TEXT("深色不透明：取反亮度"), InvertDefault, 1);
	TestEqual(TEXT("深色不透明：不是整体不透明"), UniformDefault, 0);

	UMaterialInstanceConstant* Instance = _7X_AI_Assets::CreateMaterialInstanceAsset(
		TestFolder, TEXT("MI_AutoDecal_AIS"), Material, true, Error);
	if (TestNotNull(TEXT("贴花材质实例创建"), Instance))
	{
		TestEqual(TEXT("贴花实例的父材质"), Instance->Parent.Get(), static_cast<UMaterialInterface*>(Material));
	}

	TArray<UObject*> TestObjects;
	for (UObject* Object : { static_cast<UObject*>(BaseColorTexture), static_cast<UObject*>(NormalTexture),
		static_cast<UObject*>(RoughnessTexture), static_cast<UObject*>(Material), static_cast<UObject*>(Instance) })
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_PanelModesTest, "7X.AI.PanelModes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_PanelModesTest::RunTest(const FString& Parameters)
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

	// 默认：原图模式 + 表面材质。
	F7X_AIStylizeRequest Request;
	Panel->BuildRequestForTest(Request);
	TestEqual(TEXT("默认生成模式是原图"), static_cast<int32>(Request.GenerationMode), static_cast<int32>(E7X_AIGenerationMode::Original));
	TestEqual(TEXT("默认材质模式是表面材质"), static_cast<int32>(Request.MaterialMode), static_cast<int32>(E7X_AIMaterialMode::Surface));

	// 切到二方连续（上下）+ 贴花材质。
	Panel->SetGenerationMode(E7X_AIGenerationMode::TileSingleAxis);
	Panel->SetTileAxis(E7X_AITileAxis::Vertical);
	Panel->SetSeamlessStrength(0.8f);
	Panel->SetMaterialMode(E7X_AIMaterialMode::Decal);
	Panel->BuildRequestForTest(Request);
	TestEqual(TEXT("二方连续模式传入请求"), static_cast<int32>(Request.GenerationMode), static_cast<int32>(E7X_AIGenerationMode::TileSingleAxis));
	TestEqual(TEXT("衔接方向传入请求"), static_cast<int32>(Request.TileAxis), static_cast<int32>(E7X_AITileAxis::Vertical));
	TestEqual(TEXT("无缝化强度传入请求"), Request.SeamlessStrength, 0.8f);
	TestEqual(TEXT("贴花材质模式传入请求"), static_cast<int32>(Request.MaterialMode), static_cast<int32>(E7X_AIMaterialMode::Decal));
	TestTrue(TEXT("贴花模式的提示词带纯白背景要求"), Request.Prompt.Contains(TEXT("纯白色")));
	TestTrue(TEXT("二方连续（上下）的提示词带上下衔接要求"), Request.Prompt.Contains(TEXT("上边缘与下边缘")));

	// 再切回四方连续 + 表面材质，确认来回切换不会残留。
	Panel->SetGenerationMode(E7X_AIGenerationMode::TileBoth);
	Panel->SetMaterialMode(E7X_AIMaterialMode::Surface);
	Panel->BuildRequestForTest(Request);
	TestEqual(TEXT("四方连续模式传入请求"), static_cast<int32>(Request.GenerationMode), static_cast<int32>(E7X_AIGenerationMode::TileBoth));
	TestEqual(TEXT("表面材质模式传入请求"), static_cast<int32>(Request.MaterialMode), static_cast<int32>(E7X_AIMaterialMode::Surface));
	TestFalse(TEXT("表面材质的提示词不含贴花要求"), Request.Prompt.Contains(TEXT("贴花材质")));

	Tab->RequestCloseTab();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_AtlasModesTest, "7X.AI.AtlasModes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_AtlasModesTest::RunTest(const FString& Parameters)
{
	const F7X_RawImage Input = MakeSeamedImage(65, 33);
	for (int32 Mode = 0; Mode < 4; ++Mode)
	{
		F7X_AIStylizeRequest Request;
		Request.GenerationMode = Mode == 0 ? E7X_AIGenerationMode::Original
			: Mode == 1 ? E7X_AIGenerationMode::TileBoth : E7X_AIGenerationMode::TileSingleAxis;
		Request.TileAxis = Mode == 3 ? E7X_AITileAxis::Vertical : E7X_AITileAxis::Horizontal;
		F7X_RawImage Normal, Roughness, Metallic, AO;
		_7X_AI_PBR::NormalizeAtlasMaps(Input, Input, Input, Input, 65, 33, Normal, Roughness, Metallic, AO, &Request);
		for (const F7X_RawImage* Map : { &Normal, &Roughness, &Metallic, &AO })
		{
			TestTrue(TEXT("图集后处理有效"), Map->IsValid());
			if (Mode == 1 || Mode == 2) { TestEqual(TEXT("图集左右衔接"), _7X_AI_Seamless::MeasureHorizontalSeam(*Map), 0.0f); }
			if (Mode == 1 || Mode == 3) { TestEqual(TEXT("图集上下衔接"), _7X_AI_Seamless::MeasureVerticalSeam(*Map), 0.0f); }
		}
		for (const FColor& Pixel : Normal.Pixels)
		{
			const FVector3f Vector(Pixel.R / 127.5f - 1.0f, Pixel.G / 127.5f - 1.0f, Pixel.B / 127.5f - 1.0f);
			if (!TestTrue(TEXT("图集法线保持单位长度"), FMath::Abs(Vector.Size() - 1.0f) < 0.015f)) { break; }
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_ModePipelineTest, "7X.AI.ModePipeline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_ModePipelineTest::RunTest(const FString& Parameters)
{
	const FString RunId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Folder = TEXT("/Game/7X_AI_Automation/") + RunId;
	const F7X_RawImage Input = MakeSeamedImage(64, 64);
	F7X_AIStylizeSource Source;
	Source.Texture = NewObject<UTexture2D>(); // 离线入口只使用来源命名，无 HTTP 请求。
	for (int32 Mode = 0; Mode < 4; ++Mode)
	{
		for (int32 MaterialMode = 0; MaterialMode < 2; ++MaterialMode)
		{
			F7X_AIStylizeRequest Request;
			Request.GenerationMode = Mode == 0 ? E7X_AIGenerationMode::Original
				: Mode == 1 ? E7X_AIGenerationMode::TileBoth : E7X_AIGenerationMode::TileSingleAxis;
			Request.TileAxis = Mode == 3 ? E7X_AITileAxis::Vertical : E7X_AITileAxis::Horizontal;
			Request.MaterialMode = MaterialMode == 0 ? E7X_AIMaterialMode::Surface : E7X_AIMaterialMode::Decal;
			Request.DecalOpacitySource = static_cast<E7X_AIDecalOpacitySource>(Mode);
			Request.Size = TEXT("64x64");
			Request.OutputFolder = Folder;
			Request.AssetBaseName = FString::Printf(TEXT("7X_%03d_ColorGradient_%s"), Mode * 2 + MaterialMode + 1, *RunId);
			Request.bExportLocalPNG = true;
			F7X_AIStylizeResult Result;
			bool bCompleted = false;
			auto Runner = MakeShared<F7X_AIStylizeRunner, ESPMode::ThreadSafe>();
			Runner->RunFromStylizedImage(Source, Request, Input, {}, {},
				[&](bool bSuccess, const F7X_AIStylizeResult& Value, const FString& Message)
				{
					bCompleted = true;
					Result = Value;
					TestTrue(Message, bSuccess);
				});
			TestTrue(TEXT("离线流水线完成"), bCompleted && Result.bSuccess);
			TArray<UObject*> Created;
			const TArray<FString> TexturePaths = { Result.BaseColorTexturePath, Result.NormalTexturePath,
				Result.RoughnessTexturePath, Result.MetallicTexturePath, Result.AOTexturePath, Result.HeightTexturePath };
			for (const FString& Path : TexturePaths)
			{
				if (Path.IsEmpty()) { continue; }
				UTexture2D* Texture = LoadObject<UTexture2D>(nullptr, *Path);
				if (!TestNotNull(TEXT("生成贴图可以加载"), Texture)) { continue; }
				Created.Add(Texture);
				TestEqual(TEXT("U 寻址符合生成模式"), int32(Texture->AddressX), int32(Mode == 1 || Mode == 2 ? TA_Wrap : TA_Clamp));
				TestEqual(TEXT("V 寻址符合生成模式"), int32(Texture->AddressY), int32(Mode == 1 || Mode == 3 ? TA_Wrap : TA_Clamp));
				TestTrue(TEXT("贴图已保存"), FPackageName::DoesPackageExist(Texture->GetOutermost()->GetName()));
			}
			TestEqual(TEXT("按材质用途输出贴图数量（含高度）"), Created.Num(), MaterialMode == 0 ? 6 : 4);
			UMaterial* Material = LoadObject<UMaterial>(nullptr, *Result.MaterialPath);
			if (TestNotNull(TEXT("主材质可加载"), Material))
			{
				Created.Add(Material);
				TestEqual(TEXT("材质域正确"), int32(Material->MaterialDomain), int32(MaterialMode == 0 ? MD_Surface : MD_DeferredDecal));
				TestEqual(TEXT("混合模式正确"), int32(Material->BlendMode), int32(MaterialMode == 0 ? BLEND_Opaque : BLEND_Translucent));
				TestTrue(TEXT("主材质已保存"), FPackageName::DoesPackageExist(Material->GetOutermost()->GetName()));
			}
			UMaterialInstanceConstant* Instance = LoadObject<UMaterialInstanceConstant>(nullptr, *Result.MaterialInstancePath);
			if (TestNotNull(TEXT("材质实例可加载"), Instance))
			{
				Created.Add(Instance);
				TestEqual(TEXT("实例绑定生成材质"), Instance->Parent.Get(), static_cast<UMaterialInterface*>(Material));
				TestTrue(TEXT("实例已保存"), FPackageName::DoesPackageExist(Instance->GetOutermost()->GetName()));
			}
			TArray<FString> PNGFiles;
			IFileManager::Get().FindFiles(PNGFiles, *FPaths::Combine(Result.LocalExportFolder, TEXT("*.png")), true, false);
			TestEqual(TEXT("本地 PNG 数量符合用途（含高度）"), PNGFiles.Num(), MaterialMode == 0 ? 6 : 4);
			const FString Suffix = MaterialMode == 0 ? TEXT("_BaseColor.png") : TEXT("_Decal_BaseColor.png");
			F7X_RawImage Exported;
			FString Error;
			TestTrue(TEXT("导出基础色可解码"), _7X_AI_Image::LoadImageFileToRaw(
				FPaths::Combine(Result.LocalExportFolder, Request.AssetBaseName + Suffix), Exported, Error));
			if (Exported.IsValid())
			{
				if (Mode == 1 || Mode == 2) { TestEqual(TEXT("导出左右边缘一致"), _7X_AI_Seamless::MeasureHorizontalSeam(Exported), 0.0f); }
				if (Mode == 1 || Mode == 3) { TestEqual(TEXT("导出上下边缘一致"), _7X_AI_Seamless::MeasureVerticalSeam(Exported), 0.0f); }
				if (Mode == 0) { TestTrue(TEXT("原图模式保留像素"), Exported.Pixels == Input.Pixels); }
			}
			ObjectTools::DeleteObjects(Created, false);
			// 只清理本测试 GUID 命名且位于专用导出目录的文件。
			if (FPaths::GetCleanFilename(Result.LocalExportFolder) == Request.AssetBaseName)
			{
				for (const FString& PNG : PNGFiles)
				{
					IFileManager::Get().Delete(*FPaths::Combine(Result.LocalExportFolder, PNG));
				}
				IFileManager::Get().DeleteDirectory(*Result.LocalExportFolder, false, false);
			}
		}
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

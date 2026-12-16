#include "Misc/AutomationTest.h"
#include "7X_AI_StylizeAssets.h"
#include "7X_AI_StylizePBR.h"
#include "S7X_AIStylizePanel.h"
#include "AssetCompilingManager.h"
#include "Engine/Texture2D.h"
#include "MaterialEditingLibrary.h"
#include "MaterialShared.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionBumpOffset.h"
#include "Materials/MaterialExpressionRound.h"
#include "Materials/MaterialExpressionStaticSwitchParameter.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "ObjectTools.h"
#include "RHI.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_CraftDepthTest, "7X.AI.CraftDepth",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_CraftDepthTest::RunTest(const FString& Parameters)
{
	const FString Folder = TEXT("/Game/7X_AI_Automation/") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	F7X_RawImage Input;
	Input.Allocate(64, 64);
	for (int32 Y = 0; Y < 64; ++Y)
	{
		for (int32 X = 0; X < 64; ++X)
		{
			const uint8 Value = uint8(30 + (X + Y) * 1.5f);
			Input.Pixels[Y * 64 + X] = FColor(Value, Value, Value, 255);
		}
	}
	F7X_AIStylizeRequest Request;
	F7X_RawImage Normal, Roughness, Metallic, AO;
	_7X_AI_PBR::DeriveFromBaseColor(Input, Request, Normal, Roughness, Metallic, AO);
	FString Error;
	TArray<UObject*> Created;
	auto Texture = [&](const TCHAR* Name, const F7X_RawImage& Image, E7X_AITextureUsage Usage)
	{
		UTexture2D* Result = _7X_AI_Assets::CreateTextureAsset(Folder, Name, Image, Usage, true, Error);
		if (Result) { Created.Add(Result); }
		return Result;
	};
	UTexture2D* BaseTexture = Texture(TEXT("T_7X_CraftColor"), Input, E7X_AITextureUsage::BaseColor);
	UTexture2D* NormalTexture = Texture(TEXT("T_7X_CraftNormal"), Normal, E7X_AITextureUsage::Normal);
	UTexture2D* Mask = Texture(TEXT("T_7X_CraftMask"), Roughness, E7X_AITextureUsage::Mask);
	if (!BaseTexture || !NormalTexture || !Mask) { AddError(Error); return false; }
	auto Panel = SNew(S7X_AIStylizePanel);
	for (int32 PresetIndex = int32(E7X_AIStylePreset::Embroidery); PresetIndex < int32(E7X_AIStylePreset::Count); ++PresetIndex)
	{
		const auto Preset = static_cast<E7X_AIStylePreset>(PresetIndex);
		Panel->SetStylePreset(Preset);
		Panel->BuildRequestForTest(Request);
		TestEqual(TEXT("预设通过面板传入请求"), int32(Request.StylePreset), PresetIndex);
		TestFalse(TEXT("表面深度默认关闭"), Request.bEnableDepth);
		TestTrue(TEXT("工艺提示词进入请求"), Request.Prompt.Contains(_7X_AIStylizePrompt::GetPresetClause(Preset)));
		if (Preset == E7X_AIStylePreset::Embroidery) { Request.GenerationMode = E7X_AIGenerationMode::TileBoth; }
		for (int32 Mode = 0; Mode < 2; ++Mode)
		{
			const FString Name = FString::Printf(TEXT("M_7X_Craft_%d_%d"), PresetIndex, Mode);
			UMaterial* Material = Mode == 0
				? _7X_AI_Assets::CreateMaterialAsset(Folder, Name, BaseTexture, NormalTexture, Mask, Mask, Mask, true, Error, Mask, &Request)
				: _7X_AI_Assets::CreateDecalMaterialAsset(Folder, Name, BaseTexture, NormalTexture, Mask,
					E7X_AIDecalOpacitySource::Uniform, true, Error, Mask, &Request);
			if (!TestNotNull(TEXT("工艺材质可创建"), Material)) { continue; }
			Created.Add(Material);
			UMaterialExpressionStaticSwitchParameter* DepthSwitch = nullptr;
			UMaterialExpressionBumpOffset* Bump = nullptr;
			int32 PatternSwitches = 0;
			int32 DisplacedSamples = 0;
			int32 IntegerFrequencyNodes = 0;
			for (UMaterialExpression* Expression : Material->GetExpressions())
			{
				if (auto* Switch = Cast<UMaterialExpressionStaticSwitchParameter>(Expression))
				{
					if (Switch->ParameterName == TEXT("Enable Depth")) { DepthSwitch = Switch; }
					if (Switch->ParameterName == TEXT("Embroidery Detail"))
					{
						TestEqual(TEXT("刺绣细节按预设启用"), bool(Switch->DefaultValue), Preset == E7X_AIStylePreset::Embroidery);
						++PatternSwitches;
					}
					if (Switch->ParameterName == TEXT("Layered Paper"))
					{
						TestEqual(TEXT("纸雕层级按预设启用"), bool(Switch->DefaultValue), Preset == E7X_AIStylePreset::LayeredPaper);
						++PatternSwitches;
					}
				}
				if (auto* Found = Cast<UMaterialExpressionBumpOffset>(Expression)) { Bump = Found; }
				if (Expression->IsA<UMaterialExpressionRound>()) { ++IntegerFrequencyNodes; }
			}
			if (Preset == E7X_AIStylePreset::Embroidery) { TestEqual(TEXT("四方连续针脚 UV 使用整数周期"), IntegerFrequencyNodes, 2); }
			TestEqual(TEXT("工艺视差和独立针脚法线开关存在"), PatternSwitches, Preset == E7X_AIStylePreset::Embroidery ? 3 : 2);
			if (TestNotNull(TEXT("BumpOffset 节点存在"), Bump))
			{
				TestTrue(TEXT("BumpOffset 高度、UV、强度均连接"), Bump->Coordinate.IsConnected() && Bump->Height.IsConnected() && Bump->HeightRatioInput.IsConnected());
			}
			if (TestNotNull(TEXT("深度静态开关存在"), DepthSwitch))
			{
				TestFalse(TEXT("材质深度默认关闭"), bool(DepthSwitch->DefaultValue));
				TestEqual(TEXT("开启深度选择 BumpOffset"), DepthSwitch->A.Expression, static_cast<UMaterialExpression*>(Bump));
				TestTrue(TEXT("关闭深度保留原始 UV"), DepthSwitch->B.IsConnected());
				for (UMaterialExpression* Expression : Material->GetExpressions())
				{
					if (auto* Sample = Cast<UMaterialExpressionTextureSampleParameter2D>(Expression))
					{
						if (Sample->ParameterName == TEXT("Height"))
						{
							TestTrue(TEXT("高度采样独立于视差 UV，避免循环"), Sample->Coordinates.Expression != DepthSwitch);
						}
						else if (Sample->Coordinates.Expression == DepthSwitch) { ++DisplacedSamples; }
					}
				}
				TestEqual(TEXT("所有颜色、法线、遮罩使用同一深度 UV"), DisplacedSamples, Mode == 0 ? 5 : 3);
				DepthSwitch->DefaultValue = true;
				Material->PostEditChange();
				UMaterialEditingLibrary::RecompileMaterial(Material);
				FAssetCompilingManager::Get().FinishAllCompilation();
				FMaterialResource* Resource = Material->GetMaterialResource(GMaxRHIShaderPlatform);
				if (TestNotNull(TEXT("深度开启后的材质资源存在"), Resource))
				{
					for (const FString& CompileError : Resource->GetCompileErrors()) { AddError(Name + TEXT(": ") + CompileError); }
				}
			}
		}
	}
	ObjectTools::DeleteObjects(Created, false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_CraftHeightTest, "7X.AI.CraftHeight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_CraftHeightTest::RunTest(const FString& Parameters)
{
	F7X_RawImage Input;
	Input.Allocate(128, 128);
	for (int32 Y = 0; Y < 128; ++Y)
		for (int32 X = 0; X < 128; ++X)
		{
			const float Radius = FVector2f(X - 64, Y - 64).Size();
			Input.Pixels[Y * 128 + X] = Radius > 50 ? FColor(255, 0, 0, 0)
				: (Radius > 37 || FMath::Abs(X - 64) < 5 ? FColor(16, 12, 10, 255) : FColor(242, 228, 185, 255));
		}
	F7X_RawImage Height, Normal, Roughness, Metallic, AO;
	for (int32 P = int32(E7X_AIStylePreset::Embroidery); P < int32(E7X_AIStylePreset::Count); ++P)
	{
		F7X_AIStylizeRequest Request;
		_7X_AIStylizePrompt::ApplyPresetDefaults(static_cast<E7X_AIStylePreset>(P), Request);
		TestTrue(TEXT("工艺高度可生成"), _7X_AI_PBR::DeriveCraftMaps(Input, Request, Height, Normal, Roughness, Metallic, AO));
		TestEqual(TEXT("透明背景高度为零"), int32(Height.Pixels[0].R), 0);
		TestTrue(TEXT("深色轮廓仍有实体厚度"), Height.Pixels[64 * 128 + 64].R > 25);
		int32 Tilted = 0, Occluded = 0;
		for (int32 I = 0; I < Normal.Pixels.Num(); ++I)
		{
			Tilted += FMath::Abs(int32(Normal.Pixels[I].R) - 128) > 10 || FMath::Abs(int32(Normal.Pixels[I].G) - 128) > 10;
			Occluded += AO.Pixels[I].R < 240;
		}
		TestTrue(TEXT("默认关闭视差时仍有轮廓凹凸法线"), Tilted > 100);
		TestTrue(TEXT("凹槽具有对应 AO"), Occluded > 50);
		const auto Prompt = _7X_AIStylizePrompt::BuildStylePrompt(Request.StylePreset, FString(),
			Request.GenerationMode, Request.TileAxis, Request.MaterialMode);
		TestFalse(TEXT("工艺提示词不含平面 UV 画风约束"), Prompt.Contains(TEXT("clean flat UV texture")));
		TestFalse(TEXT("工艺提示词不禁止材质自身立体光照"), Prompt.Contains(TEXT("no photoreal lighting")));
		if (P == int32(E7X_AIStylePreset::Embroidery))
		{
			TestTrue(TEXT("深色绣边不是亮度推导的凹坑"), Height.Pixels[64 * 128 + 64].R > 125);
			TestTrue(TEXT("深色包边高于浅色填充"), Height.Pixels[64 * 128 + 64].R > Height.Pixels[64 * 128 + 40].R);
			const auto SavedNormal = Normal;
			Request.bEnableDepth = true;
			_7X_AI_PBR::DeriveCraftMaps(Input, Request, Height, Normal, Roughness, Metallic, AO);
			TestTrue(TEXT("法线不依赖视差开关"), SavedNormal.Pixels == Normal.Pixels);
		}
		Request.NormalStrength = 0;
		_7X_AI_PBR::DeriveCraftMaps(Input, Request, Height, Normal, Roughness, Metallic, AO);
		TestTrue(TEXT("法线强度零时输出平法线"), Normal.Pixels[64 * 128 + 30].B == 255);
	}
	// 透明区域的 RGB 变化不能污染主体高度。
	F7X_AIStylizeRequest Request;
	_7X_AIStylizePrompt::ApplyPresetDefaults(E7X_AIStylePreset::Embroidery, Request);
	_7X_AI_PBR::DeriveCraftMaps(Input, Request, Height, Normal, Roughness, Metallic, AO);
	const auto ReferenceHeight = Height;
	for (auto& Pixel : Input.Pixels) { if (Pixel.A == 0) { Pixel = FColor(0, 200, 255, 0); } }
	_7X_AI_PBR::DeriveCraftMaps(Input, Request, Height, Normal, Roughness, Metallic, AO);
	TestTrue(TEXT("透明 RGB 不影响主体高度"), Height.Pixels == ReferenceHeight.Pixels);
	return true;
}
#endif

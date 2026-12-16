#include "Misc/AutomationTest.h"
#include "7X_AI_StylizeAssets.h"
#include "7X_AI_StylizeImage.h"
#include "7X_AI_StylizeRunner.h"
#include "Engine/Texture2D.h"
#include "HAL/FileManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionStaticSwitchParameter.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/Paths.h"
#include "ObjectTools.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
	F7X_RawImage MakePaperOnCheckerboard()
	{
		F7X_RawImage Image;
		Image.Allocate(64, 64);
		for (int32 Y = 0; Y < 64; ++Y)
		{
			for (int32 X = 0; X < 64; ++X)
			{
				const bool bPaper = X >= 12 && X < 52 && Y >= 16 && Y < 48;
				const uint8 Gray = ((X / 4 + Y / 4) % 2) ? 76 : 108;
				Image.Pixels[Y * 64 + X] = bPaper ? FColor(248, 238, 210, 255) : FColor(Gray, Gray, Gray, 255);
			}
		}
		// 明亮纸张内部的白色区域不能被全局亮度阈值删除。
		Image.Pixels[32 * 64 + 32] = FColor::White;
		return Image;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_BackgroundMaskTest, "7X.AI.BackgroundMask",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_BackgroundMaskTest::RunTest(const FString& Parameters)
{
	FString Description;
	const F7X_RawImage Input = MakePaperOnCheckerboard();
	F7X_RawImage Image = Input;
	TestTrue(TEXT("棋盘格背景可移除"), _7X_AI_Image::ExtractDecalAlpha(Image, 24.0f, Description));
	TestEqual(TEXT("外部背景透明"), Image.Pixels[2 * 64 + 2].A, uint8(0));
	TestEqual(TEXT("纸张保持不透明"), Image.Pixels[20 * 64 + 20].A, uint8(255));
	TestEqual(TEXT("内部白色保留"), Image.Pixels[32 * 64 + 32].A, uint8(255));
	TestEqual(TEXT("原图像素保留"), Input.Pixels[2 * 64 + 2].A, uint8(255));
	const auto Pixels = Image.Pixels;
	TestTrue(TEXT("再次处理保留已有 Alpha"), _7X_AI_Image::ExtractDecalAlpha(Image, 24.0f, Description));
	TestTrue(TEXT("已有 Alpha 逐像素保留"), Image.Pixels == Pixels);
	_7X_AI_Image::CompositeOnWhite(Image);
	TestEqual(TEXT("上传背景合成纯白"), Image.Pixels[2 * 64 + 2], FColor::White);
	TestEqual(TEXT("合成保留纸张颜色"), Image.Pixels[20 * 64 + 20], Input.Pixels[20 * 64 + 20]);
	TestTrue(TEXT("白背景也能提取"), _7X_AI_Image::ExtractDecalAlpha(Image, 24.0f, Description));
	TestEqual(TEXT("白背景透明"), Image.Pixels[2 * 64 + 2].A, uint8(0));
	TestEqual(TEXT("白纸内部实心"), Image.Pixels[32 * 64 + 32].A, uint8(255));
	F7X_RawImage Flat = Input;
	for (FColor& Pixel : Flat.Pixels) { Pixel = FColor::White; }
	TestFalse(TEXT("纯白空图不能误认成主体"), _7X_AI_Image::ExtractDecalAlpha(Flat, 24.0f, Description));
	TestEqual(TEXT("识别失败不修改像素"), Flat.Pixels[0], FColor::White);
	Flat.Pixels[0].A = 128;
	TestTrue(TEXT("保留少量半透明像素"), _7X_AI_Image::ExtractDecalAlpha(Flat, 24.0f, Description));
	TestEqual(TEXT("半透明值不变"), Flat.Pixels[0].A, uint8(128));
	F7X_RawImage Tiny;
	Tiny.Allocate(1, 1);
	Tiny.Pixels[0] = FColor::White;
	TestFalse(TEXT("小尺寸图不越界"), _7X_AI_Image::ExtractDecalAlpha(Tiny, 24.0f, Description));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_LocalDecalTest, "7X.AI.LocalDecal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7X_AI_LocalDecalTest::RunTest(const FString& Parameters)
{
	const F7X_RawImage Input = MakePaperOnCheckerboard();
	UTexture2D* SourceTexture = _7X_AI_Assets::CreateTransientPreviewTexture(Input);
	const TStrongObjectPtr<UTexture2D> SourceOwner(SourceTexture);
	F7X_AIStylizeSource Source;
	Source.Texture = SourceTexture;
	Source.DisplayName = TEXT("TablePaper");
	F7X_AIStylizeRequest Request;
	Request.bSkipAIStylization = true;
	Request.Prompt.Reset();
	Request.Size = TEXT("64x64");
	Request.MaterialMode = E7X_AIMaterialMode::Decal;
	Request.OutputFolder = TEXT("/Game/7X_AI_Automation/") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	Request.AssetBaseName = TEXT("7X_001_TablePaper");
	Request.bOpenMaterial = false;
	Request.bExportLocalPNG = true;
	F7X_AIStylizeResult Result;
	bool bDone = false;
	auto Runner = MakeShared<F7X_AIStylizeRunner, ESPMode::ThreadSafe>();
	Runner->Run(Source, Request, {}, {}, [&](bool bSuccess, const F7X_AIStylizeResult& Value, const FString& Message)
	{
		bDone = true;
		Result = Value;
		TestTrue(Message, bSuccess);
	});
	if (!TestTrue(TEXT("本地入口同步完成"), bDone && Result.bSuccess)) { return false; }
	TArray<UObject*> Created;
	for (const FString& Path : { Result.BaseColorTexturePath, Result.NormalTexturePath, Result.RoughnessTexturePath, Result.HeightTexturePath, Result.MaterialPath, Result.MaterialInstancePath })
	{
		if (UObject* Object = LoadObject<UObject>(nullptr, *Path)) { Created.Add(Object); }
	}
	TestEqual(TEXT("保存四张贴图及 M 和 MI"), Created.Num(), 6);
	UMaterial* Material = LoadObject<UMaterial>(nullptr, *Result.MaterialPath);
	bool bAlpha = false;
	if (Material)
	{
		TestEqual(TEXT("创建延迟贴花材质"), int32(Material->MaterialDomain), int32(MD_DeferredDecal));
		for (UMaterialExpression* Expression : Material->GetExpressions())
		{
			if (auto* Switch = Cast<UMaterialExpressionStaticSwitchParameter>(Expression))
			{
				if (Switch->ParameterName == TEXT("Opacity From Alpha")) { bAlpha = Switch->DefaultValue; }
			}
		}
	}
	TestTrue(TEXT("自动去背景后材质使用 Alpha"), bAlpha);
	FString Error;
	F7X_RawImage Exported;
	const FString File = FPaths::Combine(Result.LocalExportFolder, Request.AssetBaseName + TEXT("_Decal_BaseColor.png"));
	TestTrue(TEXT("本地 PNG 保存成功"), _7X_AI_Image::LoadImageFileToRaw(File, Exported, Error));
	if (Exported.IsValid())
	{
		TestEqual(TEXT("落盘图片背景透明"), Exported.Pixels[0].A, uint8(0));
		TestEqual(TEXT("落盘图片浅色纸张实心"), Exported.Pixels[32 * 64 + 32].A, uint8(255));
	}
	F7X_RawImage Original;
	TestTrue(TEXT("来源资产仍可读取"), _7X_AI_Image::ReadTextureToRaw(SourceTexture, Original, Error));
	TestTrue(TEXT("来源资产保持原始像素"), Original.Pixels == Input.Pixels);
	ObjectTools::DeleteObjects(Created, false);
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(Result.LocalExportFolder, TEXT("*.png")), true, false);
	for (const FString& Name : Files) { IFileManager::Get().Delete(*FPaths::Combine(Result.LocalExportFolder, Name)); }
	IFileManager::Get().DeleteDirectory(*Result.LocalExportFolder, false, false);
	return true;
}
#endif

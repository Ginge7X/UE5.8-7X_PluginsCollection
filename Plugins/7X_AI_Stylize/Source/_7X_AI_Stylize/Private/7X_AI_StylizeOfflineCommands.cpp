#include "7X_AI_StylizeAssets.h"
#include "7X_AI_StylizeImage.h"
#include "7X_AI_StylizeLog.h"
#include "7X_AI_StylizeRunner.h"
#include "7X_AI_StylizeSettings.h"
#include "7X_AI_StylizeTypes.h"

#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "Engine/Texture2D.h"

namespace
{
	TSharedPtr<F7X_AIStylizeRunner> GOfflineRunner;

	E7X_AIGenerationMode ParseGenerationMode(const FString& Token, E7X_AITileAxis& InOutAxis)
	{
		if (Token.Equals(TEXT("TileBoth"), ESearchCase::IgnoreCase))
		{
			return E7X_AIGenerationMode::TileBoth;
		}
		if (Token.Equals(TEXT("TileX"), ESearchCase::IgnoreCase))
		{
			InOutAxis = E7X_AITileAxis::Horizontal;
			return E7X_AIGenerationMode::TileSingleAxis;
		}
		if (Token.Equals(TEXT("TileY"), ESearchCase::IgnoreCase))
		{
			InOutAxis = E7X_AITileAxis::Vertical;
			return E7X_AIGenerationMode::TileSingleAxis;
		}
		return E7X_AIGenerationMode::Original;
	}

	/**
	 * 离线流水线：不调用 AI，把一张现成的图片直接走「无缝化 → PBR 推导 → 贴图 / 材质」。
	 * 用来验证生成模式、材质模式在流水线里的实际产出，或处理已经画好的贴图；不联网、不消耗额度。
	 * 用法：7X.AIStylize.ProcessOffline <图片路径> [Original | TileBoth | TileX | TileY] [Surface | Decal] [无缝化强度 0~1]
	 */
	void HandleProcessOfflineCommand(const TArray<FString>& Args)
	{
		if (GOfflineRunner.IsValid() && GOfflineRunner->IsRunning())
		{
			UE_LOG(Log7X_AIStylize, Warning, TEXT("已有离线处理任务正在运行。"));
			return;
		}

		if (Args.Num() < 1 || Args[0].TrimStartAndEnd().IsEmpty())
		{
			UE_LOG(Log7X_AIStylize, Warning,
				TEXT("用法：7X.AIStylize.ProcessOffline <图片路径> [Original | TileBoth | TileX | TileY] [Surface | Decal] [无缝化强度 0~1]"));
			UE_LOG(Log7X_AIStylize, Display, TEXT("7X_AI_Stylize_OFFLINE false | 缺少图片路径"));
			return;
		}

		F7X_RawImage Image;
		FString Error;
		FString ImagePath = Args[0];
		ImagePath.TrimStartAndEndInline();
		ImagePath.RemoveFromEnd(TEXT(";"));
		UTexture2D* Texture = ImagePath.StartsWith(TEXT("/"))
			? LoadObject<UTexture2D>(nullptr, *ImagePath) : nullptr;
		const bool bLoaded = Texture ? _7X_AI_Image::ReadTextureToRaw(Texture, Image, Error)
			: _7X_AI_Image::LoadImageFileToRaw(ImagePath, Image, Error);
		if (!bLoaded)
		{
			UE_LOG(Log7X_AIStylize, Error, TEXT("%s"), *Error);
			UE_LOG(Log7X_AIStylize, Display, TEXT("7X_AI_Stylize_OFFLINE false | %s"), *Error);
			return;
		}

		F7X_AIStylizeRequest Request;
		Request.AssetBaseName = _7X_AI_Assets::MakeAssetBaseName(FPaths::GetBaseFilename(ImagePath));
		if (Args.Num() > 4) { Request.AssetBaseName = _7X_AI_Assets::SanitizeAssetName(Args[4]); }
		Request.OutputFolder = TEXT("/Game/AI_Stylize");
		if (Args.Num() > 6) { Request.OutputFolder = _7X_AI_Assets::NormalizePackagePath(Args[6]); }
		// PNG 写到 Saved/7X_AIStylize/<基础名>/，方便直接打开检查接缝；不产生额外费用。
		Request.bExportLocalPNG = true;

		F7X_AIStylizeSource Source;
		Source.ImageFilePath = FPaths::ConvertRelativePathToFull(ImagePath);
		Source.Texture = Texture;
		if (Texture) { Source.ImageFilePath.Reset(); }
		Source.DisplayName = FPaths::GetCleanFilename(ImagePath);
		Source.BaseName = Request.AssetBaseName;

		if (Args.Num() > 1)
		{
			Request.GenerationMode = ParseGenerationMode(Args[1], Request.TileAxis);
		}
		if (Args.Num() > 2 && Args[2].Equals(TEXT("Decal"), ESearchCase::IgnoreCase))
		{
			Request.MaterialMode = E7X_AIMaterialMode::Decal;
		}
		if (Args.Num() > 3)
		{
			Request.SeamlessStrength = FMath::Clamp(FCString::Atof(*Args[3]), 0.0f, 1.0f);
		}
		if (Args.Num() > 5) { Request.BackgroundTolerance = FMath::Clamp(FCString::Atof(*Args[5]), 0.0f, 64.0f); }
		if (Args.Num() > 7)
		{
			const int64 Value = StaticEnum<E7X_AIStylePreset>()->GetValueByNameString(Args[7]);
			if (Value < 0 || Value >= int64(E7X_AIStylePreset::Count))
			{
				UE_LOG(Log7X_AIStylize, Error, TEXT("未知预设：%s。7X_AI_Stylize_OFFLINE false"), *Args[7]);
				return;
			}
			_7X_AIStylizePrompt::ApplyPresetDefaults(static_cast<E7X_AIStylePreset>(Value), Request);
		}
		Request.bEnableDepth = Args.Num() > 8 && Args[8].Equals(TEXT("DepthOn"), ESearchCase::IgnoreCase);

		UE_LOG(Log7X_AIStylize, Display, TEXT("离线处理：%s（%dx%d），生成模式=%s，材质模式=%s，无缝化强度=%.2f"),
			*Source.DisplayName, Image.Width, Image.Height,
			*_7X_AIStylizePrompt::GetGenerationModeDisplayName(Request.GenerationMode),
			*_7X_AIStylizePrompt::GetMaterialModeDisplayName(Request.MaterialMode),
			Request.SeamlessStrength);

		GOfflineRunner = MakeShared<F7X_AIStylizeRunner>();
		GOfflineRunner->RunFromStylizedImage(Source, Request, MoveTemp(Image),
			[](float InProgress, const FString& InStatus)
			{
				UE_LOG(Log7X_AIStylize, Display, TEXT("[%3d%%] %s"),
					FMath::RoundToInt(InProgress * 100.0f), *InStatus);
			},
			[](const FString& Message)
			{
				UE_LOG(Log7X_AIStylize, Display, TEXT("%s"), *Message);
			},
			[](bool bSuccess, const F7X_AIStylizeResult& Result, const FString& Message)
			{
				UE_LOG(Log7X_AIStylize, Display, TEXT("材质：%s"), *Result.MaterialPath);
				UE_LOG(Log7X_AIStylize, Display, TEXT("材质实例：%s"), *Result.MaterialInstancePath);
				UE_LOG(Log7X_AIStylize, Display, TEXT("7X_AI_Stylize_OFFLINE %s | %s"),
					bSuccess ? TEXT("true") : TEXT("false"), *Message);
			});
	}

	static FAutoConsoleCommand GProcessOfflineCommand(
		TEXT("7X.AIStylize.ProcessOffline"),
		TEXT("不调用 AI，把一张现成图片直接走「无缝化 → PBR 推导 → 贴图 / 材质」。用法：7X.AIStylize.ProcessOffline <图片路径> [Original | TileBoth | TileX | TileY] [Surface | Decal] [无缝化强度 0~1]"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&HandleProcessOfflineCommand));
}

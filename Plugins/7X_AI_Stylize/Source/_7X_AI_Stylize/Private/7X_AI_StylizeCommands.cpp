#include "7X_AI_StylizeAssets.h"
#include "7X_AI_StylizeClient.h"
#include "7X_AI_StylizeLog.h"
#include "7X_AI_StylizeRunner.h"
#include "7X_AI_StylizeSettings.h"
#include "7X_AI_StylizeTypes.h"

#include "Engine/Texture2D.h"
#include "HAL/IConsoleManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionStaticSwitchParameter.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/Paths.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	TSharedPtr<F7X_AIStylizeRunner> GActiveRunner;

	void HandleRunCommand(const TArray<FString>& Args)
	{
		if (GActiveRunner.IsValid() && GActiveRunner->IsRunning())
		{
			UE_LOG(Log7X_AIStylize, Warning, TEXT("已有生成任务正在运行。"));
			return;
		}

		if (Args.Num() < 1)
		{
			UE_LOG(Log7X_AIStylize, Warning,
				TEXT("用法：7X.AIStylize.Run <贴图资产路径 | 磁盘图片路径> [模型名] [宽x高]。"));
			UE_LOG(Log7X_AIStylize, Warning,
				TEXT("例如：7X.AIStylize.Run /Game/AI_Stylize/T_Rock gpt-image-2.6-flare 2048x2048"));
			return;
		}

		const U7X_AI_StylizeSettings* Settings = U7X_AI_StylizeSettings::Get();

		F7X_AIStylizeSource Source;
		if (FPaths::FileExists(Args[0]))
		{
			const FString FullPath = FPaths::ConvertRelativePathToFull(Args[0]);

			if (FPaths::GetExtension(FullPath).Equals(TEXT("uasset"), ESearchCase::IgnoreCase))
			{
				// 磁盘上的 .uasset：按包加载，和面板里选 UE 贴图是同一条路径。
				FString LoadError;
				UTexture2D* Texture = _7X_AI_Assets::LoadTextureFromAssetFile(FullPath, LoadError);
				if (!Texture)
				{
					UE_LOG(Log7X_AIStylize, Error, TEXT("%s"), *LoadError);
					UE_LOG(Log7X_AIStylize, Display, TEXT("7X_AI_Stylize_DONE false | %s"), *LoadError);
					return;
				}

				Source.Texture = Texture;
				Source.DisplayName = Texture->GetName();
				Source.BaseName = _7X_AI_Assets::MakeAssetBaseName(Texture->GetName());
			}
			else
			{
				// 允许直接传磁盘图片，方便脚本化处理外部素材。
				Source.ImageFilePath = FullPath;
				Source.DisplayName = FPaths::GetCleanFilename(Args[0]);
				Source.BaseName = _7X_AI_Assets::MakeAssetBaseName(FPaths::GetBaseFilename(Args[0]));
			}
		}
		else
		{
			UTexture2D* Texture = LoadObject<UTexture2D>(nullptr, *Args[0]);
			if (!Texture)
			{
				UE_LOG(Log7X_AIStylize, Error, TEXT("既不是磁盘图片也找不到贴图资产：%s"), *Args[0]);
				UE_LOG(Log7X_AIStylize, Display, TEXT("7X_AI_Stylize_DONE false"));
				return;
			}

			Source.Texture = Texture;
			Source.DisplayName = Texture->GetName();
			Source.BaseName = _7X_AI_Assets::MakeAssetBaseName(Texture->GetName());
		}

		F7X_AIStylizeRequest Request;
		Request.AssetBaseName = Source.BaseName;
		Request.OutputFolder = Settings ? Settings->DefaultOutputFolder : TEXT("/Game/AI_Stylize");
		Request.Model = Args.Num() > 1 ? Args[1] : (Settings ? Settings->DefaultModel : TEXT("gpt-image-2.6-flare"));
		Request.bExportLocalPNG = Settings ? Settings->bDefaultExportLocalPNG : true;
		Request.Prompt = _7X_AIStylizePrompt::BuildStylePrompt(E7X_AIStylePreset::ToonJoJo, FString());
		Request.PBRAtlasPrompt = _7X_AIStylizePrompt::BuildPBRAtlasPrompt();

		// 可选的输出尺寸：1024x1024 / 2048x2048 / 2048x1024 ...
		if (Args.Num() > 2 && !Args[2].IsEmpty())
		{
			Request.Size = Args[2];
		}
		if (Args.Num() > 3 && Args[3].Equals(TEXT("Decal"), ESearchCase::IgnoreCase))
		{
			Request.MaterialMode = E7X_AIMaterialMode::Decal;
			Request.Prompt = _7X_AIStylizePrompt::BuildStylePrompt(E7X_AIStylePreset::ToonJoJo, FString(),
				Request.GenerationMode, Request.TileAxis, Request.MaterialMode);
			Request.bExportLocalPNG = true;
		}
		if (Args.Num() > 4) { Request.AssetBaseName = _7X_AI_Assets::SanitizeAssetName(Args[4]); }
		if (Args.Num() > 5) { Request.OutputFolder = _7X_AI_Assets::NormalizePackagePath(Args[5]); }

		GActiveRunner = MakeShared<F7X_AIStylizeRunner>();
		GActiveRunner->Run(Source, Request,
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
				UE_LOG(Log7X_AIStylize, Display, TEXT("PNG：%s"), *Result.LocalExportFolder);
				UE_LOG(Log7X_AIStylize, Display, TEXT("7X_AI_Stylize_DONE %s | %s"),
					bSuccess ? TEXT("true") : TEXT("false"), *Message);
			});
	}

	static FAutoConsoleCommand GRunStylizeCommand(
		TEXT("7X.AIStylize.Run"),
		TEXT("用贴图资产或磁盘图片跑「3渲2 手绘风格化 + PBR 贴图 + 材质」全流程。用法：7X.AIStylize.Run <贴图资产路径 | 图片文件> [模型名] [宽x高]"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&HandleRunCommand));

	void HandlePingCommand(const TArray<FString>& Args)
	{
		UE_LOG(Log7X_AIStylize, Display, TEXT("开始检测接口连通性…"));
		TSharedPtr<F7X_AI_StylizeClient> Client = MakeShared<F7X_AI_StylizeClient>();
		Client->RequestImageModels(
			[](bool bSuccess, const TArray<FString>& Models, const FString& Error)
			{
				UE_LOG(Log7X_AIStylize, Display, TEXT("7X_AI_Stylize_PING %s | %s | 模型数=%d"),
					bSuccess ? TEXT("true") : TEXT("false"), *Error, Models.Num());
			});
	}

	static FAutoConsoleCommand GPingCommand(
		TEXT("7X.AIStylize.Ping"),
		TEXT("检测 API 地址与 Key 是否可用（请求 /v1/models）。"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&HandlePingCommand));

	/**
	 * 打印一个材质资产的参数框架（参数名 / 分组 / 默认值 / 贴图绑定）。
	 * 用来对齐 Studio 或 Fab 材质的调参习惯，不需要联网、不消耗 API 额度。
	 */
	void HandleDumpMaterialCommand(const TArray<FString>& Args)
	{
		if (Args.Num() < 1)
		{
			UE_LOG(Log7X_AIStylize, Warning,
				TEXT("用法：7X.AIStylize.DumpMaterial <材质资产路径>，例如 /Game/Fab/xxx/Materials/lambert1"));
			return;
		}

		// -ExecCmds 用分号分隔多条命令时，分号可能被带进最后一个参数，这里清一下。
		FString AssetPath = Args[0];
		AssetPath.TrimStartAndEndInline();
		AssetPath.RemoveFromEnd(TEXT(";"));

		UMaterial* Material = LoadObject<UMaterial>(nullptr, *AssetPath);
		if (!Material)
		{
			// 可能是材质实例（Fab 资产常见）：先按 UObject 加载再判断类型。
			UObject* Loaded = LoadObject<UObject>(nullptr, *AssetPath);
			UMaterialInterface* Interface = Cast<UMaterialInterface>(Loaded);

			if (!Interface)
			{
				UE_LOG(Log7X_AIStylize, Error, TEXT("加载材质失败：%s（路径要写成 /Game/... 形式；实际类型：%s）"),
					*AssetPath, Loaded ? *Loaded->GetClass()->GetName() : TEXT("加载不到"));
				UE_LOG(Log7X_AIStylize, Display, TEXT("7X_AI_Stylize_DUMP false"));
				return;
			}

			if (const UMaterialInstance* Instance = Cast<UMaterialInstance>(Interface))
			{
				UE_LOG(Log7X_AIStylize, Display, TEXT("这是一个材质实例：%s，父级=%s"),
					*Instance->GetPathName(),
					Instance->Parent ? *Instance->Parent->GetPathName() : TEXT("None"));
			}

			Material = Interface->GetMaterial();
			if (!Material)
			{
				UE_LOG(Log7X_AIStylize, Error, TEXT("%s 找不到基材质。"), *AssetPath);
				UE_LOG(Log7X_AIStylize, Display, TEXT("7X_AI_Stylize_DUMP false"));
				return;
			}
		}

		const int32 ExpressionCount = Material->GetExpressions().Num();
		UE_LOG(Log7X_AIStylize, Display,
			TEXT("7X_AI_Stylize_DUMP true | 材质=%s | BlendMode=%d | 表达式数=%d"),
			*Material->GetPathName(), static_cast<int32>(Material->GetBlendMode()), ExpressionCount);

		int32 Index = 0;
		for (const TObjectPtr<UMaterialExpression>& ExpressionPtr : Material->GetExpressions())
		{
			UMaterialExpression* Expression = ExpressionPtr.Get();
			++Index;
			if (!Expression)
			{
				continue;
			}

			FString Line;

			if (const UMaterialExpressionScalarParameter* Scalar = Cast<UMaterialExpressionScalarParameter>(Expression))
			{
				Line = FString::Printf(TEXT("Scalar    %s = %g   Group=%s"),
					*Scalar->ParameterName.ToString(), Scalar->DefaultValue, *Scalar->Group.ToString());
			}
			else if (const UMaterialExpressionVectorParameter* Vector = Cast<UMaterialExpressionVectorParameter>(Expression))
			{
				const FLinearColor& Value = Vector->DefaultValue;
				Line = FString::Printf(TEXT("Vector    %s = (%.3f, %.3f, %.3f, %.3f)   Group=%s"),
					*Vector->ParameterName.ToString(), Value.R, Value.G, Value.B, Value.A,
					*Vector->Group.ToString());
			}
			else if (const UMaterialExpressionTextureSampleParameter2D* TextureParam = Cast<UMaterialExpressionTextureSampleParameter2D>(Expression))
			{
				Line = FString::Printf(TEXT("Texture2D %s = %s   Group=%s   Sampler=%d"),
					*TextureParam->ParameterName.ToString(),
					TextureParam->Texture ? *TextureParam->Texture->GetPathName() : TEXT("None"),
					*TextureParam->Group.ToString(), static_cast<int32>(TextureParam->SamplerType));
			}
			else if (const UMaterialExpressionStaticSwitchParameter* Switch = Cast<UMaterialExpressionStaticSwitchParameter>(Expression))
			{
				Line = FString::Printf(TEXT("Switch    %s = %s   Group=%s"),
					*Switch->ParameterName.ToString(),
					Switch->DefaultValue ? TEXT("true") : TEXT("false"),
					*Switch->Group.ToString());
			}
			else
			{
				Line = Expression->GetClass()->GetName();
			}

			UE_LOG(Log7X_AIStylize, Display, TEXT("  [%02d] %s"), Index, *Line);
		}
	}

	static FAutoConsoleCommand GDumpMaterialCommand(
		TEXT("7X.AIStylize.DumpMaterial"),
		TEXT("打印材质资产的参数框架（参数名/分组/默认值/贴图），用于参考 Fab 材质的调参结构。用法：7X.AIStylize.DumpMaterial <材质路径>"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&HandleDumpMaterialCommand));

	/**
	 * 用已有的 5 张 PBR 贴图离线重建主材质 + 材质实例（不联网、不消耗 API 额度）。
	 * 参数框架升级后，旧的材质/MI 可以靠它迁到新框架，不用重新出图。
	 * 用法：7X.AIStylize.RebuildMaterial /Game/AI_Stylize/<基础名>
	 * 例：  7X.AIStylize.RebuildMaterial /Game/AI_Stylize/ladder_muddy_texture_0_AIS
	 */
	void HandleRebuildMaterialCommand(const TArray<FString>& Args)
	{
		if (Args.Num() < 1)
		{
			UE_LOG(Log7X_AIStylize, Warning,
				TEXT("用法：7X.AIStylize.RebuildMaterial <输出目录>/<基础名>，例如 /Game/AI_Stylize/ladder_muddy_texture_0_AIS"));
			return;
		}

		FString FullPath = Args[0];
		FullPath.TrimStartAndEndInline();
		FullPath.RemoveFromEnd(TEXT(";"));
		FullPath.ReplaceInline(TEXT("\\"), TEXT("/"));
		while (FullPath.EndsWith(TEXT("/")))
		{
			FullPath.LeftChopInline(1);
		}

		int32 SlashIndex = INDEX_NONE;
		if (!FullPath.FindLastChar(TEXT('/'), SlashIndex) || SlashIndex <= 0 || SlashIndex + 1 >= FullPath.Len())
		{
			UE_LOG(Log7X_AIStylize, Error, TEXT("路径要写成「目录/基础名」：%s"), *FullPath);
			UE_LOG(Log7X_AIStylize, Display, TEXT("7X_AI_Stylize_REBUILD false"));
			return;
		}

		const FString Folder = FullPath.Left(SlashIndex);
		const FString BaseName = FullPath.Mid(SlashIndex + 1);

		auto LoadTexture = [&Folder](const FString& AssetName) -> UTexture2D*
		{
			return LoadObject<UTexture2D>(nullptr, *(Folder + TEXT("/") + AssetName));
		};

		// 贴图命名沿用生成流水线：T_<基础名>_BaseColor / _Normal / _Roughness / _Metallic / _AO
		const FString TexturePrefix = TEXT("T_") + BaseName;
		UTexture2D* BaseColorTexture = LoadTexture(TexturePrefix + TEXT("_BaseColor"));
		UTexture2D* NormalTexture = LoadTexture(TexturePrefix + TEXT("_Normal"));
		UTexture2D* RoughnessTexture = LoadTexture(TexturePrefix + TEXT("_Roughness"));
		UTexture2D* MetallicTexture = LoadTexture(TexturePrefix + TEXT("_Metallic"));
		UTexture2D* AOTexture = LoadTexture(TexturePrefix + TEXT("_AO"));
		UTexture2D* HeightTexture = LoadTexture(TexturePrefix + TEXT("_Height"));

		if (!BaseColorTexture)
		{
			UE_LOG(Log7X_AIStylize, Error, TEXT("找不到基础色贴图：%s/%s_BaseColor"), *Folder, *TexturePrefix);
			UE_LOG(Log7X_AIStylize, Display, TEXT("7X_AI_Stylize_REBUILD false"));
			return;
		}

		FString Error;
		UMaterial* Material = _7X_AI_Assets::CreateMaterialAsset(Folder, TEXT("M_") + BaseName,
			BaseColorTexture, NormalTexture, RoughnessTexture, MetallicTexture, AOTexture, true, Error, HeightTexture);
		if (!Material)
		{
			UE_LOG(Log7X_AIStylize, Error, TEXT("重建主材质失败：%s"), *Error);
			UE_LOG(Log7X_AIStylize, Display, TEXT("7X_AI_Stylize_REBUILD false"));
			return;
		}

		if (!_7X_AI_Assets::SaveAssetPackage(Material, Error))
		{
			UE_LOG(Log7X_AIStylize, Error, TEXT("保存主材质失败：%s"), *Error);
		}

		UMaterialInstanceConstant* Instance = _7X_AI_Assets::CreateMaterialInstanceAsset(Folder,
			TEXT("MI_") + BaseName, Material, true, Error);
		if (Instance && !_7X_AI_Assets::SaveAssetPackage(Instance, Error))
		{
			UE_LOG(Log7X_AIStylize, Error, TEXT("保存材质实例失败：%s"), *Error);
		}

		UE_LOG(Log7X_AIStylize, Display, TEXT("已用现有贴图重建材质：%s（MI：%s）"),
			*Material->GetPathName(), Instance ? *Instance->GetPathName() : TEXT("无"));
		UE_LOG(Log7X_AIStylize, Display, TEXT("7X_AI_Stylize_REBUILD true | %s"), *Material->GetPathName());
	}

	static FAutoConsoleCommand GRebuildMaterialCommand(
		TEXT("7X.AIStylize.RebuildMaterial"),
		TEXT("用已有的 5 张 PBR 贴图离线重建主材质 + 材质实例，不消耗 API 额度。用法：7X.AIStylize.RebuildMaterial <目录>/<基础名>"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&HandleRebuildMaterialCommand));
}

#include "7X_AI_StylizeRunner.h"

#include "7X_AI_StylizeAssets.h"
#include "7X_AI_StylizeClient.h"
#include "7X_AI_StylizeLog.h"
#include "7X_AI_StylizePBR.h"
#include "7X_AI_StylizeSeamless.h"

#include "Editor.h"
#include "Engine/Texture2D.h"
#include "HAL/FileManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/Paths.h"
#include "Subsystems/AssetEditorSubsystem.h"

namespace
{
	/** 解析 1024x1024 这类尺寸字符串。 */
	void ParseSizeString(const FString& SizeString, int32& OutWidth, int32& OutHeight)
	{
		OutWidth = 1024;
		OutHeight = 1024;

		FString Left;
		FString Right;
		if (SizeString.Split(TEXT("x"), &Left, &Right) || SizeString.Split(TEXT("X"), &Left, &Right))
		{
			const int32 ParsedWidth = FCString::Atoi(*Left);
			const int32 ParsedHeight = FCString::Atoi(*Right);
			if (ParsedWidth >= 64 && ParsedHeight >= 64)
			{
				OutWidth = ParsedWidth;
				OutHeight = ParsedHeight;
			}
		}
	}

	/** 按最长边等比缩放，超过上限才缩，避免无谓放大。 */
	void ClampImageToFit(F7X_RawImage& InOutImage, int32 MaxWidth, int32 MaxHeight, int32& OutNewWidth, int32& OutNewHeight)
	{
		OutNewWidth = InOutImage.Width;
		OutNewHeight = InOutImage.Height;

		if (!InOutImage.IsValid() || InOutImage.Width <= MaxWidth && InOutImage.Height <= MaxHeight)
		{
			return;
		}

		const float Scale = FMath::Min(
			static_cast<float>(MaxWidth) / static_cast<float>(InOutImage.Width),
			static_cast<float>(MaxHeight) / static_cast<float>(InOutImage.Height));

		OutNewWidth = FMath::Max(64, FMath::RoundToInt(InOutImage.Width * Scale));
		OutNewHeight = FMath::Max(64, FMath::RoundToInt(InOutImage.Height * Scale));
		InOutImage = _7X_AI_Image::Resize(InOutImage, OutNewWidth, OutNewHeight);
	}
}

F7X_AIStylizeRunner::F7X_AIStylizeRunner()
{
	Client = MakeShared<F7X_AI_StylizeClient>();
}

F7X_AIStylizeRunner::~F7X_AIStylizeRunner()
{
	if (Client.IsValid())
	{
		Client->Cancel();
	}
}

void F7X_AIStylizeRunner::ReportProgress(float InProgress, const FString& InStatus)
{
	if (OnProgress)
	{
		OnProgress(InProgress, InStatus);
	}
}

void F7X_AIStylizeRunner::Log(const FString& Message)
{
	if (OnLog)
	{
		OnLog(Message);
	}
	UE_LOG(Log7X_AIStylize, Log, TEXT("%s"), *Message);
}

void F7X_AIStylizeRunner::Run(UTexture2D* SourceTexture, const F7X_AIStylizeRequest& InRequest,
	const FOnProgress InOnProgress, const FOnLog InOnLog, const FOnDone InOnDone)
{
	F7X_AIStylizeSource TextureSource;
	TextureSource.Texture = SourceTexture;
	TextureSource.DisplayName = SourceTexture ? SourceTexture->GetName() : FString();
	TextureSource.BaseName = InRequest.AssetBaseName;
	Run(TextureSource, InRequest, InOnProgress, InOnLog, InOnDone);
}

void F7X_AIStylizeRunner::Run(const F7X_AIStylizeSource& InSource, const F7X_AIStylizeRequest& InRequest,
	const FOnProgress InOnProgress, const FOnLog InOnLog, const FOnDone InOnDone)
{
	if (bRunning)
	{
		if (InOnDone)
		{
			InOnDone(false, F7X_AIStylizeResult(), TEXT("已有生成任务正在进行。"));
		}
		return;
	}

	OnProgress = InOnProgress;
	OnLog = InOnLog;
	OnDone = InOnDone;

	Source = InSource;
	Request = InRequest;
	Result = F7X_AIStylizeResult();
	RunStartSeconds = FPlatformTime::Seconds();
	RequestStartSeconds = 0.0;
	LocalStartSeconds = 0.0;

	StylizedImage.Reset();
	HeightImage.Reset();
	NormalImage.Reset();
	RoughnessImage.Reset();
	MetallicImage.Reset();
	AOImage.Reset();

	if (!Source.IsValid())
	{
		Finish(false, TEXT("未指定源图。"));
		return;
	}

	if (!Request.bSkipAIStylization && Request.Prompt.TrimStartAndEnd().IsEmpty())
	{
		Finish(false, TEXT("提示词为空。"));
		return;
	}

	bRunning = true;
	bCancelRequested = false;

	// 目标尺寸：优先用面板输入的宽高，其次解析 Size 字符串。
	int32 ParsedWidth = Request.RequestedWidth;
	int32 ParsedHeight = Request.RequestedHeight;
	if (ParsedWidth <= 0 || ParsedHeight <= 0)
	{
		ParseSizeString(Request.Size, ParsedWidth, ParsedHeight);
	}
	TargetWidth = FMath::Clamp(ParsedWidth, 64, 4096);
	TargetHeight = FMath::Clamp(ParsedHeight, 64, 4096);
	// 归一化成服务端好识别的形式，例如 2048x2048。
	Request.Size = FString::Printf(TEXT("%dx%d"), TargetWidth, TargetHeight);

	ReportProgress(0.05f, TEXT("准备源图…"));

	F7X_RawImage SourceImage;
	FString LoadError;
	if (!LoadSourceImage(Source, SourceImage, LoadError))
	{
		Finish(false, LoadError);
		return;
	}

	const FString SourceName = !Source.DisplayName.IsEmpty()
		? Source.DisplayName
		: (Source.Texture ? Source.Texture->GetName() : FPaths::GetCleanFilename(Source.ImageFilePath));
	Log(FString::Printf(TEXT("源图 %s 已读取（%dx%d）。"), *SourceName, SourceImage.Width, SourceImage.Height));
	if (Request.bSkipAIStylization)
	{
		StylizedImage = MoveTemp(SourceImage);
		LocalStartSeconds = FPlatformTime::Seconds();
		AlignToTargetSize(StylizedImage);
		if (!PrepareDecalAlpha()) { return; }
		ApplySeamless();
		ContinueWithPBR();
		return;
	}
	if (Request.MaterialMode == E7X_AIMaterialMode::Decal
		&& Request.DecalOpacitySource == E7X_AIDecalOpacitySource::AutoBackground)
	{
		FString Description;
		if (_7X_AI_Image::ExtractDecalAlpha(SourceImage, Request.BackgroundTolerance, Description))
		{
			_7X_AI_Image::CompositeOnWhite(SourceImage);
			Log(TEXT("上传前去背景：") + Description);
		}
		else { Log(TEXT("上传前背景检测：") + Description); }
	}

	// 上传前先压到目标尺寸附近，省流量也避免接口超时；只缩小不放大。
	const int32 OriginalWidth = SourceImage.Width;
	const int32 OriginalHeight = SourceImage.Height;
	int32 SendWidth = OriginalWidth;
	int32 SendHeight = OriginalHeight;
	ClampImageToFit(SourceImage, TargetWidth, TargetHeight, SendWidth, SendHeight);
	if (SendWidth != OriginalWidth || SendHeight != OriginalHeight)
	{
		Log(FString::Printf(TEXT("源图超过目标尺寸，已缩放至 %dx%d 后发送。"), SendWidth, SendHeight));
	}

	TArray<uint8> SourcePNG;
	FString EncodeError;
	if (!_7X_AI_Image::EncodePNG(SourceImage, SourcePNG, EncodeError))
	{
		Finish(false, EncodeError);
		return;
	}

	Log(FString::Printf(TEXT("发送图生图请求：model=%s size=%s 源图=%d 字节"),
		*Request.Model, *Request.Size, SourcePNG.Num()));

	ReportProgress(0.15f, TEXT("AI 风格化中…"));
	BeginHeartbeat(0.15f, 0.5f, TEXT("AI 风格化中…"), 45.0f);

	TWeakPtr<F7X_AIStylizeRunner, ESPMode::ThreadSafe> WeakSelf = AsShared();
	RequestStartSeconds = FPlatformTime::Seconds();
	Client->RequestImageEdit(SourcePNG, Request.Prompt, Request.Model, Request.Size,
		[WeakSelf](const F7X_AI_ImageResult& ImageResult)
		{
			if (TSharedPtr<F7X_AIStylizeRunner, ESPMode::ThreadSafe> Self = WeakSelf.Pin())
			{
				Self->HandleStyleImageResponse(ImageResult);
			}
		}, Request.bFastGeneration);
}

bool F7X_AIStylizeRunner::LoadSourceImage(const F7X_AIStylizeSource& InSource,
	F7X_RawImage& OutImage, FString& OutError)
{
	if (InSource.Texture)
	{
		return _7X_AI_Image::ReadTextureToRaw(InSource.Texture, OutImage, OutError);
	}

	if (!InSource.ImageFilePath.IsEmpty())
	{
		return _7X_AI_Image::LoadImageFileToRaw(InSource.ImageFilePath, OutImage, OutError);
	}

	OutError = TEXT("未指定源图。");
	return false;
}

void F7X_AIStylizeRunner::AlignToTargetSize(F7X_RawImage& InOutImage)
{
	if (!InOutImage.IsValid() || !Request.bMatchRequestedSize)
	{
		return;
	}

	if (InOutImage.Width == TargetWidth && InOutImage.Height == TargetHeight)
	{
		return;
	}

	const int32 ReturnedWidth = InOutImage.Width;
	const int32 ReturnedHeight = InOutImage.Height;
	InOutImage = _7X_AI_Image::Resize(InOutImage, TargetWidth, TargetHeight);
	Log(FString::Printf(TEXT("模型返回 %dx%d，已对齐到请求的 %dx%d（放大不会增加细节）。"),
		ReturnedWidth, ReturnedHeight, TargetWidth, TargetHeight));
}

void F7X_AIStylizeRunner::BeginHeartbeat(float BaseProgress, float CeilingProgress,
	const FString& Status, float ExpectedSeconds)
{
	EndHeartbeat();

	HeartbeatBase = BaseProgress;
	HeartbeatCeiling = CeilingProgress;
	HeartbeatStatus = Status;
	HeartbeatExpectedSeconds = FMath::Max(5.0f, ExpectedSeconds);
	HeartbeatAccumulator = 0.0f;
	HeartbeatLastSecond = -1;
	HeartbeatStartSeconds = FPlatformTime::Seconds();

	TWeakPtr<F7X_AIStylizeRunner, ESPMode::ThreadSafe> WeakSelf = AsShared();
	HeartbeatHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateLambda([WeakSelf](float DeltaSeconds)
		{
			if (TSharedPtr<F7X_AIStylizeRunner, ESPMode::ThreadSafe> Self = WeakSelf.Pin())
			{
				return Self->TickHeartbeat(DeltaSeconds);
			}
			return false;
		}));
}

void F7X_AIStylizeRunner::EndHeartbeat()
{
	if (HeartbeatHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(HeartbeatHandle);
		HeartbeatHandle.Reset();
	}
}

bool F7X_AIStylizeRunner::TickHeartbeat(float DeltaSeconds)
{
	if (!bRunning)
	{
		return false;
	}

	HeartbeatAccumulator += DeltaSeconds;
	if (HeartbeatAccumulator < 0.2f)
	{
		return true;
	}
	HeartbeatAccumulator = 0.0f;

	const double Elapsed = FPlatformTime::Seconds() - HeartbeatStartSeconds;
	const int32 ElapsedSecond = FMath::FloorToInt(Elapsed);
	// 每秒只刷新一次，避免刷爆日志和界面重绘。
	if (ElapsedSecond == HeartbeatLastSecond)
	{
		return true;
	}
	HeartbeatLastSecond = ElapsedSecond;

	// 指数逼近：先快后慢，最多到上限的 95%，避免看起来已经完成却迟迟不结束。
	const float Ratio = static_cast<float>(1.0 - FMath::Exp(-Elapsed / HeartbeatExpectedSeconds));
	const float Progress = FMath::Lerp(HeartbeatBase, HeartbeatCeiling, Ratio * 0.95f);
	const FString Status = FString::Printf(TEXT("%s 已等待 %d 秒"), *HeartbeatStatus, ElapsedSecond);
	ReportProgress(Progress, Status);
	return true;
}

void F7X_AIStylizeRunner::Cancel()
{
	bCancelRequested = true;
	EndHeartbeat();
	if (Client.IsValid())
	{
		Client->Cancel();
	}
	if (bRunning)
	{
		Finish(false, TEXT("已取消。"));
	}
}

void F7X_AIStylizeRunner::HandleStyleImageResponse(const F7X_AI_ImageResult& ImageResult)
{
	EndHeartbeat();
	LocalStartSeconds = FPlatformTime::Seconds();
	Log(FString::Printf(TEXT("模型请求耗时 %.2f 秒。"), LocalStartSeconds - RequestStartSeconds));

	if (bCancelRequested)
	{
		return;
	}

	if (!ImageResult.bSuccess)
	{
		Finish(false, ImageResult.Error);
		return;
	}

	FString DecodeError;
	if (!_7X_AI_Image::DecodePNG(ImageResult.ImagePNG, StylizedImage, DecodeError))
	{
		Finish(false, DecodeError);
		return;
	}

	Log(FString::Printf(TEXT("风格化完成：%dx%d。"), StylizedImage.Width, StylizedImage.Height));
	AlignToTargetSize(StylizedImage);
	if (!PrepareDecalAlpha()) { return; }
	ApplySeamless();
	ReportProgress(0.55f, TEXT("生成 PBR 贴图…"));

	const bool bCraft = Request.StylePreset >= E7X_AIStylePreset::Embroidery && Request.StylePreset < E7X_AIStylePreset::Count;
	if (Request.PBRMode == E7X_AIPBRMode::AIImageAtlas && !bCraft)
	{
		RequestPBRAtlas();
		return;
	}
	if (bCraft && Request.PBRMode == E7X_AIPBRMode::AIImageAtlas)
	{
		Log(TEXT("工艺预设使用一致高度场生成 PBR，跳过额外付费图集请求。"));
	}

	ContinueWithPBR();
}

void F7X_AIStylizeRunner::RunFromStylizedImage(const F7X_AIStylizeSource& InSource,
	const F7X_AIStylizeRequest& InRequest, F7X_RawImage Stylized,
	const FOnProgress InOnProgress, const FOnLog InOnLog, const FOnDone InOnDone)
{
	if (bRunning)
	{
		if (InOnDone)
		{
			InOnDone(false, F7X_AIStylizeResult(), TEXT("已有生成任务正在进行。"));
		}
		return;
	}

	OnProgress = InOnProgress;
	OnLog = InOnLog;
	OnDone = InOnDone;

	Source = InSource;
	Request = InRequest;
	Result = F7X_AIStylizeResult();
	RunStartSeconds = FPlatformTime::Seconds();
	LocalStartSeconds = RunStartSeconds;
	RequestStartSeconds = 0.0;

	HeightImage.Reset();
	NormalImage.Reset();
	RoughnessImage.Reset();
	MetallicImage.Reset();
	AOImage.Reset();

	if (!Source.IsValid())
	{
		Finish(false, TEXT("未指定源图（离线入口用它来给输出资产命名）。"));
		return;
	}

	if (!Stylized.IsValid())
	{
		Finish(false, TEXT("传入的图片没有像素数据。"));
		return;
	}

	// 目标尺寸：与在线流程用同一套规则。
	int32 ParsedWidth = Request.RequestedWidth;
	int32 ParsedHeight = Request.RequestedHeight;
	if (ParsedWidth <= 0 || ParsedHeight <= 0)
	{
		ParseSizeString(Request.Size, ParsedWidth, ParsedHeight);
	}
	TargetWidth = FMath::Clamp(ParsedWidth, 64, 4096);
	TargetHeight = FMath::Clamp(ParsedHeight, 64, 4096);

	bRunning = true;
	bCancelRequested = false;

	StylizedImage = MoveTemp(Stylized);
	Log(FString::Printf(TEXT("离线处理：%dx%d（跳过 AI 风格化）。"), StylizedImage.Width, StylizedImage.Height));
	AlignToTargetSize(StylizedImage);

	if (!PrepareDecalAlpha()) { return; }
	ReportProgress(0.45f, TEXT("处理接缝…"));
	ApplySeamless();
	ContinueWithPBR();
}

bool F7X_AIStylizeRunner::PrepareDecalAlpha()
{
	if (Request.MaterialMode != E7X_AIMaterialMode::Decal
		|| Request.DecalOpacitySource != E7X_AIDecalOpacitySource::AutoBackground) { return true; }
	FString Description;
	if (!_7X_AI_Image::ExtractDecalAlpha(StylizedImage, Request.BackgroundTolerance, Description))
	{
		Finish(false, TEXT("自动去背景未能识别轮廓：") + Description);
		return false;
	}
	Log(Description);
	return true;
}

void F7X_AIStylizeRunner::ApplySeamless()
{
	if (Request.GenerationMode == E7X_AIGenerationMode::Original || Request.SeamlessStrength <= 0.0f)
	{
		return;
	}

	bool bWrapX = false;
	bool bWrapY = false;
	switch (Request.GenerationMode)
	{
	case E7X_AIGenerationMode::TileBoth:
		bWrapX = true;
		bWrapY = true;
		break;
	case E7X_AIGenerationMode::TileSingleAxis:
		bWrapX = (Request.TileAxis == E7X_AITileAxis::Horizontal);
		bWrapY = (Request.TileAxis == E7X_AITileAxis::Vertical);
		break;
	default:
		break;
	}

	const float HorizontalBefore = _7X_AI_Seamless::MeasureHorizontalSeam(StylizedImage);
	const float VerticalBefore = _7X_AI_Seamless::MeasureVerticalSeam(StylizedImage);

	StylizedImage = _7X_AI_Seamless::MakeSeamless(StylizedImage, bWrapX, bWrapY, Request.SeamlessStrength);

	// 落差是“相接的两列（行）平均差多少级颜色”，和相邻两列的正常起伏同一量纲，越小越无缝。
	if (bWrapX)
	{
		Log(FString::Printf(TEXT("左右接缝落差：%.1f -> %.1f（相邻两列的正常起伏约 %.1f）"),
			HorizontalBefore,
			_7X_AI_Seamless::MeasureHorizontalSeam(StylizedImage),
			_7X_AI_Seamless::MeasureHorizontalNeighbourStep(StylizedImage)));
	}
	if (bWrapY)
	{
		Log(FString::Printf(TEXT("上下接缝落差：%.1f -> %.1f（相邻两行的正常起伏约 %.1f）"),
			VerticalBefore,
			_7X_AI_Seamless::MeasureVerticalSeam(StylizedImage),
			_7X_AI_Seamless::MeasureVerticalNeighbourStep(StylizedImage)));
	}
}

void F7X_AIStylizeRunner::ContinueWithPBR()
{
	if (!_7X_AI_PBR::DeriveCraftMaps(StylizedImage, Request, HeightImage, NormalImage, RoughnessImage, MetallicImage, AOImage))
	{
		_7X_AI_PBR::DeriveFromBaseColor(StylizedImage, Request, NormalImage, RoughnessImage, MetallicImage, AOImage);
	}

	if (!NormalImage.IsValid() || !RoughnessImage.IsValid() || !MetallicImage.IsValid() || !AOImage.IsValid())
	{
		Finish(false, TEXT("PBR 贴图推导失败。"));
		return;
	}

	Log(TEXT("程序推导 PBR 完成（法线/粗糙度/金属度/AO）。"));
	ReportProgress(0.75f, TEXT("创建资产…"));
	CreateAssets();
}

void F7X_AIStylizeRunner::RequestPBRAtlas()
{
	TArray<uint8> StylizedPNG;
	FString EncodeError;
	if (!_7X_AI_Image::EncodePNG(StylizedImage, StylizedPNG, EncodeError))
	{
		Log(FString::Printf(TEXT("风格化结果编码失败：%s，回退程序推导。"), *EncodeError));
		ContinueWithPBR();
		return;
	}

	ReportProgress(0.6f, TEXT("AI 生成 PBR 图集…"));
	BeginHeartbeat(0.6f, 0.74f, TEXT("AI 生成 PBR 图集…"), 45.0f);

	TWeakPtr<F7X_AIStylizeRunner, ESPMode::ThreadSafe> WeakSelf = AsShared();
	Client->RequestImageEdit(StylizedPNG, Request.PBRAtlasPrompt, Request.Model, Request.Size,
		[WeakSelf](const F7X_AI_ImageResult& ImageResult)
		{
			if (TSharedPtr<F7X_AIStylizeRunner, ESPMode::ThreadSafe> Self = WeakSelf.Pin())
			{
				Self->HandleAtlasResponse(ImageResult);
			}
		});
}

void F7X_AIStylizeRunner::HandleAtlasResponse(const F7X_AI_ImageResult& ImageResult)
{
	EndHeartbeat();

	if (bCancelRequested)
	{
		return;
	}

	if (!ImageResult.bSuccess)
	{
		Log(FString::Printf(TEXT("PBR 图集请求失败：%s，回退程序推导。"), *ImageResult.Error));
		ContinueWithPBR();
		return;
	}

	F7X_RawImage AtlasImage;
	FString DecodeError;
	if (!_7X_AI_Image::DecodePNG(ImageResult.ImagePNG, AtlasImage, DecodeError))
	{
		Log(FString::Printf(TEXT("图集解码失败：%s，回退程序推导。"), *DecodeError));
		ContinueWithPBR();
		return;
	}

	HandleAtlasImage(AtlasImage);
}

void F7X_AIStylizeRunner::HandleAtlasImage(const F7X_RawImage& AtlasImage)
{
	F7X_RawImage AtlasNormal;
	F7X_RawImage AtlasRoughness;
	F7X_RawImage AtlasMetallic;
	F7X_RawImage AtlasAO;

	if (!_7X_AI_Image::SplitQuadrants(AtlasImage, AtlasNormal, AtlasRoughness, AtlasMetallic, AtlasAO))
	{
		Log(TEXT("图集切分失败，回退程序推导。"));
		ContinueWithPBR();
		return;
	}

	_7X_AI_PBR::NormalizeAtlasMaps(AtlasNormal, AtlasRoughness, AtlasMetallic, AtlasAO,
		StylizedImage.Width, StylizedImage.Height,
		NormalImage, RoughnessImage, MetallicImage, AOImage, &Request);

	Log(TEXT("PBR 图集切分完成。"));
	ReportProgress(0.75f, TEXT("创建资产…"));
	CreateAssets();
}

void F7X_AIStylizeRunner::CreateAssets()
{
	const FString Folder = _7X_AI_Assets::NormalizePackagePath(Request.OutputFolder);
	const FString BaseName = _7X_AI_Assets::MakeAssetBaseName(
		Request.AssetBaseName.IsEmpty() ? TEXT("AIStylize") : Request.AssetBaseName);
	FString Error;

	// 贴花材质的资产名多带 _Decal，和同一张图的表面材质互不覆盖。
	const bool bDecal = Request.MaterialMode == E7X_AIMaterialMode::Decal;
	const FString AssetSuffix = bDecal ? TEXT("_AIS_Decal") : TEXT("_AIS");
	const bool bCraft = Request.StylePreset >= E7X_AIStylePreset::Embroidery && Request.StylePreset < E7X_AIStylePreset::Count;
	if (bCraft && !HeightImage.IsValid())
	{
		// AI 图集入口也需要一致的高度/法线，普通程序推导入口已生成，无需重复计算。
		_7X_AI_PBR::DeriveCraftMaps(StylizedImage, Request, HeightImage, NormalImage, RoughnessImage, MetallicImage, AOImage);
	}
	if (bCraft)
	{
		Log(TEXT("工艺凹凸：轮廓/色块构建隆起高度，法线与 AO 使用同一高度场；针脚法线不依赖视差开关。"));
		// DBuffer 没有独立的 AO 输入。仅贴花将少量局部凹槽遮蔽写入颜色，避免工艺凹槽悬浮发白。
		if (bDecal)
		{
			for (int32 Index = 0; Index < StylizedImage.Pixels.Num(); ++Index)
			{
				FColor& Pixel = StylizedImage.Pixels[Index];
				const float Cavity = FMath::Lerp(1.0f, AOImage.Pixels[Index].R / 255.0f, 0.45f);
				Pixel.R = uint8(FMath::RoundToInt(Pixel.R * Cavity));
				Pixel.G = uint8(FMath::RoundToInt(Pixel.G * Cavity));
				Pixel.B = uint8(FMath::RoundToInt(Pixel.B * Cavity));
			}
		}
	}
	else
	{
		HeightImage = _7X_AI_Image::ToGrayscale(StylizedImage);
		for (int32 Index = 0; Index < HeightImage.Pixels.Num(); ++Index)
		{
			const uint8 Value = uint8(FMath::RoundToInt(HeightImage.Pixels[Index].R * StylizedImage.Pixels[Index].A / 255.0f));
			HeightImage.Pixels[Index] = FColor(Value, Value, Value, 255);
		}
	}

	// 贴图寻址：需要平铺的方向用 Wrap（重复），不衔接的方向用 Clamp（边缘拉长，不出硬缝）。
	TextureAddress AddressX = TA_Clamp;
	TextureAddress AddressY = TA_Clamp;
	switch (Request.GenerationMode)
	{
	case E7X_AIGenerationMode::TileBoth:
		AddressX = TA_Wrap;
		AddressY = TA_Wrap;
		break;
	case E7X_AIGenerationMode::TileSingleAxis:
		if (Request.TileAxis == E7X_AITileAxis::Horizontal)
		{
			AddressX = TA_Wrap;
		}
		else
		{
			AddressY = TA_Wrap;
		}
		break;
	default:
		break;
	}

	UTexture2D* BaseColorTexture = _7X_AI_Assets::CreateTextureAsset(
		Folder, FString::Printf(TEXT("T_%s%s_BaseColor"), *BaseName, *AssetSuffix), StylizedImage,
		E7X_AITextureUsage::BaseColor, Request.bOverwriteExisting, Error, AddressX, AddressY);
	if (!BaseColorTexture)
	{
		Finish(false, Error);
		return;
	}

	UTexture2D* NormalTexture = _7X_AI_Assets::CreateTextureAsset(
		Folder, FString::Printf(TEXT("T_%s%s_Normal"), *BaseName, *AssetSuffix), NormalImage,
		E7X_AITextureUsage::Normal, Request.bOverwriteExisting, Error, AddressX, AddressY);
	if (!NormalTexture)
	{
		Finish(false, Error);
		return;
	}

	UTexture2D* RoughnessTexture = _7X_AI_Assets::CreateTextureAsset(
		Folder, FString::Printf(TEXT("T_%s%s_Roughness"), *BaseName, *AssetSuffix), RoughnessImage,
		E7X_AITextureUsage::Mask, Request.bOverwriteExisting, Error, AddressX, AddressY);
	if (!RoughnessTexture)
	{
		Finish(false, Error);
		return;
	}

	// 贴花材质用不到金属度和 AO（延迟贴花不支持这两个通道），这两张图不再生成，免得占空间。
	UTexture2D* MetallicTexture = nullptr;
	UTexture2D* AOTexture = nullptr;
	if (!bDecal)
	{
		MetallicTexture = _7X_AI_Assets::CreateTextureAsset(
			Folder, FString::Printf(TEXT("T_%s%s_Metallic"), *BaseName, *AssetSuffix), MetallicImage,
			E7X_AITextureUsage::Mask, Request.bOverwriteExisting, Error, AddressX, AddressY);
		if (!MetallicTexture)
		{
			Finish(false, Error);
			return;
		}

		AOTexture = _7X_AI_Assets::CreateTextureAsset(
			Folder, FString::Printf(TEXT("T_%s%s_AO"), *BaseName, *AssetSuffix), AOImage,
			E7X_AITextureUsage::Mask, Request.bOverwriteExisting, Error, AddressX, AddressY);
		if (!AOTexture)
		{
			Finish(false, Error);
			return;
		}
	}

	UTexture2D* HeightTexture = _7X_AI_Assets::CreateTextureAsset(
		Folder, FString::Printf(TEXT("T_%s%s_Height"), *BaseName, *AssetSuffix), HeightImage,
		E7X_AITextureUsage::Mask, Request.bOverwriteExisting, Error, AddressX, AddressY);
	if (!HeightTexture) { Finish(false, Error); return; }
	Result.HeightTexturePath = HeightTexture->GetPathName();
	UTexture2D* Textures[] = { BaseColorTexture, NormalTexture, RoughnessTexture, MetallicTexture, AOTexture, HeightTexture };
	for (UTexture2D* Texture : Textures)
	{
		if (Texture && !_7X_AI_Assets::SaveAssetPackage(Texture, Error))
		{
			Log(FString::Printf(TEXT("贴图保存警告：%s"), *Error));
		}
	}

	Result.BaseColorTexturePath = BaseColorTexture->GetPathName();
	Result.NormalTexturePath = NormalTexture->GetPathName();
	Result.RoughnessTexturePath = RoughnessTexture->GetPathName();
	if (MetallicTexture)
	{
		Result.MetallicTexturePath = MetallicTexture->GetPathName();
	}
	if (AOTexture)
	{
		Result.AOTexturePath = AOTexture->GetPathName();
	}

	UMaterial* Material = nullptr;
	if (Request.bCreateMaterial)
	{
		// 贴花默认按“图片 Alpha”取不透明度时，只有出图真的带 Alpha 才用得上；
		// 模型通常给的是不透明的图，这时自动改成按亮度（深色不透明），并在日志里说明。
		E7X_AIDecalOpacitySource OpacitySource = Request.DecalOpacitySource;
		if (OpacitySource == E7X_AIDecalOpacitySource::AutoBackground)
		{
			OpacitySource = E7X_AIDecalOpacitySource::ImageAlpha;
		}
		if (bDecal
			&& Request.DecalOpacitySource != E7X_AIDecalOpacitySource::AutoBackground
			&& OpacitySource == E7X_AIDecalOpacitySource::ImageAlpha
			&& !_7X_AI_Seamless::HasMeaningfulAlpha(StylizedImage))
		{
			OpacitySource = E7X_AIDecalOpacitySource::LuminanceDark;
			Log(TEXT("出图没有可用的 Alpha，贴花不透明度改为按亮度（深色部分不透明）。"));
		}

		if (bDecal)
		{
			Material = _7X_AI_Assets::CreateDecalMaterialAsset(
				Folder, FString::Printf(TEXT("M_%s%s"), *BaseName, *AssetSuffix),
				BaseColorTexture, NormalTexture, RoughnessTexture,
				OpacitySource, Request.bOverwriteExisting, Error, HeightTexture, &Request);
		}
		else
		{
			Material = _7X_AI_Assets::CreateMaterialAsset(
				Folder, FString::Printf(TEXT("M_%s%s"), *BaseName, *AssetSuffix),
				BaseColorTexture, NormalTexture, RoughnessTexture, MetallicTexture, AOTexture,
				Request.bOverwriteExisting, Error, HeightTexture, &Request);
		}

		if (!Material)
		{
			Finish(false, Error);
			return;
		}

		if (!_7X_AI_Assets::SaveAssetPackage(Material, Error))
		{
			Log(FString::Printf(TEXT("材质保存警告：%s"), *Error));
		}

		Result.MaterialPath = Material->GetPathName();

		if (Request.bCreateMaterialInstance)
		{
			FString InstanceError;
			UMaterialInstanceConstant* Instance = _7X_AI_Assets::CreateMaterialInstanceAsset(
				Folder, FString::Printf(TEXT("MI_%s%s"), *BaseName, *AssetSuffix), Material,
				Request.bOverwriteExisting, InstanceError);

			if (Instance)
			{
				if (!_7X_AI_Assets::SaveAssetPackage(Instance, Error))
				{
					Log(FString::Printf(TEXT("材质实例保存警告：%s"), *Error));
				}
				Result.MaterialInstancePath = Instance->GetPathName();
			}
			else
			{
				Log(FString::Printf(TEXT("材质实例未生成：%s"), *InstanceError));
			}
		}
	}

	if (Request.bExportLocalPNG)
	{
		Result.LocalExportFolder = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("7X_AIStylize"), BaseName);

		struct FPngJob
		{
			const F7X_RawImage* Image;
			const TCHAR* Suffix;
		};

		const FPngJob Jobs[] =
		{
			{ &StylizedImage, TEXT("BaseColor") },
			{ &NormalImage, TEXT("Normal") },
			{ &RoughnessImage, TEXT("Roughness") },
			{ &MetallicImage, TEXT("Metallic") },
			{ &AOImage, TEXT("AO") },
			{ &HeightImage, TEXT("Height") }
		};

		// 表面材质的 PNG 文件名保持不变；贴花只有三张图，文件名带 _Decal 区分。
		const TCHAR* FileSuffix = bDecal ? TEXT("_Decal") : TEXT("");

		for (const FPngJob& Job : Jobs)
		{
			if (bDecal && (Job.Image == &MetallicImage || Job.Image == &AOImage))
			{
				continue;
			}
			if (!Job.Image->IsValid())
			{
				continue;
			}

			const FString FilePath = FPaths::Combine(Result.LocalExportFolder,
				FString::Printf(TEXT("%s%s_%s.png"), *BaseName, FileSuffix, Job.Suffix));

			FString SaveError;
			if (!_7X_AI_Image::SavePNGToDisk(*Job.Image, FilePath, SaveError))
			{
				Log(FString::Printf(TEXT("PNG 保存失败：%s"), *SaveError));
			}
		}

		Log(FString::Printf(TEXT("PNG 已输出到：%s"), *Result.LocalExportFolder));
	}

	for (UTexture2D* Texture : Textures)
	{
		if (Texture)
		{
			Log(FString::Printf(TEXT("贴图资产：%s"), *Texture->GetPathName()));
		}
	}

	if (Material)
	{
		Log(FString::Printf(TEXT("材质资产：%s"), *Material->GetPathName()));

		if (!Result.MaterialInstancePath.IsEmpty())
		{
			Log(FString::Printf(TEXT("材质实例：%s（在实例上调参数，主材质不建议改）"), *Result.MaterialInstancePath));
		}

		if (Request.bOpenMaterial && GEditor)
		{
			if (UAssetEditorSubsystem* AssetEditor = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
			{
				// 有实例时打开实例，调参更符合 Fab 材质的用法。
				UObject* ToOpen = Material;
				if (UMaterialInstanceConstant* Instance = FindObject<UMaterialInstanceConstant>(nullptr, *Result.MaterialInstancePath))
				{
					ToOpen = Instance;
				}
				AssetEditor->OpenEditorForAsset(ToOpen);
			}
		}
	}

	FString CompletionMessage;
	if (!Result.MaterialPath.IsEmpty())
	{
		// Printf 的格式串必须是字面量，所以两种材质模式分开写。
		CompletionMessage = bDecal
			? FString::Printf(TEXT("完成：已生成贴花材质 %s"), *Result.MaterialPath)
			: FString::Printf(TEXT("完成：已生成材质 %s"), *Result.MaterialPath);
	}
	else
	{
		CompletionMessage = bDecal ? TEXT("完成：已生成贴花贴图。") : TEXT("完成：已生成 PBR 贴图。");
	}
	Finish(true, CompletionMessage);
}

void F7X_AIStylizeRunner::Finish(bool bSuccess, const FString& Message)
{
	EndHeartbeat();
	bRunning = false;
	Result.bSuccess = bSuccess;
	Result.ErrorMessage = bSuccess ? FString() : Message;
	if (RunStartSeconds > 0.0)
	{
		const double Now = FPlatformTime::Seconds();
		Log(FString::Printf(TEXT("本次总耗时 %.2f 秒，本地处理 %.2f 秒。"), Now - RunStartSeconds,
			LocalStartSeconds > 0.0 ? Now - LocalStartSeconds : 0.0));
	}

	ReportProgress(bSuccess ? 1.0f : 0.0f, Message);
	Log(Message);

	if (OnDone)
	{
		FOnDone Callback = OnDone;
		OnDone = nullptr;
		Callback(bSuccess, Result, Message);
	}
}

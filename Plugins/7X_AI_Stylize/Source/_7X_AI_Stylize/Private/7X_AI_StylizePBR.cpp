#include "7X_AI_StylizePBR.h"
#include "7X_AI_StylizeSeamless.h"

namespace
{
	/** 环形取样用的下标：负数和越界值都绕回另一端。 */
	int32 WrapIndex(int32 Index, int32 Size)
	{
		Index %= Size;
		return Index < 0 ? Index + Size : Index;
	}

	/**
	 * 哪些方向需要按环形取样。
	 * 连续模式下基础色在边缘处是环形连续的；如果模糊和梯度仍在边缘“夹紧”取样，
	 * 法线和 AO 在首尾相接处就会再出现一条落差，等于无缝化白做。
	 */
	void ResolveWrap(const F7X_AIStylizeRequest& Request, bool& bOutWrapX, bool& bOutWrapY)
	{
		bOutWrapX = false;
		bOutWrapY = false;
		switch (Request.GenerationMode)
		{
		case E7X_AIGenerationMode::TileBoth:
			bOutWrapX = true;
			bOutWrapY = true;
			break;
		case E7X_AIGenerationMode::TileSingleAxis:
			bOutWrapX = (Request.TileAxis == E7X_AITileAxis::Horizontal);
			bOutWrapY = (Request.TileAxis == E7X_AITileAxis::Vertical);
			break;
		case E7X_AIGenerationMode::Original:
		default:
			break;
		}
	}

	/** 可分离盒式模糊（滑动窗口，O(N)），用于提取低频高度与凹腔。bWrapX / bWrapY 为真时该方向环形取样。 */
	TArray<float> BoxBlur(const TArray<float>& InValues, int32 Width, int32 Height, int32 Radius, bool bWrapX, bool bWrapY)
	{
		Radius = FMath::Max(1, Radius);
		const float Norm = 1.0f / static_cast<float>(Radius * 2 + 1);

		TArray<float> Temp;
		Temp.SetNumUninitialized(InValues.Num());
		TArray<float> Out;
		Out.SetNumUninitialized(InValues.Num());

		// 水平方向滑动窗口
		for (int32 Y = 0; Y < Height; ++Y)
		{
			const int32 RowOffset = Y * Width;

			float Sum = 0.0f;
			for (int32 Offset = -Radius; Offset <= Radius; ++Offset)
			{
				const int32 SampleX = bWrapX ? WrapIndex(Offset, Width) : FMath::Clamp(Offset, 0, Width - 1);
				Sum += InValues[RowOffset + SampleX];
			}

			for (int32 X = 0; X < Width; ++X)
			{
				Temp[RowOffset + X] = Sum * Norm;

				const int32 AddX = bWrapX ? WrapIndex(X + Radius + 1, Width) : FMath::Clamp(X + Radius + 1, 0, Width - 1);
				const int32 SubX = bWrapX ? WrapIndex(X - Radius, Width) : FMath::Clamp(X - Radius, 0, Width - 1);
				Sum += InValues[RowOffset + AddX] - InValues[RowOffset + SubX];
			}
		}

		// 垂直方向滑动窗口
		for (int32 X = 0; X < Width; ++X)
		{
			float Sum = 0.0f;
			for (int32 Offset = -Radius; Offset <= Radius; ++Offset)
			{
				const int32 SampleY = bWrapY ? WrapIndex(Offset, Height) : FMath::Clamp(Offset, 0, Height - 1);
				Sum += Temp[SampleY * Width + X];
			}

			for (int32 Y = 0; Y < Height; ++Y)
			{
				Out[Y * Width + X] = Sum * Norm;

				const int32 AddY = bWrapY ? WrapIndex(Y + Radius + 1, Height) : FMath::Clamp(Y + Radius + 1, 0, Height - 1);
				const int32 SubY = bWrapY ? WrapIndex(Y - Radius, Height) : FMath::Clamp(Y - Radius, 0, Height - 1);
				Sum += Temp[AddY * Width + X] - Temp[SubY * Width + X];
			}
		}

		return Out;
	}

	float SrgbToLinear(float Value)
	{
		return Value <= 0.04045f ? Value / 12.92f : FMath::Pow((Value + 0.055f) / 1.055f, 2.4f);
	}
}

namespace _7X_AI_PBR
{

bool DeriveCraftMaps(const F7X_RawImage& BaseColor, const F7X_AIStylizeRequest& Request,
	F7X_RawImage& OutHeight, F7X_RawImage& OutNormal, F7X_RawImage& OutRoughness,
	F7X_RawImage& OutMetallic, F7X_RawImage& OutAO)
{
	const auto Preset = Request.StylePreset;
	if (!BaseColor.IsValid() || Preset < E7X_AIStylePreset::Embroidery || Preset >= E7X_AIStylePreset::Count)
	{
		return false;
	}
	const int32 W = BaseColor.Width, H = BaseColor.Height, N = W * H;
	bool WrapX, WrapY;
	ResolveWrap(Request, WrapX, WrapY);
	auto Index = [&](int32 X, int32 Y)
	{
		return (WrapY ? WrapIndex(Y, H) : FMath::Clamp(Y, 0, H - 1)) * W
			+ (WrapX ? WrapIndex(X, W) : FMath::Clamp(X, 0, W - 1));
	};
	TArray<float> Luma, Alpha;
	Luma.SetNumUninitialized(N);
	Alpha.SetNumUninitialized(N);
	for (int32 I = 0; I < N; ++I)
	{
		Alpha[I] = BaseColor.Pixels[I].A / 255.0f;
		// 透明像素的 RGB 不得影响轮廓内的高度。后面用加权均值恢复颜色。
		Luma[I] = _7X_AI_Image::GetLuminance(BaseColor.Pixels[I]) * Alpha[I];
	}
	const int32 SmoothRadius = FMath::Clamp(FMath::Min(W, H) / 384, 1, 6);
	TArray<float> Smooth = BoxBlur(Luma, W, H, SmoothRadius, WrapX, WrapY);
	const auto SmoothAlpha = BoxBlur(Alpha, W, H, SmoothRadius, WrapX, WrapY);
	for (int32 I = 0; I < N; ++I) { Smooth[I] /= FMath::Max(0.001f, SmoothAlpha[I]); }
	// 两张距离场分别定义主体的圆润外缘和色块的隆起。深色线不是“负高度”。
	TArray<float> Silhouette, Region;
	Silhouette.Init(float(FMath::Max(W, H)), N);
	Region = Silhouette;
	for (int32 Y = 0; Y < H; ++Y)
	{
		for (int32 X = 0; X < W; ++X)
		{
			const int32 I = Y * W + X;
			const bool Edge = Alpha[I] < 0.5f;
			if (Edge) { Silhouette[I] = Region[I] = 0.0f; continue; }
			const int32 Neighbours[] = {Index(X - 1, Y), Index(X + 1, Y), Index(X, Y - 1), Index(X, Y + 1)};
			for (int32 J : Neighbours)
			{
				if (Alpha[J] < 0.5f) { Silhouette[I] = Region[I] = 0.0f; }
				if (FMath::Abs(Smooth[I] - Smooth[J]) > 0.055f) { Region[I] = 0.0f; }
			}
		}
	}
	auto DistanceTransform = [&](TArray<float>& Field)
	{
		// 第二轮让 Wrap 方向越过边界的距离继续传播。复杂度 O(N)。
		for (int32 Pass = 0; Pass < (WrapX || WrapY ? 2 : 1); ++Pass)
		{
			for (int32 Y = 0; Y < H; ++Y)
				for (int32 X = 0; X < W; ++X)
				{
					float& D = Field[Y * W + X];
					D = FMath::Min(D, FMath::Min(Field[Index(X - 1, Y)], Field[Index(X, Y - 1)]) + 1.0f);
					D = FMath::Min(D, FMath::Min(Field[Index(X - 1, Y - 1)], Field[Index(X + 1, Y - 1)]) + 1.414214f);
				}
			for (int32 Y = H - 1; Y >= 0; --Y)
				for (int32 X = W - 1; X >= 0; --X)
				{
					float& D = Field[Y * W + X];
					D = FMath::Min(D, FMath::Min(Field[Index(X + 1, Y)], Field[Index(X, Y + 1)]) + 1.0f);
					D = FMath::Min(D, FMath::Min(Field[Index(X + 1, Y + 1)], Field[Index(X - 1, Y + 1)]) + 1.414214f);
				}
		}
	};
	DistanceTransform(Silhouette);
	DistanceTransform(Region);
	const float Bevel = FMath::Max(2.0f, FMath::Min(W, H) * 0.012f);
	TArray<float> Heights;
	Heights.SetNumUninitialized(N);
	for (int32 I = 0; I < N; ++I)
	{
		const float Puff = FMath::Sqrt(FMath::Clamp(Region[I] / (Bevel * 2.0f), 0.0f, 1.0f));
		const float Rim = FMath::SmoothStep(0.0f, Bevel, Silhouette[I] + 0.5f);
		float Value = 0.2f + Puff * 0.6f;
		switch (Preset)
		{
		case E7X_AIStylePreset::Embroidery:
			// 绣片有整体厚度，深色包边/轮廓线也向上隆起；细针脚由材质实时法线补充。
			Value = 0.5f + Puff * 0.18f + (1.0f - Smooth[I]) * 0.28f;
			break;
		case E7X_AIStylePreset::Relief: Value = 0.18f + Puff * 0.68f; break;
		case E7X_AIStylePreset::Lacquer: Value = 0.22f + Puff * 0.55f + Smooth[I] * 0.08f; break;
		case E7X_AIStylePreset::GildedEmboss: Value = 0.18f + Puff * 0.61f + Smooth[I] * 0.06f; break;
		case E7X_AIStylePreset::LayeredPaper:
		{
			const float Layers = FMath::Clamp(FMath::RoundToFloat(Request.PaperLayerCount), 2.0f, 32.0f);
			Value = 0.18f + FMath::FloorToFloat(FMath::Clamp(Smooth[I], 0.0f, 0.999f) * Layers) / Layers * 0.7f;
			break;
		}
		default: break;
		}
		Heights[I] = FMath::Clamp(Value * Rim * Alpha[I], 0.0f, 1.0f);
	}
	// 纸层保留台阶，只给截面约一个像素的倒角。其它工艺同样抑制单像素尖峰。
	Heights = BoxBlur(Heights, W, H, 1, WrapX, WrapY);
	for (int32 I = 0; I < N; ++I) { if (Alpha[I] == 0.0f) { Heights[I] = 0.0f; } }
	OutHeight = _7X_AI_Image::MakeMaskImage(W, H, Heights);
	if (WrapX || WrapY)
	{
		OutHeight = _7X_AI_Seamless::MakeSeamless(OutHeight, WrapX, WrapY, Request.SeamlessStrength);
		for (int32 I = 0; I < N; ++I) { Heights[I] = OutHeight.Pixels[I].R / 255.0f; }
	}
	const auto Coarse = BoxBlur(Heights, W, H, FMath::Clamp(FMath::Min(W, H) / 48, 2, 40), WrapX, WrapY);
	TArray<FVector3f> Normals;
	TArray<float> Roughness, Metallic, AO;
	Normals.SetNumUninitialized(N); Roughness.SetNumUninitialized(N); Metallic.SetNumUninitialized(N); AO.SetNumUninitialized(N);
	// 归一化 UV 高度的法线随输出尺寸补偿，1K 与 4K 的宏观厚度一致。
	const float Strength = FMath::Max(0.0f, Request.NormalStrength) * FMath::Min(W, H) * 0.018f;
	for (int32 Y = 0; Y < H; ++Y)
	{
		for (int32 X = 0; X < W; ++X)
		{
			const int32 I = Y * W + X;
			const float DX = Heights[Index(X + 1, Y)] - Heights[Index(X - 1, Y)];
			const float DY = Heights[Index(X, Y + 1)] - Heights[Index(X, Y - 1)];
			Normals[I] = Alpha[I] < 0.01f ? FVector3f(0, 0, 1) : FVector3f(-DX * Strength, DY * Strength, 1).GetSafeNormal();
			const float Cavity = FMath::Max(0.0f, Coarse[I] - Heights[I]);
			AO[I] = Alpha[I] < 0.01f ? 1.0f : FMath::Clamp(1.0f - Cavity * Request.AOStrength * 3.5f, 0.2f, 1.0f);
			Roughness[I] = FMath::Clamp(Request.RoughnessBase + Cavity * 0.25f
				+ (0.5f - Smooth[I]) * Request.RoughnessContrast * 0.12f, 0.04f, 1.0f);
			Metallic[I] = FMath::Clamp(Request.Metallic, 0.0f, 1.0f) * Alpha[I];
		}
	}
	OutNormal = _7X_AI_Image::MakeNormalImage(W, H, Normals);
	OutRoughness = _7X_AI_Image::MakeMaskImage(W, H, Roughness);
	OutMetallic = _7X_AI_Image::MakeMaskImage(W, H, Metallic);
	OutAO = _7X_AI_Image::MakeMaskImage(W, H, AO);
	return true;
}

void DeriveFromBaseColor(const F7X_RawImage& BaseColor, const F7X_AIStylizeRequest& Request,
	F7X_RawImage& OutNormal, F7X_RawImage& OutRoughness,
	F7X_RawImage& OutMetallic, F7X_RawImage& OutAO)
{
	if (!BaseColor.IsValid())
	{
		return;
	}

	const int32 Width = BaseColor.Width;
	const int32 Height = BaseColor.Height;
	const int32 PixelCount = Width * Height;
	bool bWrapX = false;
	bool bWrapY = false;
	ResolveWrap(Request, bWrapX, bWrapY);

	TArray<float> Luminance;
	Luminance.SetNumUninitialized(PixelCount);
	for (int32 Index = 0; Index < PixelCount; ++Index)
	{
		Luminance[Index] = _7X_AI_Image::GetLuminance(BaseColor.Pixels[Index]);
	}

	const TArray<float> HeightFine = BoxBlur(Luminance, Width, Height, FMath::Clamp(Width / 256, 1, 3), bWrapX, bWrapY);
	const TArray<float> HeightCoarse = BoxBlur(Luminance, Width, Height, FMath::Clamp(Width / 40, 4, 28), bWrapX, bWrapY);

	// 法线：由高度场求梯度，压缩到 1 个像素的有限差分，避免高频噪点。
	const float NormalScale = FMath::Max(0.0f, Request.NormalStrength) * 12.0f;
	TArray<FVector3f> Normals;
	Normals.SetNumUninitialized(PixelCount);
	for (int32 Y = 0; Y < Height; ++Y)
	{
		const int32 RowBelow = (bWrapY ? WrapIndex(Y + 1, Height) : FMath::Min(Y + 1, Height - 1)) * Width;
		const int32 RowAbove = (bWrapY ? WrapIndex(Y - 1, Height) : FMath::Max(Y - 1, 0)) * Width;
		const int32 RowOffset = Y * Width;
		for (int32 X = 0; X < Width; ++X)
		{
			const int32 XRight = bWrapX ? WrapIndex(X + 1, Width) : FMath::Min(X + 1, Width - 1);
			const int32 XLeft = bWrapX ? WrapIndex(X - 1, Width) : FMath::Max(X - 1, 0);

			const float dX = HeightFine[RowOffset + XRight] - HeightFine[RowOffset + XLeft];
			// 图像 V 轴向下，UE 切线空间绿色通道向上，因此 Y 分量取正向偏移。
			const float dY = HeightFine[RowBelow + X] - HeightFine[RowAbove + X];

			FVector3f Normal(-dX * NormalScale, dY * NormalScale, 1.0f);
			Normal.Normalize();
			Normals[RowOffset + X] = Normal;
		}
	}
	OutNormal = _7X_AI_Image::MakeNormalImage(Width, Height, Normals);

	// 粗糙度：亮部（高光区）更光滑，暗部更粗糙。
	TArray<float> Roughness;
	Roughness.SetNumUninitialized(PixelCount);
	for (int32 Index = 0; Index < PixelCount; ++Index)
	{
		const float Delta = (Luminance[Index] - 0.5f) * Request.RoughnessContrast * 1.5f;
		Roughness[Index] = FMath::Clamp(Request.RoughnessBase - Delta, 0.05f, 1.0f);
	}
	OutRoughness = _7X_AI_Image::MakeMaskImage(Width, Height, Roughness);

	// 金属度：暗部与低饱和区域更容易被识别为金属，由全局金属度控制强度。
	TArray<float> Metallic;
	Metallic.SetNumUninitialized(PixelCount);
	for (int32 Index = 0; Index < PixelCount; ++Index)
	{
		const float DarkFactor = FMath::Clamp((0.72f - Luminance[Index]) * 1.8f, 0.0f, 1.0f);
		const float DesatFactor = 1.0f - FMath::Clamp(_7X_AI_Image::GetSaturation(BaseColor.Pixels[Index]) * 1.2f, 0.0f, 1.0f);
		Metallic[Index] = FMath::Clamp(Request.Metallic * DarkFactor * FMath::Lerp(0.75f, 1.0f, DesatFactor), 0.0f, 1.0f);
		if (Request.StylePreset == E7X_AIStylePreset::GildedEmboss)
		{
			Metallic[Index] = FMath::Clamp(Request.Metallic, 0.0f, 1.0f);
		}
	}
	OutMetallic = _7X_AI_Image::MakeMaskImage(Width, Height, Metallic);

	// AO：低频减细频得到凹腔，凹腔越深越暗。
	TArray<float> AO;
	AO.SetNumUninitialized(PixelCount);
	for (int32 Index = 0; Index < PixelCount; ++Index)
	{
		const float Cavity = FMath::Max(0.0f, HeightCoarse[Index] - HeightFine[Index]);
		const float Occlusion = FMath::Clamp(Cavity * Request.AOStrength * 4.0f, 0.0f, 1.0f);
		const float Lighting = FMath::Lerp(1.0f, Luminance[Index], 0.12f);
		AO[Index] = FMath::Clamp((1.0f - Occlusion) * Lighting, 0.0f, 1.0f);
	}
	OutAO = _7X_AI_Image::MakeMaskImage(Width, Height, AO);
}

void NormalizeAtlasMaps(const F7X_RawImage& InAtlasNormal, const F7X_RawImage& InAtlasRoughness,
	const F7X_RawImage& InAtlasMetallic, const F7X_RawImage& InAtlasAO,
	int32 TargetWidth, int32 TargetHeight,
	F7X_RawImage& OutNormal, F7X_RawImage& OutRoughness,
	F7X_RawImage& OutMetallic, F7X_RawImage& OutAO,
	const F7X_AIStylizeRequest* Request)
{
	TargetWidth = FMath::Max(4, TargetWidth);
	TargetHeight = FMath::Max(4, TargetHeight);

	const F7X_RawImage NormalSource = _7X_AI_Image::Resize(InAtlasNormal, TargetWidth, TargetHeight);
	OutNormal = NormalSource;
	if (OutNormal.IsValid())
	{
		// AI 输出是 sRGB 编码的法线，需要反 gamma 后再归一化，避免法线整体偏亮导致光照扁平。
		for (FColor& Pixel : OutNormal.Pixels)
		{
			const float R = SrgbToLinear(Pixel.R / 255.0f) * 2.0f - 1.0f;
			const float G = SrgbToLinear(Pixel.G / 255.0f) * 2.0f - 1.0f;
			const float B = SrgbToLinear(Pixel.B / 255.0f) * 2.0f - 1.0f;

			FVector3f Normal(R, G, B);
			if (Normal.SizeSquared() < KINDA_SMALL_NUMBER)
			{
				Normal = FVector3f(0.0f, 0.0f, 1.0f);
			}
			Normal.Normalize();

			Pixel = FColor(
				static_cast<uint8>(FMath::Clamp(Normal.X * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f + 0.5f),
				static_cast<uint8>(FMath::Clamp(Normal.Y * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f + 0.5f),
				static_cast<uint8>(FMath::Clamp(Normal.Z * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f + 0.5f),
				255);
		}
	}

	OutRoughness = _7X_AI_Image::ToGrayscale(_7X_AI_Image::Resize(InAtlasRoughness, TargetWidth, TargetHeight));
	OutMetallic = _7X_AI_Image::ToGrayscale(_7X_AI_Image::Resize(InAtlasMetallic, TargetWidth, TargetHeight));
	OutAO = _7X_AI_Image::ToGrayscale(_7X_AI_Image::Resize(InAtlasAO, TargetWidth, TargetHeight));
	if (Request && Request->GenerationMode != E7X_AIGenerationMode::Original && Request->SeamlessStrength > 0.0f)
	{
		bool bWrapX = false;
		bool bWrapY = false;
		ResolveWrap(*Request, bWrapX, bWrapY);
		for (F7X_RawImage* Map : { &OutNormal, &OutRoughness, &OutMetallic, &OutAO })
		{
			*Map = _7X_AI_Seamless::MakeSeamless(*Map, bWrapX, bWrapY, Request->SeamlessStrength);
		}
		// 法线融合后重新归一化，不能把 RGB 均值直接当作单位向量。
		for (FColor& Pixel : OutNormal.Pixels)
		{
			FVector3f Normal(Pixel.R / 127.5f - 1.0f, Pixel.G / 127.5f - 1.0f, Pixel.B / 127.5f - 1.0f);
			Normal = Normal.GetSafeNormal(SMALL_NUMBER, FVector3f(0.0f, 0.0f, 1.0f));
			Pixel = FColor(
				uint8(FMath::Clamp(FMath::RoundToInt((Normal.X * 0.5f + 0.5f) * 255.0f), 0, 255)),
				uint8(FMath::Clamp(FMath::RoundToInt((Normal.Y * 0.5f + 0.5f) * 255.0f), 0, 255)),
				uint8(FMath::Clamp(FMath::RoundToInt((Normal.Z * 0.5f + 0.5f) * 255.0f), 0, 255)), 255);
		}
	}
}

}

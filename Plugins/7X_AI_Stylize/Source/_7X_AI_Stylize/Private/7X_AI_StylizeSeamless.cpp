#include "7X_AI_StylizeSeamless.h"

namespace
{
	/** 两个像素 RGB 三通道的平均绝对差（0~255）。Alpha 不参与：它主要用来衡量颜色接缝。 */
	float ChannelDifference(const FColor& A, const FColor& B)
	{
		const float Total = static_cast<float>(
			FMath::Abs(static_cast<int32>(A.R) - static_cast<int32>(B.R))
			+ FMath::Abs(static_cast<int32>(A.G) - static_cast<int32>(B.G))
			+ FMath::Abs(static_cast<int32>(A.B) - static_cast<int32>(B.B)));
		return Total / 3.0f;
	}

	FColor BlendColor(const FColor& A, const FColor& B, float Alpha)
	{
		auto Blend = [Alpha](uint8 ValueA, uint8 ValueB) -> uint8
		{
			const float Value = FMath::Lerp(static_cast<float>(ValueA), static_cast<float>(ValueB), Alpha);
			return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Value), 0, 255));
		};
		return FColor(Blend(A.R, B.R), Blend(A.G, B.G), Blend(A.B, B.B), Blend(A.A, B.A));
	}

	/** 首尾像素取共同均值，使用平滑权重在两侧过渡带内衰减修正量。支持奇数与非正方形。 */
	F7X_RawImage HealWrapAxis(const F7X_RawImage& Source, bool bHorizontal, float Strength)
	{
		const int32 Length = bHorizontal ? Source.Width : Source.Height;
		const int32 Lines = bHorizontal ? Source.Height : Source.Width;
		const int32 Band = FMath::Clamp(FMath::RoundToInt(
			FMath::Clamp(Strength, 0.0f, 1.0f) * Length * 0.5f), 2, Length / 2);
		F7X_RawImage Result = Source;
		auto Index = [&Source, bHorizontal](int32 Position, int32 Line)
		{
			return bHorizontal ? Line * Source.Width + Position : Position * Source.Width + Line;
		};
		for (int32 Line = 0; Line < Lines; ++Line)
		{
			for (int32 Depth = 0; Depth < Band; ++Depth)
			{
				const float T = static_cast<float>(Depth) / (Band - 1);
				const float Weight = 0.5f * (1.0f - T * T * (3.0f - 2.0f * T));
				const int32 Left = Index(Depth, Line);
				const int32 Right = Index(Length - 1 - Depth, Line);
				Result.Pixels[Left] = BlendColor(Source.Pixels[Left], Source.Pixels[Right], Weight);
				Result.Pixels[Right] = BlendColor(Source.Pixels[Right], Source.Pixels[Left], Weight);
			}
		}

		return Result;
	}
}

namespace _7X_AI_Seamless
{

float MeasureHorizontalSeam(const F7X_RawImage& Image)
{
	if (!Image.IsValid() || Image.Width < 2)
	{
		return 0.0f;
	}

	double Total = 0.0;
	for (int32 Y = 0; Y < Image.Height; ++Y)
	{
		const FColor& RightEdge = Image.Pixels[Y * Image.Width + Image.Width - 1];
		const FColor& LeftEdge = Image.Pixels[Y * Image.Width];
		Total += ChannelDifference(RightEdge, LeftEdge);
	}
	return static_cast<float>(Total / Image.Height);
}

float MeasureVerticalSeam(const F7X_RawImage& Image)
{
	if (!Image.IsValid() || Image.Height < 2)
	{
		return 0.0f;
	}

	double Total = 0.0;
	const int32 BottomRow = (Image.Height - 1) * Image.Width;
	for (int32 X = 0; X < Image.Width; ++X)
	{
		Total += ChannelDifference(Image.Pixels[BottomRow + X], Image.Pixels[X]);
	}
	return static_cast<float>(Total / Image.Width);
}

float MeasureHorizontalNeighbourStep(const F7X_RawImage& Image)
{
	if (!Image.IsValid() || Image.Width < 2)
	{
		return 0.0f;
	}

	double Total = 0.0;
	int32 Count = 0;
	for (int32 Y = 0; Y < Image.Height; ++Y)
	{
		const FColor* Row = Image.Pixels.GetData() + Y * Image.Width;
		for (int32 X = 0; X < Image.Width - 1; ++X)
		{
			Total += ChannelDifference(Row[X + 1], Row[X]);
			++Count;
		}
	}
	return Count > 0 ? static_cast<float>(Total / Count) : 0.0f;
}

float MeasureVerticalNeighbourStep(const F7X_RawImage& Image)
{
	if (!Image.IsValid() || Image.Height < 2)
	{
		return 0.0f;
	}

	double Total = 0.0;
	int32 Count = 0;
	for (int32 Y = 0; Y < Image.Height - 1; ++Y)
	{
		const FColor* Row = Image.Pixels.GetData() + Y * Image.Width;
		const FColor* NextRow = Row + Image.Width;
		for (int32 X = 0; X < Image.Width; ++X)
		{
			Total += ChannelDifference(NextRow[X], Row[X]);
			++Count;
		}
	}
	return Count > 0 ? static_cast<float>(Total / Count) : 0.0f;
}

bool HasMeaningfulAlpha(const F7X_RawImage& Image)
{
	if (!Image.IsValid())
	{
		return false;
	}

	int32 TransparentCount = 0;
	int32 OpaqueCount = 0;
	for (const FColor& Pixel : Image.Pixels)
	{
		if (Pixel.A < 32)
		{
			++TransparentCount;
		}
		else if (Pixel.A > 223)
		{
			++OpaqueCount;
		}
	}

	const int32 PixelCount = Image.Pixels.Num();
	// 透明和不透明各占 2% 以上，才认为这张图真的用了 Alpha，而不是全不透明或全透明。
	return TransparentCount > PixelCount / 50 && OpaqueCount > PixelCount / 50;
}

F7X_RawImage MakeSeamless(const F7X_RawImage& Source, bool bHorizontal, bool bVertical, float Strength)
{
	if (!Source.IsValid() || Strength <= 0.0f)
	{
		return Source;
	}

	F7X_RawImage Result = Source;
	if (bHorizontal && Source.Width >= 8)
	{
		Result = HealWrapAxis(Result, true, Strength);
	}
	if (bVertical && Source.Height >= 8)
	{
		Result = HealWrapAxis(Result, false, Strength);
	}
	return Result;
}

}

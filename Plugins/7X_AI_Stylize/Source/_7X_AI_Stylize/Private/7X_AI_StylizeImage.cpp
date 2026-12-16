#include "7X_AI_StylizeImage.h"

#include "7X_AI_StylizeLog.h"

#include "Engine/Texture2D.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "TextureResource.h"

namespace
{
	IImageWrapperModule* GetImageWrapperModule()
	{
		return FModuleManager::GetModulePtr<IImageWrapperModule>(TEXT("ImageWrapper"));
	}
}

namespace _7X_AI_Image
{

/** 把已经 SetCompressed 的 wrapper 解成 RGBA8。SourceLabel 只用于拼错误信息。 */
static bool WrapperToRaw(IImageWrapper& Wrapper, const TCHAR* SourceLabel, F7X_RawImage& OutImage, FString& OutError)
{
	OutImage.Reset();

	const int32 Width = Wrapper.GetWidth();
	const int32 Height = Wrapper.GetHeight();
	const ERGBFormat SourceFormat = Wrapper.GetFormat();
	const int32 BitDepth = Wrapper.GetBitDepth();

	if (Width <= 0 || Height <= 0)
	{
		OutError = FString::Printf(TEXT("%s 尺寸无效。"), SourceLabel);
		return false;
	}

	if (BitDepth != 8)
	{
		OutError = FString::Printf(TEXT("暂只支持 8 位图像（当前 %s 为 %d 位）。"), SourceLabel, BitDepth);
		return false;
	}

	TArray64<uint8> Raw;
	if (!Wrapper.GetRaw(Raw) || Raw.Num() == 0)
	{
		OutError = FString::Printf(TEXT("%s 解码失败。"), SourceLabel);
		return false;
	}

	OutImage.Allocate(Width, Height);
	const int64 PixelCount = static_cast<int64>(Width) * Height;

	switch (SourceFormat)
	{
	case ERGBFormat::BGRA:
	{
		if (Raw.Num() < PixelCount * 4)
		{
			OutError = FString::Printf(TEXT("%s 像素数据长度不足。"), SourceLabel);
			return false;
		}
		FMemory::Memcpy(OutImage.Pixels.GetData(), Raw.GetData(), PixelCount * 4);
		break;
	}
	case ERGBFormat::RGBA:
	{
		if (Raw.Num() < PixelCount * 4)
		{
			OutError = FString::Printf(TEXT("%s 像素数据长度不足。"), SourceLabel);
			return false;
		}
		for (int64 Index = 0; Index < PixelCount; ++Index)
		{
			const uint8* Source = Raw.GetData() + Index * 4;
			OutImage.Pixels[Index] = FColor(Source[0], Source[1], Source[2], Source[3]);
		}
		break;
	}
	case ERGBFormat::Gray:
	{
		if (Raw.Num() < PixelCount)
		{
			OutError = FString::Printf(TEXT("%s 像素数据长度不足。"), SourceLabel);
			return false;
		}
		for (int64 Index = 0; Index < PixelCount; ++Index)
		{
			const uint8 Gray = Raw[Index];
			OutImage.Pixels[Index] = FColor(Gray, Gray, Gray, 255);
		}
		break;
	}
	default:
	{
		OutError = FString::Printf(TEXT("%s 颜色格式不受支持。"), SourceLabel);
		return false;
	}
	}

	return true;
}

bool DecodePNG(const TArray<uint8>& InPNG, F7X_RawImage& OutImage, FString& OutError)
{
	OutImage.Reset();

	if (InPNG.Num() == 0)
	{
		OutError = TEXT("PNG 数据为空。");
		return false;
	}

	IImageWrapperModule* Module = GetImageWrapperModule();
	if (!Module)
	{
		OutError = TEXT("ImageWrapper 模块未加载。");
		return false;
	}

	TSharedPtr<IImageWrapper> Wrapper = Module->CreateImageWrapper(EImageFormat::PNG);
	if (!Wrapper.IsValid())
	{
		OutError = TEXT("无法创建 PNG 解码器。");
		return false;
	}

	if (!Wrapper->SetCompressed(InPNG.GetData(), InPNG.Num()))
	{
		OutError = TEXT("PNG 数据无法解析。");
		return false;
	}

	return WrapperToRaw(*Wrapper, TEXT("PNG"), OutImage, OutError);
}

/** 按扩展名挑解码器。 */
static EImageFormat GetImageFormatFromExtension(const FString& FilePath)
{
	const FString Ext = FPaths::GetExtension(FilePath).ToLower();
	if (Ext == TEXT("png")) { return EImageFormat::PNG; }
	if (Ext == TEXT("jpg") || Ext == TEXT("jpeg")) { return EImageFormat::JPEG; }
	if (Ext == TEXT("bmp")) { return EImageFormat::BMP; }
	if (Ext == TEXT("tga")) { return EImageFormat::TGA; }
	if (Ext == TEXT("tif") || Ext == TEXT("tiff")) { return EImageFormat::TIFF; }
	if (Ext == TEXT("exr")) { return EImageFormat::EXR; }
	if (Ext == TEXT("dds")) { return EImageFormat::DDS; }
	return EImageFormat::Invalid;
}

bool LoadImageFileToRaw(const FString& AbsoluteFilePath, F7X_RawImage& OutImage, FString& OutError)
{
	OutImage.Reset();

	if (AbsoluteFilePath.IsEmpty())
	{
		OutError = TEXT("图片路径为空。");
		return false;
	}

	FString FullPath = AbsoluteFilePath;
	if (!FPaths::FileExists(FullPath))
	{
		FullPath = FPaths::ConvertRelativePathToFull(FullPath);
	}

	if (!FPaths::FileExists(FullPath))
	{
		OutError = FString::Printf(TEXT("找不到图片文件：%s"), *AbsoluteFilePath);
		return false;
	}

	const EImageFormat Format = GetImageFormatFromExtension(FullPath);
	if (Format == EImageFormat::Invalid)
	{
		OutError = FString::Printf(TEXT("不支持的图片格式：.%s（支持 png/jpg/bmp/tga/tif/exr/dds）"),
			*FPaths::GetExtension(FullPath));
		return false;
	}

	TArray<uint8> FileBytes;
	if (!FFileHelper::LoadFileToArray(FileBytes, *FullPath))
	{
		OutError = FString::Printf(TEXT("读取图片文件失败：%s"), *FullPath);
		return false;
	}

	if (FileBytes.Num() == 0)
	{
		OutError = TEXT("图片文件为空。");
		return false;
	}

	// PNG 复用与网络响应一致的解码路径。
	if (Format == EImageFormat::PNG)
	{
		return DecodePNG(FileBytes, OutImage, OutError);
	}

	IImageWrapperModule* Module = GetImageWrapperModule();
	if (!Module)
	{
		OutError = TEXT("ImageWrapper 模块未加载。");
		return false;
	}

	TSharedPtr<IImageWrapper> Wrapper = Module->CreateImageWrapper(Format);
	if (!Wrapper.IsValid())
	{
		OutError = FString::Printf(TEXT("无法创建解码器：.%s"), *FPaths::GetExtension(FullPath));
		return false;
	}

	if (!Wrapper->SetCompressed(FileBytes.GetData(), FileBytes.Num()))
	{
		OutError = FString::Printf(TEXT("图片数据无法解析：%s"), *FullPath);
		return false;
	}

	return WrapperToRaw(*Wrapper, TEXT("图片"), OutImage, OutError);
}

bool EncodePNG(const F7X_RawImage& InImage, TArray<uint8>& OutPNG, FString& OutError)
{
	OutPNG.Reset();

	if (!InImage.IsValid())
	{
		OutError = TEXT("图像数据无效，无法编码 PNG。");
		return false;
	}

	TArray64<uint8> Compressed;
	const TArrayView64<const FColor> View(InImage.Pixels.GetData(), InImage.Pixels.Num());
	FImageUtils::PNGCompressImageArray(InImage.Width, InImage.Height, View, Compressed);

	if (Compressed.Num() == 0)
	{
		OutError = TEXT("PNG 编码失败。");
		return false;
	}

	OutPNG.SetNumUninitialized(Compressed.Num());
	FMemory::Memcpy(OutPNG.GetData(), Compressed.GetData(), Compressed.Num());
	return true;
}

bool ExportTextureToPNG(UTexture2D* Texture, TArray<uint8>& OutPNG, FString& OutError)
{
	OutPNG.Reset();
	F7X_RawImage Image;
	return ReadTextureToRaw(Texture, Image, OutError) && EncodePNG(Image, OutPNG, OutError);
}

bool ReadTextureToRaw(UTexture2D* Texture, F7X_RawImage& OutImage, FString& OutError)
{
	OutImage.Reset();

	if (!Texture)
	{
		OutError = TEXT("未选择贴图。");
		return false;
	}

	FTextureSource& Source = Texture->Source;
	if (!Source.IsValid())
	{
		OutError = FString::Printf(TEXT("贴图 %s 没有可用的 Source 数据（可能是虚拟贴图或程序化贴图），请先烘焙为普通贴图。"), *Texture->GetName());
		return false;
	}

	const int32 Width = static_cast<int32>(Source.GetSizeX());
	const int32 Height = static_cast<int32>(Source.GetSizeY());
	const ETextureSourceFormat Format = Source.GetFormat(0);

	if (Width <= 0 || Height <= 0)
	{
		OutError = TEXT("贴图尺寸无效。");
		return false;
	}

	TArray64<uint8> MipData;
	if (!Source.GetMipData(MipData, 0))
	{
		OutError = TEXT("读取贴图 0 级 mip 失败。");
		return false;
	}

	const int64 PixelCount = static_cast<int64>(Width) * Height;
	TArray<FColor> Pixels;
	Pixels.SetNumUninitialized(static_cast<int32>(PixelCount));

	switch (Format)
	{
	case TSF_BGRA8:
	{
		if (MipData.Num() < PixelCount * 4)
		{
			OutError = TEXT("贴图 mip 数据长度不足。");
			return false;
		}
		FMemory::Memcpy(Pixels.GetData(), MipData.GetData(), PixelCount * 4);
		break;
	}
	case TSF_G8:
	{
		if (MipData.Num() < PixelCount)
		{
			OutError = TEXT("贴图 mip 数据长度不足。");
			return false;
		}
		for (int64 Index = 0; Index < PixelCount; ++Index)
		{
			const uint8 Gray = MipData[Index];
			Pixels[Index] = FColor(Gray, Gray, Gray, 255);
		}
		break;
	}
	case TSF_RGBA16:
	{
		if (MipData.Num() < PixelCount * 8)
		{
			OutError = TEXT("贴图 mip 数据长度不足。");
			return false;
		}
		for (int64 Index = 0; Index < PixelCount; ++Index)
		{
			const uint8* Texel = MipData.GetData() + Index * 8;
			// RGBA16 小端：每通道低字节在前，取高字节近似到 8 位。
			Pixels[Index] = FColor(Texel[1], Texel[3], Texel[5], Texel[7]);
		}
		break;
	}
	case TSF_G16:
	{
		if (MipData.Num() < PixelCount * 2)
		{
			OutError = TEXT("贴图 mip 数据长度不足。");
			return false;
		}
		for (int64 Index = 0; Index < PixelCount; ++Index)
		{
			const uint8 Gray = MipData[Index * 2 + 1];
			Pixels[Index] = FColor(Gray, Gray, Gray, 255);
		}
		break;
	}
	default:
	{
		OutError = FString::Printf(
			TEXT("暂不支持的源贴图格式（%d）。请在贴图编辑器把压缩设置改为 Default，并保存后重试。"),
			static_cast<int32>(Format));
		return false;
	}
	}

	OutImage.Width = Width;
	OutImage.Height = Height;
	OutImage.Pixels = MoveTemp(Pixels);
	return OutImage.IsValid();
}

bool ExtractDecalAlpha(F7X_RawImage& Image, float Tolerance, FString& OutDescription)
{
	if (!Image.IsValid() || Image.Width < 4 || Image.Height < 4) { OutDescription = TEXT("图片尺寸无效。"); return false; }
	int32 Visible = 0;
	int32 Transparent = 0;
	for (const FColor& Pixel : Image.Pixels)
	{
		Visible += Pixel.A > 16;
		Transparent += Pixel.A < 250;
	}
	if (Transparent > 0 && Visible > 0)
	{
		OutDescription = TEXT("保留图片已有的 Alpha 轮廓。");
		return true;
	}
	// 在边界内侧取样，避开截图常带的 1 像素白框。只识别中性背景。
	const int32 Inset = FMath::Clamp(FMath::Min(Image.Width, Image.Height) / 128, 1, 8);
	int32 Histogram[32] = {};
	int32 Sums[32] = {};
	int32 Samples = 0;
	auto Sample = [&](int32 X, int32 Y)
	{
		const FColor& C = Image.Pixels[Y * Image.Width + X];
		const int32 High = FMath::Max3(int32(C.R), int32(C.G), int32(C.B));
		const int32 Low = FMath::Min3(int32(C.R), int32(C.G), int32(C.B));
		++Samples;
		if (High - Low <= 16)
		{
			const int32 Gray = (int32(C.R) + C.G + C.B) / 3;
			++Histogram[Gray / 8];
			Sums[Gray / 8] += Gray;
		}
	};
	for (int32 X = Inset; X < Image.Width - Inset; ++X)
	{
		Sample(X, Inset);
		Sample(X, Image.Height - 1 - Inset);
	}
	for (int32 Y = Inset; Y < Image.Height - Inset; ++Y)
	{
		Sample(Inset, Y);
		Sample(Image.Width - 1 - Inset, Y);
	}
	int32 First = 0;
	for (int32 Bin = 1; Bin < 32; ++Bin)
	{
		if (Histogram[Bin] > Histogram[First]) { First = Bin; }
	}
	if (Histogram[First] < FMath::Max(4, Samples / 5))
	{
		OutDescription = TEXT("边界不是稳定的中性背景，请使用带 Alpha 的原图或手动选择不透明度来源。");
		return false;
	}
	const int32 Primary = Sums[First] / Histogram[First];
	int32 Second = INDEX_NONE;
	for (int32 Bin = 0; Bin < 32; ++Bin)
	{
		if (FMath::Abs(Bin - First) > 1 && Histogram[Bin] > Samples / 6
			&& (Second == INDEX_NONE || Histogram[Bin] > Histogram[Second])) { Second = Bin; }
	}
	const int32 Secondary = Second == INDEX_NONE ? Primary : Sums[Second] / Histogram[Second];
	const float Limit = FMath::Clamp(Tolerance, 0.0f, 64.0f);
	auto IsBackground = [&](const FColor& C)
	{
		const int32 High = FMath::Max3(int32(C.R), int32(C.G), int32(C.B));
		const int32 Low = FMath::Min3(int32(C.R), int32(C.G), int32(C.B));
		const int32 Gray = (int32(C.R) + C.G + C.B) / 3;
		return High - Low <= 16 && FMath::Min(FMath::Abs(Gray - Primary), FMath::Abs(Gray - Secondary)) <= Limit;
	};
	TBitArray<> Background(false, Image.Pixels.Num());
	TArray<int32> Queue;
	Queue.Reserve(Image.Pixels.Num() / 2);
	auto Enqueue = [&](int32 Index)
	{
		if (!Background[Index] && IsBackground(Image.Pixels[Index]))
		{
			Background[Index] = true;
			Queue.Add(Index);
		}
	};
	// 从内侧边框与实际外框启动，能够清除棋盘格截图的外部白框。
	for (int32 X = 0; X < Image.Width; ++X)
	{
		Enqueue(X);
		Enqueue((Image.Height - 1) * Image.Width + X);
		Enqueue(Inset * Image.Width + X);
		Enqueue((Image.Height - 1 - Inset) * Image.Width + X);
	}
	for (int32 Y = 0; Y < Image.Height; ++Y)
	{
		Enqueue(Y * Image.Width);
		Enqueue(Y * Image.Width + Image.Width - 1);
		Enqueue(Y * Image.Width + Inset);
		Enqueue(Y * Image.Width + Image.Width - 1 - Inset);
	}
	for (int32 Head = 0; Head < Queue.Num(); ++Head)
	{
		const int32 Index = Queue[Head];
		const int32 X = Index % Image.Width;
		const int32 Y = Index / Image.Width;
		if (X > 0) { Enqueue(Index - 1); }
		if (X + 1 < Image.Width) { Enqueue(Index + 1); }
		if (Y > 0) { Enqueue(Index - Image.Width); }
		if (Y + 1 < Image.Height) { Enqueue(Index + Image.Width); }
	}
	if (Queue.Num() < Image.Pixels.Num() / 100 || Queue.Num() > Image.Pixels.Num() * 0.98)
	{
		OutDescription = TEXT("无法可靠分离主体与背景，请调整背景容差或提供透明原图。");
		return false;
	}
	for (int32 Index = 0; Index < Image.Pixels.Num(); ++Index)
	{
		if (Background[Index])
		{
			// 保持背景 RGB 接近白底输出，避免压缩与缩放时引入黑色边缘。
			Image.Pixels[Index] = FColor(255, 255, 255, 0);
		}
	}
	// 有背景种子时一并移除截图最外层的中性细框。
	for (int32 Y = 0; Y < Image.Height; ++Y)
	{
		for (int32 X = 0; X < Image.Width; ++X)
		{
			if (X < Inset || Y < Inset || X >= Image.Width - Inset || Y >= Image.Height - Inset)
			{
				const int32 Index = Y * Image.Width + X;
				const FColor& C = Image.Pixels[Index];
				if (FMath::Max3(int32(C.R), int32(C.G), int32(C.B)) - FMath::Min3(int32(C.R), int32(C.G), int32(C.B)) <= 16)
				{
					Image.Pixels[Index] = FColor(255, 255, 255, 0);
				}
			}
		}
	}
	OutDescription = FString::Printf(TEXT("移除边缘连通背景 %.1f%%，保留主体内部的浅色区域。"), 100.0f * Queue.Num() / Image.Pixels.Num());
	return true;
}

void CompositeOnWhite(F7X_RawImage& Image)
{
	for (FColor& Pixel : Image.Pixels)
	{
		const float Alpha = Pixel.A / 255.0f;
		Pixel.R = uint8(FMath::RoundToInt(FMath::Lerp(255.0f, float(Pixel.R), Alpha)));
		Pixel.G = uint8(FMath::RoundToInt(FMath::Lerp(255.0f, float(Pixel.G), Alpha)));
		Pixel.B = uint8(FMath::RoundToInt(FMath::Lerp(255.0f, float(Pixel.B), Alpha)));
		Pixel.A = 255;
	}
}

F7X_RawImage Resize(const F7X_RawImage& Source, int32 NewWidth, int32 NewHeight)
{
	F7X_RawImage Result;
	if (!Source.IsValid() || NewWidth <= 0 || NewHeight <= 0)
	{
		return Result;
	}

	if (Source.Width == NewWidth && Source.Height == NewHeight)
	{
		return Source;
	}

	Result.Allocate(NewWidth, NewHeight);

	const float ScaleX = static_cast<float>(Source.Width) / static_cast<float>(NewWidth);
	const float ScaleY = static_cast<float>(Source.Height) / static_cast<float>(NewHeight);

	for (int32 Y = 0; Y < NewHeight; ++Y)
	{
		const float SourceY = (Y + 0.5f) * ScaleY - 0.5f;
		const int32 Y0 = FMath::FloorToInt(SourceY);
		const float FracY = SourceY - Y0;

		for (int32 X = 0; X < NewWidth; ++X)
		{
			const float SourceX = (X + 0.5f) * ScaleX - 0.5f;
			const int32 X0 = FMath::FloorToInt(SourceX);
			const float FracX = SourceX - X0;

			const FColor C00 = Source.SampleClamped(X0, Y0);
			const FColor C10 = Source.SampleClamped(X0 + 1, Y0);
			const FColor C01 = Source.SampleClamped(X0, Y0 + 1);
			const FColor C11 = Source.SampleClamped(X0 + 1, Y0 + 1);

			auto Blend = [FracX, FracY](uint8 A, uint8 B, uint8 C, uint8 D)
			{
				const float Top = FMath::Lerp<float>(A, B, FracX);
				const float Bottom = FMath::Lerp<float>(C, D, FracX);
				return static_cast<uint8>(FMath::Clamp(FMath::Lerp(Top, Bottom, FracY), 0.0f, 255.0f));
			};

			Result.Pixels[Y * NewWidth + X] = FColor(
				Blend(C00.R, C10.R, C01.R, C11.R),
				Blend(C00.G, C10.G, C01.G, C11.G),
				Blend(C00.B, C10.B, C01.B, C11.B),
				Blend(C00.A, C10.A, C01.A, C11.A));
		}
	}

	return Result;
}

bool SplitQuadrants(const F7X_RawImage& Source,
	F7X_RawImage& OutTopLeft, F7X_RawImage& OutTopRight,
	F7X_RawImage& OutBottomLeft, F7X_RawImage& OutBottomRight)
{
	if (!Source.IsValid())
	{
		return false;
	}

	const int32 HalfWidth = Source.Width / 2;
	const int32 HalfHeight = Source.Height / 2;
	if (HalfWidth < 2 || HalfHeight < 2)
	{
		return false;
	}

	F7X_RawImage* Targets[4] = { &OutTopLeft, &OutTopRight, &OutBottomLeft, &OutBottomRight };
	const int32 OffsetX[4] = { 0, HalfWidth, 0, HalfWidth };
	const int32 OffsetY[4] = { 0, 0, HalfHeight, HalfHeight };

	for (int32 Quadrant = 0; Quadrant < 4; ++Quadrant)
	{
		F7X_RawImage& Target = *Targets[Quadrant];
		Target.Allocate(HalfWidth, HalfHeight);
		for (int32 Y = 0; Y < HalfHeight; ++Y)
		{
			const FColor* SourceRow = Source.Pixels.GetData() + (OffsetY[Quadrant] + Y) * Source.Width + OffsetX[Quadrant];
			FColor* TargetRow = Target.Pixels.GetData() + Y * HalfWidth;
			FMemory::Memcpy(TargetRow, SourceRow, HalfWidth * sizeof(FColor));
		}
	}

	return true;
}

F7X_RawImage ToGrayscale(const F7X_RawImage& Source)
{
	F7X_RawImage Result;
	if (!Source.IsValid())
	{
		return Result;
	}

	Result.Allocate(Source.Width, Source.Height);
	for (int32 Index = 0; Index < Source.Pixels.Num(); ++Index)
	{
		const uint8 Gray = static_cast<uint8>(FMath::Clamp(GetLuminance(Source.Pixels[Index]) * 255.0f, 0.0f, 255.0f));
		Result.Pixels[Index] = FColor(Gray, Gray, Gray, Source.Pixels[Index].A);
	}
	return Result;
}

bool SavePNGToDisk(const F7X_RawImage& Image, const FString& AbsoluteFilePath, FString& OutError)
{
	TArray<uint8> PNG;
	if (!EncodePNG(Image, PNG, OutError))
	{
		return false;
	}

	const FString Directory = FPaths::GetPath(AbsoluteFilePath);
	if (!Directory.IsEmpty() && !IFileManager::Get().DirectoryExists(*Directory))
	{
		IFileManager::Get().MakeDirectory(*Directory, true);
	}

	if (!FFileHelper::SaveArrayToFile(PNG, *AbsoluteFilePath))
	{
		OutError = FString::Printf(TEXT("写入文件失败: %s"), *AbsoluteFilePath);
		return false;
	}
	return true;
}

F7X_RawImage MakeMaskImage(int32 Width, int32 Height, const TArray<float>& Values)
{
	F7X_RawImage Result;
	if (Width <= 0 || Height <= 0 || Values.Num() != Width * Height)
	{
		return Result;
	}

	Result.Allocate(Width, Height);
	for (int32 Index = 0; Index < Values.Num(); ++Index)
	{
		const uint8 Value = static_cast<uint8>(FMath::Clamp(Values[Index], 0.0f, 1.0f) * 255.0f + 0.5f);
		Result.Pixels[Index] = FColor(Value, Value, Value, 255);
	}
	return Result;
}

F7X_RawImage MakeNormalImage(int32 Width, int32 Height, const TArray<FVector3f>& Normals)
{
	F7X_RawImage Result;
	if (Width <= 0 || Height <= 0 || Normals.Num() != Width * Height)
	{
		return Result;
	}

	Result.Allocate(Width, Height);
	for (int32 Index = 0; Index < Normals.Num(); ++Index)
	{
		FVector3f N = Normals[Index];
		N.Normalize();
		const uint8 R = static_cast<uint8>(FMath::Clamp(N.X * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f + 0.5f);
		const uint8 G = static_cast<uint8>(FMath::Clamp(N.Y * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f + 0.5f);
		const uint8 B = static_cast<uint8>(FMath::Clamp(N.Z * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f + 0.5f);
		Result.Pixels[Index] = FColor(R, G, B, 255);
	}
	return Result;
}

float GetLuminance(const FColor& Color)
{
	return (0.2126f * Color.R + 0.7152f * Color.G + 0.0722f * Color.B) / 255.0f;
}

float GetSaturation(const FColor& Color)
{
	const float R = Color.R / 255.0f;
	const float G = Color.G / 255.0f;
	const float B = Color.B / 255.0f;
	const float Max = FMath::Max3(R, G, B);
	const float Min = FMath::Min3(R, G, B);
	return Max <= KINDA_SMALL_NUMBER ? 0.0f : (Max - Min) / Max;
}

}

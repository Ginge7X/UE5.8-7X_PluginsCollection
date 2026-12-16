#pragma once

#include "CoreMinimal.h"

class UTexture2D;

/** 简单的 CPU 侧 RGBA8 图像容器，避免在流程里反复依赖 FImage 的格式细节。 */
struct F7X_RawImage
{
	int32 Width = 0;
	int32 Height = 0;
	TArray<FColor> Pixels;

	bool IsValid() const { return Width > 0 && Height > 0 && Pixels.Num() == Width * Height; }

	void Reset()
	{
		Width = 0;
		Height = 0;
		Pixels.Reset();
	}

	void Allocate(int32 InWidth, int32 InHeight)
	{
		Width = FMath::Max(0, InWidth);
		Height = FMath::Max(0, InHeight);
		Pixels.SetNumUninitialized(Width * Height);
	}

	FColor SampleClamped(int32 X, int32 Y) const
	{
		X = FMath::Clamp(X, 0, Width - 1);
		Y = FMath::Clamp(Y, 0, Height - 1);
		return Pixels[Y * Width + X];
	}
};

/** 图像编解码、采样与变换工具。全部为纯 CPU 实现，可在工作线程调用。 */
namespace _7X_AI_Image
{
	/** 直接读取 Source 像素，省去 PNG 编解码中转。游戏线程调用。 */
	bool ReadTextureToRaw(UTexture2D* Texture, F7X_RawImage& OutImage, FString& OutError);

	/** 保留有效透明通道，或只移除边缘连通的白色/灰色/棋盘格背景。 */
	bool ExtractDecalAlpha(F7X_RawImage& Image, float Tolerance, FString& OutDescription);

	/** 透明区域合成白色，避免模型把预览背景画进主体。 */
	void CompositeOnWhite(F7X_RawImage& Image);

	/** 把 PNG 字节解码成 RGBA8 图像。 */
	bool DecodePNG(const TArray<uint8>& InPNG, F7X_RawImage& OutImage, FString& OutError);

	/** 把图像编码成 PNG 字节。 */
	bool EncodePNG(const F7X_RawImage& InImage, TArray<uint8>& OutPNG, FString& OutError);

	/** 从 UE 贴图资产的 Source 数据导出 PNG。必须在游戏线程调用。 */
	bool ExportTextureToPNG(UTexture2D* Texture, TArray<uint8>& OutPNG, FString& OutError);

	/** 从磁盘图片文件（png/jpg/jpeg/bmp/tga/tif/tiff）解码成 RGBA8 图像。 */
	bool LoadImageFileToRaw(const FString& AbsoluteFilePath, F7X_RawImage& OutImage, FString& OutError);

	/** 双线性缩放，返回新图像。 */
	F7X_RawImage Resize(const F7X_RawImage& Source, int32 NewWidth, int32 NewHeight);

	/** 把图像切成左上、右上、左下、右下四个等分象限。 */
	bool SplitQuadrants(const F7X_RawImage& Source,
		F7X_RawImage& OutTopLeft, F7X_RawImage& OutTopRight,
		F7X_RawImage& OutBottomLeft, F7X_RawImage& OutBottomRight);

	/** 转灰度（保留 Alpha）。 */
	F7X_RawImage ToGrayscale(const F7X_RawImage& Source);

	/** 写 PNG 到磁盘。 */
	bool SavePNGToDisk(const F7X_RawImage& Image, const FString& AbsoluteFilePath, FString& OutError);

	/** 由数值数组构造灰度图：Values 范围 0..1。 */
	F7X_RawImage MakeMaskImage(int32 Width, int32 Height, const TArray<float>& Values);

	/** 由数值数组构造法线图：输入三个分量为 [-1,1] 的 XYZ 数组。 */
	F7X_RawImage MakeNormalImage(int32 Width, int32 Height, const TArray<FVector3f>& Normals);

	/** 读取像素亮度（感知加权）。 */
	float GetLuminance(const FColor& Color);

	/** 读取 HSV 饱和度。 */
	float GetSaturation(const FColor& Color);
}

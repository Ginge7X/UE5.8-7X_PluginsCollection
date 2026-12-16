#pragma once

#include "CoreMinimal.h"
#include "7X_AI_StylizeImage.h"

/**
 * 无缝化处理：让贴图在指定方向上平铺时接缝看不出来。
 * 全部为纯 CPU 实现，不依赖渲染线程。
 *
 * 命名约定（方向以“平铺方向”为准，避免“横向接缝”这类歧义）：
 *   横向（Horizontal）= 左边缘与右边缘相互衔接，可以沿水平方向一直平铺；
 *   纵向（Vertical）  = 上边缘与下边缘相互衔接，可以沿垂直方向一直平铺。
 */
namespace _7X_AI_Seamless
{
	/** 横向接缝落差：最右列与最左列的平均通道差（0~255），越小说明左右衔接越好。 */
	float MeasureHorizontalSeam(const F7X_RawImage& Image);

	/** 纵向接缝落差：最下行与最上行的平均通道差（0~255），越小说明上下衔接越好。 */
	float MeasureVerticalSeam(const F7X_RawImage& Image);

	/** 图片里“相邻两列”的平均通道差，作为衡量接缝是否自然的基准（正常纹理自身的起伏）。 */
	float MeasureHorizontalNeighbourStep(const F7X_RawImage& Image);

	/** 图片里“相邻两行”的平均通道差。 */
	float MeasureVerticalNeighbourStep(const F7X_RawImage& Image);

	/** 图片是否带可用的 Alpha：同时存在明显透明和明显不透明的像素。 */
	bool HasMeaningfulAlpha(const F7X_RawImage& Image);

	/**
	 * 无缝化：首尾取共同均值，并用平滑权重在两侧过渡带内衰减修正量。
	 * 对齐边缘像素；复杂图案可能出现融合痕迹，仍需检查平铺观感。
	 *
	 * @param bHorizontal  处理左右衔接
	 * @param bVertical    处理上下衔接
	 * @param Strength     0~1，决定过渡带宽度：0 = 不处理直接返回原图；越大接缝越柔和，但过渡带里的重影越明显。
	 */
	F7X_RawImage MakeSeamless(const F7X_RawImage& Source, bool bHorizontal, bool bVertical, float Strength);
}

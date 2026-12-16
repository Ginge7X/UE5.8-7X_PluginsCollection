#pragma once

#include "CoreMinimal.h"
#include "7X_AI_StylizeTypes.h"
#include "7X_AI_StylizeImage.h"

/**
 * 由基础色贴图推导 PBR 贴图。
 * 纯 CPU 算法，全部可在工作线程调用，不依赖渲染线程。
 */
namespace _7X_AI_PBR
{
	/** 工艺高度与法线/AO共用一个结构场；返回 false 表示普通绘画预设。 */
	bool DeriveCraftMaps(const F7X_RawImage& BaseColor, const F7X_AIStylizeRequest& Request,
		F7X_RawImage& OutHeight, F7X_RawImage& OutNormal, F7X_RawImage& OutRoughness,
		F7X_RawImage& OutMetallic, F7X_RawImage& OutAO);
	/** 由基础色推导 法线 / 粗糙度 / 金属度 / AO。 */
	void DeriveFromBaseColor(const F7X_RawImage& BaseColor, const F7X_AIStylizeRequest& Request,
		F7X_RawImage& OutNormal, F7X_RawImage& OutRoughness,
		F7X_RawImage& OutMetallic, F7X_RawImage& OutAO);

	/** 把 AI 图集的四个象限整理成可用的 PBR 贴图。 */
	void NormalizeAtlasMaps(const F7X_RawImage& InAtlasNormal, const F7X_RawImage& InAtlasRoughness,
		const F7X_RawImage& InAtlasMetallic, const F7X_RawImage& InAtlasAO, int32 TargetWidth, int32 TargetHeight,
		F7X_RawImage& OutNormal, F7X_RawImage& OutRoughness,
		F7X_RawImage& OutMetallic, F7X_RawImage& OutAO,
		const F7X_AIStylizeRequest* Request = nullptr);
}

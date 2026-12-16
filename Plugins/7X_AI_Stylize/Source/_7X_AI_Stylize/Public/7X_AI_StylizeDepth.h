#pragma once
#include "CoreMinimal.h"
#include "7X_AI_StylizeTypes.h"
class UMaterial;
class UMaterialExpression;
class UTexture2D;

namespace _7X_AI_Depth
{
	/** 共用的高度采样与 BumpOffset 图，返回供所有纹理使用的 UV。 */
	UMaterialExpression* BuildUV(UMaterial* Material, UMaterialExpression* UV, UTexture2D* Height,
		const F7X_AIStylizeRequest* Options);
	/** 针脚法线独立于 Enable Depth；密度/方向/线高在 MI 中实时生效。 */
	UMaterialExpression* BuildNormal(UMaterial* Material, UMaterialExpression* Normal, UMaterialExpression* UV,
		const F7X_AIStylizeRequest* Options);
	void ApplyMaterialPreset(UMaterial* Material, const F7X_AIStylizeRequest* Options);
}

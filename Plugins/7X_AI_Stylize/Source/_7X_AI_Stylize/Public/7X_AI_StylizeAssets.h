#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "7X_AI_StylizeTypes.h"
#include "7X_AI_StylizeImage.h"

class UTexture2D;
class UMaterial;
class UMaterialInstanceConstant;

/** 资产创建与保存工具，全部必须在游戏线程调用。 */
namespace _7X_AI_Assets
{
	/**
	 * 创建（或覆盖）一张贴图资产。
	 * AddressX / AddressY 是贴图的寻址方式：要平铺的方向传 TA_Wrap，不衔接的方向传 TA_Clamp。
	 */
	UTexture2D* CreateTextureAsset(const FString& PackagePath, const FString& AssetName,
		const F7X_RawImage& Image, E7X_AITextureUsage Usage, bool bOverwrite, FString& OutError,
		TextureAddress AddressX = TA_Wrap, TextureAddress AddressY = TA_Wrap);

	/** 由五张贴图创建材质资产（表面材质）。 */
	UMaterial* CreateMaterialAsset(const FString& PackagePath, const FString& AssetName,
		UTexture2D* BaseColor, UTexture2D* Normal, UTexture2D* Roughness, UTexture2D* Metallic, UTexture2D* AO,
		bool bOverwrite, FString& OutError, UTexture2D* Height = nullptr, const F7X_AIStylizeRequest* Options = nullptr);

	/**
	 * 创建 Deferred Decal 域贴花材质，包含可选 BumpOffset 图。
	 * 可直接用于 Decal Actor。贴花不写金属度和 AO（延迟贴花不支持这两个通道）。
	 * OpacitySource 决定不透明度相关静态开关的默认勾选，之后可在材质实例里改。
	 */
	UMaterial* CreateDecalMaterialAsset(const FString& PackagePath, const FString& AssetName,
		UTexture2D* BaseColor, UTexture2D* Normal, UTexture2D* Roughness,
		E7X_AIDecalOpacitySource OpacitySource, bool bOverwrite, FString& OutError,
		UTexture2D* Height = nullptr, const F7X_AIStylizeRequest* Options = nullptr);

	/**
	 * 在已有主材质上创建一个材质实例（Fab 的「主材质 + MI」用法）。
	 * 参数都来自主材质里暴露的 Scalar/Vector 参数，实例里可直接改。
	 */
	UMaterialInstanceConstant* CreateMaterialInstanceAsset(const FString& PackagePath, const FString& AssetName,
		UMaterial* Parent, bool bOverwrite, FString& OutError);

	/**
	 * 从磁盘上的 .uasset 文件加载贴图（UE 自己的贴图格式）。
	 * 支持工程 Content / 插件目录内的包；工程外的目录会自动挂一个临时 mount point 再加载。
	 */
	UTexture2D* LoadTextureFromAssetFile(const FString& Filename, FString& OutError);

	/** 建一张只用于界面缩略图的瞬态贴图（不保存、不生成资产）。每次调用都会新建一个对象。 */
	UTexture2D* CreateTransientPreviewTexture(const F7X_RawImage& Image);

	/** 保存资产所在包到磁盘。 */
	bool SaveAssetPackage(UObject* Asset, FString& OutError);

	/** 规范化输出目录（去掉末尾斜杠，保证以 / 开头）。 */
	FString NormalizePackagePath(const FString& InPath);

	/** 清理资产名中的非法字符。 */
	FString SanitizeAssetName(const FString& InName);

	/** 由源贴图名生成资产基础名（去掉 T_ 前缀，避免生成 T_T_ 之类的重复前缀）。 */
	FString MakeAssetBaseName(const FString& TextureName);
}

#include "7X_AI_StylizeAssets.h"
#include "7X_AI_StylizeLog.h"
#include "7X_AI_StylizeDepth.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Engine/Texture2D.h"
#include "Factories/MaterialFactoryNew.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionDesaturation.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionSaturate.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionStaticSwitchParameter.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Modules/ModuleManager.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"

namespace _7X_AI_Assets
{

UMaterial* CreateDecalMaterialAsset(const FString& PackagePath, const FString& AssetName,
	UTexture2D* BaseColor, UTexture2D* Normal, UTexture2D* Roughness,
	E7X_AIDecalOpacitySource OpacitySource, bool bOverwrite, FString& OutError,
	UTexture2D* Height, const F7X_AIStylizeRequest* Options)
{
	if (!BaseColor)
	{
		OutError = TEXT("缺少基础色贴图，无法创建贴花材质。");
		return nullptr;
	}

	const FString CleanPath = NormalizePackagePath(PackagePath);
	const FString CleanName = SanitizeAssetName(AssetName);
	const FString PackageName = CleanPath + TEXT("/") + CleanName;

	// 覆盖模式下材质可能已存盘但未加载，必须先 Find 再 Load，不能直接 CreateAsset。
	const FString ObjectPath = PackageName + TEXT(".") + CleanName;
	UMaterial* Material = FindObject<UMaterial>(nullptr, *ObjectPath);
	if (!Material && FPackageName::DoesPackageExist(PackageName))
	{
		Material = LoadObject<UMaterial>(nullptr, *ObjectPath);
	}

	if (Material && !bOverwrite)
	{
		OutError = FString::Printf(TEXT("贴花材质已存在且未开启覆盖: %s"), *PackageName);
		return nullptr;
	}

	if (!Material)
	{
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
		UMaterialFactoryNew* Factory = NewObject<UMaterialFactoryNew>();
		Material = Cast<UMaterial>(AssetTools.CreateAsset(CleanName, CleanPath, UMaterial::StaticClass(), Factory));
	}

	if (!Material)
	{
		OutError = FString::Printf(TEXT("创建贴花材质失败: %s"), *PackageName);
		return nullptr;
	}

	Material->PreEditChange(nullptr);
	// 覆盖同名材质时先清空旧表达式。不能用 DeleteAllMaterialExpressions：它一边遍历一边删，
	// 数组变短后会跳过节点，旧参数会残留在 MI 面板里；这里先做快照，再倒序逐个删除。
	{
		TArray<UMaterialExpression*> OldExpressions;
		for (const TObjectPtr<UMaterialExpression>& ExpressionPtr : Material->GetExpressions())
		{
			if (UMaterialExpression* Expression = ExpressionPtr.Get())
			{
				OldExpressions.Add(Expression);
			}
		}
		for (int32 Index = OldExpressions.Num() - 1; Index >= 0; --Index)
		{
			UMaterialEditingLibrary::DeleteMaterialExpression(Material, OldExpressions[Index]);
		}
	}

	// UDecalComponent 只接受 Deferred Decal 域；Surface 半透明材质无法用于投射贴花。
	Material->MaterialDomain = MD_DeferredDecal;
	Material->BlendMode = BLEND_Translucent;

	const TCHAR* GroupUV = TEXT("01 UV");
	const TCHAR* GroupBaseColor = TEXT("02 Base Color");
	const TCHAR* GroupNormal = TEXT("03 Normal");
	const TCHAR* GroupRoughness = TEXT("04 Roughness");
	const TCHAR* GroupSpecular = TEXT("06 Specular");
	const TCHAR* GroupOpacity = TEXT("08 Opacity");

	auto AddNode = [Material](UClass* Class, int32 PosX, int32 PosY) -> UMaterialExpression*
	{
		return UMaterialEditingLibrary::CreateMaterialExpression(Material, Class, PosX, PosY);
	};

	// 标量和常量节点各自排成一列，参数多的材质图里不会全叠在同一个位置。
	int32 ScalarIndex = 0;
	int32 ConstantIndex = 0;

	auto AddScalar = [&AddNode, &ScalarIndex](const TCHAR* ParameterName, const TCHAR* GroupName, float DefaultValue) -> UMaterialExpressionScalarParameter*
	{
		UMaterialExpressionScalarParameter* Node = Cast<UMaterialExpressionScalarParameter>(
			AddNode(UMaterialExpressionScalarParameter::StaticClass(), -1900, -300 + 140 * ScalarIndex));
		++ScalarIndex;
		if (Node)
		{
			Node->ParameterName = ParameterName;
			Node->Group = GroupName;
			Node->DefaultValue = DefaultValue;
		}
		return Node;
	};

	auto AddConstant = [&AddNode, &ConstantIndex](float Value) -> UMaterialExpressionConstant*
	{
		UMaterialExpressionConstant* Node = Cast<UMaterialExpressionConstant>(
			AddNode(UMaterialExpressionConstant::StaticClass(), -1900, 1900 + 140 * ConstantIndex));
		++ConstantIndex;
		if (Node)
		{
			Node->R = Value;
		}
		return Node;
	};

	// 直接拿 FExpressionInput 引用连线：连不上就是空指针，不会像按名字连线那样静默失败。
	auto ConnectTo = [](UMaterialExpression* From, FExpressionInput& To) -> bool
	{
		if (!From)
		{
			return false;
		}
		To.Connect(0, From);
		return true;
	};

	auto ConnectProperty = [Material](UMaterialExpression* From, EMaterialProperty Property) -> bool
	{
		FExpressionInput* Input = From ? Material->GetExpressionInputForProperty(Property) : nullptr;
		if (!Input)
		{
			return false;
		}
		Input->Connect(0, From);
		return true;
	};

	// ---- UV：TexCoord × (UV Scale U, UV Scale V) + (UV Offset U, UV Offset V) ----
	// 贴花自身的大小、旋转在 Decal Actor 上调，这里只保留缩放和偏移。
	UMaterialExpressionTextureCoordinate* TexCoord = Cast<UMaterialExpressionTextureCoordinate>(
		AddNode(UMaterialExpressionTextureCoordinate::StaticClass(), -1700, -300));
	UMaterialExpressionScalarParameter* UVScaleU = AddScalar(TEXT("UV Scale U"), GroupUV, 1.0f);
	UMaterialExpressionScalarParameter* UVScaleV = AddScalar(TEXT("UV Scale V"), GroupUV, 1.0f);
	UMaterialExpressionAppendVector* UVScale = Cast<UMaterialExpressionAppendVector>(
		AddNode(UMaterialExpressionAppendVector::StaticClass(), -1450, -300));
	ConnectTo(UVScaleU, UVScale->A);
	ConnectTo(UVScaleV, UVScale->B);

	UMaterialExpressionMultiply* UVScaleMultiply = Cast<UMaterialExpressionMultiply>(
		AddNode(UMaterialExpressionMultiply::StaticClass(), -1220, -300));
	ConnectTo(TexCoord, UVScaleMultiply->A);
	ConnectTo(UVScale, UVScaleMultiply->B);

	UMaterialExpressionScalarParameter* UVOffsetU = AddScalar(TEXT("UV Offset U"), GroupUV, 0.0f);
	UMaterialExpressionScalarParameter* UVOffsetV = AddScalar(TEXT("UV Offset V"), GroupUV, 0.0f);
	UMaterialExpressionAppendVector* UVOffset = Cast<UMaterialExpressionAppendVector>(
		AddNode(UMaterialExpressionAppendVector::StaticClass(), -980, -300));
	ConnectTo(UVOffsetU, UVOffset->A);
	ConnectTo(UVOffsetV, UVOffset->B);

	UMaterialExpressionAdd* UVAdd = Cast<UMaterialExpressionAdd>(
		AddNode(UMaterialExpressionAdd::StaticClass(), -750, -300));
	ConnectTo(UVScaleMultiply, UVAdd->A);
	ConnectTo(UVOffset, UVAdd->B);
	UMaterialExpression* UV = _7X_AI_Depth::BuildUV(Material, UVAdd, Height ? Height : Roughness, Options);

	// ---- Base Color：贴图 × Tint ----
	UMaterialExpressionTextureSampleParameter2D* BaseColorNode = Cast<UMaterialExpressionTextureSampleParameter2D>(
		AddNode(UMaterialExpressionTextureSampleParameter2D::StaticClass(), -1400, 100));
	if (!BaseColorNode)
	{
		OutError = TEXT("创建基础色采样节点失败。");
		return nullptr;
	}
	BaseColorNode->ParameterName = TEXT("BaseColor");
	BaseColorNode->Group = GroupBaseColor;
	BaseColorNode->Texture = BaseColor;
	BaseColorNode->SamplerType = SAMPLERTYPE_Color;
	ConnectTo(UV, BaseColorNode->Coordinates);

	UMaterialExpressionVectorParameter* BaseColorTint = Cast<UMaterialExpressionVectorParameter>(
		AddNode(UMaterialExpressionVectorParameter::StaticClass(), -1400, 260));
	if (BaseColorTint)
	{
		BaseColorTint->ParameterName = TEXT("BaseColor Tint");
		BaseColorTint->Group = GroupBaseColor;
		BaseColorTint->DefaultValue = FLinearColor(1.0f, 1.0f, 1.0f, 1.0f);
	}

	UMaterialExpressionMultiply* TintMultiply = Cast<UMaterialExpressionMultiply>(
		AddNode(UMaterialExpressionMultiply::StaticClass(), -750, 100));
	ConnectTo(BaseColorNode, TintMultiply->A);
	ConnectTo(BaseColorTint, TintMultiply->B);
	ConnectProperty(TintMultiply, MP_BaseColor);

	// ---- Opacity：不透明度来源 → 低/高阈值截取 → 乘以整体强度 ----
	// 来源有四种，用三个静态开关组合出来（勾选只在生成时按 Opacity Source 设好，之后可在 MI 里改）：
	//   Opacity From Alpha  勾上 = 用贴图自带的 Alpha；
	//   Opacity Invert      勾上 = 取反（纯白底上的深色裂纹：1 - 亮度 = 裂纹处不透明）；
	//   Opacity Uniform     勾上 = 整体不透明，不看图案。
	UMaterialExpressionDesaturation* Luminance = Cast<UMaterialExpressionDesaturation>(
		AddNode(UMaterialExpressionDesaturation::StaticClass(), -1100, 600));
	UMaterialExpressionConstant* FullFraction = AddConstant(1.0f);
	if (Luminance)
	{
		ConnectTo(BaseColorNode, Luminance->Input);
		ConnectTo(FullFraction, Luminance->Fraction);
	}

	UMaterialExpressionStaticSwitchParameter* FromAlphaSwitch = Cast<UMaterialExpressionStaticSwitchParameter>(
		AddNode(UMaterialExpressionStaticSwitchParameter::StaticClass(), -820, 520));
	if (FromAlphaSwitch)
	{
		FromAlphaSwitch->ParameterName = TEXT("Opacity From Alpha");
		FromAlphaSwitch->Group = GroupOpacity;
		FromAlphaSwitch->A.Connect(4, BaseColorNode);   // 4 = 贴图的 Alpha 输出
		ConnectTo(Luminance, FromAlphaSwitch->B);
	}

	UMaterialExpressionOneMinus* Inverted = Cast<UMaterialExpressionOneMinus>(
		AddNode(UMaterialExpressionOneMinus::StaticClass(), -580, 600));
	if (Inverted)
	{
		ConnectTo(FromAlphaSwitch, Inverted->Input);
	}

	UMaterialExpressionStaticSwitchParameter* InvertSwitch = Cast<UMaterialExpressionStaticSwitchParameter>(
		AddNode(UMaterialExpressionStaticSwitchParameter::StaticClass(), -360, 520));
	if (InvertSwitch)
	{
		InvertSwitch->ParameterName = TEXT("Opacity Invert");
		InvertSwitch->Group = GroupOpacity;
		ConnectTo(Inverted, InvertSwitch->A);
		ConnectTo(FromAlphaSwitch, InvertSwitch->B);
	}

	UMaterialExpressionConstant* FullValue = AddConstant(1.0f);
	UMaterialExpressionStaticSwitchParameter* UniformSwitch = Cast<UMaterialExpressionStaticSwitchParameter>(
		AddNode(UMaterialExpressionStaticSwitchParameter::StaticClass(), -120, 520));
	if (UniformSwitch)
	{
		UniformSwitch->ParameterName = TEXT("Opacity Uniform");
		UniformSwitch->Group = GroupOpacity;
		ConnectTo(FullValue, UniformSwitch->A);
		ConnectTo(InvertSwitch, UniformSwitch->B);
	}

	// (来源 - Low) / (High - Low)，再截到 0~1：Low~High 之间是柔和过渡，两端完全透明 / 完全不透明。
	UMaterialExpressionScalarParameter* OpacityLow = AddScalar(TEXT("Opacity Low"), GroupOpacity, 0.0f);
	UMaterialExpressionScalarParameter* OpacityHigh = AddScalar(TEXT("Opacity High"), GroupOpacity, 1.0f);
	UMaterialExpressionScalarParameter* OpacityStrength = AddScalar(TEXT("Opacity Strength"), GroupOpacity, 1.0f);

	UMaterialExpressionSubtract* RemoveLow = Cast<UMaterialExpressionSubtract>(
		AddNode(UMaterialExpressionSubtract::StaticClass(), 120, 520));
	ConnectTo(UniformSwitch, RemoveLow->A);
	ConnectTo(OpacityLow, RemoveLow->B);

	UMaterialExpressionSubtract* RangeWidth = Cast<UMaterialExpressionSubtract>(
		AddNode(UMaterialExpressionSubtract::StaticClass(), 120, 700));
	ConnectTo(OpacityHigh, RangeWidth->A);
	ConnectTo(OpacityLow, RangeWidth->B);

	UMaterialExpressionDivide* Normalize = Cast<UMaterialExpressionDivide>(
		AddNode(UMaterialExpressionDivide::StaticClass(), 360, 520));
	ConnectTo(RemoveLow, Normalize->A);
	ConnectTo(RangeWidth, Normalize->B);

	UMaterialExpressionSaturate* Clamped = Cast<UMaterialExpressionSaturate>(
		AddNode(UMaterialExpressionSaturate::StaticClass(), 600, 520));
	ConnectTo(Normalize, Clamped->Input);

	UMaterialExpressionMultiply* Opacity = Cast<UMaterialExpressionMultiply>(
		AddNode(UMaterialExpressionMultiply::StaticClass(), 840, 520));
	ConnectTo(Clamped, Opacity->A);
	ConnectTo(OpacityStrength, Opacity->B);
	ConnectProperty(Opacity, MP_Opacity);

	// 不透明度来源决定三个静态开关的默认值。
	bool bFromAlpha = false;
	bool bInvert = false;
	bool bUniform = false;
	switch (OpacitySource)
	{
	case E7X_AIDecalOpacitySource::ImageAlpha:
	case E7X_AIDecalOpacitySource::AutoBackground:
		bFromAlpha = true;
		break;
	case E7X_AIDecalOpacitySource::LuminanceDark:
		bInvert = true;
		break;
	case E7X_AIDecalOpacitySource::Uniform:
		bUniform = true;
		break;
	case E7X_AIDecalOpacitySource::LuminanceLight:
	default:
		break;
	}
	if (FromAlphaSwitch)
	{
		FromAlphaSwitch->DefaultValue = bFromAlpha ? 1 : 0;
	}
	if (InvertSwitch)
	{
		InvertSwitch->DefaultValue = bInvert ? 1 : 0;
	}
	if (UniformSwitch)
	{
		UniformSwitch->DefaultValue = bUniform ? 1 : 0;
	}

	// ---- Normal：平法线与贴图法线按 Normal Intensity 插值 ----
	if (Normal)
	{
		UMaterialExpressionTextureSampleParameter2D* NormalNode = Cast<UMaterialExpressionTextureSampleParameter2D>(
			AddNode(UMaterialExpressionTextureSampleParameter2D::StaticClass(), -1400, -100));
		NormalNode->ParameterName = TEXT("Normal");
		NormalNode->Group = GroupNormal;
		NormalNode->Texture = Normal;
		NormalNode->SamplerType = SAMPLERTYPE_Normal;
		ConnectTo(UV, NormalNode->Coordinates);

		UMaterialExpressionConstant3Vector* FlatNormal = Cast<UMaterialExpressionConstant3Vector>(
			AddNode(UMaterialExpressionConstant3Vector::StaticClass(), -1400, 60));
		if (FlatNormal)
		{
			FlatNormal->Constant = FLinearColor(0.0f, 0.0f, 1.0f, 1.0f);
		}

		UMaterialExpressionScalarParameter* NormalIntensity = AddScalar(TEXT("Normal Intensity"), GroupNormal, 1.0f);
		UMaterialExpressionLinearInterpolate* NormalLerp = Cast<UMaterialExpressionLinearInterpolate>(
			AddNode(UMaterialExpressionLinearInterpolate::StaticClass(), -750, -100));
		ConnectTo(FlatNormal, NormalLerp->A);
		ConnectTo(_7X_AI_Depth::BuildNormal(Material, NormalNode, UV, Options), NormalLerp->B);
		ConnectTo(NormalIntensity, NormalLerp->Alpha);
		ConnectProperty(NormalLerp, MP_Normal);
	}

	// ---- Roughness：在 Min / Max Roughness 之间重映射 ----
	if (Roughness)
	{
		UMaterialExpressionTextureSampleParameter2D* RoughnessNode = Cast<UMaterialExpressionTextureSampleParameter2D>(
			AddNode(UMaterialExpressionTextureSampleParameter2D::StaticClass(), -1400, 380));
		RoughnessNode->ParameterName = TEXT("Roughness");
		RoughnessNode->Group = GroupRoughness;
		RoughnessNode->Texture = Roughness;
		RoughnessNode->SamplerType = SAMPLERTYPE_Masks;
		ConnectTo(UV, RoughnessNode->Coordinates);

		UMaterialExpressionScalarParameter* RoughnessMin = AddScalar(TEXT("Min Roughness"), GroupRoughness, 0.0f);
		UMaterialExpressionScalarParameter* RoughnessMax = AddScalar(TEXT("Max Roughness"), GroupRoughness, 1.0f);
		UMaterialExpressionLinearInterpolate* RoughnessLerp = Cast<UMaterialExpressionLinearInterpolate>(
			AddNode(UMaterialExpressionLinearInterpolate::StaticClass(), -750, 380));
		ConnectTo(RoughnessMin, RoughnessLerp->A);
		ConnectTo(RoughnessMax, RoughnessLerp->B);
		// 贴图输出 0=RGB，1=R
		RoughnessLerp->Alpha.Connect(1, RoughnessNode);
		ConnectProperty(RoughnessLerp, MP_Roughness);
	}

	// ---- Specular ----
	UMaterialExpressionScalarParameter* SpecularParam = AddScalar(TEXT("Specular"), GroupSpecular, 0.5f);
	ConnectProperty(SpecularParam, MP_Specular);
	// DBuffer 支持金属度，鎏金贴花需要金属反射，不能只有黄色基础色。
	UMaterialExpressionScalarParameter* MetallicParam = AddScalar(TEXT("Metallic"), TEXT("05 Metallic"), Options ? Options->Metallic : 0.0f);
	ConnectProperty(MetallicParam, MP_Metallic);

	_7X_AI_Depth::ApplyMaterialPreset(Material, Options);
	Material->PostEditChange();
	UMaterialEditingLibrary::RecompileMaterial(Material);
	Material->MarkPackageDirty();

	if (UPackage* Package = Material->GetOutermost())
	{
		FAssetRegistryModule::AssetCreated(Material);
		Package->MarkPackageDirty();
	}

	return Material;
}

}

#include "7X_AI_StylizeAssets.h"

#include "7X_AI_StylizeLog.h"
#include "7X_AI_StylizeDepth.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Engine/Texture2D.h"
#include "Factories/MaterialFactoryNew.h"
#include "Factories/MaterialInstanceConstantFactoryNew.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionDesaturation.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionRotator.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionStaticSwitchParameter.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace _7X_AI_Assets
{

FString NormalizePackagePath(const FString& InPath)
{
	FString Path = InPath;
	Path.TrimStartAndEndInline();
	Path.ReplaceInline(TEXT("\\"), TEXT("/"));
	while (Path.EndsWith(TEXT("/")))
	{
		Path.LeftChopInline(1);
	}
	if (!Path.StartsWith(TEXT("/")))
	{
		Path = TEXT("/Game/") + Path;
	}
	return Path;
}

FString SanitizeAssetName(const FString& InName)
{
	FString Name = InName;
	Name.TrimStartAndEndInline();

	FString Result;
	Result.Reserve(Name.Len());
	for (int32 Index = 0; Index < Name.Len(); ++Index)
	{
		const TCHAR Char = Name[Index];
		const bool bIllegal = Char == TEXT(' ') || Char == TEXT('.') || Char == TEXT('/') || Char == TEXT('\\')
			|| Char == TEXT(':') || Char == TEXT('*') || Char == TEXT('?') || Char == TEXT('"')
			|| Char == TEXT('<') || Char == TEXT('>') || Char == TEXT('|');
		Result.AppendChar(bIllegal ? TEXT('_') : Char);
	}

	if (Result.IsEmpty())
	{
		Result = TEXT("AIStylize");
	}
	return Result;
}

FString MakeAssetBaseName(const FString& TextureName)
{
	FString Name = TextureName.TrimStartAndEnd();
	if (Name.StartsWith(TEXT("T_"), ESearchCase::IgnoreCase))
	{
		Name.RightChopInline(2);
	}
	return SanitizeAssetName(Name);
}

bool SaveAssetPackage(UObject* Asset, FString& OutError)
{
	if (!Asset)
	{
		OutError = TEXT("要保存的资产为空。");
		return false;
	}

	UPackage* Package = Asset->GetOutermost();
	if (!Package)
	{
		OutError = TEXT("资产没有所属包。");
		return false;
	}

	Package->MarkPackageDirty();

	const FString FileName = FPackageName::LongPackageNameToFilename(
		Package->GetName(), FPackageName::GetAssetPackageExtension());

	const FString Directory = FPaths::GetPath(FileName);
	if (!Directory.IsEmpty() && !IFileManager::Get().DirectoryExists(*Directory))
	{
		IFileManager::Get().MakeDirectory(*Directory, true);
	}

	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	SaveArgs.SaveFlags = SAVE_NoError;

	const FSavePackageResultStruct SaveResult = UPackage::Save(Package, Asset, *FileName, SaveArgs);
	if (!IsSuccessful(SaveResult.Result))
	{
		OutError = FString::Printf(TEXT("保存资产失败(结果 %d): %s"),
			static_cast<int32>(SaveResult.Result), *FileName);
		return false;
	}

	return true;
}

UTexture2D* CreateTextureAsset(const FString& PackagePath, const FString& AssetName,
	const F7X_RawImage& Image, E7X_AITextureUsage Usage, bool bOverwrite, FString& OutError,
	TextureAddress AddressX, TextureAddress AddressY)
{
	if (!Image.IsValid())
	{
		OutError = TEXT("贴图像素数据无效。");
		return nullptr;
	}

	const FString CleanPath = NormalizePackagePath(PackagePath);
	const FString CleanName = SanitizeAssetName(AssetName);
	const FString PackageName = CleanPath + TEXT("/") + CleanName;

	// 覆盖同名贴图时必须复用磁盘上那个包的实例：新建一个同名的空包会让 SavePackage 直接失败。
	UPackage* Package = FindObject<UPackage>(nullptr, *PackageName);
	UTexture2D* Texture = Package ? FindObject<UTexture2D>(Package, *CleanName) : nullptr;

	if (!Texture && FPackageName::DoesPackageExist(PackageName))
	{
		Texture = LoadObject<UTexture2D>(nullptr, *(PackageName + TEXT(".") + CleanName));
		if (Texture)
		{
			Package = Texture->GetOutermost();
		}
	}

	if (!Package)
	{
		Package = CreatePackage(*PackageName);
	}

	if (!Package)
	{
		OutError = FString::Printf(TEXT("创建包失败: %s"), *PackageName);
		return nullptr;
	}

	if (!Texture)
	{
		Texture = FindObject<UTexture2D>(Package, *CleanName);
	}

	const bool bIsNew = (Texture == nullptr);
	if (bIsNew)
	{
		Texture = NewObject<UTexture2D>(Package, *CleanName, RF_Public | RF_Standalone | RF_Transactional);
	}
	else if (!bOverwrite)
	{
		OutError = FString::Printf(TEXT("资产已存在且未开启覆盖: %s"), *PackageName);
		return nullptr;
	}

	TArray<uint8> RawBGRA;
	RawBGRA.SetNumUninitialized(Image.Pixels.Num() * 4);
	FMemory::Memcpy(RawBGRA.GetData(), Image.Pixels.GetData(), RawBGRA.Num());

	Texture->PreEditChange(nullptr);
	Texture->Source.Init(Image.Width, Image.Height, 1, 1, TSF_BGRA8, RawBGRA.GetData());
	// 寻址方式由调用方按生成模式决定：需要平铺的方向用 Wrap，不衔接的方向用 Clamp，
	// 这样把不无缝的图拿去平铺时看到的是边缘拉长，而不是一条硬接缝。
	Texture->AddressX = AddressX;
	Texture->AddressY = AddressY;
	Texture->Filter = TF_Default;
	Texture->MipGenSettings = TMGS_FromTextureGroup;
	Texture->NeverStream = false;
	Texture->VirtualTextureStreaming = false;
	Texture->CompressionNoAlpha = false;

	switch (Usage)
	{
	case E7X_AITextureUsage::BaseColor:
		Texture->SRGB = true;
		Texture->CompressionSettings = TC_Default;
		Texture->LODGroup = TEXTUREGROUP_World;
		break;

	case E7X_AITextureUsage::Normal:
		Texture->SRGB = false;
		Texture->CompressionSettings = TC_Normalmap;
		Texture->LODGroup = TEXTUREGROUP_WorldNormalMap;
		Texture->CompressionNoAlpha = true;
		break;

	case E7X_AITextureUsage::Mask:
	default:
		Texture->SRGB = false;
		Texture->CompressionSettings = TC_Masks;
		Texture->LODGroup = TEXTUREGROUP_World;
		break;
	}

	Texture->UpdateResource();
	Texture->PostEditChange();
	Package->MarkPackageDirty();

	if (bIsNew)
	{
		FAssetRegistryModule::AssetCreated(Texture);
	}

	return Texture;
}

UMaterial* CreateMaterialAsset(const FString& PackagePath, const FString& AssetName,
	UTexture2D* BaseColor, UTexture2D* Normal, UTexture2D* Roughness, UTexture2D* Metallic, UTexture2D* AO,
	bool bOverwrite, FString& OutError, UTexture2D* Height, const F7X_AIStylizeRequest* Options)
{
	if (!BaseColor)
	{
		OutError = TEXT("缺少基础色贴图，无法创建材质。");
		return nullptr;
	}

	const FString CleanPath = NormalizePackagePath(PackagePath);
	const FString CleanName = SanitizeAssetName(AssetName);
	const FString PackageName = CleanPath + TEXT("/") + CleanName;

	// 覆盖模式下材质可能已存盘但未加载，必须走 LoadObject，否则 CreateAsset 会因包名占用失败。
	const FString ObjectPath = PackageName + TEXT(".") + CleanName;
	UMaterial* Material = FindObject<UMaterial>(nullptr, *ObjectPath);
	if (!Material && FPackageName::DoesPackageExist(PackageName))
	{
		Material = LoadObject<UMaterial>(nullptr, *ObjectPath);
	}

	if (Material && !bOverwrite)
	{
		OutError = FString::Printf(TEXT("材质已存在且未开启覆盖: %s"), *PackageName);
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
		OutError = FString::Printf(TEXT("创建材质失败: %s"), *PackageName);
		return nullptr;
	}

	Material->PreEditChange(nullptr);
	// 覆盖同名材质时先清空旧表达式，避免反复生成后节点越堆越多。
	// 注意不能用 UMaterialEditingLibrary::DeleteAllMaterialExpressions：它一边遍历 GetExpressions()
	// 一边删元素，数组变短后会跳过节点，旧版本的参数就残留在 MI 面板里（实测 dump 能看到上几版的参数）。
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


	// ---- 参数框架：对齐 Fab / glTF 材质实例的分组与命名 ----
	// 分组名带两位序号，MI 面板里的分组顺序就固定成：
	// 01 UV / 02 Base Color / 03 Normal / 04 Roughness / 05 Metallic / 06 Specular / 07 Occlusion
	// 贴图全部改用 TextureSampleParameter2D，MI 面板里可以直接换图（Fab 材质的用法），
	// 参数名带空格是为了在 MI 面板里读起来和 Fab 一致（UE 的 FName 参数名允许空格）。
	const TCHAR* GroupUV = TEXT("01 UV");
	const TCHAR* GroupBaseColor = TEXT("02 Base Color");
	const TCHAR* GroupNormal = TEXT("03 Normal");
	const TCHAR* GroupRoughness = TEXT("04 Roughness");
	const TCHAR* GroupMetallic = TEXT("05 Metallic");
	const TCHAR* GroupSpecular = TEXT("06 Specular");
	const TCHAR* GroupOcclusion = TEXT("07 Occlusion");

	auto AddScalar = [Material](const TCHAR* ParameterName, const TCHAR* GroupName, float DefaultValue, int32 PosX, int32 PosY)
		-> UMaterialExpressionScalarParameter*
	{
		UMaterialExpressionScalarParameter* Node = Cast<UMaterialExpressionScalarParameter>(
			UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionScalarParameter::StaticClass(), PosX, PosY));
		if (Node)
		{
			Node->ParameterName = ParameterName;
			Node->Group = GroupName;
			Node->DefaultValue = DefaultValue;
		}
		return Node;
	};

	auto AddColor = [Material](const TCHAR* ParameterName, const TCHAR* GroupName, const FLinearColor& DefaultValue, int32 PosX, int32 PosY)
		-> UMaterialExpressionVectorParameter*
	{
		UMaterialExpressionVectorParameter* Node = Cast<UMaterialExpressionVectorParameter>(
			UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionVectorParameter::StaticClass(), PosX, PosY));
		if (Node)
		{
			Node->ParameterName = ParameterName;
			Node->Group = GroupName;
			Node->DefaultValue = DefaultValue;
		}
		return Node;
	};

	// 连接方式说明：UMaterialEditingLibrary 的按名字连线要查节点的 Outputs 表，
	// 5.8 里贴图参数 / 去饱和这类节点走 MIR，名字匹配会静默返回 false（没有任何日志），
	// 结果就是「参数都在、线全没接」。这里直接拿 FExpressionInput 引用连，连不上就是空指针，不会静默。
	const auto ConnectTo = [](UMaterialExpression* From, FExpressionInput& To) -> bool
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

	// ---- UV：TexCoord × (UV Scale U, UV Scale V) → Rotator → + (UV Offset U, UV Offset V) ----
	// 五张贴图共用这一套 UV，缩放/旋转/偏移各自独立可调。
	UMaterialExpressionTextureCoordinate* TexCoord = Cast<UMaterialExpressionTextureCoordinate>(
		UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionTextureCoordinate::StaticClass(), -2900, -260));

	UMaterialExpressionScalarParameter* UVScaleU = AddScalar(TEXT("UV Scale U"), GroupUV, 1.0f, -2900, -100);
	UMaterialExpressionScalarParameter* UVScaleV = AddScalar(TEXT("UV Scale V"), GroupUV, 1.0f, -2900, 30);
	UMaterialExpressionAppendVector* UVScale = Cast<UMaterialExpressionAppendVector>(
		UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionAppendVector::StaticClass(), -2650, -40));
	ConnectTo(UVScaleU, UVScale->A);
	ConnectTo(UVScaleV, UVScale->B);

	UMaterialExpressionMultiply* UVScaleMultiply = Cast<UMaterialExpressionMultiply>(
		UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionMultiply::StaticClass(), -2410, -170));
	ConnectTo(TexCoord, UVScaleMultiply->A);
	ConnectTo(UVScale, UVScaleMultiply->B);

	// 旋转：Rotator 的转角 = Time 输入 × Speed。把 Time 接到「UV Rotation」、Speed 设为 1，
	// 旋转角就等于参数值（弧度），而且接上 Time 之后是静态值，不会随时间转动。
	UMaterialExpressionScalarParameter* UVRotation = AddScalar(TEXT("UV Rotation"), GroupUV, 0.0f, -2160, 120);
	UMaterialExpressionRotator* UVRotator = Cast<UMaterialExpressionRotator>(
		UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionRotator::StaticClass(), -2160, -170));
	if (UVRotator)
	{
		UVRotator->Speed = 1.0f;
		UVRotator->CenterX = 0.5f;
		UVRotator->CenterY = 0.5f;
	}
	ConnectTo(UVScaleMultiply, UVRotator->Coordinate);
	ConnectTo(UVRotation, UVRotator->Time);

	UMaterialExpressionScalarParameter* UVOffsetU = AddScalar(TEXT("UV Offset U"), GroupUV, 0.0f, -1910, 120);
	UMaterialExpressionScalarParameter* UVOffsetV = AddScalar(TEXT("UV Offset V"), GroupUV, 0.0f, -1910, 250);
	UMaterialExpressionAppendVector* UVOffset = Cast<UMaterialExpressionAppendVector>(
		UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionAppendVector::StaticClass(), -1660, 180));
	ConnectTo(UVOffsetU, UVOffset->A);
	ConnectTo(UVOffsetV, UVOffset->B);

	UMaterialExpressionAdd* UVAdd = Cast<UMaterialExpressionAdd>(
		UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionAdd::StaticClass(), -1420, -120));
	ConnectTo(UVRotator, UVAdd->A);
	ConnectTo(UVOffset, UVAdd->B);
	UMaterialExpression* TextureUV = _7X_AI_Depth::BuildUV(Material, UVAdd, Height ? Height : Roughness, Options);

	// 贴图一律用 TextureSampleParameter2D：MI 面板里可以直接换图，和 Fab 材质一样。
	auto AddTextureSample = [Material, ConnectTo, TextureUV](const TCHAR* ParameterName, const TCHAR* GroupName,
		UTexture2D* DefaultTexture, EMaterialSamplerType SamplerType, int32 PosX, int32 PosY)
		-> UMaterialExpressionTextureSampleParameter2D*
	{
		if (!DefaultTexture)
		{
			return nullptr;
		}

		UMaterialExpressionTextureSampleParameter2D* Node = Cast<UMaterialExpressionTextureSampleParameter2D>(
			UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionTextureSampleParameter2D::StaticClass(), PosX, PosY));

		if (Node)
		{
			Node->ParameterName = ParameterName;
			Node->Group = GroupName;
			Node->Texture = DefaultTexture;
			Node->SamplerType = SamplerType;
			ConnectTo(TextureUV, Node->Coordinates);
		}
		return Node;
	};

	// ---- Base Color：贴图 × Tint × Brightness → Saturation → Contrast ----
	// 顺序和 Fab 材质实例里看到的顺序一致：BaseColor / BaseColor Tint / Brightness / Saturation / Contrast。
	UMaterialExpressionTextureSampleParameter2D* BaseColorNode = AddTextureSample(
		TEXT("BaseColor"), GroupBaseColor, BaseColor, SAMPLERTYPE_Color, -1400, -460);
	if (!BaseColorNode)
	{
		OutError = TEXT("创建基础色采样节点失败。");
		return nullptr;
	}

	UMaterialExpressionVectorParameter* BaseColorTint = AddColor(TEXT("BaseColor Tint"), GroupBaseColor,
		FLinearColor(1.0f, 1.0f, 1.0f, 1.0f), -1400, -300);
	UMaterialExpressionScalarParameter* Brightness = AddScalar(TEXT("Brightness"), GroupBaseColor, 1.0f, -1400, -170);
	UMaterialExpressionScalarParameter* Saturation = AddScalar(TEXT("Saturation"), GroupBaseColor, 1.0f, -1140, -300);
	UMaterialExpressionScalarParameter* Contrast = AddScalar(TEXT("Contrast"), GroupBaseColor, 1.0f, -1140, -170);

	UMaterialExpressionMultiply* TintMultiply = Cast<UMaterialExpressionMultiply>(
		UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionMultiply::StaticClass(), -1140, -460));
	UMaterialExpressionMultiply* BrightnessMultiply = Cast<UMaterialExpressionMultiply>(
		UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionMultiply::StaticClass(), -900, -460));
	UMaterialExpressionDesaturation* SaturationNode = Cast<UMaterialExpressionDesaturation>(
		UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionDesaturation::StaticClass(), -660, -460));
	UMaterialExpressionConstant3Vector* HalfGray = Cast<UMaterialExpressionConstant3Vector>(
		UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionConstant3Vector::StaticClass(), -660, -650));
	if (HalfGray)
	{
		HalfGray->Constant = FLinearColor(0.5f, 0.5f, 0.5f, 1.0f);
	}
	UMaterialExpressionSubtract* ContrastSubtract = Cast<UMaterialExpressionSubtract>(
		UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionSubtract::StaticClass(), -420, -460));
	UMaterialExpressionMultiply* ContrastMultiply = Cast<UMaterialExpressionMultiply>(
		UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionMultiply::StaticClass(), -190, -460));
	UMaterialExpressionAdd* ContrastAdd = Cast<UMaterialExpressionAdd>(
		UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionAdd::StaticClass(), 50, -460));

	ConnectTo(BaseColorNode, TintMultiply->A);
	ConnectTo(BaseColorTint, TintMultiply->B);
	ConnectTo(TintMultiply, BrightnessMultiply->A);
	ConnectTo(Brightness, BrightnessMultiply->B);
	ConnectTo(BrightnessMultiply, SaturationNode->Input);
	// Desaturation 的 Fraction=1 是全灰；面板 Saturation=1 应保留原色。
	auto* DesaturationAmount = CastChecked<UMaterialExpressionOneMinus>(UMaterialEditingLibrary::CreateMaterialExpression(
		Material, UMaterialExpressionOneMinus::StaticClass(), -900, -300));
	ConnectTo(Saturation, DesaturationAmount->Input);
	ConnectTo(DesaturationAmount, SaturationNode->Fraction);
	// 对比度：(颜色 - 0.5) × Contrast + 0.5
	ConnectTo(SaturationNode, ContrastSubtract->A);
	ConnectTo(HalfGray, ContrastSubtract->B);
	ConnectTo(ContrastSubtract, ContrastMultiply->A);
	ConnectTo(Contrast, ContrastMultiply->B);
	ConnectTo(ContrastMultiply, ContrastAdd->A);
	ConnectTo(HalfGray, ContrastAdd->B);
	ConnectProperty(ContrastAdd, MP_BaseColor);

	// ---- Normal：平法线 (0,0,1) 与贴图法线按 Normal Intensity 插值，1=原样，0=完全平坦 ----
	if (Normal)
	{
		UMaterialExpressionTextureSampleParameter2D* NormalNode = AddTextureSample(
			TEXT("Normal"), GroupNormal, Normal, SAMPLERTYPE_Normal, -1400, -110);
		UMaterialExpressionConstant3Vector* FlatNormal = Cast<UMaterialExpressionConstant3Vector>(
			UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionConstant3Vector::StaticClass(), -1400, 70));
		if (FlatNormal)
		{
			FlatNormal->Constant = FLinearColor(0.0f, 0.0f, 1.0f, 1.0f);
		}

		UMaterialExpressionScalarParameter* NormalIntensity = AddScalar(TEXT("Normal Intensity"), GroupNormal, 1.0f, -1400, 210);
		UMaterialExpressionLinearInterpolate* NormalLerp = Cast<UMaterialExpressionLinearInterpolate>(
			UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionLinearInterpolate::StaticClass(), -1060, -20));

		ConnectTo(FlatNormal, NormalLerp->A);
		ConnectTo(_7X_AI_Depth::BuildNormal(Material, NormalNode, TextureUV, Options), NormalLerp->B);
		ConnectTo(NormalIntensity, NormalLerp->Alpha);
		ConnectProperty(NormalLerp, MP_Normal);
	}

	// ---- Roughness：在 Min / Max Roughness 之间重映射，留出上下限控制 ----
	if (Roughness)
	{
		UMaterialExpressionTextureSampleParameter2D* RoughnessNode = AddTextureSample(
			TEXT("Roughness"), GroupRoughness, Roughness, SAMPLERTYPE_Masks, -1400, 500);
		UMaterialExpressionScalarParameter* RoughnessMin = AddScalar(TEXT("Min Roughness"), GroupRoughness, 0.0f, -1400, 680);
		UMaterialExpressionScalarParameter* RoughnessMax = AddScalar(TEXT("Max Roughness"), GroupRoughness, 1.0f, -1400, 810);

		UMaterialExpressionLinearInterpolate* RoughnessLerp = Cast<UMaterialExpressionLinearInterpolate>(
			UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionLinearInterpolate::StaticClass(), -1060, 560));

		ConnectTo(RoughnessMin, RoughnessLerp->A);
		ConnectTo(RoughnessMax, RoughnessLerp->B);
		// 贴图输出 0=RGB，1=R，这里取 R 通道当粗糙度
		RoughnessLerp->Alpha.Connect(1, RoughnessNode);
		ConnectProperty(RoughnessLerp, MP_Roughness);
	}

	// ---- Metallic：贴图 × Metallic Strength，再用静态开关「Nonmetal Surface」一键归零 ----
	if (Metallic)
	{
		UMaterialExpressionTextureSampleParameter2D* MetallicNode = AddTextureSample(
			TEXT("Metallic"), GroupMetallic, Metallic, SAMPLERTYPE_Masks, -1400, 1080);
		UMaterialExpressionScalarParameter* MetallicStrength = AddScalar(TEXT("Metallic Strength"), GroupMetallic, 1.0f, -1400, 1260);

		UMaterialExpressionMultiply* MetallicMultiply = Cast<UMaterialExpressionMultiply>(
			UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionMultiply::StaticClass(), -1080, 1120));

		UMaterialExpressionConstant* ZeroConstant = Cast<UMaterialExpressionConstant>(
			UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionConstant::StaticClass(), -1080, 1300));
		if (ZeroConstant)
		{
			ZeroConstant->R = 0.0f;
		}

		UMaterialExpressionStaticSwitchParameter* NonmetalSwitch = Cast<UMaterialExpressionStaticSwitchParameter>(
			UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionStaticSwitchParameter::StaticClass(), -820, 1120));
		if (NonmetalSwitch)
		{
			NonmetalSwitch->ParameterName = TEXT("Nonmetal Surface");
			NonmetalSwitch->Group = GroupMetallic;
			// 默认关闭：勾上「Nonmetal Surface」才把金属度压成 0（做塑料、木头、布料时一键切换）。
			NonmetalSwitch->DefaultValue = 0;
		}

		ConnectTo(MetallicStrength, MetallicMultiply->B);
		// 贴图输出 0=RGB，1=R
		MetallicMultiply->A.Connect(1, MetallicNode);
		ConnectTo(ZeroConstant, NonmetalSwitch->A);
		ConnectTo(MetallicMultiply, NonmetalSwitch->B);
		ConnectProperty(NonmetalSwitch, MP_Metallic);
	}

	// ---- Occlusion：与纯白插值，Occlusion Strength 0 = 不压暗 ----
	if (AO)
	{
		UMaterialExpressionTextureSampleParameter2D* AONode = AddTextureSample(
			TEXT("Occlusion"), GroupOcclusion, AO, SAMPLERTYPE_Masks, -1400, 1600);
		UMaterialExpressionConstant* WhiteConstant = Cast<UMaterialExpressionConstant>(
			UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionConstant::StaticClass(), -1400, 1780));
		if (WhiteConstant)
		{
			WhiteConstant->R = 1.0f;
		}

		UMaterialExpressionScalarParameter* OcclusionStrength = AddScalar(TEXT("Occlusion Strength"), GroupOcclusion, 1.0f, -1400, 1910);
		UMaterialExpressionLinearInterpolate* AOLerp = Cast<UMaterialExpressionLinearInterpolate>(
			UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionLinearInterpolate::StaticClass(), -1060, 1680));

		ConnectTo(WhiteConstant, AOLerp->A);
		// 贴图输出 0=RGB，1=R
		AOLerp->B.Connect(1, AONode);
		ConnectTo(OcclusionStrength, AOLerp->Alpha);
		ConnectProperty(AOLerp, MP_AmbientOcclusion);
	}

	// ---- Specular：非金属高光强度（glTF 的 SpecularFactor），默认 0.5 ----
	UMaterialExpressionScalarParameter* SpecularParam = AddScalar(TEXT("Specular"), GroupSpecular, 0.5f, -1400, 2180);
	ConnectProperty(SpecularParam, MP_Specular);

	Material->BlendMode = BLEND_Opaque;
	Material->MaterialDomain = MD_Surface;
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

UMaterialInstanceConstant* CreateMaterialInstanceAsset(const FString& PackagePath, const FString& AssetName,
	UMaterial* Parent, bool bOverwrite, FString& OutError)
{
	if (!Parent)
	{
		OutError = TEXT("缺少父材质，无法创建材质实例。");
		return nullptr;
	}

	const FString CleanPath = NormalizePackagePath(PackagePath);
	const FString CleanName = SanitizeAssetName(AssetName);
	const FString PackageName = CleanPath + TEXT("/") + CleanName;
	const FString ObjectPath = PackageName + TEXT(".") + CleanName;

	UMaterialInstanceConstant* Instance = FindObject<UMaterialInstanceConstant>(nullptr, *ObjectPath);
	if (!Instance && FPackageName::DoesPackageExist(PackageName))
	{
		Instance = LoadObject<UMaterialInstanceConstant>(nullptr, *ObjectPath);
	}

	if (Instance && !bOverwrite)
	{
		OutError = FString::Printf(TEXT("材质实例已存在且未开启覆盖: %s"), *PackageName);
		return nullptr;
	}

	bool bIsNew = false;
	if (Instance)
	{
		if (Instance->Parent != Parent)
		{
			Instance->PreEditChange(nullptr);
			Instance->SetParentEditorOnly(Parent);
			Instance->PostEditChange();
		}
	}
	else
	{
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
		UMaterialInstanceConstantFactoryNew* Factory = NewObject<UMaterialInstanceConstantFactoryNew>();
		Factory->InitialParent = Parent;
		Instance = Cast<UMaterialInstanceConstant>(
			AssetTools.CreateAsset(CleanName, CleanPath, UMaterialInstanceConstant::StaticClass(), Factory));
		bIsNew = true;
	}

	if (!Instance)
	{
		OutError = FString::Printf(TEXT("创建材质实例失败: %s"), *PackageName);
		return nullptr;
	}

	if (bIsNew)
	{
		FAssetRegistryModule::AssetCreated(Instance);
	}
	// 同名父材质会重建表达式；即使 Parent 指针不变，也必须刷新已有 MI 的着色与参数缓存。
	// 使用编辑器标准更新入口，不复制/清空用户的参数覆盖。
	UMaterialEditingLibrary::UpdateMaterialInstance(Instance);
	if (UPackage* Package = Instance->GetOutermost())
	{
		Package->MarkPackageDirty();
	}

	return Instance;
}

UTexture2D* LoadTextureFromAssetFile(const FString& Filename, FString& OutError)
{
	const FString FullPath = FPaths::ConvertRelativePathToFull(Filename);
	if (!FPaths::GetExtension(FullPath).Equals(TEXT("uasset"), ESearchCase::IgnoreCase))
	{
		OutError = FString::Printf(TEXT("不是 .uasset 文件：%s"), *Filename);
		return nullptr;
	}

	FString PackageName;
	if (!FPackageName::TryConvertFilenameToLongPackageName(FullPath, PackageName))
	{
		// 工程目录之外的包：把所在目录挂成一个临时 mount point，之后就能按普通 /Game 路径加载。
		const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::GetPath(FullPath));
		static TMap<FString, FString> ExternalMounts;
		if (const FString* ExistingRoot = ExternalMounts.Find(Directory))
		{
			FPackageName::TryConvertFilenameToLongPackageName(FullPath, PackageName);
		}
		else
		{
			const FString MountRoot = FString::Printf(TEXT("/7XExternal%d/"), ExternalMounts.Num());
			FPackageName::RegisterMountPoint(MountRoot, Directory + TEXT("/"));
			ExternalMounts.Add(Directory, MountRoot);
			UE_LOG(Log7X_AIStylize, Log, TEXT("已把外部目录挂载为 %s -> %s"), *MountRoot, *Directory);
			FPackageName::TryConvertFilenameToLongPackageName(FullPath, PackageName);
		}
	}

	if (PackageName.IsEmpty())
	{
		OutError = FString::Printf(TEXT("无法把这个文件解析成包路径：%s"), *FullPath);
		return nullptr;
	}

	const FString AssetName = FPackageName::GetShortName(PackageName);
	const FString ObjectPath = PackageName + TEXT(".") + AssetName;
	UTexture2D* Texture = LoadObject<UTexture2D>(nullptr, *ObjectPath);
	if (!Texture)
	{
		OutError = FString::Printf(TEXT("包 %s 里没有 Texture2D（可能选到了非贴图资产或未烘焙的虚拟贴图）"), *PackageName);
		return nullptr;
	}

	if (!Texture->Source.IsValid())
	{
		OutError = FString::Printf(TEXT("%s 没有可用的 Source 数据，无法导出成图片。"), *Texture->GetName());
		return nullptr;
	}

	return Texture;
}

UTexture2D* CreateTransientPreviewTexture(const F7X_RawImage& Image)
{
	if (!Image.IsValid())
	{
		return nullptr;
	}

	UTexture2D* Texture = NewObject<UTexture2D>(GetTransientPackage(), NAME_None, RF_Transient);
	if (!Texture)
	{
		return nullptr;
	}

	TArray<uint8> RawBGRA;
	RawBGRA.SetNumUninitialized(Image.Pixels.Num() * 4);
	FMemory::Memcpy(RawBGRA.GetData(), Image.Pixels.GetData(), RawBGRA.Num());

	Texture->Source.Init(Image.Width, Image.Height, 1, 1, TSF_BGRA8, RawBGRA.GetData());
	Texture->SRGB = true;
	// 预览图走未压缩 RGBA8，避免为了显示缩略图去烘焙 DXT。
	Texture->CompressionSettings = TC_VectorDisplacementmap;
	Texture->Filter = TF_Bilinear;
	Texture->AddressX = TA_Clamp;
	Texture->AddressY = TA_Clamp;
	Texture->MipGenSettings = TMGS_NoMipmaps;
	Texture->NeverStream = true;
	Texture->VirtualTextureStreaming = false;
	Texture->UpdateResource();

	return Texture;
}

}

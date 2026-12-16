#include "7X_AI_StylizeDepth.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionBumpOffset.h"
#include "Materials/MaterialExpressionClamp.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionCosine.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionDotProduct.h"
#include "Materials/MaterialExpressionFloor.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionRound.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSine.h"
#include "Materials/MaterialExpressionStaticSwitchParameter.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"

namespace _7X_AI_Depth
{
UMaterialExpression* BuildUV(UMaterial* Material, UMaterialExpression* UV, UTexture2D* Height,
	const F7X_AIStylizeRequest* Options)
{
	const F7X_AIStylizeRequest Defaults;
	const F7X_AIStylizeRequest& Settings = Options ? *Options : Defaults;
	const bool bWrapX = Settings.GenerationMode == E7X_AIGenerationMode::TileBoth
		|| (Settings.GenerationMode == E7X_AIGenerationMode::TileSingleAxis && Settings.TileAxis == E7X_AITileAxis::Horizontal);
	const bool bWrapY = Settings.GenerationMode == E7X_AIGenerationMode::TileBoth
		|| (Settings.GenerationMode == E7X_AIGenerationMode::TileSingleAxis && Settings.TileAxis == E7X_AITileAxis::Vertical);
	int32 NodeIndex = 0;
	auto Node = [&]<typename T>() -> T*
	{
		T* Result = CastChecked<T>(UMaterialEditingLibrary::CreateMaterialExpression(Material, T::StaticClass(),
			-3000 + (NodeIndex % 6) * 260, 2600 + (NodeIndex / 6) * 180));
		++NodeIndex;
		return Result;
	};
	auto Scalar = [&](const TCHAR* Name, float Value, const TCHAR* Group = TEXT("09 Depth"))
	{
		auto* Result = Node.operator()<UMaterialExpressionScalarParameter>();
		Result->ParameterName = Name;
		Result->DefaultValue = Value;
		Result->Group = Group;
		return Result;
	};
	auto Switch = [&](const TCHAR* Name, bool Value, UMaterialExpression* A, UMaterialExpression* B)
	{
		auto* Result = Node.operator()<UMaterialExpressionStaticSwitchParameter>();
		Result->ParameterName = Name;
		Result->DefaultValue = Value;
		Result->Group = TEXT("09 Depth");
		Result->A.Connect(0, A);
		Result->B.Connect(0, B);
		return Result;
	};
	UMaterialExpression* HeightSource = nullptr;
	if (Height)
	{
		auto* HeightSample = Node.operator()<UMaterialExpressionTextureSampleParameter2D>();
		HeightSample->ParameterName = TEXT("Height");
		HeightSample->Group = TEXT("09 Depth");
		HeightSample->Texture = Height;
		HeightSample->SamplerType = SAMPLERTYPE_Masks;
		HeightSample->Coordinates.Connect(0, UV);
		HeightSource = HeightSample;
	}
	else
	{
		auto* Flat = Node.operator()<UMaterialExpressionConstant>();
		Flat->R = 0.5f;
		HeightSource = Flat;
	}
	auto* HeightScale = Node.operator()<UMaterialExpressionMultiply>();
	HeightScale->A.Connect(Height ? 1 : 0, HeightSource);
	HeightScale->B.Connect(0, Scalar(TEXT("Height Contrast"), Settings.HeightContrast));
	auto* HeightAdd = Node.operator()<UMaterialExpressionAdd>();
	HeightAdd->A.Connect(0, HeightScale);
	HeightAdd->B.Connect(0, Scalar(TEXT("Height Bias"), Settings.HeightBias));
	auto* Inverse = Node.operator()<UMaterialExpressionOneMinus>();
	Inverse->Input.Connect(0, HeightAdd);
	UMaterialExpression* CurrentHeight = Switch(TEXT("Invert Height"), Settings.bInvertHeight, Inverse, HeightAdd);

	// 针脚纹理参与视差高度；方向用角度，密度表示每个 UV 单位的线数。
	auto* Angle = Node.operator()<UMaterialExpressionDivide>();
	Angle->A.Connect(0, Scalar(TEXT("Stitch Angle"), Settings.StitchAngle, TEXT("10 Embroidery")));
	Angle->ConstB = 360.0f;
	auto* SinAngle = Node.operator()<UMaterialExpressionSine>();
	SinAngle->Input.Connect(0, Angle);
	SinAngle->Period = 1.0f;
	auto* CosAngle = Node.operator()<UMaterialExpressionCosine>();
	CosAngle->Input.Connect(0, Angle);
	CosAngle->Period = 1.0f;
	auto* Direction = Node.operator()<UMaterialExpressionAppendVector>();
	Direction->A.Connect(0, CosAngle);
	Direction->B.Connect(0, SinAngle);
	auto* Frequency = Node.operator()<UMaterialExpressionMultiply>();
	Frequency->A.Connect(0, Direction);
	Frequency->B.Connect(0, Scalar(TEXT("Stitch Density"), Settings.StitchDensity, TEXT("10 Embroidery")));
	UMaterialExpression* ThreadFrequency = Frequency;
	if (bWrapX || bWrapY)
	{
		auto Component = [&](bool bX, bool bRound) -> UMaterialExpression*
		{
			auto* Mask = Node.operator()<UMaterialExpressionComponentMask>();
			Mask->Input.Connect(0, Frequency);
			Mask->R = bX; Mask->G = !bX; Mask->B = false; Mask->A = false;
			if (!bRound) { return Mask; }
			auto* Integer = Node.operator()<UMaterialExpressionRound>();
			Integer->Input.Connect(0, Mask);
			return Integer;
		};
		auto* Periodic = Node.operator()<UMaterialExpressionAppendVector>();
		Periodic->A.Connect(0, Component(true, bWrapX));
		Periodic->B.Connect(0, Component(false, bWrapY));
		ThreadFrequency = Periodic;
	}
	auto* Projection = Node.operator()<UMaterialExpressionDotProduct>();
	Projection->A.Connect(0, UV);
	Projection->B.Connect(0, ThreadFrequency);
	auto* Wave = Node.operator()<UMaterialExpressionSine>();
	Wave->Input.Connect(0, Projection);
	Wave->Period = 2.0f;
	auto* Ridge = Node.operator()<UMaterialExpressionMultiply>();
	Ridge->A.Connect(0, Wave);
	Ridge->B.Connect(0, Wave);
	auto* ThreadScale = Node.operator()<UMaterialExpressionMultiply>();
	ThreadScale->A.Connect(0, Ridge);
	auto* ThreadAmplitude = Node.operator()<UMaterialExpressionMultiply>();
	ThreadAmplitude->A.Connect(0, Scalar(TEXT("Thread Height"), Settings.ThreadHeight, TEXT("10 Embroidery")));
	ThreadAmplitude->ConstB = 0.12f;
	ThreadScale->B.Connect(0, ThreadAmplitude);
	// 缝线不延伸到主体外，减少透明边缘的视差毛刺。
	auto* HeightMask = Node.operator()<UMaterialExpressionClamp>();
	HeightMask->Input.Connect(0, HeightAdd);
	HeightMask->MinDefault = 0.0f;
	HeightMask->MaxDefault = 1.0f;
	auto* MaskedThread = Node.operator()<UMaterialExpressionMultiply>();
	MaskedThread->A.Connect(0, ThreadScale);
	MaskedThread->B.Connect(0, HeightMask);
	auto* StitchedHeight = Node.operator()<UMaterialExpressionAdd>();
	StitchedHeight->A.Connect(0, CurrentHeight);
	StitchedHeight->B.Connect(0, MaskedThread);
	CurrentHeight = Switch(TEXT("Embroidery Detail"), Settings.StylePreset == E7X_AIStylePreset::Embroidery,
		StitchedHeight, CurrentHeight);
	auto* LayerCount = Node.operator()<UMaterialExpressionClamp>();
	LayerCount->Input.Connect(0, Scalar(TEXT("Paper Layer Count"), Settings.PaperLayerCount, TEXT("11 Paper")));
	LayerCount->MinDefault = 2.0f;
	LayerCount->MaxDefault = 32.0f;
	auto* LayerScale = Node.operator()<UMaterialExpressionMultiply>();
	LayerScale->A.Connect(0, CurrentHeight);
	LayerScale->B.Connect(0, LayerCount);
	auto* Steps = Node.operator()<UMaterialExpressionFloor>();
	Steps->Input.Connect(0, LayerScale);
	auto* Quantized = Node.operator()<UMaterialExpressionDivide>();
	Quantized->A.Connect(0, Steps);
	Quantized->B.Connect(0, LayerCount);
	CurrentHeight = Switch(TEXT("Layered Paper"), Settings.StylePreset == E7X_AIStylePreset::LayeredPaper,
		Quantized, CurrentHeight);
	auto* Reference = Node.operator()<UMaterialExpressionSubtract>();
	Reference->A.Connect(0, CurrentHeight);
	Reference->B.Connect(0, Scalar(TEXT("Depth Reference Plane"), Settings.DepthReferencePlane));
	auto* Bump = Node.operator()<UMaterialExpressionBumpOffset>();
	Bump->Coordinate.Connect(0, UV);
	Bump->Height.Connect(0, Reference);
	Bump->ReferencePlane = 0.0f;
	auto* DepthAmount = Node.operator()<UMaterialExpressionClamp>();
	DepthAmount->Input.Connect(0, Scalar(TEXT("Depth Amount"), Settings.DepthAmount));
	DepthAmount->MinDefault = 0.0f;
	DepthAmount->MaxDefault = 0.1f;
	Bump->HeightRatioInput.Connect(0, DepthAmount);
	return Switch(TEXT("Enable Depth"), Settings.bEnableDepth, Bump, UV);
}

UMaterialExpression* BuildNormal(UMaterial* Material, UMaterialExpression* Normal, UMaterialExpression* UV,
	const F7X_AIStylizeRequest* Options)
{
	if (!Options || Options->StylePreset != E7X_AIStylePreset::Embroidery) { return Normal; }
	auto* Detail = CastChecked<UMaterialExpressionCustom>(UMaterialEditingLibrary::CreateMaterialExpression(
		Material, UMaterialExpressionCustom::StaticClass(), -650, 2000));
	Detail->Description = TEXT("Silk thread normals (also works with Enable Depth OFF)");
	Detail->OutputType = CMOT_Float3;
	Detail->Code = TEXT(
		"float a = radians(Angle); float2 d = float2(cos(a),sin(a));\n"
		"float2 f = d * max(Density,1.0);\n"
		"float2 af = float2(-d.y,d.x) * max(Density,1.0) * 0.18;\n");
	const bool bWrapX = Options->GenerationMode == E7X_AIGenerationMode::TileBoth
		|| (Options->GenerationMode == E7X_AIGenerationMode::TileSingleAxis && Options->TileAxis == E7X_AITileAxis::Horizontal);
	const bool bWrapY = Options->GenerationMode == E7X_AIGenerationMode::TileBoth
		|| (Options->GenerationMode == E7X_AIGenerationMode::TileSingleAxis && Options->TileAxis == E7X_AITileAxis::Vertical);
	if (bWrapX) { Detail->Code += TEXT("f.x = round(f.x); af.x = round(af.x);\n"); }
	if (bWrapY) { Detail->Code += TEXT("f.y = round(f.y); af.y = round(af.y);\n"); }
	Detail->Code += TEXT(
		"float p = dot(UV,f); float along = dot(UV,af);\n"
		"float aa = saturate(1.0 - fwidth(p) * 1.5);\n"
		"float ridge = sin(p * 6.2831853);\n"
		"float segment = 0.75 + 0.25 * sin(along * 6.2831853);\n"
		"float2 slope = float2(-f.x,f.y) / max(length(f),1.0) * ridge * segment * max(ThreadHeight,0.0) * 2.4 * aa * min(length(f) / 100.0, 3.0);\n"
		"return normalize(float3(BaseNormal.xy + slope, max(BaseNormal.z,0.05)));" );
	Detail->Inputs.Empty();
	auto Input = [&](const TCHAR* Name, UMaterialExpression* Expression)
	{
		FCustomInput& Item = Detail->Inputs.AddDefaulted_GetRef();
		Item.InputName = Name;
		Item.Input.Connect(0, Expression);
	};
	auto Scalar = [&](const TCHAR* Name, float Value, int32 Y)
	{
		auto* Result = CastChecked<UMaterialExpressionScalarParameter>(UMaterialEditingLibrary::CreateMaterialExpression(
			Material, UMaterialExpressionScalarParameter::StaticClass(), -1200, Y));
		Result->ParameterName = Name;
		Result->DefaultValue = Value;
		Result->Group = TEXT("10 Embroidery");
		return Result;
	};
	Input(TEXT("BaseNormal"), Normal);
	Input(TEXT("UV"), UV);
	Input(TEXT("Density"), Scalar(TEXT("Stitch Density"), Options->StitchDensity, 2000));
	Input(TEXT("ThreadHeight"), Scalar(TEXT("Thread Height"), Options->ThreadHeight, 2160));
	Input(TEXT("Angle"), Scalar(TEXT("Stitch Angle"), Options->StitchAngle, 2320));
	auto* Switch = CastChecked<UMaterialExpressionStaticSwitchParameter>(UMaterialEditingLibrary::CreateMaterialExpression(
		Material, UMaterialExpressionStaticSwitchParameter::StaticClass(), -350, 2000));
	Switch->ParameterName = TEXT("Embroidery Detail");
	Switch->Group = TEXT("10 Embroidery");
	Switch->DefaultValue = true;
	Switch->A.Connect(0, Detail);
	Switch->B.Connect(0, Normal);
	return Switch;
}

void ApplyMaterialPreset(UMaterial* Material, const F7X_AIStylizeRequest* Options)
{
	if (!Options) { return; }
	float MinRoughness = 0.0f;
	float MaxRoughness = 1.0f;
	float Specular = 0.5f;
	switch (Options->StylePreset)
	{
	case E7X_AIStylePreset::Embroidery: MinRoughness = 0.35f; MaxRoughness = 0.9f; Specular = 0.3f; break;
	case E7X_AIStylePreset::Relief: MinRoughness = 0.5f; MaxRoughness = 1.0f; Specular = 0.25f; break;
	case E7X_AIStylePreset::Lacquer: MinRoughness = 0.04f; MaxRoughness = 0.3f; Specular = 0.8f; break;
	case E7X_AIStylePreset::GildedEmboss: MinRoughness = 0.12f; MaxRoughness = 0.5f; break;
	case E7X_AIStylePreset::LayeredPaper: MinRoughness = 0.7f; MaxRoughness = 1.0f; Specular = 0.15f; break;
	default: break;
	}
	for (UMaterialExpression* Expression : Material->GetExpressions())
	{
		if (auto* Scalar = Cast<UMaterialExpressionScalarParameter>(Expression))
		{
			if (Scalar->ParameterName == TEXT("Min Roughness")) { Scalar->DefaultValue = MinRoughness; }
			if (Scalar->ParameterName == TEXT("Max Roughness")) { Scalar->DefaultValue = MaxRoughness; }
			if (Scalar->ParameterName == TEXT("Specular")) { Scalar->DefaultValue = Specular; }
		}
	}
}
}

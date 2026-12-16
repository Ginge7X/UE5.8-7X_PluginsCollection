#include "Misc/AutomationTest.h"
#include "7X_AI_StylizeAssets.h"
#include "7X_AI_StylizeImage.h"
#include "7X_AI_StylizePBR.h"
#include "AssetCompilingManager.h"
#include "Components/DecalComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureCube.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/Paths.h"
#include "ObjectTools.h"
#include "PreviewScene.h"
#include "RenderingThread.h"
#include "TextureResource.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
struct FCraftView
{
	FString Name;
	UMaterialInterface* Surface = nullptr;
	UMaterialInterface* Decal = nullptr;
	int32 Compare = INDEX_NONE;
};

// Rendering must span editor frames: newly compiled DBuffer material proxies are not
// guaranteed to be published in the same frame as CreateMaterialAsset.
struct FCraftRenderState
{
	FAutomationTestBase* Test = nullptr;
	TUniquePtr<FPreviewScene> Scene;
	UStaticMeshComponent* Plane = nullptr;
	USceneCaptureComponent2D* Capture = nullptr;
	UDecalComponent* Decal = nullptr;
	UTextureRenderTarget2D* Target = nullptr;
	TArray<TStrongObjectPtr<UObject>> Keep;
	TArray<UObject*> Created;
	TArray<FCraftView> Views;
	TArray<F7X_RawImage> Renders;
	int32 Current = 0;
	int32 WaitFrames = 0;
	FString Error;
	FString Folder = TEXT("/Game/7X_AI_Automation/") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	FString Output = FPaths::ProjectSavedDir() / TEXT("7X_AIStylize/CraftVisual");

	template<typename T> T* Retain(T* Object) { if (Object) { Keep.Emplace(Object); } return Object; }
	UTexture2D* Texture(const FString& Name, const F7X_RawImage& Image, E7X_AITextureUsage Usage)
	{
		auto* Result = _7X_AI_Assets::CreateTextureAsset(Folder, Name, Image, Usage, true, Error);
		if (Result) { Created.Add(Result); Result->SetForceMipLevelsToBeResident(60); }
		return Retain(Result);
	}
	bool Init()
	{
		F7X_RawImage Input;
		auto* Cat = LoadObject<UTexture2D>(nullptr, TEXT("/Game/AI_Stylize/Test/T_TEX_AIS_Decal_BaseColor.T_TEX_AIS_Decal_BaseColor"), nullptr, LOAD_NoWarn);
		if (!Cat || !_7X_AI_Image::ReadTextureToRaw(Cat, Input, Error))
		{
			Input.Allocate(256,256);
			for (int32 Y=0; Y<256; ++Y) for (int32 X=0; X<256; ++X)
			{
				float D=FVector2f(X-128,Y-128).Size();
				Input.Pixels[Y*256+X]=D>105 ? FColor(0,0,0,0) : (D>90 || FMath::Abs(X-128)<8 ? FColor(20,14,10) : FColor(235,195,120));
			}
		}
		Input = _7X_AI_Image::Resize(Input,1024,1024);
		Scene = MakeUnique<FPreviewScene>(FPreviewScene::ConstructionValues().SetCreatePhysicsScene(false)
			.SetLightRotation(FRotator(-35,-40,0)).SetLightBrightness(12).SetSkyBrightness(0.8f));
		Scene->SetSkyCubemap(LoadObject<UTextureCube>(nullptr,TEXT("/Engine/MapTemplates/Sky/DaylightAmbientCubemap.DaylightAmbientCubemap")));
		Scene->UpdateCaptureContents();
		Plane = Retain(NewObject<UStaticMeshComponent>());
		Plane->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Plane.Plane")));
		Plane->SetReceivesDecals(true);
		Scene->AddComponent(Plane,FTransform(FRotator::ZeroRotator,FVector::ZeroVector,FVector(2)));
		Capture = Retain(NewObject<USceneCaptureComponent2D>());
		Capture->bCaptureEveryFrame=false; Capture->bCaptureOnMovement=false;
		Capture->bAlwaysPersistRenderingState=true;
		Capture->CaptureSource=SCS_FinalColorLDR;
		Capture->FOVAngle=48;
		Capture->ShowFlags.SetTemporalAA(false); Capture->ShowFlags.SetMotionBlur(false);
		Capture->ShowFlags.SetBloom(false); Capture->ShowFlags.SetFog(false); Capture->ShowFlags.SetAtmosphere(false);
		Capture->ShowFlags.SetDecals(true);
		Capture->PostProcessSettings.bOverride_AutoExposureMethod=true;
		Capture->PostProcessSettings.AutoExposureMethod=AEM_Manual;
		Capture->PostProcessSettings.bOverride_AutoExposureApplyPhysicalCameraExposure=true;
		Capture->PostProcessSettings.AutoExposureApplyPhysicalCameraExposure=false;
		FVector Eye(0,160,230);
		Scene->AddComponent(Capture,FTransform((-Eye).Rotation(),Eye));
		Target = Retain(NewObject<UTextureRenderTarget2D>());
		Target->RenderTargetFormat=RTF_RGBA8; Target->ClearColor=FLinearColor::Black;
		Target->InitAutoFormat(1024,1024); Target->UpdateResourceImmediate(true);
		Capture->TextureTarget=Target;
		Decal = Retain(NewObject<UDecalComponent>());
		Decal->DecalSize=FVector(20,100,100);
		Scene->AddComponent(Decal,FTransform(FRotator(-90,0,0),FVector(0,0,8)));
		Decal->SetVisibility(false);
		F7X_RawImage Gray;
		Gray.Allocate(4,4); for(auto& Pixel:Gray.Pixels) { Pixel=FColor(155,155,155); }
		auto* ReceiverTexture=Texture(TEXT("T_7X_Receiver"),Gray,E7X_AITextureUsage::BaseColor);
		auto* Receiver=_7X_AI_Assets::CreateMaterialAsset(Folder,TEXT("M_7X_Receiver"),ReceiverTexture,nullptr,nullptr,nullptr,nullptr,true,Error);
		if(!Receiver) { Test->AddError(Error); return false; }
		Created.Add(Receiver); Retain(Receiver);
		if(auto* Old=LoadObject<UMaterial>(nullptr,TEXT("/Game/AI_Stylize/Test/M_TEX_AIS_Decal.M_TEX_AIS_Decal"),nullptr,LOAD_NoWarn))
		{ Views.Add({TEXT("006_PreviousDecal"),Receiver,Retain(Old)}); }
		if(auto* Saved=LoadObject<UMaterialInstanceConstant>(nullptr,TEXT("/Game/AI_Stylize/CraftDepthV20/MI_7X_001_EmbroideryCat_AIS_Decal.MI_7X_001_EmbroideryCat_AIS_Decal"),nullptr,LOAD_NoWarn))
		{ Views.Add({TEXT("007_SavedEmbroideryDecal"),Receiver,Retain(Saved)}); }
		for(int32 P=int32(E7X_AIStylePreset::Embroidery); P<int32(E7X_AIStylePreset::Count); ++P)
		{
			F7X_AIStylizeRequest Request;
			_7X_AIStylizePrompt::ApplyPresetDefaults(static_cast<E7X_AIStylePreset>(P),Request);
			F7X_RawImage H,N,R,M,A;
			_7X_AI_PBR::DeriveCraftMaps(Input,Request,H,N,R,M,A);
			FString Prefix=FString::Printf(TEXT("%03d_%s"),P-3,*StaticEnum<E7X_AIStylePreset>()->GetNameStringByValue(P));
			auto* BTex=Texture(TEXT("T_")+Prefix+TEXT("_Color"),Input,E7X_AITextureUsage::BaseColor);
			auto* NTex=Texture(TEXT("T_")+Prefix+TEXT("_Normal"),N,E7X_AITextureUsage::Normal);
			auto* RTex=Texture(TEXT("T_")+Prefix+TEXT("_Roughness"),R,E7X_AITextureUsage::Mask);
			auto* HTex=Texture(TEXT("T_")+Prefix+TEXT("_Height"),H,E7X_AITextureUsage::Mask);
			auto* MTex=Texture(TEXT("T_")+Prefix+TEXT("_Metal"),M,E7X_AITextureUsage::Mask);
			auto* ATex=Texture(TEXT("T_")+Prefix+TEXT("_AO"),A,E7X_AITextureUsage::Mask);
			if(!BTex || !NTex || !RTex || !HTex || !MTex || !ATex) { Test->AddError(Error); return false; }
			auto* Surface=_7X_AI_Assets::CreateMaterialAsset(Folder,TEXT("M_")+Prefix,BTex,NTex,RTex,MTex,ATex,true,Error,HTex,&Request);
			auto* D=_7X_AI_Assets::CreateDecalMaterialAsset(Folder,TEXT("M_")+Prefix+TEXT("_Decal"),BTex,NTex,RTex,
				E7X_AIDecalOpacitySource::ImageAlpha,true,Error,HTex,&Request);
			if(!Surface || !D) { Test->AddError(Error); return false; }
			Created.Add(Surface); Created.Add(D); Retain(Surface); Retain(D);
			// Run the same M -> MI flow as the generation panel. Material instances are the delivered adjustable assets.
			auto* SurfaceMI=_7X_AI_Assets::CreateMaterialInstanceAsset(Folder,TEXT("MI_")+Prefix,Surface,true,Error);
			auto* DecalMI=_7X_AI_Assets::CreateMaterialInstanceAsset(Folder,TEXT("MI_")+Prefix+TEXT("_Decal"),D,true,Error);
			if(!SurfaceMI || !DecalMI) { Test->AddError(Error); return false; }
			Created.Add(SurfaceMI); Created.Add(DecalMI); Retain(SurfaceMI); Retain(DecalMI);
			auto* Flat=Retain(UMaterialInstanceDynamic::Create(Surface,GetTransientPackage()));
			Flat->SetScalarParameterValue(TEXT("Normal Intensity"),0);
			int32 FlatIndex=Views.Num(); Views.Add({Prefix+TEXT("_FlatSurface"),Flat,nullptr});
			Views.Add({Prefix+TEXT("_RaisedSurface"),SurfaceMI,nullptr,FlatIndex});
			int32 BackgroundIndex=Views.Num(); Views.Add({Prefix+TEXT("_Receiver"),Receiver,nullptr});
			Views.Add({Prefix+TEXT("_RaisedDecal"),Receiver,DecalMI,BackgroundIndex});
			if(P==int32(E7X_AIStylePreset::Embroidery))
			{
				auto* NoThread=Retain(UMaterialInstanceDynamic::Create(DecalMI,GetTransientPackage()));
				NoThread->SetScalarParameterValue(TEXT("Thread Height"),0);
				Views.Add({Prefix+TEXT("_NoThreadDecal"),Receiver,NoThread,BackgroundIndex+1});
			}
		}
		FAssetCompilingManager::Get().FinishAllCompilation();
		Renders.SetNum(Views.Num());
		return true;
	}
	bool Update()
	{
		if(Current>=Views.Num())
		{
			Plane->SetMaterial(0,nullptr); Decal->SetDecalMaterial(nullptr);
			Scene->RemoveComponent(Plane); Scene->RemoveComponent(Decal); Scene->RemoveComponent(Capture);
			Keep.Empty(); ObjectTools::DeleteObjects(Created,false);
			Test->AddInfo(TEXT("离屏材质图：")+Output);
			return true;
		}
		const auto& View=Views[Current];
		if(WaitFrames==0)
		{
			Plane->SetMaterial(0,View.Surface);
			Decal->SetDecalMaterial(View.Decal); Decal->SetVisibility(View.Decal!=nullptr);
			Scene->GetWorld()->SendAllEndOfFrameUpdates();
			WaitFrames=1; return false;
		}
		Scene->GetWorld()->SendAllEndOfFrameUpdates(); FlushRenderingCommands();
		Capture->CaptureScene(); FlushRenderingCommands();
		// Warm the capture itself on distinct render frames (waiting without captures does
		// not initialize the new decal's render dependencies in a preview-only scene).
		if(WaitFrames++ < 4) { return false; }
		auto& Image=Renders[Current]; Image.Allocate(1024,1024);
		FReadSurfaceDataFlags Flags(RCM_UNorm); Flags.SetLinearToGamma(false);
		if(!Target->GameThread_GetRenderTargetResource()->ReadPixels(Image.Pixels,Flags)) { Test->AddError(TEXT("离屏读回失败")); }
		int32 Visible=0;
		for(auto& Pixel:Image.Pixels) { Pixel.A=255; Visible+=Pixel.R>10 || Pixel.G>10 || Pixel.B>10; }
		// Overwritten assets can publish render resources later than a newly created test asset.
		// Retry real captures for a bounded number of frames; a persistent black image still fails.
		if (Visible <= 10000 && WaitFrames < 64) { return false; }
		Test->TestTrue(View.Name+TEXT(" 不是全黑画面"),Visible>10000);
		if(!_7X_AI_Image::SavePNGToDisk(Image,Output/(View.Name+TEXT(".png")),Error)) { Test->AddError(Error); }
		if(View.Compare!=INDEX_NONE)
		{
			double Difference=0;
			const auto& Previous=Renders[View.Compare];
			for(int32 I=0; I<Image.Pixels.Num(); ++I)
			{
				Difference+=FMath::Abs(int32(Image.Pixels[I].R)-Previous.Pixels[I].R);
				Difference+=FMath::Abs(int32(Image.Pixels[I].G)-Previous.Pixels[I].G);
				Difference+=FMath::Abs(int32(Image.Pixels[I].B)-Previous.Pixels[I].B);
			}
			Difference/=Image.Pixels.Num()*3.0;
			Test->AddInfo(FString::Printf(TEXT("%s 画面差异 %.3f/255"),*View.Name,Difference));
			Test->TestTrue(View.Name+TEXT(" 参数改变实际画面"),Difference>0.1);
		}
		++Current; WaitFrames=0;
		return false;
	}
};

class FCraftRenderCommand : public IAutomationLatentCommand
{
public:
	explicit FCraftRenderCommand(TSharedPtr<FCraftRenderState> InState):State(MoveTemp(InState)){}
	virtual bool Update() override { return State->Update(); }
private:
	TSharedPtr<FCraftRenderState> State;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7X_AI_CraftVisualTest,"7X.AI.CraftVisual",
	EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool F7X_AI_CraftVisualTest::RunTest(const FString& Parameters)
{
	auto State=MakeShared<FCraftRenderState>(); State->Test=this;
	if(!State->Init()) { return false; }
	ADD_LATENT_AUTOMATION_COMMAND(FCraftRenderCommand(State));
	return true;
}
#endif

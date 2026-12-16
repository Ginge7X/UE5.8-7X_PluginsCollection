#include "S7X_AIStylizePanel.h"

#include "7X_AI_StylizeAssets.h"
#include "7X_AI_StylizeClient.h"
#include "7X_AI_StylizeImage.h"
#include "7X_AI_StylizeLog.h"
#include "7X_AI_StylizeRunner.h"
#include "7X_AI_StylizeSettings.h"

#include "AssetRegistry/AssetData.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SOverlay.h"
#include "Slate/DeferredCleanupSlateBrush.h"
#include "Brushes/SlateImageBrush.h"
#include "ContentBrowserModule.h"
#include "DesktopPlatformModule.h"
#include "DragAndDrop/AssetDragDropOp.h"
#include "Editor.h"
#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "IContentBrowserSingleton.h"
#include "IDesktopPlatform.h"
#include "Input/DragAndDrop.h"
#include "Interfaces/IPluginManager.h"
#include "Materials/Material.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "PropertyCustomizationHelpers.h"
#include "Styling/CoreStyle.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/SoftObjectPath.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "7X_AIStylizePanel"

namespace
{


 FString PresetCardTitle(E7X_AIStylePreset Preset)
 {
 switch(Preset)
 {
 case E7X_AIStylePreset::ToonJoJo: return TEXT("三渲二");
 case E7X_AIStylePreset::AmericanComic: return TEXT("美漫");
 case E7X_AIStylePreset::Shinkai: return TEXT("日式新海诚");
 case E7X_AIStylePreset::Impasto: return TEXT("厚涂");
 case E7X_AIStylePreset::Embroidery: return TEXT("刺绣");
 case E7X_AIStylePreset::Relief: return TEXT("浮雕");
 case E7X_AIStylePreset::Lacquer: return TEXT("雕漆");
 case E7X_AIStylePreset::GildedEmboss: return TEXT("鎏金压纹");
 case E7X_AIStylePreset::LayeredPaper: return TEXT("剪纸");
 default: return FString();
 }
 }

 struct F7XPanelTheme
 {
 const FLinearColor Accent = FLinearColor(0.18f,0.55f,1.0f);
 FSlateRoundedBoxBrush Background{FLinearColor(0.022f,0.027f,0.036f), 8.0f};
 FSlateRoundedBoxBrush Section{FLinearColor(0.042f,0.050f,0.065f),8.0f,FLinearColor(0.09f,0.11f,0.14f),1.0f};
 FSlateRoundedBoxBrush Card{FLinearColor(0.060f,0.073f,0.094f),8.0f,FLinearColor(0.12f,0.15f,0.19f),1.0f};
 FSlateRoundedBoxBrush Selected{FLinearColor(0.045f,0.11f,0.20f),8.0f,Accent,2.0f};
 FButtonStyle Button;
 FButtonStyle Primary;
 FCheckBoxStyle Toggle;
 F7XPanelTheme()
 {
 Button=FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("Button");
 Button.SetNormal(Card).SetHovered(Selected).SetPressed(Selected).SetNormalPadding(FMargin(8,4)).SetPressedPadding(FMargin(8,4));
 Primary=Button;
 Primary.SetNormal(FSlateRoundedBoxBrush(FLinearColor(0.025f,0.24f,0.58f),6.0f));
 Toggle=FCoreStyle::Get().GetWidgetStyle<FCheckBoxStyle>("ToggleButtonCheckbox");
 Toggle.SetUncheckedImage(Card).SetUncheckedHoveredImage(Selected).SetUncheckedPressedImage(Selected)
 .SetCheckedImage(Selected).SetCheckedHoveredImage(Selected).SetCheckedPressedImage(Selected).SetPadding(FMargin(5,4));
 }
 };
 const F7XPanelTheme& PanelTheme() { static const F7XPanelTheme Theme; return Theme; }

 TSharedRef<SWidget> MakePanelSection(const TCHAR* Title, const TCHAR* Hint, TSharedRef<SWidget> Body, bool bCollapsed=false)
 {
 return SNew(SBorder).Tag(FName(*(FString(TEXT("7X.Section."))+Title))).BorderImage(&PanelTheme().Section).Padding(7)
 [
 SNew(SExpandableArea).InitiallyCollapsed(bCollapsed)
 .BorderImage(FCoreStyle::Get().GetBrush("NoBrush"))
 .BodyBorderImage(FCoreStyle::Get().GetBrush("NoBrush"))
 .HeaderPadding(FMargin(0))
 .HeaderContent()
 [
 SNew(STextBlock).Text(FText::FromString(Title)).Font(FCoreStyle::GetDefaultFontStyle("Bold",9))
 .ToolTipText(FText::FromString(Hint))
 ]
 .BodyContent()[ SNew(SBox).Padding(FMargin(0,6,0,0))[Body] ]
 ];
 }

	const TCHAR* GProceduralOption = TEXT("本地推导（快速）");
	const TCHAR* GAtlasOption = TEXT("AI 图集（实验）");


    /** Keeps labels beside controls when there is room, and above them in a narrow left column. */
    class S7XCompactFormRow : public SCompoundWidget
    {
    public:
        SLATE_BEGIN_ARGS(S7XCompactFormRow) {}
            SLATE_ARGUMENT(FString, Label)
            SLATE_DEFAULT_SLOT(FArguments, Content)
        SLATE_END_ARGS()
        void Construct(const FArguments& Args)
        {
            Control = Args._Content.Widget;
            Control->SetTag(FName(*(FString(TEXT("7X.Control.")) + Args._Label)));
            Label = SNew(STextBlock).Text(FText::FromString(Args._Label))
                .Font(FCoreStyle::GetDefaultFontStyle("Regular",8))
                .ColorAndOpacity(FSlateColor::UseSubduedForeground());
            Rebuild(true);
        }
        virtual void Tick(const FGeometry& Geometry, double Time, float Delta) override
        {
            SCompoundWidget::Tick(Geometry,Time,Delta);
            const bool bNewStacked=Geometry.GetLocalSize().X<220.0f;
            if(Geometry.GetLocalSize().X>0 && bNewStacked!=bStacked) Rebuild(bNewStacked);
        }
    private:
        void Rebuild(bool bNewStacked)
        {
            bStacked=bNewStacked;
            ChildSlot.AttachWidget(SNullWidget::NullWidget);
            if(bStacked)
            {
                ChildSlot[SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().Padding(0,3,0,2)[Label.ToSharedRef()]
                    + SVerticalBox::Slot().AutoHeight().Padding(0,0,0,3)[Control.ToSharedRef()]];
            }
            else
            {
                ChildSlot[SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,3,5,3)
                    [SNew(SBox).WidthOverride(56)[Label.ToSharedRef()]]
                    + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(0,3)[Control.ToSharedRef()]];
            }
        }
        bool bStacked=true;
        TSharedPtr<SWidget> Label;
        TSharedPtr<SWidget> Control;
    };

    TSharedRef<SWidget> MakeRow(const FString& Label,TSharedRef<SWidget> Control)
    {
        return SNew(S7XCompactFormRow).Label(Label)[Control];
    }

}

void S7X_AIStylizePanel::Construct(const FArguments& InArgs)
{
	const U7X_AI_StylizeSettings* Settings = U7X_AI_StylizeSettings::Get();
	OutputFolder = Settings ? Settings->DefaultOutputFolder : TEXT("/Game/AI_Stylize");
	bExportLocalPNG = Settings ? Settings->bDefaultExportLocalPNG : true;

	Client = MakeShared<F7X_AI_StylizeClient>();

	// 进度条三套样式：跑的时候沿用编辑器默认的蓝色斜纹 + 填充动画（看起来在流动），
	// 跑完换成纯绿实心并关掉动画，一眼区分「还在做」和「做完了」。
	{
		const FProgressBarStyle DefaultStyle = FCoreStyle::Get().GetWidgetStyle<FProgressBarStyle>(TEXT("ProgressBar"));

		// 进行中：默认样式原样保留（蓝色斜纹 + EnableFillAnimation = true）。
		ProgressBarRunningStyle = DefaultStyle;
		ProgressBarRunningStyle.EnableFillAnimation = true;
		ProgressBarRunningStyle.BackgroundImage.TintColor = FSlateColor(FLinearColor(0.06f, 0.06f, 0.06f, 0.85f));

		// 完成：纯绿实心，动画关闭。
		ProgressBarDoneStyle = DefaultStyle;
		ProgressBarDoneStyle.FillImage = FSlateColorBrush(FLinearColor(0.153f, 0.769f, 0.322f, 1.0f));
		ProgressBarDoneStyle.FillImage.ImageType = ESlateBrushImageType::NoImage;
		ProgressBarDoneStyle.MarqueeImage = ProgressBarDoneStyle.FillImage;
		ProgressBarDoneStyle.BackgroundImage.TintColor = FSlateColor(FLinearColor(0.06f, 0.06f, 0.06f, 0.85f));
		ProgressBarDoneStyle.EnableFillAnimation = false;

		// 空闲 / 已取消：蓝色实心，但不再流动。
		ProgressBarIdleStyle = ProgressBarDoneStyle;
		ProgressBarIdleStyle.FillImage = FSlateColorBrush(FLinearColor(0.235f, 0.478f, 0.839f, 1.0f));
		ProgressBarIdleStyle.FillImage.ImageType = ESlateBrushImageType::NoImage;
		ProgressBarIdleStyle.MarqueeImage = ProgressBarIdleStyle.FillImage;
		ProgressBarIdleStyle.EnableFillAnimation = false;
	}

	// 风格缩略图使用插件自带的 PNG 预览图，
	// 与图片队列缩略图走同一条贴图路径，不依赖内容浏览器资产。
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("7X_AI_Stylize"));
	for (int32 Index = 0; Index < static_cast<int32>(E7X_AIStylePreset::Count); ++Index)
	{
		const E7X_AIStylePreset Preset = static_cast<E7X_AIStylePreset>(Index);
		const FString FileName = _7X_AIStylizePrompt::GetPresetThumbnailFileName(Preset);
		const FString FilePath = Plugin.IsValid()
			? FPaths::Combine(Plugin->GetBaseDir(), TEXT("Resources/StylePresets"), FileName)
			: FString();

		F7X_RawImage Raw;
		FString Error;
		UTexture2D* Preview = nullptr;
		if (!FilePath.IsEmpty() && FPaths::FileExists(FilePath) && _7X_AI_Image::LoadImageFileToRaw(FilePath, Raw, Error))
		{
			Preview = _7X_AI_Assets::CreateTransientPreviewTexture(Raw);
		}

		if (Preview)
		{
			StylePreviewBrushes.Add(FDeferredCleanupSlateBrush::CreateBrush(Preview, FVector2f(Raw.Width, Raw.Height)));
		}
		else
		{
			StylePreviewBrushes.Add(FDeferredCleanupSlateBrush::CreateBrush(FSlateColorBrush(FLinearColor(0.12f, 0.12f, 0.14f, 1.0f))));
			UE_LOG(Log7X_AIStylize, Warning, TEXT("风格缩略图加载失败：%s %s"), *FilePath, *Error);
		}
	}

	// 贴花不透明度来源：下拉框第 N 项对应 E7X_AIDecalOpacitySource 的第 N 个值。
	DecalOpacityOptions.Add(MakeShared<FString>(TEXT("原图 Alpha")));
	DecalOpacityOptions.Add(MakeShared<FString>(TEXT("深色不透明")));
	DecalOpacityOptions.Add(MakeShared<FString>(TEXT("浅色不透明")));
	DecalOpacityOptions.Add(MakeShared<FString>(TEXT("全图不透明")));
	DecalOpacityOptions.Add(MakeShared<FString>(TEXT("自动去背景")));

	// PBR 模式
	PBRModeOptions.Add(MakeShared<FString>(GProceduralOption));
	PBRModeOptions.Add(MakeShared<FString>(GAtlasOption));
	SelectedPBRMode = PBRModeOptions[0];

	// 模型
	ModelOptions.Add(MakeShared<FString>(Settings ? Settings->DefaultModel : TEXT("gpt-image-2.6-flare")));
	ModelOptions.AddUnique(MakeShared<FString>(TEXT("gpt-image-2.6-sunburst")));
	ModelOptions.AddUnique(MakeShared<FString>(TEXT("gpt-image-2")));
	ModelOptions.AddUnique(MakeShared<FString>(TEXT("flux-2-turbo")));
	SelectedModel = ModelOptions[0];

	SettingsBody = SNew(SVerticalBox)
+ SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)
[
MakePanelSection(TEXT("源图片"), TEXT("支持 UE 贴图、磁盘图片和拖入图片。"), SNew(SVerticalBox)
+ SVerticalBox::Slot().AutoHeight().Padding(0,6)
[
SNew(SObjectPropertyEntryBox).AllowedClass(UTexture2D::StaticClass()).AllowClear(true)
.DisplayUseSelected(true).DisplayBrowse(true).DisplayThumbnail(false).DisplayCompactSize(true)
.ObjectPath_Lambda([this](){ return PickedTexture.IsValid()?PickedTexture->GetPathName():FString(); })
.OnObjectChanged(this,&S7X_AIStylizePanel::OnPickedObjectChanged)
]
+ SVerticalBox::Slot().AutoHeight().Padding(0,0,0,6)
[
SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(6,6))
+ SWrapBox::Slot()
[SNew(SButton).Tag("7X.AddSelected").ButtonStyle(&PanelTheme().Button)
.Text(LOCTEXT("AddSelectedV22","加入选中"))
.IsEnabled(this,&S7X_AIStylizePanel::CanAssignPicked)
.OnClicked(this,&S7X_AIStylizePanel::OnAssignPickedClicked)]
+ SWrapBox::Slot()
[SNew(SButton).ButtonStyle(&PanelTheme().Button).Text(LOCTEXT("DiskV22","磁盘添加")).OnClicked(this,&S7X_AIStylizePanel::OnAddFromDiskClicked)]
+ SWrapBox::Slot()
[SNew(SButton).ButtonStyle(&PanelTheme().Button).Text(LOCTEXT("ClearV22","清空")).OnClicked(this,&S7X_AIStylizePanel::OnClearSourcesClicked)]
]
+ SVerticalBox::Slot().AutoHeight()
[
SNew(SBox).HeightOverride(64)
[
SNew(SOverlay)
+ SOverlay::Slot()
[SAssignNew(SourceListView,SListView<TSharedPtr<F7X_AISourceItem>>)
.ListItemsSource(&SourceItems).SelectionMode(ESelectionMode::None)
.OnGenerateRow(this,&S7X_AIStylizePanel::OnGenerateSourceRow)]
+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
[SNew(STextBlock).Text(LOCTEXT("DropV22","拖入图片 / 添加贴图")).AutoWrapText(true)
.ColorAndOpacity(FSlateColor::UseSubduedForeground())
.Visibility_Lambda([this](){return SourceItems.IsEmpty()?EVisibility::HitTestInvisible:EVisibility::Collapsed;})]
]
]
+ SVerticalBox::Slot().AutoHeight().Padding(0,4)
[SNew(STextBlock).Text(this,&S7X_AIStylizePanel::GetSourceSummaryText).ColorAndOpacity(FSlateColor::UseSubduedForeground())]
)
]
+ SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)
[ MakePanelSection(TEXT("生成参数"), TEXT("设置平铺方式、材质用途与输出尺寸。"), SNew(SVerticalBox)
+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 6.0f, 0.0f, 0.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						MakeRow(TEXT("生成模式"),
							SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(4,4))
							+ SWrapBox::Slot()
							
							
							[
								MakeModeToggleButton(
									LOCTEXT("OriginalCompactV23","原图"),
									FText::FromString(_7X_AIStylizePrompt::GetGenerationModeDescription(E7X_AIGenerationMode::Original)),
									[this]() { return GetGenerationModeCheckState(E7X_AIGenerationMode::Original); },
									[this](ECheckBoxState State) { OnGenerationModeChanged(E7X_AIGenerationMode::Original, State); })
							]
							+ SWrapBox::Slot()
							
							
							.Padding(4.0f, 0.0f, 0.0f, 0.0f)
							[
								MakeModeToggleButton(
									LOCTEXT("TileBothCompactV23","四方连续"),
									FText::FromString(_7X_AIStylizePrompt::GetGenerationModeDescription(E7X_AIGenerationMode::TileBoth)),
									[this]() { return GetGenerationModeCheckState(E7X_AIGenerationMode::TileBoth); },
									[this](ECheckBoxState State) { OnGenerationModeChanged(E7X_AIGenerationMode::TileBoth, State); })
							]
							+ SWrapBox::Slot()
							
							
							.Padding(4.0f, 0.0f, 0.0f, 0.0f)
							[
								MakeModeToggleButton(
									LOCTEXT("TileAxisCompactV23","二方连续"),
									FText::FromString(_7X_AIStylizePrompt::GetGenerationModeDescription(E7X_AIGenerationMode::TileSingleAxis)),
									[this]() { return GetGenerationModeCheckState(E7X_AIGenerationMode::TileSingleAxis); },
									[this](ECheckBoxState State) { OnGenerationModeChanged(E7X_AIGenerationMode::TileSingleAxis, State); })
							]
						)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(92.0f, 2.0f, 0.0f, 0.0f)
					[
						SNew(STextBlock)
						.Visibility(EVisibility::Collapsed)
.Text(this, &S7X_AIStylizePanel::GetGenerationModeHintText)
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
						.AutoWrapText(true)
					]

					
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						
						SNew(SBox)
						.Visibility(this, &S7X_AIStylizePanel::GetTileAxisVisibility)
						[
							MakeRow(TEXT("衔接方向"),
							SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(4,4))
							+ SWrapBox::Slot()
							
							
							[
								MakeModeToggleButton(
									FText::FromString(TEXT("左右衔接")),
									LOCTEXT("TileHorizontalTip", "左边缘与右边缘衔接，可以沿水平方向一直平铺（例如饰条、栏杆）"),
									[this]() { return GetTileAxisCheckState(E7X_AITileAxis::Horizontal); },
									[this](ECheckBoxState State) { OnTileAxisChanged(E7X_AITileAxis::Horizontal, State); })
							]
							+ SWrapBox::Slot()
							
							
							.Padding(4.0f, 0.0f, 0.0f, 0.0f)
							[
								MakeModeToggleButton(
									FText::FromString(TEXT("上下衔接")),
									LOCTEXT("TileVerticalTip", "上边缘与下边缘衔接，可以沿垂直方向一直平铺"),
									[this]() { return GetTileAxisCheckState(E7X_AITileAxis::Vertical); },
									[this](ECheckBoxState State) { OnTileAxisChanged(E7X_AITileAxis::Vertical, State); })
							]
						)
						]
					]

					
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SBox)
						.Visibility(this, &S7X_AIStylizePanel::GetSeamlessStrengthVisibility)
						[
							MakeRow(TEXT("无缝化强度"),
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.FillWidth(1.0f)
							.VAlign(VAlign_Center)
							[
								SNew(SSpinBox<float>)
								.MinValue(0.0f)
								.MaxValue(1.0f)
								.Delta(0.05f)
								.Value_Lambda([this]() { return SeamlessStrength; })
								.OnValueChanged(this, &S7X_AIStylizePanel::OnSeamlessStrengthChanged)
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							.Padding(8.0f, 0.0f, 0.0f, 0.0f)
							[
								SNew(STextBlock)
								.Visibility(EVisibility::Collapsed)
.Text(LOCTEXT("SeamlessStrengthHint", "0 = 只靠模型出图；越大接缝越柔和，过渡带重影越明显"))
								.ColorAndOpacity(FSlateColor::UseSubduedForeground())
							]
						)
						]
					]
				]

				
+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 6.0f, 0.0f, 0.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						MakeRow(TEXT("材质模式"),
							SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(4,4))
							+ SWrapBox::Slot()
							
							
							[
								MakeModeToggleButton(
									FText::FromString(_7X_AIStylizePrompt::GetMaterialModeDisplayName(E7X_AIMaterialMode::Surface)),
									FText::FromString(_7X_AIStylizePrompt::GetMaterialModeDescription(E7X_AIMaterialMode::Surface)),
									[this]() { return GetMaterialModeCheckState(E7X_AIMaterialMode::Surface); },
									[this](ECheckBoxState State) { OnMaterialModeChanged(E7X_AIMaterialMode::Surface, State); })
							]
							+ SWrapBox::Slot()
							
							
							.Padding(4.0f, 0.0f, 0.0f, 0.0f)
							[
								MakeModeToggleButton(
									FText::FromString(_7X_AIStylizePrompt::GetMaterialModeDisplayName(E7X_AIMaterialMode::Decal)),
									FText::FromString(_7X_AIStylizePrompt::GetMaterialModeDescription(E7X_AIMaterialMode::Decal)),
									[this]() { return GetMaterialModeCheckState(E7X_AIMaterialMode::Decal); },
									[this](ECheckBoxState State) { OnMaterialModeChanged(E7X_AIMaterialMode::Decal, State); })
							]
						)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(92.0f, 2.0f, 0.0f, 0.0f)
					[
						SNew(STextBlock)
						.Visibility(EVisibility::Collapsed)
.Text(this, &S7X_AIStylizePanel::GetMaterialModeHintText)
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
						.AutoWrapText(true)
					]

					
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SBox)
						.Visibility(this, &S7X_AIStylizePanel::GetDecalOptionVisibility)
						[
							MakeRow(TEXT("不透明度"),
							SNew(SComboBox<TSharedPtr<FString>>)
							.OptionsSource(&DecalOpacityOptions)
							.InitiallySelectedItem(DecalOpacityOptions[static_cast<int32>(DecalOpacitySource)])
							.OnSelectionChanged(this, &S7X_AIStylizePanel::OnDecalOpacitySourceChanged)
							.OnGenerateWidget_Lambda([](TSharedPtr<FString> Item)
							{
								return SNew(STextBlock).Text(FText::FromString(Item.IsValid() ? *Item : FString()));
							})
							.ToolTipText(LOCTEXT("DecalOpacityTip", "自动模式优先保留 Alpha，或移除边缘连通的白色、灰色、棋盘格背景。主体内部的浅色区域保留。"))
							[
								SNew(STextBlock)
								.Text_Lambda([this]()
								{
									const int32 Index = static_cast<int32>(DecalOpacitySource);
									return DecalOpacityOptions.IsValidIndex(Index)
										? FText::FromString(*DecalOpacityOptions[Index])
										: FText::GetEmpty();
								})
							]
						)
						]
					]
				]
+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SBox)
					.Visibility_Lambda([this]() { return MaterialMode == E7X_AIMaterialMode::Decal && DecalOpacitySource == E7X_AIDecalOpacitySource::AutoBackground ? EVisibility::Visible : EVisibility::Collapsed; })
					[
						MakeRow(TEXT("背景容差"),
							SNew(SSpinBox<float>)
							.MinValue(0.0f).MaxValue(64.0f)
							.Value_Lambda([this]() { return BackgroundTolerance; })
							.OnValueChanged_Lambda([this](float Value) { BackgroundTolerance = Value; })
							.ToolTipText(LOCTEXT("BackgroundTolerance", "0 到 64，默认 24。背景残留可适当增大，主体边缘被误删时减小。")))
					]
				]
+ SVerticalBox::Slot()
				.AutoHeight()
				[
					MakeRow(TEXT("输出规格"),
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(4,4))
							+ SWrapBox::Slot()
							
							
							[
								SNew(SCheckBox)
								.Style(&PanelTheme().Toggle)
								.IsChecked_Lambda([this]() { return GetResolutionCheckState(E7X_AIResolutionPreset::R1K); })
								.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { OnResolutionPresetChanged(E7X_AIResolutionPreset::R1K, State); })
								.ToolTipText(LOCTEXT("R1KTip", "1024 × 1024，出图最快，适合预览与远景"))
								[
									SNew(SBox).MinDesiredWidth(26.0f)
									[
										SNew(STextBlock).Text(LOCTEXT("R1K", "1K")).Justification(ETextJustify::Center)
									]
								]
							]
							+ SWrapBox::Slot()
							
							
							.Padding(4.0f, 0.0f, 0.0f, 0.0f)
							[
								SNew(SCheckBox)
								.Style(&PanelTheme().Toggle)
								.IsChecked_Lambda([this]() { return GetResolutionCheckState(E7X_AIResolutionPreset::R2K); })
								.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { OnResolutionPresetChanged(E7X_AIResolutionPreset::R2K, State); })
								.ToolTipText(LOCTEXT("R2KTip", "2048 × 2048，普通场景的常规精度"))
								[
									SNew(SBox).MinDesiredWidth(26.0f)
									[
										SNew(STextBlock).Text(LOCTEXT("R2K", "2K")).Justification(ETextJustify::Center)
									]
								]
							]
							+ SWrapBox::Slot()
							
							
							.Padding(4.0f, 0.0f, 0.0f, 0.0f)
							[
								SNew(SCheckBox)
								.Style(&PanelTheme().Toggle)
								.IsChecked_Lambda([this]() { return GetResolutionCheckState(E7X_AIResolutionPreset::R4K); })
								.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { OnResolutionPresetChanged(E7X_AIResolutionPreset::R4K, State); })
								.ToolTipText(LOCTEXT("R4KTip", "4096 × 4096，特写用，内存与显存占用较高"))
								[
									SNew(SBox).MinDesiredWidth(26.0f)
									[
										SNew(STextBlock).Text(LOCTEXT("R4K", "4K")).Justification(ETextJustify::Center)
									]
								]
							]
							+ SWrapBox::Slot()
							
							
							.Padding(4.0f, 0.0f, 0.0f, 0.0f)
							[
								SNew(SCheckBox)
								.Style(&PanelTheme().Toggle)
								.IsChecked_Lambda([this]() { return GetResolutionCheckState(E7X_AIResolutionPreset::Custom); })
								.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { OnResolutionPresetChanged(E7X_AIResolutionPreset::Custom, State); })
								.ToolTipText(LOCTEXT("CustomTip", "自己填宽高，可做非正方形的长条贴图"))
								[
									SNew(SBox).MinDesiredWidth(26.0f)
									[
										SNew(STextBlock).Text(LOCTEXT("CustomSize", "自定义")).Justification(ETextJustify::Center)
									]
								]
							]
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0.0f, 4.0f, 0.0f, 0.0f)
						[
							SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(4,4))
							+ SWrapBox::Slot()
							
							
							[
								SNew(SSpinBox<int32>)
								.MinValue(64)
								.MaxValue(4096)
								.MinSliderValue(256)
								.MaxSliderValue(4096)
								.Delta(64)
								.Visibility(this, &S7X_AIStylizePanel::GetCustomSizeVisibility)
								.ToolTipText(LOCTEXT("WidthTip", "目标宽度（像素）。生成后贴图会对齐到这个尺寸。"))
								.Value_Lambda([this]() { return RequestedWidth; })
								.OnValueChanged(this, &S7X_AIStylizePanel::OnRequestedWidthChanged)
							]
							+ SWrapBox::Slot()
							
							
							.Padding(6.0f, 0.0f)
							[
								SNew(STextBlock)
								.Text(LOCTEXT("SizeTimes", "×"))
								.Visibility(this, &S7X_AIStylizePanel::GetCustomSizeVisibility)
							]
							+ SWrapBox::Slot()
							
							
							[
								SNew(SSpinBox<int32>)
								.MinValue(64)
								.MaxValue(4096)
								.MinSliderValue(256)
								.MaxSliderValue(4096)
								.Delta(64)
								.Visibility(this, &S7X_AIStylizePanel::GetCustomSizeVisibility)
								.ToolTipText(LOCTEXT("HeightTip", "目标高度（像素）。"))
								.Value_Lambda([this]() { return RequestedHeight; })
								.OnValueChanged(this, &S7X_AIStylizePanel::OnRequestedHeightChanged)
							]
							+ SWrapBox::Slot()
							
							
							.Padding(10.0f, 0.0f, 0.0f, 0.0f)
							[
								SNew(STextBlock)
								.Visibility(EVisibility::Collapsed)
.Text(this, &S7X_AIStylizePanel::GetSizeHintText)
								.ColorAndOpacity(FSlateColor::UseSubduedForeground())
								.AutoWrapText(true)
							]
						]
					)
				]
+ SVerticalBox::Slot()
				.AutoHeight()
				[
					MakeRow(TEXT("生成速度"),
						SNew(SCheckBox)
						.IsChecked_Lambda([this]() { return bFastGeneration ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { bFastGeneration = State == ECheckBoxState::Checked; })
						.ToolTipText(LOCTEXT("FastGenerationHint", "GPT Image 兼容模型发送 quality=low，细节可能减少。网关是否生效及实际等待时间由服务端决定。关闭后使用服务端默认质量。"))
						[
							SNew(STextBlock).Text(LOCTEXT("FastGeneration", "快速模式"))
						])
				], false) ]
+ SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)
[ MakePanelSection(TEXT("追加提示词"), TEXT("保留预设风格，补充你希望改变的细节。"), SNew(SVerticalBox)
+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 6.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 3.0f)
					[
					SNew(STextBlock)
					.Visibility(EVisibility::Collapsed)
.Text(LOCTEXT("PromptLabel", "追加提示词（可选，在预设基础上补充；切换预设不会覆盖）"))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SBox)
						.HeightOverride(72.0f)
						[
						SNew(SMultiLineEditableTextBox)
						.Text_Lambda([this]() { return FText::FromString(PromptText); })
						.OnTextChanged_Lambda([this](const FText& NewText) { PromptText = NewText.ToString(); })
						.HintText(LOCTEXT("ExtraPromptHint", "补充颜色、细节等要求（可选）"))
						.AutoWrapText(true)
							.AlwaysShowScrollbars(false)
					]
				]
				]

				, false) ]
+ SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)
[ MakePanelSection(TEXT("深度与工艺"), TEXT("工艺法线始终生效；BumpOffset 控制斜视视差。"), SNew(SVerticalBox)
+ SVerticalBox::Slot().AutoHeight()
				[
					MakeRow(TEXT("视差深度"),
						SNew(SCheckBox)
						.IsChecked_Lambda([this]() { return bEnableDepth ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { bEnableDepth = State == ECheckBoxState::Checked; })
						.ToolTipText(LOCTEXT("CraftDepthHint", "BumpOffset 控制斜视时的视差。工艺轮廓法线与刺绣针脚法线不依赖此开关；不会改变几何轮廓或产生真实厚度投影。"))
						[
							SNew(STextBlock).Text(LOCTEXT("EnableDepth", "启用 BumpOffset"))
						])
				]
+ SVerticalBox::Slot().AutoHeight()
				[
					MakeRow(TEXT("深度强度"),
						SNew(SSpinBox<float>).MinValue(0.0f).MaxValue(0.1f)
						.Value_Lambda([this]() { return DepthAmount; })
						.OnValueChanged_Lambda([this](float Value) { DepthAmount = Value; }))
				]
+ SVerticalBox::Slot().AutoHeight()
				[
					MakeRow(TEXT("高度对比"),
						SNew(SSpinBox<float>).MinValue(0.0f).MaxValue(4.0f)
						.Value_Lambda([this]() { return HeightContrast; })
						.OnValueChanged_Lambda([this](float Value) { HeightContrast = Value; }))
				]
+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SBox)
					.Visibility_Lambda([this]() { return SelectedStylePreset == E7X_AIStylePreset::Embroidery ? EVisibility::Visible : EVisibility::Collapsed; })
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()
						[
							MakeRow(TEXT("针脚密度"), SNew(SSpinBox<float>).MinValue(1.0f).MaxValue(512.0f)
								.Value_Lambda([this]() { return StitchDensity; })
								.OnValueChanged_Lambda([this](float Value) { StitchDensity = Value; }))
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							MakeRow(TEXT("丝线高度"), SNew(SSpinBox<float>).MinValue(0.0f).MaxValue(1.0f)
								.Value_Lambda([this]() { return ThreadHeight; })
								.OnValueChanged_Lambda([this](float Value) { ThreadHeight = Value; })
								.ToolTipText(LOCTEXT("ThreadReliefHint", "同时影响针脚法线和开启后的视差；在 MI 的 10 Embroidery 分组可以实时调整。")))
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							MakeRow(TEXT("针脚方向"), SNew(SSpinBox<float>).MinValue(0.0f).MaxValue(360.0f)
								.Value_Lambda([this]() { return StitchAngle; })
								.OnValueChanged_Lambda([this](float Value) { StitchAngle = Value; }))
						]
					]
				]
+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SBox)
					.Visibility_Lambda([this]() { return SelectedStylePreset == E7X_AIStylePreset::LayeredPaper ? EVisibility::Visible : EVisibility::Collapsed; })
					[
						MakeRow(TEXT("纸雕层数"), SNew(SSpinBox<float>).MinValue(2.0f).MaxValue(32.0f)
							.Value_Lambda([this]() { return PaperLayerCount; })
							.OnValueChanged_Lambda([this](float Value) { PaperLayerCount = Value; })
							.ToolTipText(LOCTEXT("PaperLayerHint", "生成时重建纸层高度、法线和 AO；生成后 MI 中的同名参数只调整视差分层，改变真实法线层数请重新本地生成。")))
					]
				]
				, true) ]
+ SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)
[ MakePanelSection(TEXT("PBR 贴图"), TEXT("调整法线、粗糙度、金属度与环境遮蔽。"), SNew(SVerticalBox)
+ SVerticalBox::Slot()
				.AutoHeight()
				[
					MakeRow(TEXT("PBR 方式"),
						SNew(SComboBox<TSharedPtr<FString>>)
						.OptionsSource(&PBRModeOptions)
						.InitiallySelectedItem(SelectedPBRMode)
						.OnSelectionChanged(this, &S7X_AIStylizePanel::OnPBRModeChanged)
						.OnGenerateWidget_Lambda([](TSharedPtr<FString> Item)
						{
							return SNew(STextBlock).Text(FText::FromString(Item.IsValid() ? *Item : FString()));
						})
						[
							SNew(STextBlock)
							.Text_Lambda([this]()
							{
								return FText::FromString(SelectedPBRMode.IsValid() ? *SelectedPBRMode : FString());
							})
						])
				]

				
+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 6.0f, 0.0f, 0.0f)
				[
					SNew(SBorder)
					.BorderImage(&PanelTheme().Section)
					.Padding(8.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()
						[
							MakeRow(TEXT("法线强度"),
								SNew(SSpinBox<float>)
								.MinValue(0.0f).MaxValue(5.0f).Delta(0.1f)
								.Value_Lambda([this]() { return NormalStrength; })
								.OnValueChanged(this, &S7X_AIStylizePanel::OnNormalStrengthChanged))
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							MakeRow(TEXT("粗糙度基准"),
								SNew(SSpinBox<float>)
								.MinValue(0.0f).MaxValue(1.0f).Delta(0.02f)
								.Value_Lambda([this]() { return RoughnessBase; })
								.OnValueChanged(this, &S7X_AIStylizePanel::OnRoughnessBaseChanged))
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							MakeRow(TEXT("粗糙度对比"),
								SNew(SSpinBox<float>)
								.MinValue(0.0f).MaxValue(1.5f).Delta(0.05f)
								.Value_Lambda([this]() { return RoughnessContrast; })
								.OnValueChanged(this, &S7X_AIStylizePanel::OnRoughnessContrastChanged))
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							MakeRow(TEXT("金属度"),
								SNew(SSpinBox<float>)
								.MinValue(0.0f).MaxValue(1.0f).Delta(0.02f)
								.Value_Lambda([this]() { return Metallic; })
								.OnValueChanged(this, &S7X_AIStylizePanel::OnMetallicChanged))
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							MakeRow(TEXT("AO 强度"),
								SNew(SSpinBox<float>)
								.MinValue(0.0f).MaxValue(4.0f).Delta(0.05f)
								.Value_Lambda([this]() { return AOStrength; })
								.OnValueChanged(this, &S7X_AIStylizePanel::OnAOStrengthChanged))
						]
					]
				], true) ]
+ SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)
[ MakePanelSection(TEXT("输出与保存"), TEXT("生成 UE 材质资产，并可保存本地 PNG。"), SNew(SVerticalBox)
+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 6.0f, 0.0f, 0.0f)
				[
					MakeRow(TEXT("输出目录"),
						SNew(SEditableTextBox)
						.Text_Lambda([this]() { return FText::FromString(OutputFolder); })
						.OnTextChanged_Lambda([this](const FText& NewText) { OutputFolder = NewText.ToString(); })
						.HintText(LOCTEXT("OutputHint", "/Game/AI_Stylize"))
						.ToolTipText(LOCTEXT("OutputTip", "UE 资产输出目录，必须是 /Game 下的游戏路径"))
					)
				]
+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 2.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SCheckBox)
						.IsChecked_Lambda([this]() { return bExportLocalPNG ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { bExportLocalPNG = (State == ECheckBoxState::Checked); })
						[
							SNew(STextBlock).Text(LOCTEXT("ExportPNG", "保存本地 PNG"))
						]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0,6,0,0)
					[
						SNew(SCheckBox)
						.IsChecked_Lambda([this]() { return bOpenMaterialAfterGenerate ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { bOpenMaterialAfterGenerate = (State == ECheckBoxState::Checked); })
						[
							SNew(STextBlock).Text(LOCTEXT("OpenMaterial", "完成后打开材质"))
						]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0,6,0,0)
					[
						SNew(SCheckBox)
						.IsChecked_Lambda([this]() { return bCreateMaterialInstance ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { bCreateMaterialInstance = (State == ECheckBoxState::Checked); })
						.ToolTipText(LOCTEXT("MakeMITip", "额外生成 MI_ 材质实例，调参走实例、主材质不动（Fab 的常见用法）"))
						[
							SNew(STextBlock).Text(LOCTEXT("MakeMI", "生成材质实例 MI"))
						]
					]
				], true) ]
+ SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)
[ MakePanelSection(TEXT("接口配置"), TEXT("服务地址、模型与 API Key。"), MakeServiceSettings(), true) ];
	PresetBody = SNew(SVerticalBox)
 + SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)
 [ SNew(STextBlock).Text(LOCTEXT("ChooseEffectV21","选择效果")).Font(FCoreStyle::GetDefaultFontStyle("Bold",10)) ]
 + SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)
 [
 SNew(SHorizontalBox)
 + SHorizontalBox::Slot().FillWidth(1).Padding(0,0,4,0)
 [ MakeModeToggleButton(LOCTEXT("StylizedTabV21","风格化"), LOCTEXT("StylizedTabHintV21","三渲二、美漫、日式新海诚、厚涂"),
 [this](){ return bSpecialEffectsTab ? ECheckBoxState::Unchecked : ECheckBoxState::Checked; },
 [this](ECheckBoxState State){ if(State==ECheckBoxState::Checked) bSpecialEffectsTab=false; }) ]
 + SHorizontalBox::Slot().FillWidth(1).Padding(4,0,0,0)
 [ MakeModeToggleButton(LOCTEXT("SpecialTabV21","特殊效果"), LOCTEXT("SpecialTabHintV21","刺绣、浮雕、漆器、鎏金与层叠纸雕"),
 [this](){ return bSpecialEffectsTab ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; },
 [this](ECheckBoxState State){ if(State==ECheckBoxState::Checked) bSpecialEffectsTab=true; }) ]
 ]
 + SVerticalBox::Slot().AutoHeight().Padding(0,0,0,0)
 [ SAssignNew(PresetGridHost,SBox)[MakeStylePresetGrid()] ]
 + SVerticalBox::Slot().AutoHeight().Padding(0,8,0,8)
 [ SNew(STextBlock).Text_Lambda([this](){ return FText::FromString(FString(TEXT("当前预设："))+PresetCardTitle(SelectedStylePreset)); }).AutoWrapText(true).ColorAndOpacity(PanelTheme().Accent) ];

	ChildSlot
[
 SNew(SDPIScaler).DPIScale_Lambda([this](){return GetPanelScale();})
 [
 SNew(SBorder).BorderImage(&PanelTheme().Background).Padding(8)
 [
 SNew(SVerticalBox)
 + SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)
 [
 SNew(SVerticalBox)
 + SVerticalBox::Slot().AutoHeight()
 [ SNew(STextBlock).Text(LOCTEXT("PanelTitleV21","材质风格化")).Font(FCoreStyle::GetDefaultFontStyle("Bold",14)) ]
 

 ]
 + SVerticalBox::Slot().FillHeight(1)
 [
 SAssignNew(ResponsiveBodyHost, SBox)
 ]
 
+ SVerticalBox::Slot().AutoHeight().Padding(0,8,0,0)
[
SNew(SVerticalBox)
+ SVerticalBox::Slot().AutoHeight()
[
SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(6,6))
+ SWrapBox::Slot()
[SNew(SButton).Tag("7X.Generate").ButtonStyle(&PanelTheme().Primary).ContentPadding(FMargin(18,8))
.Text(LOCTEXT("GenerateV22","开始生成")).IsEnabled_Lambda([this](){return !bBusy;})
.OnClicked(this,&S7X_AIStylizePanel::OnGenerateClicked)]
+ SWrapBox::Slot()
[SNew(SButton).Tag("7X.LocalDecal").ButtonStyle(&PanelTheme().Button)
.Text(LOCTEXT("LocalV22","本地去背景")).ToolTipText(LOCTEXT("LocalHintV22","使用现有图片去背景并生成贴花材质，不调用图像 API。"))
.IsEnabled_Lambda([this](){return !bBusy;}).OnClicked(this,&S7X_AIStylizePanel::OnLocalDecalClicked)]
+ SWrapBox::Slot()
[SNew(SButton).Tag("7X.Cancel").ButtonStyle(&PanelTheme().Button).Text(LOCTEXT("CancelV22","取消"))
.IsEnabled_Lambda([this](){return bBusy;}).OnClicked(this,&S7X_AIStylizePanel::OnCancelClicked)]
+ SWrapBox::Slot()
[SNew(SButton).Tag("7X.Output").ButtonStyle(&PanelTheme().Button).Text(LOCTEXT("OutputV22","输出目录"))
.OnClicked(this,&S7X_AIStylizePanel::OnOpenFolderClicked)]
]
+ SVerticalBox::Slot().AutoHeight().Padding(0,4)
[SNew(STextBlock).Text(this,&S7X_AIStylizePanel::GetStatusText).AutoWrapText(true)
.Visibility_Lambda([this](){return StatusText.IsEmpty()?EVisibility::Collapsed:EVisibility::Visible;})]
+ SVerticalBox::Slot().AutoHeight()
[
SNew(SHorizontalBox)
+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
[SNew(SBox).HeightOverride(6)
[SAssignNew(ProgressBarWidget,SProgressBar).Style(&ProgressBarIdleStyle).Percent(this,&S7X_AIStylizePanel::GetProgressFraction)]]
+ SHorizontalBox::Slot().AutoWidth().Padding(8,0,0,0)
[SNew(STextBlock).Text(this,&S7X_AIStylizePanel::GetProgressPercentText).ColorAndOpacity(FSlateColor::UseSubduedForeground())]
]
]

 + SVerticalBox::Slot().AutoHeight().Padding(0,8,0,0)
 [
 SNew(SExpandableArea).InitiallyCollapsed(true)
 .HeaderContent()[ SNew(STextBlock).Text(LOCTEXT("LogV21","任务日志")).Font(FCoreStyle::GetDefaultFontStyle("Bold",10)) ]
 .BodyContent()[ SNew(SBox).HeightOverride(120)
 [ SNew(SMultiLineEditableTextBox).Text(this, &S7X_AIStylizePanel::GetLogText).IsReadOnly(true).AutoWrapText(true) ] ]
 ]
 ]
 ]
];
	UpdateResponsiveLayout(1024.0f);
	if (!GIsAutomationTesting) { RefreshModelList(); }

	// 打开面板时，如果内容浏览器里已经选中贴图，先填进槽位，省一次点击。
	if (!PickedTexture.IsValid())
	{
		const TArray<UTexture2D*> Selected = GetContentBrowserSelectedTextures();
		if (Selected.Num() > 0)
		{
			PickedTexture = Selected[0];
		}
	}

	AppendLog(TEXT("就绪：内容浏览器选中贴图后点「→ 加入列表」，或直接把贴图/图片/.uasset 拖进面板。"));
}


void S7X_AIStylizePanel::Tick(const FGeometry& AllottedGeometry, const double CurrentTime, const float DeltaTime)
{
 SCompoundWidget::Tick(AllottedGeometry,CurrentTime,DeltaTime);
 UpdateResponsiveLayout(AllottedGeometry.GetLocalSize().X);
 const int32 NewColumns=GetPresetColumnCount();
 if(PresetGridHost.IsValid() && PresetColumns!=NewColumns)
 {
  PresetColumns=NewColumns;
  PresetGridHost->SetContent(MakeStylePresetGrid());
 }
}


void S7X_AIStylizePanel::UpdateResponsiveLayout(float Width)
{
    if(Width<=0 || !ResponsiveBodyHost.IsValid()) return;
    LayoutWidth=Width;
    bCompactLayout=Width<820.0f;
    if(bLayoutInitialized) return;
    bLayoutInitialized=true;
    // Keep both columns mounted so resizing never resets values or scroll positions.
    ResponsiveBodyHost->SetContent(
        SNew(SSplitter).Orientation(Orient_Horizontal).PhysicalSplitterHandleSize(6)
        + SSplitter::Slot().Value(0.48f).MinSize(120)
        [SAssignNew(SettingsScroll,SScrollBox).ScrollBarThickness(FVector2D(5,5))
            + SScrollBox::Slot().Padding(0,0,4,0)[SettingsBody.ToSharedRef()]]
        + SSplitter::Slot().Value(0.52f).MinSize(120)
        [SAssignNew(PresetScroll,SScrollBox).ScrollBarThickness(FVector2D(5,5))
            + SScrollBox::Slot().Padding(4,0,0,0)[PresetBody.ToSharedRef()]]);
}

float S7X_AIStylizePanel::GetPanelScale() const
{
    // Counter oversized dock density in small, high-DPI editor panels without scaling the editor itself.
    return LayoutWidth<500.0f?0.80f:(LayoutWidth<820.0f?0.90f:1.0f);
}

int32 S7X_AIStylizePanel::GetPresetColumnCount() const
{
    return 2;
}

float S7X_AIStylizePanel::GetPresetImageHeight() const
{
    const float Width=PresetBody.IsValid()?PresetBody->GetCachedGeometry().GetLocalSize().X:LayoutWidth*0.52f;
    return FMath::Clamp((Width/2.0f-12.0f)*0.5625f,28.0f,230.0f);
}

// ---------------------------------------------------------------- 源图列表

void S7X_AIStylizePanel::SetSourceTexture(UTexture2D* InTexture)
{
	AddTextureAsset(InTexture);
}

void S7X_AIStylizePanel::SetSourceTextures(const TArray<UTexture2D*>& InTextures)
{
	SourceItems.Reset();
	RefreshSourceList();

	for (UTexture2D* Texture : InTextures)
	{
		AddTextureAsset(Texture);
	}
}

void S7X_AIStylizePanel::AddTextureAsset(UTexture2D* InTexture)
{
	if (!InTexture)
	{
		return;
	}

	if (!InTexture->Source.IsValid())
	{
		AppendLog(FString::Printf(TEXT("%s 没有可用的 Source 数据（虚拟贴图或运行时贴图），请先烘焙。"), *InTexture->GetName()));
		return;
	}

	TSharedPtr<F7X_AISourceItem> Item = MakeShared<F7X_AISourceItem>();
	Item->DisplayName = InTexture->GetName();
	Item->AssetPath = InTexture->GetPathName();
	Item->BaseName = _7X_AI_Assets::MakeAssetBaseName(InTexture->GetName());
	// 优先用 Source 尺寸：未编译/虚拟贴图的平台数据可能是 0。
	Item->Width = InTexture->Source.IsValid() ? static_cast<int32>(InTexture->Source.GetSizeX()) : InTexture->GetSizeX();
	Item->Height = InTexture->Source.IsValid() ? static_cast<int32>(InTexture->Source.GetSizeY()) : InTexture->GetSizeY();
	Item->PreviewTexture = InTexture;

	Item->Thumbnail = FDeferredCleanupSlateBrush::CreateBrush(InTexture);

	if (AddSourceItem(Item))
	{
		AppendLog(FString::Printf(TEXT("已添加资产：%s（%dx%d）"), *Item->DisplayName, Item->Width, Item->Height));
	}
}

FReply S7X_AIStylizePanel::OnAddFromDiskClicked()
{
	if (bBusy)
	{
		return FReply::Handled();
	}

	IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
	if (!DesktopPlatform)
	{
		AppendLog(TEXT("文件对话框不可用（DesktopPlatform 模块未加载）。"));
		return FReply::Handled();
	}

	TArray<FString> Files;
	int32 FilterIndex = 0;
	const void* ParentWindowHandle = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr);
	const FString Filter = TEXT("图片与UE贴图 (*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.tif;*.tiff;*.uasset)|*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.tif;*.tiff;*.uasset|图片文件 (*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.tif;*.tiff)|*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.tif;*.tiff|UE 贴图资产 (*.uasset)|*.uasset|所有文件 (*.*)|*.*");

	if (DesktopPlatform->OpenFileDialog(ParentWindowHandle, TEXT("选择要风格化的图片或 UE 贴图（可多选）"),
		FPaths::ProjectContentDir(), TEXT(""), Filter, EFileDialogFlags::Multiple, Files, FilterIndex) && Files.Num() > 0)
	{
		AddExternalFiles(Files);
	}

	return FReply::Handled();
}

void S7X_AIStylizePanel::AddExternalFiles(const TArray<FString>& Files)
{
	for (const FString& File : Files)
	{
		const FString FullPath = FPaths::ConvertRelativePathToFull(File);

		// UE 自己的贴图格式：按包加载，不能当普通图片解码。
		if (FPaths::GetExtension(FullPath).Equals(TEXT("uasset"), ESearchCase::IgnoreCase))
		{
			FString LoadError;
			if (UTexture2D* Texture = _7X_AI_Assets::LoadTextureFromAssetFile(FullPath, LoadError))
			{
				AddTextureAsset(Texture);
			}
			else
			{
				AppendLog(FString::Printf(TEXT("资产加载失败：%s"), *LoadError));
			}
			continue;
		}

		F7X_RawImage Raw;
		FString Error;
		if (!_7X_AI_Image::LoadImageFileToRaw(FullPath, Raw, Error))
		{
			AppendLog(FString::Printf(TEXT("外部图片读取失败：%s"), *Error));
			continue;
		}

		TSharedPtr<F7X_AISourceItem> Item = MakeShared<F7X_AISourceItem>();
		Item->FilePath = FPaths::ConvertRelativePathToFull(File);
		Item->DisplayName = FPaths::GetCleanFilename(File);
		Item->BaseName = _7X_AI_Assets::MakeAssetBaseName(FPaths::GetBaseFilename(File));
		Item->Width = Raw.Width;
		Item->Height = Raw.Height;

		// 缩略图：按最长边缩到 96，保持比例。
		const float Scale = 96.0f / static_cast<float>(FMath::Max(Raw.Width, Raw.Height));
		const int32 ThumbWidth = FMath::Max(1, FMath::RoundToInt(Raw.Width * Scale));
		const int32 ThumbHeight = FMath::Max(1, FMath::RoundToInt(Raw.Height * Scale));
		F7X_RawImage Thumb = _7X_AI_Image::Resize(Raw, ThumbWidth, ThumbHeight);

		if (UTexture2D* Preview = _7X_AI_Assets::CreateTransientPreviewTexture(Thumb))
		{
			Item->PreviewTexture = Preview;
			Item->Thumbnail = FDeferredCleanupSlateBrush::CreateBrush(Preview);
		}

		if (AddSourceItem(Item))
		{
			AppendLog(FString::Printf(TEXT("已添加图片：%s（%dx%d）"), *Item->DisplayName, Item->Width, Item->Height));
		}
	}
}

bool S7X_AIStylizePanel::AddSourceItem(const TSharedPtr<F7X_AISourceItem>& Item)
{
	if (!Item.IsValid())
	{
		return false;
	}

	const FString Key = Item->GetKey();
	for (const TSharedPtr<F7X_AISourceItem>& Existing : SourceItems)
	{
		if (Existing.IsValid() && Existing->GetKey() == Key)
		{
			AppendLog(FString::Printf(TEXT("列表里已有：%s"), *Item->DisplayName));
			return false;
		}
	}

	SourceItems.Add(Item);
	RefreshSourceList();
	return true;
}

void S7X_AIStylizePanel::RemoveSourceItem(const TSharedPtr<F7X_AISourceItem>& Item)
{
	if (bBusy)
	{
		AppendLog(TEXT("生成过程中不能修改列表，请先取消。"));
		return;
	}

	if (SourceItems.Remove(Item) > 0)
	{
		AppendLog(FString::Printf(TEXT("已移除：%s"), *Item->DisplayName));
		RefreshSourceList();
	}
}

void S7X_AIStylizePanel::RefreshSourceList()
{
	if (SourceListView.IsValid())
	{
		SourceListView->RequestListRefresh();
	}
}

FReply S7X_AIStylizePanel::OnClearSourcesClicked()
{
	if (bBusy)
	{
		AppendLog(TEXT("生成过程中不能清空列表，请先取消。"));
		return FReply::Handled();
	}

	if (SourceItems.Num() == 0)
	{
		return FReply::Handled();
	}

	const int32 Count = SourceItems.Num();
	SourceItems.Reset();
	RefreshSourceList();
	AppendLog(FString::Printf(TEXT("已清空列表（%d 张）。"), Count));
	return FReply::Handled();
}

// ---------------------------------------------------------------- 当前贴图槽位

void S7X_AIStylizePanel::SetPickedTexture(UTexture2D* InTexture)
{
	PickedTexture = InTexture;
}

TArray<UTexture2D*> S7X_AIStylizePanel::GetContentBrowserSelectedTextures() const
{
	TArray<UTexture2D*> Textures;

	FContentBrowserModule& ContentBrowserModule =
		FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser"));

	TArray<FAssetData> SelectedAssets;
	ContentBrowserModule.Get().GetSelectedAssets(SelectedAssets);

	for (const FAssetData& Asset : SelectedAssets)
	{
		if (Asset.AssetClassPath != UTexture2D::StaticClass()->GetClassPathName())
		{
			continue;
		}

		if (UTexture2D* Texture = Cast<UTexture2D>(Asset.GetAsset()))
		{
			Textures.Add(Texture);
		}
	}

	return Textures;
}

void S7X_AIStylizePanel::OnPickedObjectChanged(const FAssetData& AssetData)
{
	PickedTexture = Cast<UTexture2D>(AssetData.GetAsset());
}

bool S7X_AIStylizePanel::CanAssignPicked() const
{
	// 不给每帧去查内容浏览器（会拖慢绘制）；槽位为空时点下去会自动回退到“内容浏览器选中”。
	return !bBusy;
}

FReply S7X_AIStylizePanel::OnAssignPickedClicked()
{
	if (bBusy)
	{
		AppendLog(TEXT("生成过程中不能修改列表，请先取消。"));
		return FReply::Handled();
	}

	TArray<UTexture2D*> ToAdd;

	if (UTexture2D* Picked = PickedTexture.Get())
	{
		ToAdd.Add(Picked);
	}
	else
	{
		// 槽位空着时，直接把内容浏览器里选中的贴图放进来，少一步点击。
		ToAdd = GetContentBrowserSelectedTextures();
		if (ToAdd.Num() == 0)
		{
			AppendLog(TEXT("没有可加入的贴图：先在内容浏览器里选中 Texture2D，或用上面的选择器挑一张。"));
			return FReply::Handled();
		}
	}

	for (UTexture2D* Texture : ToAdd)
	{
		AddTextureAsset(Texture);
	}

	// 赋予后清空槽位，方便接着挑下一张。
	PickedTexture.Reset();
	return FReply::Handled();
}

FText S7X_AIStylizePanel::GetPickedHintText() const
{
	if (const UTexture2D* Picked = PickedTexture.Get())
	{
		const int32 Width = Picked->Source.IsValid() ? static_cast<int32>(Picked->Source.GetSizeX()) : Picked->GetSizeX();
		const int32 Height = Picked->Source.IsValid() ? static_cast<int32>(Picked->Source.GetSizeY()) : Picked->GetSizeY();
		return FText::FromString(FString::Printf(TEXT("%s（%dx%d）"), *Picked->GetName(), Width, Height));
	}

	return LOCTEXT("PickedEmptyHint", "内容浏览器选中贴图 → 点小箭头填入 → 点「→ 加入列表」");
}

FText S7X_AIStylizePanel::GetSourceSummaryText() const
{
	int32 AssetCount = 0;
	int32 ExternalCount = 0;
	for (const TSharedPtr<F7X_AISourceItem>& Item : SourceItems)
	{
		if (!Item.IsValid())
		{
			continue;
		}
		if (Item->IsExternal())
		{
			++ExternalCount;
		}
		else
		{
			++AssetCount;
		}
	}

	if (SourceItems.Num() == 0)
	{
		return LOCTEXT("SourceEmpty", "未添加图片");
	}

	return FText::FromString(FString::Printf(TEXT("共 %d 张（资产 %d / 图片 %d）"),
		SourceItems.Num(), AssetCount, ExternalCount));
}

TSharedRef<ITableRow> S7X_AIStylizePanel::OnGenerateSourceRow(
	TSharedPtr<F7X_AISourceItem> Item, const TSharedRef<STableViewBase>& OwnerTable)
{
	return SNew(STableRow<TSharedPtr<F7X_AISourceItem>>, OwnerTable)
		.Padding(2.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(2.0f)
			[
				SNew(SBox)
				.WidthOverride(32.0f)
				.HeightOverride(32.0f)
				[
					SNew(SScaleBox).Stretch(EStretch::ScaleToFit)
                    [ SNew(SImage)
					.Image_Lambda([Item]()
					{
						return (Item.IsValid() && Item->Thumbnail.IsValid())
						? Item->Thumbnail->GetSlateBrush()
							: FCoreStyle::Get().GetBrush("WhiteBrush");
					})
                    ]
				]
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			.Padding(8.0f, 0.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text(FText::FromString(Item.IsValid() ? Item->DisplayName : FString()))
                    .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text(FText::FromString(Item.IsValid()
						? FString::Printf(TEXT("%dx%d · %s"), Item->Width, Item->Height,
							Item->IsExternal() ? TEXT("磁盘图片") : TEXT("内容浏览器资产"))
						: FString()))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SButton).ButtonStyle(&PanelTheme().Button)
				.ContentPadding(FMargin(5,2))
                .Text(LOCTEXT("RemoveSource", "×")).ToolTipText(LOCTEXT("RemoveSourceHintV23","移除图片"))
				.IsEnabled_Lambda([this]() { return !bBusy; })
				.OnClicked_Lambda([this, Item]()
				{
					RemoveSourceItem(Item);
					return FReply::Handled();
				})
			]
		];
}

// ---------------------------------------------------------------- 拖放

FReply S7X_AIStylizePanel::OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	if (bBusy)
	{
		return FReply::Unhandled();
	}

	if (const TSharedPtr<FAssetDragDropOp> AssetOp = DragDropEvent.GetOperationAs<FAssetDragDropOp>())
	{
		if (AssetOp->GetAssets().Num() > 0 || AssetOp->HasAssetPaths())
		{
			AssetOp->CurrentHoverText = FText::FromString(TEXT("松开：加入源图列表"));
			return FReply::Handled();
		}
	}

	if (const TSharedPtr<FExternalDragOperation> FileOp = DragDropEvent.GetOperationAs<FExternalDragOperation>())
	{
		if (FileOp->HasFiles())
		{
			return FReply::Handled();
		}
	}

	return FReply::Unhandled();
}

FReply S7X_AIStylizePanel::OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	if (bBusy)
	{
		AppendLog(TEXT("生成过程中不能修改列表，请先取消。"));
		return FReply::Handled();
	}

	// 内容浏览器拖过来的资产
	if (const TSharedPtr<FAssetDragDropOp> AssetOp = DragDropEvent.GetOperationAs<FAssetDragDropOp>())
	{
		int32 AddedCount = 0;
		for (const FAssetData& AssetData : AssetOp->GetAssets())
		{
			if (UTexture2D* Texture = Cast<UTexture2D>(AssetData.GetAsset()))
			{
				AddTextureAsset(Texture);
				++AddedCount;
			}
		}

		// 只有路径（没有 FAssetData）时按路径加载。
		if (AddedCount == 0 && AssetOp->HasAssetPaths())
		{
			for (const FString& AssetPath : AssetOp->GetAssetPaths())
			{
				if (UTexture2D* Texture = Cast<UTexture2D>(FSoftObjectPath(AssetPath).TryLoad()))
				{
					AddTextureAsset(Texture);
					++AddedCount;
				}
			}
		}

		if (AddedCount == 0)
		{
			AppendLog(TEXT("拖进来的内容里没有 Texture2D 贴图（材质、网格等请先转成贴图）。"));
		}
		return FReply::Handled();
	}

	// 从 Windows 资源管理器拖过来的文件
	if (const TSharedPtr<FExternalDragOperation> FileOp = DragDropEvent.GetOperationAs<FExternalDragOperation>())
	{
		if (FileOp->HasFiles())
		{
			AddExternalFiles(FileOp->GetFiles());
			return FReply::Handled();
		}
	}

	return FReply::Unhandled();
}

// ---------------------------------------------------------------- 输出规格

void S7X_AIStylizePanel::SetResolutionPreset(E7X_AIResolutionPreset NewPreset)
{
	ResolutionPreset = NewPreset;

	switch (NewPreset)
	{
	case E7X_AIResolutionPreset::R1K:
		RequestedWidth = 1024;
		RequestedHeight = 1024;
		break;
	case E7X_AIResolutionPreset::R2K:
		RequestedWidth = 2048;
		RequestedHeight = 2048;
		break;
	case E7X_AIResolutionPreset::R4K:
		RequestedWidth = 4096;
		RequestedHeight = 4096;
		break;
	default:
		break;
	}

	Invalidate(EInvalidateWidgetReason::Paint);
}

void S7X_AIStylizePanel::OnResolutionPresetChanged(E7X_AIResolutionPreset Preset, ECheckBoxState State)
{
	if (State == ECheckBoxState::Checked)
	{
		SetResolutionPreset(Preset);
		return;
	}

	// 已选中的项被点掉时保持有选项，避免出现「一个都没选中」的空白状态。
	if (ResolutionPreset == Preset)
	{
		SetResolutionPreset(Preset == E7X_AIResolutionPreset::R1K
			? E7X_AIResolutionPreset::Custom
			: E7X_AIResolutionPreset::R1K);
	}
}

ECheckBoxState S7X_AIStylizePanel::GetResolutionCheckState(E7X_AIResolutionPreset Preset) const
{
	return ResolutionPreset == Preset ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

EVisibility S7X_AIStylizePanel::GetCustomSizeVisibility() const
{
	return ResolutionPreset == E7X_AIResolutionPreset::Custom ? EVisibility::Visible : EVisibility::Collapsed;
}

FText S7X_AIStylizePanel::GetSizeHintText() const
{
	switch (ResolutionPreset)
	{
	case E7X_AIResolutionPreset::R1K:
		return LOCTEXT("HintR1K", "1024 × 1024，出图最快，适合预览与远景");
	case E7X_AIResolutionPreset::R2K:
		return LOCTEXT("HintR2K", "2048 × 2048，常规精度，多数场景够用");
	case E7X_AIResolutionPreset::R4K:
		return LOCTEXT("HintR4K", "4096 × 4096，特写级");
	default:
		return FText::FromString(FString::Printf(TEXT("自定义：%d × %d（64–4096）"), RequestedWidth, RequestedHeight));
	}
}

// ---------------------------------------------------------------- 参数回调

TSharedRef<SWidget> S7X_AIStylizePanel::MakeServiceSettings()
{
 return SNew(SVerticalBox)
 + SVerticalBox::Slot().AutoHeight()
 [
 MakeRow(TEXT("API 地址"), SNew(SEditableTextBox)
 .IsEnabled_Lambda([this](){ return !bBusy; })
 .Text_Lambda([](){ return FText::FromString(U7X_AI_StylizeSettings::Get()->ApiBaseUrl); })
 .OnTextCommitted_Lambda([](const FText& Text, ETextCommit::Type)
 {
 auto* Settings=GetMutableDefault<U7X_AI_StylizeSettings>();
 Settings->ApiBaseUrl=Text.ToString().TrimStartAndEnd();
 Settings->TryUpdateDefaultConfigFile();
 }))
 ]
 + SVerticalBox::Slot().AutoHeight()
 [
 MakeRow(TEXT("API Key"), SNew(SEditableTextBox).IsPassword(true)
 .IsEnabled_Lambda([this](){ return !bBusy; })
 .Text_Lambda([](){ return FText::FromString(U7X_AI_StylizeSettings::Get()->ApiKey); })
 .OnTextCommitted_Lambda([](const FText& Text, ETextCommit::Type)
 {
 auto* Settings=GetMutableDefault<U7X_AI_StylizeSettings>();
 Settings->ApiKey=Text.ToString().TrimStartAndEnd();
 Settings->TryUpdateDefaultConfigFile();
 }))
 ]
 + SVerticalBox::Slot().AutoHeight()
 [
 MakeRow(TEXT("模型"), SNew(SHorizontalBox)
 + SHorizontalBox::Slot().FillWidth(1)
 [
 SAssignNew(ModelComboBox,SComboBox<TSharedPtr<FString>>)
 .OptionsSource(&ModelOptions).InitiallySelectedItem(SelectedModel)
 .OnSelectionChanged(this,&S7X_AIStylizePanel::OnModelChanged)
 .OnGenerateWidget_Lambda([](TSharedPtr<FString> Item){return SNew(STextBlock).Text(FText::FromString(Item.IsValid()?*Item:FString()));})
 [SNew(STextBlock).Text_Lambda([this](){return FText::FromString(SelectedModel.IsValid()?*SelectedModel:FString());})]
 ]
 + SHorizontalBox::Slot().AutoWidth().Padding(6,0,0,0)
 [SNew(SButton).ButtonStyle(&PanelTheme().Button).Text(LOCTEXT("RefreshModelsV21","刷新")).OnClicked(this,&S7X_AIStylizePanel::OnRefreshModelsClicked)]
 )
 ]
 + SVerticalBox::Slot().AutoHeight().Padding(0,8,0,0)
 [SNew(STextBlock).Visibility(EVisibility::Collapsed).Text(LOCTEXT("ServiceSaveV21","地址与密钥在输入完成后保存到本工程配置；密钥以掩码显示。")).AutoWrapText(true).ColorAndOpacity(FSlateColor::UseSubduedForeground())];
}

TSharedRef<SWidget> S7X_AIStylizePanel::MakeStylePresetGrid()
{
 auto Categories = SNew(SVerticalBox);
 const TArray<E7X_AIStylePreset> Presets = {
 E7X_AIStylePreset::ToonJoJo, E7X_AIStylePreset::AmericanComic,
 E7X_AIStylePreset::Shinkai, E7X_AIStylePreset::Impasto,
 E7X_AIStylePreset::Embroidery, E7X_AIStylePreset::Relief,
 E7X_AIStylePreset::Lacquer, E7X_AIStylePreset::GildedEmboss, E7X_AIStylePreset::LayeredPaper };
 for(int32 Category=0;Category<2;++Category)
 {
 auto Grid=SNew(SUniformGridPanel).SlotPadding(FMargin(4));
 const int32 First=Category==0?0:4, Last=Category==0?4:9;
 for(int32 Index=First;Index<Last;++Index)
 Grid->AddSlot((Index-First)%PresetColumns,(Index-First)/PresetColumns)[MakeStylePresetCard(Presets[Index])];
 Categories->AddSlot().AutoHeight()
 [
 SNew(SBox).Visibility_Lambda([this,Category](){return bSpecialEffectsTab==(Category==1)?EVisibility::Visible:EVisibility::Collapsed;})
 [Grid]
 ];
 }
 return Categories;
}

TSharedRef<SWidget> S7X_AIStylizePanel::MakeStylePresetCard(E7X_AIStylePreset Preset)
{
	const int32 BrushIndex = static_cast<int32>(Preset);
	const TSharedPtr<FDeferredCleanupSlateBrush> PreviewBrush = StylePreviewBrushes.IsValidIndex(BrushIndex)
		? StylePreviewBrushes[BrushIndex] : nullptr;

	return SNew(SCheckBox)
        .Tag(FName(*FString::Printf(TEXT("7X.Preset.%d"), int32(Preset))))
        .Clipping(EWidgetClipping::ClipToBounds)
		.Style(&PanelTheme().Toggle)
		.IsChecked_Lambda([this, Preset]() { return GetStylePresetCheckState(Preset); })
		.OnCheckStateChanged_Lambda([this, Preset](ECheckBoxState State) { OnStylePresetChanged(Preset, State); })
		.ToolTipText(FText::FromString(FString::Printf(TEXT("%s\n%s\n内置完整提示词，下方可继续追加要求。"),
			*_7X_AIStylizePrompt::GetPresetDisplayName(Preset),
			*_7X_AIStylizePrompt::GetPresetDescription(Preset))))
		.Padding(FMargin(3.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SBox)
				.HeightOverride_Lambda([this](){return GetPresetImageHeight();})
                .Clipping(EWidgetClipping::ClipToBounds)
				[
					SNew(SScaleBox).Stretch(EStretch::ScaleToFill)
                    [ SNew(SImage)
					.Image_Lambda([PreviewBrush]() { return FDeferredCleanupSlateBrush::TrySlateBrush(PreviewBrush); }) ]
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 5.0f, 0.0f, 1.0f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(PresetCardTitle(Preset)))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
                .AutoWrapText(true)
				.Justification(ETextJustify::Center)
			]
		];
}

void S7X_AIStylizePanel::OnStylePresetChanged(E7X_AIStylePreset NewPreset, ECheckBoxState State)
{
	// 再次点击已选卡片时保持选中，始终只有一项风格生效。
	if (State != ECheckBoxState::Checked || SelectedStylePreset == NewPreset)
	{
        if (State == ECheckBoxState::Checked)
        {
            bSpecialEffectsTab = static_cast<int32>(NewPreset) >= static_cast<int32>(E7X_AIStylePreset::Embroidery);
        }
		return;
	}

	SelectedStylePreset = NewPreset;
	bSpecialEffectsTab = static_cast<int32>(NewPreset) >= static_cast<int32>(E7X_AIStylePreset::Embroidery);
	F7X_AIStylizeRequest Defaults;
	_7X_AIStylizePrompt::ApplyPresetDefaults(NewPreset, Defaults);
	NormalStrength = Defaults.NormalStrength;
	RoughnessBase = Defaults.RoughnessBase;
	Metallic = Defaults.Metallic;
	DepthAmount = Defaults.DepthAmount;
	HeightContrast = Defaults.HeightContrast;
	StitchDensity = Defaults.StitchDensity;
	ThreadHeight = Defaults.ThreadHeight;
	StitchAngle = Defaults.StitchAngle;
	PaperLayerCount = Defaults.PaperLayerCount;
	AppendLog(FString::Printf(TEXT("已选择风格：%s（追加提示词已保留）。"),
		*_7X_AIStylizePrompt::GetPresetDisplayName(SelectedStylePreset)));
}

ECheckBoxState S7X_AIStylizePanel::GetStylePresetCheckState(E7X_AIStylePreset Preset) const
{
	return SelectedStylePreset == Preset ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void S7X_AIStylizePanel::OnModelChanged(TSharedPtr<FString> NewValue, ESelectInfo::Type SelectInfo)
{
	if (NewValue.IsValid())
	{
		SelectedModel = NewValue;
	}
}

void S7X_AIStylizePanel::OnPBRModeChanged(TSharedPtr<FString> NewValue, ESelectInfo::Type SelectInfo)
{
	if (NewValue.IsValid())
	{
		SelectedPBRMode = NewValue;
	}
}

// ---------------------------------------------------------------- 生成模式 / 材质模式

TSharedRef<SWidget> S7X_AIStylizePanel::MakeModeToggleButton(const FText& Label, const FText& ToolTip,
	TFunction<ECheckBoxState()> IsChecked, TFunction<void(ECheckBoxState)> OnCheckedChanged)
{
	return SNew(SCheckBox)
        .Tag("7X.ModeToggle")
		.Style(&PanelTheme().Toggle)
		.IsChecked_Lambda([IsChecked = MoveTemp(IsChecked)]() { return IsChecked(); })
		.OnCheckStateChanged_Lambda([OnCheckedChanged = MoveTemp(OnCheckedChanged)](ECheckBoxState State) { OnCheckedChanged(State); })
		.ToolTipText(ToolTip)
		[
			SNew(SBox)
			.MinDesiredWidth(42.0f)
			[
				SNew(STextBlock)
				.Text(Label)
				.Justification(ETextJustify::Center)
			]
		];
}

void S7X_AIStylizePanel::RefreshModeLayout()
{
	// 「衔接方向」「无缝化强度」「不透明度」是按当前模式显示或隐藏的，切换后要重新排版。
	Invalidate(EInvalidateWidgetReason::Layout | EInvalidateWidgetReason::Paint);
}

void S7X_AIStylizePanel::SetGenerationMode(E7X_AIGenerationMode NewMode)
{
	GenerationMode = NewMode;
	RefreshModeLayout();
}

void S7X_AIStylizePanel::SetTileAxis(E7X_AITileAxis NewAxis)
{
	TileAxis = NewAxis;
	RefreshModeLayout();
}

void S7X_AIStylizePanel::SetMaterialMode(E7X_AIMaterialMode NewMode)
{
	MaterialMode = NewMode;
	RefreshModeLayout();
}

void S7X_AIStylizePanel::OnGenerationModeChanged(E7X_AIGenerationMode NewMode, ECheckBoxState State)
{
	// 再次点击已选中的按钮时保持选中，三种模式始终有且只有一项生效。
	if (State != ECheckBoxState::Checked || GenerationMode == NewMode)
	{
		return;
	}

	GenerationMode = NewMode;
	RefreshModeLayout();
	AppendLog(FString::Printf(TEXT("生成模式：%s。"),
		*_7X_AIStylizePrompt::GetGenerationModeDisplayName(GenerationMode)));
}

ECheckBoxState S7X_AIStylizePanel::GetGenerationModeCheckState(E7X_AIGenerationMode Mode) const
{
	return GenerationMode == Mode ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

FText S7X_AIStylizePanel::GetGenerationModeHintText() const
{
	return FText::FromString(_7X_AIStylizePrompt::GetGenerationModeDescription(GenerationMode));
}

void S7X_AIStylizePanel::OnTileAxisChanged(E7X_AITileAxis NewAxis, ECheckBoxState State)
{
	if (State != ECheckBoxState::Checked || TileAxis == NewAxis)
	{
		return;
	}

	TileAxis = NewAxis;
	RefreshModeLayout();
}

ECheckBoxState S7X_AIStylizePanel::GetTileAxisCheckState(E7X_AITileAxis Axis) const
{
	return TileAxis == Axis ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

EVisibility S7X_AIStylizePanel::GetTileAxisVisibility() const
{
	return GenerationMode == E7X_AIGenerationMode::TileSingleAxis ? EVisibility::Visible : EVisibility::Collapsed;
}

EVisibility S7X_AIStylizePanel::GetSeamlessStrengthVisibility() const
{
	return GenerationMode == E7X_AIGenerationMode::Original ? EVisibility::Collapsed : EVisibility::Visible;
}

void S7X_AIStylizePanel::OnMaterialModeChanged(E7X_AIMaterialMode NewMode, ECheckBoxState State)
{
	if (State != ECheckBoxState::Checked || MaterialMode == NewMode)
	{
		return;
	}

	MaterialMode = NewMode;
	RefreshModeLayout();
	AppendLog(FString::Printf(TEXT("材质模式：%s。"),
		*_7X_AIStylizePrompt::GetMaterialModeDisplayName(MaterialMode)));
}

ECheckBoxState S7X_AIStylizePanel::GetMaterialModeCheckState(E7X_AIMaterialMode Mode) const
{
	return MaterialMode == Mode ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

FText S7X_AIStylizePanel::GetMaterialModeHintText() const
{
	FString Hint = _7X_AIStylizePrompt::GetMaterialModeDescription(MaterialMode);
	if (MaterialMode == E7X_AIMaterialMode::Decal)
	{
		Hint += TEXT("。提示词会要求把主体图案放在纯白背景上，生成后拖进场景里的「延迟贴花」Actor 即可使用。");
	}
	return FText::FromString(Hint);
}

EVisibility S7X_AIStylizePanel::GetDecalOptionVisibility() const
{
	return MaterialMode == E7X_AIMaterialMode::Decal ? EVisibility::Visible : EVisibility::Collapsed;
}

void S7X_AIStylizePanel::OnDecalOpacitySourceChanged(TSharedPtr<FString> NewValue, ESelectInfo::Type SelectInfo)
{
	const int32 Index = DecalOpacityOptions.IndexOfByKey(NewValue);
	if (DecalOpacityOptions.IsValidIndex(Index))
	{
		DecalOpacitySource = static_cast<E7X_AIDecalOpacitySource>(Index);
	}
}

FReply S7X_AIStylizePanel::OnGenerateClicked()
{
	StartGeneration();
	return FReply::Handled();
}

FReply S7X_AIStylizePanel::OnLocalDecalClicked()
{
	StartGeneration(true);
	return FReply::Handled();
}

FReply S7X_AIStylizePanel::OnCancelClicked()
{
	bCancelBatch = true;
	if (Runner.IsValid())
	{
		Runner->Cancel();
	}
	return FReply::Handled();
}

FReply S7X_AIStylizePanel::OnRefreshModelsClicked()
{
	RefreshModelList();
	return FReply::Handled();
}

FReply S7X_AIStylizePanel::OnOpenFolderClicked()
{
	FString Folder = GeneratedLocalFolder;
	if (Folder.IsEmpty())
	{
		Folder = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("7X_AIStylize"));
	}

	Folder = FPaths::ConvertRelativePathToFull(Folder);
	if (!IFileManager::Get().DirectoryExists(*Folder))
	{
		IFileManager::Get().MakeDirectory(*Folder, true);
	}

	FPlatformProcess::LaunchURL(*Folder, nullptr, nullptr);
	return FReply::Handled();
}

FText S7X_AIStylizePanel::GetStatusText() const
{
	return FText::FromString(StatusText);
}

TOptional<float> S7X_AIStylizePanel::GetProgressFraction() const
{
	return FMath::Clamp(ProgressValue, 0.0f, 1.0f);
}

FText S7X_AIStylizePanel::GetProgressPercentText() const
{
	return FText::FromString(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(ProgressValue * 100.0f)));
}

const FProgressBarStyle* S7X_AIStylizePanel::GetProgressBarStyle() const
{
	switch (ProgressVisual)
	{
	case EProgressVisual::Running:
		return &ProgressBarRunningStyle;
	case EProgressVisual::Done:
		return &ProgressBarDoneStyle;
	case EProgressVisual::Idle:
	default:
		return &ProgressBarIdleStyle;
	}
}

void S7X_AIStylizePanel::RefreshProgressStyle()
{
	if (ProgressBarWidget.IsValid())
	{
		ProgressBarWidget->SetStyle(GetProgressBarStyle());
		ProgressBarWidget->Invalidate(EInvalidateWidgetReason::Paint);
	}
}

FText S7X_AIStylizePanel::GetLogText() const
{
	return FText::FromString(LogText);
}

void S7X_AIStylizePanel::AppendLog(const FString& Message)
{
	const FString TimeStamp = FDateTime::Now().ToString(TEXT("%H:%M:%S"));
	LogText += FString::Printf(TEXT("[%s] %s\n"), *TimeStamp, *Message);
	UE_LOG(Log7X_AIStylize, Log, TEXT("%s"), *Message);
}

void S7X_AIStylizePanel::RefreshModelList()
{
	if (!Client.IsValid())
	{
		Client = MakeShared<F7X_AI_StylizeClient>();
	}

	TWeakPtr<SWidget> WeakSelf = AsShared();
    Client->RefreshCredentials();
	Client->RequestImageModels(
		[WeakSelf](bool bSuccess, const TArray<FString>& Models, const FString& Error)
		{
			TSharedPtr<S7X_AIStylizePanel> Self = StaticCastSharedPtr<S7X_AIStylizePanel>(WeakSelf.Pin());
			if (!Self.IsValid())
			{
				return;
			}

			if (!bSuccess)
			{
				Self->AppendLog(FString::Printf(TEXT("模型列表获取失败：%s（仍可使用默认模型）"), *Error));
				return;
			}

			if (Models.Num() == 0)
			{
				return;
			}

			const FString Previous = Self->SelectedModel.IsValid() ? *Self->SelectedModel : FString();
			Self->ModelOptions.Reset();
			for (const FString& ModelName : Models)
			{
				Self->ModelOptions.Add(MakeShared<FString>(ModelName));
			}

			Self->SelectedModel = Self->ModelOptions[0];
			for (const TSharedPtr<FString>& Option : Self->ModelOptions)
			{
				if (Option.IsValid() && *Option == Previous)
				{
					Self->SelectedModel = Option;
					break;
				}
			}

			if (Self->ModelComboBox.IsValid())
			{
				Self->ModelComboBox->RefreshOptions();
				Self->ModelComboBox->SetSelectedItem(Self->SelectedModel);
			}

			Self->AppendLog(FString::Printf(TEXT("已获取 %d 个图像模型。"), Models.Num()));
		});
}

void S7X_AIStylizePanel::BuildRequest(F7X_AIStylizeRequest& OutRequest) const
{
	OutRequest = F7X_AIStylizeRequest();
	_7X_AIStylizePrompt::ApplyPresetDefaults(GetSelectedStylePreset(), OutRequest);
	OutRequest.bEnableDepth = bEnableDepth;
	OutRequest.DepthAmount = DepthAmount;
	OutRequest.HeightContrast = HeightContrast;
	OutRequest.StitchDensity = StitchDensity;
	OutRequest.ThreadHeight = ThreadHeight;
	OutRequest.StitchAngle = StitchAngle;
	OutRequest.PaperLayerCount = PaperLayerCount;
	OutRequest.GenerationMode = GenerationMode;
	OutRequest.TileAxis = TileAxis;
	OutRequest.SeamlessStrength = FMath::Clamp(SeamlessStrength, 0.0f, 1.0f);
	OutRequest.MaterialMode = MaterialMode;
	OutRequest.DecalOpacitySource = DecalOpacitySource;
	OutRequest.BackgroundTolerance = BackgroundTolerance;
	OutRequest.bFastGeneration = bFastGeneration;
	// 提示词里的边缘要求和用途说明跟着这两个模式走。
	OutRequest.Prompt = _7X_AIStylizePrompt::BuildStylePrompt(
		GetSelectedStylePreset(), PromptText, GenerationMode, TileAxis, MaterialMode);
	OutRequest.Model = SelectedModel.IsValid() ? *SelectedModel : TEXT("gpt-image-2.6-flare");
	OutRequest.RequestedWidth = FMath::Clamp(RequestedWidth, 64, 4096);
	OutRequest.RequestedHeight = FMath::Clamp(RequestedHeight, 64, 4096);
	OutRequest.Size = FString::Printf(TEXT("%dx%d"), OutRequest.RequestedWidth, OutRequest.RequestedHeight);
	OutRequest.bMatchRequestedSize = true;
	OutRequest.PBRMode = (SelectedPBRMode.IsValid() && *SelectedPBRMode == GAtlasOption)
		? E7X_AIPBRMode::AIImageAtlas
		: E7X_AIPBRMode::Procedural;
	OutRequest.PBRAtlasPrompt = _7X_AIStylizePrompt::BuildPBRAtlasPrompt();
	OutRequest.NormalStrength = NormalStrength;
	OutRequest.RoughnessBase = RoughnessBase;
	OutRequest.RoughnessContrast = RoughnessContrast;
	OutRequest.Metallic = Metallic;
	OutRequest.AOStrength = AOStrength;
	OutRequest.OutputFolder = OutputFolder;
	OutRequest.bExportLocalPNG = bExportLocalPNG;
	OutRequest.bCreateMaterial = true;
	OutRequest.bCreateMaterialInstance = bCreateMaterialInstance;
	OutRequest.bOpenMaterial = bOpenMaterialAfterGenerate;
	OutRequest.bOverwriteExisting = true;
}

void S7X_AIStylizePanel::StartGeneration(bool bLocalDecal)
{
	if (bBusy)
	{
		return;
	}

	if (SourceItems.Num() == 0)
	{
		AppendLog(TEXT("请先添加至少一张源图（内容浏览器资产或磁盘图片）。"));
		return;
	}
	bLocalDecalBatch = bLocalDecal;

	Queue.Reset();
	QueueBaseNames.Reset();
	for (const TSharedPtr<F7X_AISourceItem>& Item : SourceItems)
	{
		if (!Item.IsValid())
		{
			continue;
		}

		F7X_AIStylizeSource Src;
		Src.DisplayName = Item->DisplayName;
		Src.BaseName = Item->BaseName;

		if (Item->IsExternal())
		{
			Src.ImageFilePath = Item->FilePath;
		}
		else
		{
			Src.Texture = LoadObject<UTexture2D>(nullptr, *Item->AssetPath);
			if (!Src.Texture && Item->PreviewTexture.IsValid())
			{
				Src.Texture = Item->PreviewTexture.Get();
			}
		}

		if (!Src.IsValid())
		{
			AppendLog(FString::Printf(TEXT("跳过不可用的源图：%s"), *Item->DisplayName));
			continue;
		}

		Queue.Add(Src);
		QueueBaseNames.Add(Item->BaseName);
	}

	if (Queue.Num() == 0)
	{
		AppendLog(TEXT("没有可用的源图。"));
		return;
	}

	QueueIndex = 0;
	BatchTotal = Queue.Num();
	BatchSucceeded = 0;
	BatchFailed = 0;
	bCancelBatch = false;
	bBusy = true;
	ProgressValue = 0.0f;
	// 开始跑：进度条切回蓝色斜纹流动，表示还在出图。
	ProgressVisual = EProgressVisual::Running;
	RefreshProgressStyle();
	GeneratedMaterialPath.Reset();
	GeneratedInstancePath.Reset();
	GeneratedLocalFolder.Reset();
	LastCompletedAssetPath.Reset();

	AppendLog(FString::Printf(TEXT("开始生成：%s｜生成模式：%s｜材质模式：%s，共 %d 张，目标尺寸 %dx%d。"),
		*_7X_AIStylizePrompt::GetPresetDisplayName(GetSelectedStylePreset()),
		*_7X_AIStylizePrompt::GetGenerationModeDisplayName(GenerationMode),
		*_7X_AIStylizePrompt::GetMaterialModeDisplayName(MaterialMode),
		BatchTotal, RequestedWidth, RequestedHeight));
	StartNextInQueue();
}

void S7X_AIStylizePanel::StartNextInQueue()
{
	if (bCancelBatch || QueueIndex >= Queue.Num())
	{
		FinishBatch();
		return;
	}

	if (!Runner.IsValid())
	{
		Runner = MakeShared<F7X_AIStylizeRunner>();
	}

	F7X_AIStylizeRequest Request;
	BuildRequest(Request);
	if (bLocalDecalBatch)
	{
		Request.bSkipAIStylization = true;
		Request.MaterialMode = E7X_AIMaterialMode::Decal;
		Request.DecalOpacitySource = E7X_AIDecalOpacitySource::AutoBackground;
		Request.bExportLocalPNG = true;
	}
	Request.AssetBaseName = QueueBaseNames.IsValidIndex(QueueIndex) ? QueueBaseNames[QueueIndex] : TEXT("AIStylize");
	// 批量时不要每张都弹材质编辑器，只保留单张时的行为。
	Request.bOpenMaterial = bOpenMaterialAfterGenerate && BatchTotal == 1;

	const int32 Index = QueueIndex;
	const FString ItemName = Queue[Index].DisplayName;

	TWeakPtr<SWidget> WeakSelf = AsShared();
	Runner->Run(Queue[Index], Request,
		[WeakSelf, Index, ItemName](float InProgress, const FString& InStatus)
		{
			TSharedPtr<S7X_AIStylizePanel> Self = StaticCastSharedPtr<S7X_AIStylizePanel>(WeakSelf.Pin());
			if (!Self.IsValid())
			{
				return;
			}

			const float PerItem = FMath::Clamp(InProgress, 0.0f, 1.0f);
			Self->ProgressValue = (Self->BatchTotal > 0)
				? (Index + PerItem) / static_cast<float>(Self->BatchTotal)
				: PerItem;
			Self->StatusText = (Self->BatchTotal > 1)
				? FString::Printf(TEXT("第 %d/%d 张（%s）：%s"), Index + 1, Self->BatchTotal, *ItemName, *InStatus)
				: InStatus;
		},
		[WeakSelf](const FString& Message)
		{
			TSharedPtr<S7X_AIStylizePanel> Self = StaticCastSharedPtr<S7X_AIStylizePanel>(WeakSelf.Pin());
			if (Self.IsValid())
			{
				Self->AppendLog(Message);
			}
		},
		[WeakSelf](bool bSuccess, const F7X_AIStylizeResult& RunResult, const FString& Message)
		{
			TSharedPtr<S7X_AIStylizePanel> Self = StaticCastSharedPtr<S7X_AIStylizePanel>(WeakSelf.Pin());
			if (!Self.IsValid())
			{
				return;
			}

			if (bSuccess)
			{
				++Self->BatchSucceeded;
				if (!RunResult.MaterialPath.IsEmpty())
				{
					Self->GeneratedMaterialPath = RunResult.MaterialPath;
					Self->LastCompletedAssetPath = RunResult.MaterialPath;
				}
				if (!RunResult.MaterialInstancePath.IsEmpty())
				{
					Self->GeneratedInstancePath = RunResult.MaterialInstancePath;
				}
				if (!RunResult.LocalExportFolder.IsEmpty())
				{
					Self->GeneratedLocalFolder = RunResult.LocalExportFolder;
				}
			}
			else
			{
				++Self->BatchFailed;
			}

			Self->AppendLog(FString::Printf(TEXT("第 %d/%d 张：%s"), Self->QueueIndex + 1, Self->BatchTotal, *Message));
			++Self->QueueIndex;
			Self->StartNextInQueue();
		});
}

void S7X_AIStylizePanel::FinishBatch()
{
	bBusy = false;
	// 全部走完才显示 100%；中途取消保留当前进度，避免误导成“做完了”。
	if (!bCancelBatch)
	{
		ProgressValue = 1.0f;
	}

	// 正常跑完（至少成功一张）→ 纯绿静止；全部失败或中途取消 → 蓝色静止，避免“绿了但其实没出图”。
	ProgressVisual = (!bCancelBatch && BatchSucceeded > 0) ? EProgressVisual::Done : EProgressVisual::Idle;
	RefreshProgressStyle();

	if (bCancelBatch)
	{
		StatusText = FString::Printf(TEXT("已取消：成功 %d 张，失败 %d 张，未处理 %d 张"),
			BatchSucceeded, BatchFailed, FMath::Max(0, BatchTotal - QueueIndex));
	}
	else
	{
		StatusText = FString::Printf(TEXT("完成：成功 %d 张，失败 %d 张（共 %d 张）"),
			BatchSucceeded, BatchFailed, BatchTotal);
	}

	AppendLog(StatusText);

	if (!GeneratedMaterialPath.IsEmpty())
	{
		// 有材质实例时定位到实例（日常调参改的就是它）。
		const FString TargetPath = GeneratedInstancePath.IsEmpty() ? GeneratedMaterialPath : GeneratedInstancePath;
		if (UObject* NewAsset = LoadObject<UObject>(nullptr, *TargetPath))
		{
			TArray<UObject*> NewAssets;
			NewAssets.Add(NewAsset);
			FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser"));
			ContentBrowserModule.Get().SyncBrowserToAssets(NewAssets);
		}
	}

	bCancelBatch = false;
}

#undef LOCTEXT_NAMESPACE

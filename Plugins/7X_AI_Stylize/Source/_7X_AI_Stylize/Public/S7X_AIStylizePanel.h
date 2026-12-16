#pragma once

#include "CoreMinimal.h"
#include "7X_AI_StylizeTypes.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateTypes.h"
#include "Widgets/SCompoundWidget.h"

class UTexture2D;
class FDeferredCleanupSlateBrush;
class SProgressBar;
class SBox;
class SScrollBox;
class F7X_AI_StylizeClient;
class F7X_AIStylizeRunner;
template <typename OptionType> class SComboBox;
template <typename ItemType> class SListView;

/** 源图列表里的一项：内容浏览器里的贴图资产，或磁盘上的图片文件。 */
struct F7X_AISourceItem
{
	/** 列表显示名。 */
	FString DisplayName;

	/** 内容浏览器资产路径（外部图片时为空）。 */
	FString AssetPath;

	/** 磁盘图片路径（资产时为空）。 */
	FString FilePath;

	/** 输出资产的基础名。 */
	FString BaseName;

	int32 Width = 0;
	int32 Height = 0;

	/** 缩略图用的贴图（外部图片是瞬态贴图；资产就是资产本身）。 */
	TWeakObjectPtr<UTexture2D> PreviewTexture;

	/** 列表缩略图笔刷。 */
	TSharedPtr<FDeferredCleanupSlateBrush> Thumbnail;

	bool IsExternal() const { return !FilePath.IsEmpty(); }

	/** 去重用的唯一键。 */
	FString GetKey() const { return IsExternal() ? FilePath : AssetPath; }
};

/** AI 贴图风格化主面板。 */
class _7X_AI_STYLIZE_API S7X_AIStylizePanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(S7X_AIStylizePanel) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
 virtual void Tick(const FGeometry& AllottedGeometry, const double CurrentTime, const float DeltaTime) override;

	/** 把内容浏览器里选中的贴图追加进源图列表。 */
	void SetSourceTexture(UTexture2D* InTexture);

	/** 追加一张贴图资产（已存在则跳过）。 */
	void AddTextureAsset(UTexture2D* InTexture);

	/** 用一组贴图替换当前列表（内容浏览器右键进入时用）。 */
	void SetSourceTextures(const TArray<UTexture2D*>& InTextures);

	/** 把「当前贴图」槽位设为指定资产（外部调用 / 拖放时用）。 */
	void SetPickedTexture(UTexture2D* InTexture);

	// ---- 生成模式 / 材质模式：界面切换走这里，自动化测试也直接调用 ----
	void SetGenerationMode(E7X_AIGenerationMode NewMode);
	void SetTileAxis(E7X_AITileAxis NewAxis);
	void SetSeamlessStrength(float NewStrength) { SeamlessStrength = NewStrength; }
	void SetMaterialMode(E7X_AIMaterialMode NewMode);
	void SetStylePreset(E7X_AIStylePreset Preset) { OnStylePresetChanged(Preset, ECheckBoxState::Checked); }

	/** 把面板当前设置填进一份请求（自动化测试用它确认界面设置确实传到了流水线）。 */
	void BuildRequestForTest(F7X_AIStylizeRequest& OutRequest) const { BuildRequest(OutRequest); }

	// ---- SWidget：接收内容浏览器 / 资源管理器拖进来的东西 ----
	virtual FReply OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;
	virtual FReply OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;

private:
 void UpdateResponsiveLayout(float Width);
 int32 GetPresetColumnCount() const;
 float GetPresetImageHeight() const;
 float GetPanelScale() const;
 bool bCompactLayout = false;
 bool bLayoutInitialized = false;
 float LayoutWidth = 1024.0f;
 TSharedPtr<SBox> ResponsiveBodyHost;
 TSharedPtr<SBox> PresetGridHost;
 int32 PresetColumns = 2;
 TSharedPtr<SWidget> SettingsBody;
 TSharedPtr<SWidget> PresetBody;
 TSharedPtr<SScrollBox> SettingsScroll;
 TSharedPtr<SScrollBox> PresetScroll;
 bool bSpecialEffectsTab = false;
 TSharedRef<SWidget> MakeServiceSettings();
#if WITH_DEV_AUTOMATION_TESTS
 friend class F7X_AI_PanelLayoutTest;
	friend class F7X_AI_PreviewLifetimeTest;
#endif
	// ---- 源图列表 ----
	void AddExternalFiles(const TArray<FString>& Files);
	bool AddSourceItem(const TSharedPtr<F7X_AISourceItem>& Item);
	void RemoveSourceItem(const TSharedPtr<F7X_AISourceItem>& Item);
	void RefreshSourceList();
	FText GetSourceSummaryText() const;
	TSharedRef<ITableRow> OnGenerateSourceRow(TSharedPtr<F7X_AISourceItem> Item,
		const TSharedRef<STableViewBase>& OwnerTable);

	FReply OnAddFromDiskClicked();
	FReply OnClearSourcesClicked();

	// ---- 「当前贴图」槽位 + 箭头赋予 ----
	/** 槽位里的资产变了（资产选择器 / 内容浏览器“使用选中资产”都会走这里）。 */
	void OnPickedObjectChanged(const FAssetData& AssetData);

	/** 箭头按钮：把槽位里的贴图加入列表；槽位为空时取内容浏览器当前选中。 */
	FReply OnAssignPickedClicked();

	/** 槽位为空时提示文字。 */
	FText GetPickedHintText() const;

	/** 箭头按钮是否可用（槽位有图，或内容浏览器里有选中的贴图）。 */
	bool CanAssignPicked() const;

	/** 内容浏览器当前选中的贴图（最多取前若干张）。 */
	TArray<UTexture2D*> GetContentBrowserSelectedTextures() const;

	// ---- 参数回调 ----
	TSharedRef<SWidget> MakeStylePresetCard(E7X_AIStylePreset Preset);
	TSharedRef<SWidget> MakeStylePresetGrid();
	void OnStylePresetChanged(E7X_AIStylePreset NewPreset, ECheckBoxState State);
	ECheckBoxState GetStylePresetCheckState(E7X_AIStylePreset Preset) const;
	E7X_AIStylePreset GetSelectedStylePreset() const { return SelectedStylePreset; }
	void OnModelChanged(TSharedPtr<FString> NewValue, ESelectInfo::Type SelectInfo);
	void OnPBRModeChanged(TSharedPtr<FString> NewValue, ESelectInfo::Type SelectInfo);

	FReply OnGenerateClicked();
	FReply OnLocalDecalClicked();
	FReply OnCancelClicked();
	FReply OnOpenFolderClicked();
	FReply OnRefreshModelsClicked();

	void OnNormalStrengthChanged(float NewValue) { NormalStrength = NewValue; }
	void OnRoughnessBaseChanged(float NewValue) { RoughnessBase = NewValue; }
	void OnRoughnessContrastChanged(float NewValue) { RoughnessContrast = NewValue; }
	void OnMetallicChanged(float NewValue) { Metallic = NewValue; }
	void OnAOStrengthChanged(float NewValue) { AOStrength = NewValue; }
	void OnRequestedWidthChanged(int32 NewValue) { RequestedWidth = NewValue; }
	void OnRequestedHeightChanged(int32 NewValue) { RequestedHeight = NewValue; }

	// ---- 生成模式 / 材质模式 ----
	void OnGenerationModeChanged(E7X_AIGenerationMode NewMode, ECheckBoxState State);
	ECheckBoxState GetGenerationModeCheckState(E7X_AIGenerationMode Mode) const;
	FText GetGenerationModeHintText() const;

	void OnTileAxisChanged(E7X_AITileAxis NewAxis, ECheckBoxState State);
	ECheckBoxState GetTileAxisCheckState(E7X_AITileAxis Axis) const;
	/** 「衔接方向」只在二方连续时出现。 */
	EVisibility GetTileAxisVisibility() const;
	/** 「无缝化强度」在四方连续、二方连续时出现。 */
	EVisibility GetSeamlessStrengthVisibility() const;
	void OnSeamlessStrengthChanged(float NewValue) { SeamlessStrength = NewValue; }

	void OnMaterialModeChanged(E7X_AIMaterialMode NewMode, ECheckBoxState State);
	ECheckBoxState GetMaterialModeCheckState(E7X_AIMaterialMode Mode) const;
	FText GetMaterialModeHintText() const;
	/** 「不透明度来源」只在贴花材质时出现。 */
	EVisibility GetDecalOptionVisibility() const;
	void OnDecalOpacitySourceChanged(TSharedPtr<FString> NewValue, ESelectInfo::Type SelectInfo);

	/** 做一个和「输出规格」同款的切换按钮。 */
	TSharedRef<SWidget> MakeModeToggleButton(const FText& Label, const FText& ToolTip,
		TFunction<ECheckBoxState()> IsChecked, TFunction<void(ECheckBoxState)> OnCheckedChanged);

	void RefreshModeLayout();

	// ---- 输出规格预设 ----
	void SetResolutionPreset(E7X_AIResolutionPreset NewPreset);
	void OnResolutionPresetChanged(E7X_AIResolutionPreset Preset, ECheckBoxState State);
	ECheckBoxState GetResolutionCheckState(E7X_AIResolutionPreset Preset) const;
	EVisibility GetCustomSizeVisibility() const;
	FText GetSizeHintText() const;

	FText GetStatusText() const;
	TOptional<float> GetProgressFraction() const;
	FText GetProgressPercentText() const;
	FText GetLogText() const;

	// ---- 流程 ----
	void RefreshModelList();
	void BuildRequest(F7X_AIStylizeRequest& OutRequest) const;

	void StartGeneration(bool bLocalDecal = false);
	void StartNextInQueue();
	void FinishBatch();

	void AppendLog(const FString& Message);

	// ---- 状态 ----
	TArray<TSharedPtr<F7X_AISourceItem>> SourceItems;
	TSharedPtr<SListView<TSharedPtr<F7X_AISourceItem>>> SourceListView;

	/** 「当前贴图」槽位里的资产，点箭头后进入源图列表。 */
	TWeakObjectPtr<UTexture2D> PickedTexture;

	/** 风格缩略图笔刷，顺序与 E7X_AIStylePreset 一致。 */
	TArray<TSharedPtr<FDeferredCleanupSlateBrush>> StylePreviewBrushes;
	E7X_AIStylePreset SelectedStylePreset = E7X_AIStylePreset::ToonJoJo;

	TArray<TSharedPtr<FString>> ModelOptions;
	TSharedPtr<FString> SelectedModel;
	TArray<TSharedPtr<FString>> PBRModeOptions;
	TSharedPtr<FString> SelectedPBRMode;

	/** 用户追加提示词；真正的风格正文封装在所选预设内，发送请求时才合并。 */
	FString PromptText;
	FString OutputFolder;
	bool bExportLocalPNG = true;
	bool bOpenMaterialAfterGenerate = true;
	bool bCreateMaterialInstance = true;

	/** 输出规格预设：1K/2K/4K 为正方形，Custom 用下面的宽高。 */
	E7X_AIResolutionPreset ResolutionPreset = E7X_AIResolutionPreset::R1K;

	/** 请求的输出宽高，直接决定最终贴图清晰度。 */
	int32 RequestedWidth = 1024;
	int32 RequestedHeight = 1024;

	float NormalStrength = 1.6f;
	float RoughnessBase = 0.62f;
	float RoughnessContrast = 0.45f;
	float Metallic = 0.0f;
	float AOStrength = 1.0f;
	bool bEnableDepth = false;
	float DepthAmount = 0.025f;
	float HeightContrast = 1.0f;
	float StitchDensity = 100.0f;
	float ThreadHeight = 0.25f;
	float StitchAngle = 45.0f;
	float PaperLayerCount = 6.0f;

	/** 生成模式：原图 / 四方连续 / 二方连续。 */
	E7X_AIGenerationMode GenerationMode = E7X_AIGenerationMode::Original;
	E7X_AITileAxis TileAxis = E7X_AITileAxis::Horizontal;
	float SeamlessStrength = 0.5f;

	/** 材质模式：表面材质 / 贴花材质。 */
	E7X_AIMaterialMode MaterialMode = E7X_AIMaterialMode::Surface;

	/** 贴花不透明度来源；下拉框里的第 N 项对应枚举的第 N 个值。 */
	E7X_AIDecalOpacitySource DecalOpacitySource = E7X_AIDecalOpacitySource::AutoBackground;
	float BackgroundTolerance = 24.0f;
	bool bFastGeneration = true;
	bool bLocalDecalBatch = false;
	TArray<TSharedPtr<FString>> DecalOpacityOptions;

	FString LogText;
	FString StatusText;
	float ProgressValue = 0.0f;
	bool bBusy = false;

	// 批量队列
	TArray<F7X_AIStylizeSource> Queue;
	TArray<FString> QueueBaseNames;
	int32 QueueIndex = 0;
	int32 BatchTotal = 0;
	int32 BatchSucceeded = 0;
	int32 BatchFailed = 0;
	bool bCancelBatch = false;

	FString GeneratedMaterialPath;
	FString GeneratedInstancePath;
	FString GeneratedLocalFolder;
	FString LastCompletedAssetPath;

	TSharedPtr<F7X_AI_StylizeClient> Client;
	TSharedPtr<F7X_AIStylizeRunner> Runner;
	TSharedPtr<SComboBox<TSharedPtr<FString>>> ModelComboBox;

	/** 进度条的三套样式：进行中蓝色斜纹流动 / 完成纯绿静止 / 空闲蓝色静止。 */
	FProgressBarStyle ProgressBarRunningStyle;
	FProgressBarStyle ProgressBarDoneStyle;
	FProgressBarStyle ProgressBarIdleStyle;

	/** 直接持有进度条控件，靠 SetStyle 在运行中/完成之间切换样式。 */
	TSharedPtr<SProgressBar> ProgressBarWidget;

	enum class EProgressVisual : uint8
	{
		/** 正在生成：蓝色斜纹 + 填充动画（“流动”），一眼看出还在跑。 */
		Running,
		/** 生成完成：纯绿色、静止，不再流动。 */
		Done,
		/** 空闲或被取消：蓝色静止，不加动画。 */
		Idle,
	};

	EProgressVisual ProgressVisual = EProgressVisual::Idle;

	const FProgressBarStyle* GetProgressBarStyle() const;
	void RefreshProgressStyle();
};

#pragma once

#include "CoreMinimal.h"
#include "7X_AI_StylizeTypes.generated.h"

class UTexture2D;

/** 风格化预设，决定发送给图像模型的提示词主体。 */
UENUM(BlueprintType)
enum class E7X_AIStylePreset : uint8
{
	ToonJoJo		UMETA(DisplayName="3渲2 · JoJo 笔触"),
	Impasto			UMETA(DisplayName="厚涂风"),
	Shinkai			UMETA(DisplayName="日式新海诚风"),
	AmericanComic	UMETA(DisplayName="美漫风"),
	Embroidery		UMETA(DisplayName="刺绣"),
	Relief			UMETA(DisplayName="浮雕"),
	Lacquer			UMETA(DisplayName="雕漆 / 漆器"),
	GildedEmboss	UMETA(DisplayName="鎏金压纹"),
	LayeredPaper	UMETA(DisplayName="剪纸 / 层叠纸雕"),
	Count			UMETA(Hidden)
};

/** PBR 贴图来源方式。 */
UENUM(BlueprintType)
enum class E7X_AIPBRMode : uint8
{
	Procedural		UMETA(DisplayName="程序推导（快速稳定）"),
	AIImageAtlas	UMETA(DisplayName="AI 图集（实验）")
};

/**
 * 生成模式：决定提示词里的边缘要求、出图后的无缝化处理，以及贴图的寻址方式。
 * 方向约定：横向 = 左右两边缘相互衔接；纵向 = 上下两边缘相互衔接。
 */
UENUM(BlueprintType)
enum class E7X_AIGenerationMode : uint8
{
	/** 原图模式：普通图片的整体风格化，不要求边缘相互衔接。 */
	Original		UMETA(DisplayName="原图模式"),
	/** 四方连续贴图：左右、上下都能无缝平铺。 */
	TileBoth		UMETA(DisplayName="四方连续贴图"),
	/** 二方连续贴图：只在选定方向上无缝平铺。 */
	TileSingleAxis	UMETA(DisplayName="二方连续贴图")
};

/** 二方连续贴图的衔接方向。 */
UENUM(BlueprintType)
enum class E7X_AITileAxis : uint8
{
	/** 左右衔接，可以沿水平方向一直平铺。 */
	Horizontal		UMETA(DisplayName="左右衔接（横向平铺）"),
	/** 上下衔接，可以沿垂直方向一直平铺。 */
	Vertical		UMETA(DisplayName="上下衔接（纵向平铺）")
};

/** 材质模式：决定生成表面材质还是贴花材质。 */
UENUM(BlueprintType)
enum class E7X_AIMaterialMode : uint8
{
	/** 表面材质：地面、墙面、模型表面。不透明，完整 PBR。 */
	Surface			UMETA(DisplayName="表面材质"),
	/** 贴花材质：裂纹、污渍、局部装饰。半透明，带不透明度控制。 */
	Decal			UMETA(DisplayName="贴花材质")
};

/** 贴花材质的不透明度来源，决定贴花材质里三个静态开关的默认勾选。 */
UENUM(BlueprintType)
enum class E7X_AIDecalOpacitySource : uint8
{
	/** 用图片自带的 Alpha 通道。 */
	ImageAlpha		UMETA(DisplayName="图片 Alpha"),
	/** 按亮度：深色部分不透明（纯白底上的裂纹、墨线）。 */
	LuminanceDark	UMETA(DisplayName="亮度：深色不透明"),
	/** 按亮度：浅色部分不透明（深色底上的浅色污渍）。 */
	LuminanceLight	UMETA(DisplayName="亮度：浅色不透明"),
	/** 整体不透明，不看图案。 */
	Uniform			UMETA(DisplayName="整体不透明"),
	/** 保留已有 Alpha，或从边界连通背景提取主体轮廓。 */
	AutoBackground	UMETA(DisplayName="自动去背景（保留主体）")
};

/** PNG 贴图用途，决定导入 UE 后的压缩与色彩空间设置。 */
UENUM()
enum class E7X_AITextureUsage : uint8
{
	BaseColor,
	Normal,
	Mask
};

/** 一次生成的输入来源：内容浏览器里的贴图资产，或磁盘上的图片文件（二选一）。 */
struct F7X_AIStylizeSource
{
	/** 内容浏览器贴图资产（与 ImageFilePath 互斥）。 */
	UTexture2D* Texture = nullptr;

	/** 磁盘图片绝对路径，支持 png/jpg/jpeg/bmp/tga/tif/tiff（与 Texture 互斥）。 */
	FString ImageFilePath;

	/** 列表里显示的名字。 */
	FString DisplayName;

	/** 生成资产用的基础名（不含 T_ 前缀）。 */
	FString BaseName;

	bool IsExternal() const { return Texture == nullptr && !ImageFilePath.IsEmpty(); }
	bool IsValid() const { return Texture != nullptr || !ImageFilePath.IsEmpty(); }
};

/** 一次风格化 + PBR 生成的完整参数。 */
USTRUCT(BlueprintType)
struct F7X_AIStylizeRequest
{
	GENERATED_BODY()

	/** 用户自定义或由预设生成的提示词。 */
	FString Prompt;
	E7X_AIStylePreset StylePreset = E7X_AIStylePreset::ToonJoJo;

	/** BumpOffset 视差深度，表面与贴花均默认关闭。 */
	bool bEnableDepth = false;
	float DepthAmount = 0.025f;
	float DepthReferencePlane = 0.5f;
	float HeightContrast = 1.0f;
	float HeightBias = 0.0f;
	bool bInvertHeight = false;
	float StitchDensity = 100.0f;
	float ThreadHeight = 0.25f;
	float StitchAngle = 45.0f;
	float PaperLayerCount = 6.0f;

	/** 图像模型名，例如 gpt-image-2.6-flare。 */
	FString Model = TEXT("gpt-image-2.6-flare");

	/** 输出尺寸，1024x1024 / 1536x1024 / 1024x1536，也可以是任意自定义值如 2048x2048。 */
	FString Size = TEXT("1024x1024");

	/** GPT Image 兼容模型发送 quality=low，由服务端决定实际速度。 */
	bool bFastGeneration = true;

	/** 本地生成贴花，复用现有图片的画风。 */
	bool bSkipAIStylization = false;

	/** 目标宽高（<=0 表示以 Size 字符串为准）。用于把最终贴图对齐到用户输入的清晰度。 */
	int32 RequestedWidth = 0;

	/** 目标高（<=0 表示以 Size 字符串为准）。 */
	int32 RequestedHeight = 0;

	/** 模型返回尺寸与目标不一致时，是否把贴图缩放到目标尺寸（保持用户输入的分辨率）。 */
	bool bMatchRequestedSize = true;

	/** AI 图集模式使用的提示词（仅在 AIImageAtlas 模式下发送）。 */
	FString PBRAtlasPrompt;

	E7X_AIPBRMode PBRMode = E7X_AIPBRMode::Procedural;

	/** 生成模式：原图 / 四方连续 / 二方连续。 */
	E7X_AIGenerationMode GenerationMode = E7X_AIGenerationMode::Original;

	/** 二方连续贴图的衔接方向（仅 GenerationMode == TileSingleAxis 时生效）。 */
	E7X_AITileAxis TileAxis = E7X_AITileAxis::Horizontal;

	/**
	 * 无缝化强度 0~1。模型出图只是“尽量”无缝，插件会在出图后把接缝处理成真正连续：
	 * 0 = 不处理，完全依赖模型出图；越大接缝过渡带越宽、越柔和，但过渡带里的重影也越明显。
	 * 仅在四方连续 / 二方连续模式下生效。
	 */
	float SeamlessStrength = 0.5f;

	/** 材质模式：表面材质 / 贴花材质。 */
	E7X_AIMaterialMode MaterialMode = E7X_AIMaterialMode::Surface;

	/** 贴花材质的不透明度来源（仅材质模式为贴花时生效）。 */
	E7X_AIDecalOpacitySource DecalOpacitySource = E7X_AIDecalOpacitySource::AutoBackground;

	/** 中性背景识别的颜色容差，0~64。仅自动去背景模式生效。 */
	float BackgroundTolerance = 24.0f;

	/** 法线强度，0 表示纯平面。 */
	float NormalStrength = 1.6f;

	/** 粗糙度基准值。 */
	float RoughnessBase = 0.62f;

	/** 粗糙度明暗对比。 */
	float RoughnessContrast = 0.45f;

	/** 全局金属度（程序推导模式下按亮度遮罩调制）。 */
	float Metallic = 0.0f;

	/** AO 强度。 */
	float AOStrength = 1.0f;

	/** 资产输出目录，游戏路径，例如 /Game/AI_Stylize。 */
	FString OutputFolder = TEXT("/Game/AI_Stylize");

	/** 资产名前缀，默认用源贴图名。 */
	FString AssetBaseName;

	/** 是否把 PNG 写到 Saved 目录。 */
	bool bExportLocalPNG = true;

	/** 是否生成材质资产。 */
	bool bCreateMaterial = true;

	/** 是否在材质之外再生成一个可调参数的材质实例（Fab 常见的 主材质 + MI 用法）。 */
	bool bCreateMaterialInstance = true;

	/** 生成后是否自动打开材质编辑器。 */
	bool bOpenMaterial = false;

	/** 是否覆盖同名资产。 */
	bool bOverwriteExisting = true;
};

/** 输出贴图规格预设（正方形）。 */
UENUM(BlueprintType)
enum class E7X_AIResolutionPreset : uint8
{
	R1K			UMETA(DisplayName="1K (1024)"),
	R2K			UMETA(DisplayName="2K (2048)"),
	R4K			UMETA(DisplayName="4K (4096)"),
	Custom		UMETA(DisplayName="自定义")
};

/** 生成结果。 */
USTRUCT(BlueprintType)
struct F7X_AIStylizeResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="7X")
	FString BaseColorTexturePath;

	UPROPERTY(BlueprintReadOnly, Category="7X")
	FString NormalTexturePath;

	UPROPERTY(BlueprintReadOnly, Category="7X")
	FString RoughnessTexturePath;

	UPROPERTY(BlueprintReadOnly, Category="7X")
	FString MetallicTexturePath;

	UPROPERTY(BlueprintReadOnly, Category="7X")
	FString AOTexturePath;

	UPROPERTY(BlueprintReadOnly, Category="7X")
	FString HeightTexturePath;

	UPROPERTY(BlueprintReadOnly, Category="7X")
	FString MaterialPath;

	/** 材质实例路径（父材质是 MaterialPath，未生成时为空）。 */
	UPROPERTY(BlueprintReadOnly, Category="7X")
	FString MaterialInstancePath;

	/** 本地 PNG 所在目录。 */
	UPROPERTY(BlueprintReadOnly, Category="7X")
	FString LocalExportFolder;

	UPROPERTY(BlueprintReadOnly, Category="7X")
	bool bSuccess = false;

	UPROPERTY(BlueprintReadOnly, Category="7X")
	FString ErrorMessage;

	bool IsValid() const { return bSuccess && !MaterialPath.IsEmpty(); }
};

/** 提示词构造工具。 */
namespace _7X_AIStylizePrompt
{
	/** 仅切换预设时使用，之后可继续调整参数。 */
	void ApplyPresetDefaults(E7X_AIStylePreset Preset, F7X_AIStylizeRequest& Request);
	/** 取预设的中文名称。 */
	FString GetPresetDisplayName(E7X_AIStylePreset Preset);

	/** 取预设卡片上的简短特征说明。 */
	FString GetPresetDescription(E7X_AIStylePreset Preset);

	/** 取 Resources/StylePresets 下的缩略图文件名。 */
	FString GetPresetThumbnailFileName(E7X_AIStylePreset Preset);

	/** 取封装在预设内部的风格描述，不在追加提示词窗口中展开。 */
	FString GetPresetClause(E7X_AIStylePreset Preset);

	/** 组合完整的内置预设与用户追加提示词（按 四方连续 + 表面材质 生成，保持旧行为）。 */
	FString BuildStylePrompt(E7X_AIStylePreset Preset, const FString& ExtraPrompt);

	/**
	 * 组合完整的提示词：保真约束 + 边缘要求（生成模式、衔接方向）+ 风格正文 + 用途（材质模式）+ 用户追加。
	 */
	FString BuildStylePrompt(E7X_AIStylePreset Preset, const FString& ExtraPrompt,
		E7X_AIGenerationMode GenerationMode, E7X_AITileAxis TileAxis, E7X_AIMaterialMode MaterialMode);

	/** 生成模式的界面名称。 */
	FString GetGenerationModeDisplayName(E7X_AIGenerationMode Mode);

	/** 生成模式的界面说明（提示文字）。 */
	FString GetGenerationModeDescription(E7X_AIGenerationMode Mode);

	/** 衔接方向的界面名称。 */
	FString GetTileAxisDisplayName(E7X_AITileAxis Axis);

	/** 材质模式的界面名称。 */
	FString GetMaterialModeDisplayName(E7X_AIMaterialMode Mode);

	/** 材质模式的界面说明（提示文字）。 */
	FString GetMaterialModeDescription(E7X_AIMaterialMode Mode);

	/** PBR 图集提示词。 */
	FString BuildPBRAtlasPrompt();
}

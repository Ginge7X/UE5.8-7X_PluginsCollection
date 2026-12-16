#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "7X_AI_StylizeSettings.generated.h"

/**
 * 插件全局设置，位于 项目设置 -> 插件 -> 7X AI 贴图风格化。
 */
UCLASS(config=Game, defaultconfig, meta=(DisplayName="7X AI 贴图风格化"))
class _7X_AI_STYLIZE_API U7X_AI_StylizeSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	U7X_AI_StylizeSettings();

	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	/** OpenAI 兼容网关地址，例如 https://oneapi.zaiwenai.com/v1 （不要以斜杠结尾）。 */
	UPROPERTY(config, EditAnywhere, Category="01 服务", meta=(DisplayName="API 地址"))
	FString ApiBaseUrl = TEXT("https://oneapi.zaiwenai.com/v1");

	/** Bearer Token。 */
	UPROPERTY(config, EditAnywhere, Category="01 服务", meta=(DisplayName="API Key"))
	FString ApiKey = TEXT("");

	/** 默认图像模型。 */
	UPROPERTY(config, EditAnywhere, Category="01 服务", meta=(DisplayName="默认模型"))
	FString DefaultModel = TEXT("gpt-image-2.6-flare");

	/** 默认输出目录（游戏路径）。 */
	UPROPERTY(config, EditAnywhere, Category="02 输出", meta=(DisplayName="默认输出目录"))
	FString DefaultOutputFolder = TEXT("/Game/AI_Stylize");

	/** 是否默认把 PNG 保存到 Saved 目录。 */
	UPROPERTY(config, EditAnywhere, Category="02 输出", meta=(DisplayName="保存 PNG 到本地"))
	bool bDefaultExportLocalPNG = true;

	/** HTTP 超时时间（秒）。 */
	UPROPERTY(config, EditAnywhere, Category="03 高级", meta=(DisplayName="请求超时(秒)", ClampMin="10.0", ClampMax="600.0"))
	float RequestTimeoutSeconds = 240.0f;

	/** 去掉末尾斜杠后的地址。 */
	FString GetSanitizedBaseUrl() const;

	static const U7X_AI_StylizeSettings* Get() { return GetDefault<U7X_AI_StylizeSettings>(); }
};

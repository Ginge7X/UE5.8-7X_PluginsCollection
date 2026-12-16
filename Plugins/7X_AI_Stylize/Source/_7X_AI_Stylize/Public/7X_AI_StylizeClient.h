#pragma once

#include "CoreMinimal.h"
#include "Interfaces/IHttpRequest.h"

/** 一次图像请求的结果。 */
struct F7X_AI_ImageResult
{
	bool bSuccess = false;
	TArray<uint8> ImagePNG;
	FString Error;
	int32 HttpStatus = 0;
};

/**
 * OpenAI 兼容网关的 HTTP 客户端（/models 与 /images/edits）。
 * 所有回调都在游戏线程执行；必须用 MakeShared 创建，内部用自我引用保证请求期间不被释放。
 */
class F7X_AI_StylizeClient : public TSharedFromThis<F7X_AI_StylizeClient, ESPMode::ThreadSafe>
{
public:
	using FOnImageResult = TFunction<void(const F7X_AI_ImageResult&)>;
	using FOnModelsResult = TFunction<void(bool /*bSuccess*/, const TArray<FString>& /*Models*/, const FString& /*Error*/)>;

	F7X_AI_StylizeClient();

	/** 拉取可用图像模型列表。 */
	void RequestImageModels(const FOnModelsResult& OnDone);

	/** 发起图生图请求（multipart /images/edits）。 */
	void RequestImageEdit(const TArray<uint8>& SourcePNG, const FString& Prompt, const FString& Model,
		const FString& Size, const FOnImageResult& OnDone, bool bFastGeneration = false);

	/** 取消当前请求。 */
	void Cancel();

	bool IsBusy() const { return bBusy; }

	/** 用默认设置重建内部地址与密钥。 */
	void RefreshCredentials();

private:
	void HandleImageResponse(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bConnected, FOnImageResult OnDone);
	void DownloadImageFromUrl(const FString& Url, F7X_AI_ImageResult Partial, FOnImageResult OnDone);

	FString BaseUrl;
	FString ApiKey;
	float TimeoutSeconds = 240.0f;
	bool bBusy = false;
	FHttpRequestPtr ActiveRequest;
};

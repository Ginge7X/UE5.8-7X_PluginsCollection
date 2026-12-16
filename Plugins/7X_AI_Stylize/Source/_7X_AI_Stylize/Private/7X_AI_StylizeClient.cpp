#include "7X_AI_StylizeClient.h"

#include "7X_AI_StylizeLog.h"
#include "7X_AI_StylizeSettings.h"

#include "Dom/JsonObject.h"
#include "HttpModule.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/Base64.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	void AppendUtf8(TArray<uint8>& Out, const FString& Text)
	{
		FTCHARToUTF8 Converted(*Text);
		Out.Append(reinterpret_cast<const uint8*>(Converted.Get()), Converted.Length());
	}

	void AppendField(TArray<uint8>& Out, const FString& Boundary, const FString& Name, const FString& Value)
	{
		AppendUtf8(Out, FString::Printf(TEXT("--%s\r\nContent-Disposition: form-data; name=\"%s\"\r\n\r\n"), *Boundary, *Name));
		AppendUtf8(Out, Value);
		AppendUtf8(Out, TEXT("\r\n"));
	}

	void AppendFile(TArray<uint8>& Out, const FString& Boundary, const FString& Name,
		const FString& FileName, const FString& MimeType, const TArray<uint8>& Data)
	{
		AppendUtf8(Out, FString::Printf(
			TEXT("--%s\r\nContent-Disposition: form-data; name=\"%s\"; filename=\"%s\"\r\nContent-Type: %s\r\n\r\n"),
			*Boundary, *Name, *FileName, *MimeType));
		Out.Append(Data);
		AppendUtf8(Out, TEXT("\r\n"));
	}

	/** 去掉 data:image/png;base64, 前缀。 */
	FString StripDataUriPrefix(const FString& InBase64)
	{
		int32 CommaIndex = INDEX_NONE;
		if (InBase64.FindChar(TEXT(','), CommaIndex) && InBase64.StartsWith(TEXT("data:")))
		{
			return InBase64.Mid(CommaIndex + 1);
		}
		return InBase64;
	}

	FString ExtractServerError(const FString& Payload)
	{
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Payload);
		if (FJsonSerializer::Deserialize(Reader, Root) && Root.IsValid())
		{
			const TSharedPtr<FJsonObject>* ErrorObject = nullptr;
			if (Root->TryGetObjectField(TEXT("error"), ErrorObject) && ErrorObject && ErrorObject->IsValid())
			{
				FString Message;
				if ((*ErrorObject)->TryGetStringField(TEXT("message"), Message) && !Message.IsEmpty())
				{
					return Message;
				}
			}
			FString Message;
			if (Root->TryGetStringField(TEXT("message"), Message) && !Message.IsEmpty())
			{
				return Message;
			}
		}
		return Payload.Left(400);
	}
}

F7X_AI_StylizeClient::F7X_AI_StylizeClient()
{
	RefreshCredentials();
}

void F7X_AI_StylizeClient::RefreshCredentials()
{
	if (const U7X_AI_StylizeSettings* Settings = U7X_AI_StylizeSettings::Get())
	{
		BaseUrl = Settings->GetSanitizedBaseUrl();
		ApiKey = Settings->ApiKey;
		TimeoutSeconds = FMath::Clamp(Settings->RequestTimeoutSeconds, 10.0f, 600.0f);
	}
}

void F7X_AI_StylizeClient::Cancel()
{
	if (ActiveRequest.IsValid())
	{
		ActiveRequest->CancelRequest();
		ActiveRequest.Reset();
	}
	bBusy = false;
}

void F7X_AI_StylizeClient::RequestImageModels(const FOnModelsResult& OnDone)
{
	if (BaseUrl.IsEmpty() || ApiKey.IsEmpty())
	{
		if (OnDone)
		{
			OnDone(false, TArray<FString>(), TEXT("API 地址或 API Key 为空，请在 项目设置 -> 插件 -> 7X AI 贴图风格化 中填写。"));
		}
		return;
	}

	FHttpRequestRef Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(BaseUrl + TEXT("/models"));
	Request->SetVerb(TEXT("GET"));
	Request->SetHeader(TEXT("Authorization"), FString::Printf(TEXT("Bearer %s"), *ApiKey));
	Request->SetHeader(TEXT("Accept"), TEXT("application/json"));
	Request->SetTimeout(FMath::Min(TimeoutSeconds, 60.0f));
	Request->SetActivityTimeout(FMath::Min(TimeoutSeconds, 60.0f));

	TSharedPtr<FOnModelsResult> Callback = MakeShared<FOnModelsResult>(OnDone);
	Request->OnProcessRequestComplete().BindLambda(
		[Callback](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
		{
			if (!bConnected || !Response.IsValid())
			{
				if (*Callback)
				{
					(*Callback)(false, TArray<FString>(), TEXT("无法连接模型列表接口。"));
				}
				return;
			}

			const FString Payload = Response->GetContentAsString();
			TSharedPtr<FJsonObject> Root;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Payload);
			if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
			{
				if (*Callback)
				{
					(*Callback)(false, TArray<FString>(), FString::Printf(TEXT("模型列表解析失败（HTTP %d）。"), Response->GetResponseCode()));
				}
				return;
			}

			TArray<FString> ImageModels;
			TArray<FString> AllModels;
			const TArray<TSharedPtr<FJsonValue>>* DataArray = nullptr;
			if (Root->TryGetArrayField(TEXT("data"), DataArray) && DataArray)
			{
				for (const TSharedPtr<FJsonValue>& Value : *DataArray)
				{
					const TSharedPtr<FJsonObject> Item = Value.IsValid() ? Value->AsObject() : nullptr;
					if (!Item.IsValid())
					{
						continue;
					}

					FString Id;
					if (!Item->TryGetStringField(TEXT("id"), Id) || Id.IsEmpty())
					{
						continue;
					}

					AllModels.AddUnique(Id);

					FString ModelType;
					Item->TryGetStringField(TEXT("model_type"), ModelType);
					if (ModelType.Equals(TEXT("image"), ESearchCase::IgnoreCase))
					{
						ImageModels.AddUnique(Id);
					}
				}
			}

			const TArray<FString>& Result = ImageModels.Num() > 0 ? ImageModels : AllModels;
			if (Callback && *Callback)
			{
				(*Callback)(true, Result, FString());
			}
		});

	Request->ProcessRequest();
}

void F7X_AI_StylizeClient::RequestImageEdit(const TArray<uint8>& SourcePNG, const FString& Prompt,
	const FString& Model, const FString& Size, const FOnImageResult& OnDone, bool bFastGeneration)
{
	if (SourcePNG.Num() == 0)
	{
		F7X_AI_ImageResult Result;
		Result.Error = TEXT("源贴图数据为空。");
		if (OnDone) { OnDone(Result); }
		return;
	}

	RefreshCredentials();
	if (BaseUrl.IsEmpty() || ApiKey.IsEmpty())
	{
		F7X_AI_ImageResult Result;
		Result.Error = TEXT("API 地址或 API Key 为空。");
		if (OnDone) { OnDone(Result); }
		return;
	}

	if (bBusy)
	{
		F7X_AI_ImageResult Result;
		Result.Error = TEXT("已有请求正在进行，请稍候或取消。");
		if (OnDone) { OnDone(Result); }
		return;
	}

	const FString Boundary = FString::Printf(TEXT("----7XBoundary%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));

	TArray<uint8> Body;
	Body.Reserve(SourcePNG.Num() + 4096);
	AppendField(Body, Boundary, TEXT("model"), Model);
	AppendField(Body, Boundary, TEXT("prompt"), Prompt);
	AppendField(Body, Boundary, TEXT("size"), Size);
	AppendField(Body, Boundary, TEXT("n"), TEXT("1"));
	if (bFastGeneration && Model.StartsWith(TEXT("gpt-image"), ESearchCase::IgnoreCase))
	{
		AppendField(Body, Boundary, TEXT("quality"), TEXT("low"));
	}
	AppendFile(Body, Boundary, TEXT("image"), TEXT("source.png"), TEXT("image/png"), SourcePNG);
	AppendUtf8(Body, FString::Printf(TEXT("--%s--\r\n"), *Boundary));

	UE_LOG(Log7X_AIStylize, Log, TEXT("发送图生图请求: model=%s size=%s 源图=%d 字节"), *Model, *Size, SourcePNG.Num());

	FHttpRequestRef Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(BaseUrl + TEXT("/images/edits"));
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Authorization"), FString::Printf(TEXT("Bearer %s"), *ApiKey));
	Request->SetHeader(TEXT("Content-Type"), FString::Printf(TEXT("multipart/form-data; boundary=%s"), *Boundary));
	Request->SetHeader(TEXT("Accept"), TEXT("application/json"));
	Request->SetTimeout(TimeoutSeconds);
	// 图像生成期间服务端可能长时间不返回数据，必须放宽“活动超时”（默认仅 30 秒）。
	Request->SetActivityTimeout(TimeoutSeconds);
	Request->SetContent(MoveTemp(Body));

	TSharedPtr<FOnImageResult> Callback = MakeShared<FOnImageResult>(OnDone);
	TSharedRef<F7X_AI_StylizeClient, ESPMode::ThreadSafe> Self = AsShared();
	Request->OnProcessRequestComplete().BindLambda(
		[Self, Callback](FHttpRequestPtr CompletedRequest, FHttpResponsePtr Response, bool bConnected)
		{
			Self->bBusy = false;
			Self->HandleImageResponse(CompletedRequest, Response, bConnected, *Callback);
		});

	ActiveRequest = Request;
	bBusy = true;
	if (!Request->ProcessRequest())
	{
		bBusy = false;
		ActiveRequest.Reset();
		F7X_AI_ImageResult Result;
		Result.Error = TEXT("请求发送失败，请检查网络或代理设置。");
		if (Callback && *Callback) { (*Callback)(Result); }
	}
}

void F7X_AI_StylizeClient::HandleImageResponse(FHttpRequestPtr Request, FHttpResponsePtr Response,
	bool bConnected, FOnImageResult OnDone)
{
	F7X_AI_ImageResult Result;

	if (!bConnected || !Response.IsValid())
	{
		const FString StatusText = Request.IsValid()
			? FString(EHttpRequestStatus::ToString(Request->GetStatus()))
			: FString(TEXT("Unknown"));
		Result.Error = FString::Printf(TEXT("网络请求失败（状态：%s），请检查网络、代理或 API 地址。"), *StatusText);
		UE_LOG(Log7X_AIStylize, Error, TEXT("%s"), *Result.Error);
		if (OnDone) { OnDone(Result); }
		return;
	}

	Result.HttpStatus = Response->GetResponseCode();
	const FString Payload = Response->GetContentAsString();

	if (Result.HttpStatus != 200)
	{
		// 把常见错误翻译成人能直接照做的建议，避免只看到一串英文。
		FString Hint;
		switch (Result.HttpStatus)
		{
		case 400:
			Hint = TEXT("\n若提示不支持 quality，请取消面板中的快速生成后重试。");
			break;
		case 401:
		case 403:
			Hint = TEXT("\n原因：API Key 无效、过期或没有该模型权限。请检查插件设置（Project Settings → Plugins → 7X AI Stylize）里的 Key。");
			break;
		case 402:
			Hint = TEXT("\n原因：账户余额不足。到服务商控制台给这个 Key 所属分组充值；不同模型可能走不同渠道、余额不通用，可先换个模型试（例如 gpt-image-2.6-flare）。");
			break;
		case 404:
			Hint = TEXT("\n原因：模型不存在，或该模型不支持图生图接口。换个 gpt-image 系列模型试试。");
			break;
		case 413:
			Hint = TEXT("\n原因：上传图片太大。插件会把源图等比缩到目标尺寸，若仍报错请降低输出规格。");
			break;
		case 429:
			Hint = TEXT("\n原因：请求过于频繁或并发受限，等几十秒再试。");
			break;
		case 500:
		case 502:
		case 503:
		case 504:
			Hint = TEXT("\n原因：服务端错误或网关超时，稍后重试，或换个模型。");
			break;
		default:
			break;
		}

		Result.Error = FString::Printf(TEXT("接口返回 HTTP %d：%s%s"), Result.HttpStatus, *ExtractServerError(Payload), *Hint);
		UE_LOG(Log7X_AIStylize, Error, TEXT("%s"), *Result.Error);
		if (OnDone) { OnDone(Result); }
		return;
	}

	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Payload);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		Result.Error = TEXT("返回内容不是合法 JSON。");
		if (OnDone) { OnDone(Result); }
		return;
	}

	const TArray<TSharedPtr<FJsonValue>>* DataArray = nullptr;
	if (!Root->TryGetArrayField(TEXT("data"), DataArray) || !DataArray || DataArray->Num() == 0)
	{
		Result.Error = FString::Printf(TEXT("返回结果缺少 data 字段: %s"), *ExtractServerError(Payload));
		if (OnDone) { OnDone(Result); }
		return;
	}

	const TSharedPtr<FJsonObject> FirstItem = (*DataArray)[0].IsValid() ? (*DataArray)[0]->AsObject() : nullptr;
	if (!FirstItem.IsValid())
	{
		Result.Error = TEXT("返回结果格式异常。");
		if (OnDone) { OnDone(Result); }
		return;
	}

	FString Base64Data;
	if (FirstItem->TryGetStringField(TEXT("b64_json"), Base64Data) && !Base64Data.IsEmpty())
	{
		TArray<uint8> Decoded;
		if (!FBase64::Decode(StripDataUriPrefix(Base64Data), Decoded) || Decoded.Num() == 0)
		{
			Result.Error = TEXT("base64 图像解码失败。");
			if (OnDone) { OnDone(Result); }
			return;
		}

		Result.bSuccess = true;
		Result.ImagePNG = MoveTemp(Decoded);
		UE_LOG(Log7X_AIStylize, Log, TEXT("图生图完成，收到 %d 字节图像。"), Result.ImagePNG.Num());
		if (OnDone) { OnDone(Result); }
		return;
	}

	FString ImageUrl;
	if (FirstItem->TryGetStringField(TEXT("url"), ImageUrl) && !ImageUrl.IsEmpty())
	{
		DownloadImageFromUrl(ImageUrl, Result, OnDone);
		return;
	}

	Result.Error = TEXT("返回结果中既没有 b64_json 也没有 url。");
	if (OnDone) { OnDone(Result); }
}

void F7X_AI_StylizeClient::DownloadImageFromUrl(const FString& Url, F7X_AI_ImageResult Partial,
	FOnImageResult OnDone)
{
	FHttpRequestRef Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(Url);
	Request->SetVerb(TEXT("GET"));
	Request->SetHeader(TEXT("Authorization"), FString::Printf(TEXT("Bearer %s"), *ApiKey));
	Request->SetTimeout(TimeoutSeconds);
	Request->SetActivityTimeout(TimeoutSeconds);

	TSharedPtr<FOnImageResult> Callback = MakeShared<FOnImageResult>(OnDone);
	Request->OnProcessRequestComplete().BindLambda(
		[Callback, Partial](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected) mutable
		{
			F7X_AI_ImageResult Result = Partial;
			if (!bConnected || !Response.IsValid() || Response->GetResponseCode() != 200)
			{
				Result.bSuccess = false;
				Result.Error = TEXT("图像 URL 下载失败。");
			}
			else
			{
				Result.bSuccess = true;
				Result.ImagePNG = Response->GetContent();
			}

			if (Callback && *Callback)
			{
				(*Callback)(Result);
			}
		});

	Request->ProcessRequest();
}

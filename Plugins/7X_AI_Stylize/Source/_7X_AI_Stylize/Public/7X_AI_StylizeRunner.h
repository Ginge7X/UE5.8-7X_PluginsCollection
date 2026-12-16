#pragma once

#include "CoreMinimal.h"
#include "7X_AI_StylizeTypes.h"
#include "7X_AI_StylizeImage.h"
#include "Containers/Ticker.h"

class UTexture2D;
class F7X_AI_StylizeClient;
struct F7X_AI_ImageResult;

/**
 * 风格化 + PBR 生成流水线。
 * 面板与命令行共用同一套流程；所有回调都在游戏线程。
 */
class _7X_AI_STYLIZE_API F7X_AIStylizeRunner : public TSharedFromThis<F7X_AIStylizeRunner, ESPMode::ThreadSafe>
{
public:
	using FOnProgress = TFunction<void(float /*Progress 0..1*/, const FString& /*Status*/)>;
	using FOnLog = TFunction<void(const FString& /*Message*/)>;
	using FOnDone = TFunction<void(bool /*bSuccess*/, const F7X_AIStylizeResult& /*Result*/, const FString& /*Message*/)>;

	F7X_AIStylizeRunner();
	virtual ~F7X_AIStylizeRunner();

	/** 启动流水线。Source 可以是内容浏览器里的贴图资产，也可以是磁盘图片文件。 */
	void Run(const F7X_AIStylizeSource& Source, const F7X_AIStylizeRequest& InRequest,
		FOnProgress InOnProgress, FOnLog InOnLog, FOnDone InOnDone);

	/** 兼容旧调用：直接传贴图资产。 */
	void Run(UTexture2D* SourceTexture, const F7X_AIStylizeRequest& InRequest,
		FOnProgress InOnProgress, FOnLog InOnLog, FOnDone InOnDone);

	/**
	 * 离线入口：跳过 AI 风格化，直接把一张现成的图送进后半段（无缝化 → PBR 推导 → 资产）。
	 * 不联网、不消耗额度；用来验证流水线，或处理已经画好的贴图。
	 * Source 只用来决定输出资产的命名。
	 */
	void RunFromStylizedImage(const F7X_AIStylizeSource& InSource, const F7X_AIStylizeRequest& InRequest,
		F7X_RawImage Stylized,
		FOnProgress InOnProgress, FOnLog InOnLog, FOnDone InOnDone);

	/** 中断当前 HTTP 请求（已产生的资产不回滚）。 */
	void Cancel();

	bool IsRunning() const { return bRunning; }

private:
	bool LoadSourceImage(const F7X_AIStylizeSource& Source, F7X_RawImage& OutImage, FString& OutError);
	void AlignToTargetSize(F7X_RawImage& InOutImage);

	void HandleStyleImageResponse(const F7X_AI_ImageResult& Result);
	/** 四方 / 二方连续模式下，把风格化结果的接缝处理成真正连续；原图模式不做任何处理。 */
	void ApplySeamless();
	bool PrepareDecalAlpha();
	void ContinueWithPBR();
	void RequestPBRAtlas();
	void HandleAtlasResponse(const F7X_AI_ImageResult& Result);
	void HandleAtlasImage(const F7X_RawImage& AtlasImage);
	void CreateAssets();
	void Finish(bool bSuccess, const FString& Message);

	void ReportProgress(float InProgress, const FString& InStatus);
	void Log(const FString& Message);

	/** 请求等待期间的心跳：让进度条按时间平滑前进，并在状态里显示已等待秒数。 */
	void BeginHeartbeat(float BaseProgress, float CeilingProgress, const FString& Status, float ExpectedSeconds);
	void EndHeartbeat();
	bool TickHeartbeat(float DeltaSeconds);

	TSharedPtr<F7X_AI_StylizeClient> Client;

	F7X_AIStylizeSource Source;
	F7X_AIStylizeRequest Request;

	F7X_RawImage StylizedImage;
	F7X_RawImage NormalImage;
	F7X_RawImage RoughnessImage;
	F7X_RawImage MetallicImage;
	F7X_RawImage AOImage;
	F7X_RawImage HeightImage;

	/** 用户请求的输出尺寸，最终贴图会对齐到它。 */
	int32 TargetWidth = 1024;
	int32 TargetHeight = 1024;

	F7X_AIStylizeResult Result;

	FOnProgress OnProgress;
	FOnLog OnLog;
	FOnDone OnDone;

	FTSTicker::FDelegateHandle HeartbeatHandle;
	double HeartbeatStartSeconds = 0.0;
	float HeartbeatBase = 0.0f;
	float HeartbeatCeiling = 1.0f;
	float HeartbeatExpectedSeconds = 45.0f;
	float HeartbeatAccumulator = 0.0f;
	int32 HeartbeatLastSecond = -1;
	FString HeartbeatStatus;

	bool bRunning = false;
	bool bCancelRequested = false;
	double RunStartSeconds = 0.0;
	double RequestStartSeconds = 0.0;
	double LocalStartSeconds = 0.0;
};

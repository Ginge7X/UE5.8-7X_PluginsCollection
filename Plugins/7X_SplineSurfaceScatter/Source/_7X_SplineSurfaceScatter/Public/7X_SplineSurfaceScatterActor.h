#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "GameFramework/Actor.h"
#include "7X_SplineSurfaceScatterActor.generated.h"

class UInstancedStaticMeshComponent;
class USceneComponent;
class USplineComponent;
class UStaticMesh;

USTRUCT(BlueprintType)
struct _7X_SPLINESURFACESCATTER_API F7X_ScatterMeshSlot
{
	GENERATED_BODY()

	/**
	 * 此插槽使用的静态网格或蓝图 Actor。蓝图可以包含一个或多个
	 * StaticMeshComponent，插件会按部件分别批量实例化。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="01 模型",
		meta=(DisplayName="模型", AllowedClasses="/Script/Engine.StaticMesh,/Script/Engine.Blueprint"))
	TObjectPtr<UObject> ModelAsset;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="01 模型",
		meta=(DisplayName="启用"))
	bool bEnabled = true;

	/** 此层在边界平面两个方向上的间距。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="02 间距",
		meta=(DisplayName="间距", ClampMin="1.0", UIMin="1.0", Units="cm"))
	FVector2D Spacing = FVector2D(200.0f, 200.0f);

	/** 整个网格绕边界平面法线旋转的角度。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="02 间距",
		meta=(DisplayName="网格旋转", Units="deg"))
	float GridRotation = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="02 分布",
		meta=(DisplayName="生成概率", ClampMin="0.0", ClampMax="1.0", UIMin="0.0", UIMax="1.0"))
	float PlacementProbability = 1.0f;

	/** 每个模型的基础旋转。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="03 变换",
		meta=(DisplayName="旋转", Units="deg"))
	FRotator BaseRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="03 变换",
		meta=(DisplayName="缩放", ClampMin="0.001"))
	FVector BaseScale = FVector::OneVector;

	/**
	 * 在模型最终旋转空间中应用的偏移。开启贴合表面法线时，
	 * Z 轴沿命中表面的法线方向。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="03 变换",
		meta=(DisplayName="偏移", Units="cm"))
	FVector MeshOffset = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 随机",
		meta=(DisplayName="启用随机缩放"))
	bool bEnableRandomScale = true;

	/** 等比随机缩放倍率的最小值和最大值。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 随机",
		meta=(DisplayName="随机缩放范围", ClampMin="0.001", EditCondition="bEnableRandomScale", EditConditionHides))
	FVector2D RandomScaleRange = FVector2D(0.75f, 1.25f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 随机",
		meta=(DisplayName="启用随机旋转"))
	bool bEnableRandomRotation = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 随机",
		meta=(DisplayName="随机旋转最小值", Units="deg", EditCondition="bEnableRandomRotation", EditConditionHides))
	FRotator RandomRotationMin = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 随机",
		meta=(DisplayName="随机旋转最大值", Units="deg", EditCondition="bEnableRandomRotation", EditConditionHides))
	FRotator RandomRotationMax = FRotator(0.0f, 360.0f, 0.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 随机",
		meta=(DisplayName="启用随机位置"))
	bool bEnableRandomPosition = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 随机",
		meta=(DisplayName="随机位置最小值", Units="cm", EditCondition="bEnableRandomPosition", EditConditionHides))
	FVector RandomPositionMin = FVector(-75.0f, -75.0f, 0.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 随机",
		meta=(DisplayName="随机位置最大值", Units="cm", EditCondition="bEnableRandomPosition", EditConditionHides))
	FVector RandomPositionMax = FVector(75.0f, 75.0f, 0.0f);

	/** 根据旋转和缩放后的模型包围盒抬高模型，避免模型穿入地面。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="05 表面",
		meta=(DisplayName="模型底部贴地"))
	bool bGroundToSurface = true;

	/**
	 * 旧版参数仅用于读取 V6 及更早资产，不显示在新版细节面板中。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="20 旧版兼容",
		meta=(DisplayName="网格偏移（旧版）", Units="cm", EditCondition="false", EditConditionHides))
	FVector2D GridOffset = FVector2D::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="20 旧版兼容",
		meta=(DisplayName="隔行错位（旧版）", ClampMin="0.0", ClampMax="0.95", UIMin="0.0", UIMax="0.95", EditCondition="false", EditConditionHides))
	float RowStagger = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="20 旧版兼容",
		meta=(DisplayName="位置抖动（旧版）", ClampMin="0.0", ClampMax="0.49", UIMin="0.0", UIMax="0.49", EditCondition="false", EditConditionHides))
	float PositionJitter = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="20 旧版兼容",
		meta=(DisplayName="基础偏航角（旧版）", Units="deg", EditCondition="false", EditConditionHides))
	float BaseYaw = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="20 旧版兼容",
		meta=(DisplayName="随机偏航角范围（旧版）", Units="deg", EditCondition="false", EditConditionHides))
	FVector2D RandomYawRange = FVector2D::ZeroVector;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="09 统计",
		meta=(DisplayName="本层生成数量"))
	int32 GeneratedCount = 0;
};

/**
 * 在闭合样条范围内散布多个可独立配置的实例化静态网格。
 * 实例可以吸附到下方第一个阻挡表面，并对齐该表面的法线。
 */
UCLASS(BlueprintType, Blueprintable, meta=(DisplayName="7X 样条表面散布器"))
class _7X_SPLINESURFACESCATTER_API A7X_SplineSurfaceScatterActor : public AActor
{
	GENERATED_BODY()

public:
	A7X_SplineSurfaceScatterActor();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="00 组件",
		meta=(DisplayName="场景根组件"))
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="00 组件",
		meta=(DisplayName="边界样条"))
	TObjectPtr<USplineComponent> BoundarySpline;

	/** 每个有效模型插槽及其部件都会对应一个生成的实例组件。 */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="00 组件",
		meta=(DisplayName="生成的实例组件"))
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> GeneratedInstanceComponents;

	/**
	 * 每个模型添加一个数组元素。每个插槽都拥有独立的间距、
	 * 旋转、缩放、偏移和随机参数。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="01 模型",
		meta=(DisplayName="模型插槽", TitleProperty="ModelAsset"))
	TArray<F7X_ScatterMeshSlot> MeshSlots;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="06 样条边界",
		meta=(DisplayName="边界采样间距", ClampMin="1.0", UIMin="1.0", Units="cm"))
	float BoundarySampleSpacing = 25.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="06 样条边界",
		meta=(DisplayName="闭合边界"))
	bool bClosedBoundary = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="06 样条边界",
		meta=(DisplayName="边界平面法线"))
	FVector BoundaryPlaneNormal = FVector::UpVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="06 样条边界",
		meta=(DisplayName="边界平面偏移", Units="cm"))
	float BoundaryPlaneOffset = 0.0f;

	/**
	 * 吸附到地面的总开关。关闭后不发射表面射线，直接按样条边界平面生成。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="05 表面",
		meta=(DisplayName="吸附到地面"))
	bool bSnapToGround = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="05 表面",
		meta=(DisplayName="贴合表面法线", EditCondition="bSnapToGround"))
	bool bAlignToSurfaceNormal = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="05 表面",
		meta=(DisplayName="表面前偏移", Units="cm"))
	float SurfaceOffset = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="05 表面",
		meta=(DisplayName="最大坡度角", ClampMin="0.0", ClampMax="89.9", UIMin="0.0", UIMax="89.9", Units="deg", EditCondition="bSnapToGround"))
	float MaxSlopeAngle = 45.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="05 表面",
		meta=(DisplayName="射线起始高度", ClampMin="0.0", Units="cm", EditCondition="bSnapToGround"))
	float TraceStartHeight = 1000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="05 表面",
		meta=(DisplayName="射线追踪距离", ClampMin="1.0", UIMin="1.0", Units="cm", EditCondition="bSnapToGround"))
	float TraceDistance = 5000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="05 表面",
		meta=(DisplayName="表面追踪通道", EditCondition="bSnapToGround"))
	TEnumAsByte<ECollisionChannel> SurfaceTraceChannel = ECC_Visibility;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="05 表面",
		meta=(DisplayName="复杂碰撞追踪", EditCondition="bSnapToGround"))
	bool bTraceComplex = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="02 分布",
		meta=(DisplayName="随机种子", ClampMin="1"))
	int32 RandomSeed = 1337;

	/**
	 * 避让总开关。开启后，候选实例会与已接受实例保持最小间距。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 避让",
		meta=(DisplayName="启用避让"))
	bool bEnableAvoidance = true;

	/**
	 * 在模型旋转、缩放后的平面占位半径之外，额外保留的最小间距。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 避让",
		meta=(DisplayName="避让间距", ClampMin="0.0", UIMin="0.0", Units="cm", EditCondition="bEnableAvoidance", EditConditionHides))
	float LayerAvoidanceRadius = 20.0f;

	/**
	 * 开启后，同一模型插槽内的随机位置实例也会互相避让。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 避让",
		meta=(DisplayName="同一层内也避让", EditCondition="bEnableAvoidance", EditConditionHides))
	bool bAvoidWithinSameSlot = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="02 分布",
		meta=(DisplayName="最大实例总数", ClampMin="1", UIMin="1"))
	int32 MaxInstances = 20000;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="02 分布",
		meta=(DisplayName="最大候选点计算数", ClampMin="1"))
	int32 MaxCandidateEvaluations = 1000000;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="02 分布",
		meta=(DisplayName="编辑器中自动重新生成"))
	bool bAutoRegenerateInEditor = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="02 分布",
		meta=(DisplayName="运行时开始时生成"))
	bool bGenerateOnBeginPlay = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="07 排除区域", meta=(DisplayName="启用指定物体避让"))
	bool bEnableActorExclusion = true;

	/** 开启后将排除区域沿世界 Z 轴贯穿，关闭后只检查三维范围。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="07 排除区域", meta=(DisplayName="按地面投影避让", EditCondition="bEnableActorExclusion"))
	bool bProjectExclusionsToGround = true;

	/** 使用吸管选择关卡物体。可添加多个，不需要启用碰撞。 */
	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category="07 排除区域", meta=(DisplayName="排除球体/模型 Actor", EditCondition="bEnableActorExclusion"))
	TArray<TObjectPtr<AActor>> ExclusionActors;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="07 排除区域",
		meta=(DisplayName="排除范围外扩", ClampMin="0.0", UIMin="0.0", Units="cm"))
	float ExclusionPadding = 0.0f;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="09 统计",
		meta=(DisplayName="实例总数"))
	int32 GeneratedInstanceCount = 0;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="09 统计",
		meta=(DisplayName="候选点数量"))
	int32 CandidateCount = 0;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="09 统计",
		meta=(DisplayName="未命中表面的数量"))
	int32 SkippedNoSurfaceHit = 0;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="09 统计",
		meta=(DisplayName="坡度超限跳过数量"))
	int32 SkippedBySlope = 0;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="09 统计",
		meta=(DisplayName="概率过滤跳过数量"))
	int32 SkippedByProbability = 0;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="09 统计",
		meta=(DisplayName="避让跳过数量"))
	int32 SkippedByLayerAvoidance = 0;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="09 统计",
		meta=(DisplayName="排除区域跳过数量"))
	int32 SkippedByExclusionVolume = 0;

#if WITH_EDITORONLY_DATA
	/**
	 * 将当前生成结果烘焙为一个整体静态网格资源，并生成一个静态网格 Actor。
	 * 与“拆分生成多个 Actor”互斥。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="08 烘焙静态网格体",
		meta=(DisplayName="烘焙成整体"))
	bool bBakeAsSingleMesh = true;

	/**
	 * 每个生成点输出一个静态网格 Actor。一个蓝图模型包含多个部件时，
	 * 这些部件会保留在同一个 Actor 中。与“烘焙成整体”互斥。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="08 烘焙静态网格体",
		meta=(DisplayName="拆分生成多个 Actor"))
	bool bBakeAsSeparateActors = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="08 烘焙静态网格体",
		meta=(DisplayName="整体烘焙资源目录", LongPackageName))
	FString BakeFolder = TEXT("/Game/7X_Baked");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="08 烘焙静态网格体",
		meta=(DisplayName="整体烘焙资源名前缀"))
	FString BakeAssetNamePrefix = TEXT("7X_Baked");

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="09 统计",
		meta=(DisplayName="上次烘焙结果"))
	FString LastBakeResult;
#endif

	UFUNCTION(BlueprintCallable, CallInEditor, Category="7X|生成",
		meta=(DisplayName="重新生成"))
	void Regenerate();

	UFUNCTION(BlueprintPure, Category="7X|生成",
		meta=(DisplayName="获取边界样条"))
	USplineComponent* GetBoundarySpline() const { return BoundarySpline; }

	UFUNCTION(BlueprintPure, Category="7X|生成",
		meta=(DisplayName="获取实例组件"))
	TArray<UInstancedStaticMeshComponent*> GetInstanceComponents() const;

#if WITH_EDITOR
	UFUNCTION(BlueprintCallable, CallInEditor, Category="7X|烘焙",
		meta=(DisplayName="烘焙为静态网格体"))
	void BakeStaticMeshes();
#endif

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual void PostEditMove(bool bFinished) override;
	virtual void PostEditUndo() override;
#endif

private:
	void ClearInstanceComponents();
	void RemoveOrphanInstanceComponents();
	UInstancedStaticMeshComponent* CreateInstanceComponentForSlot(
		int32 SlotIndex,
		int32 PartIndex,
		UStaticMesh* Mesh);

	bool BuildBoundaryPolygon(TArray<FVector2D>& OutPolygon, FVector& OutPlaneNormal,
		FVector& OutAxisU, FVector& OutAxisV) const;

	static bool IsPointInsidePolygon(const FVector2D& Point, const TArray<FVector2D>& Polygon);
	static void ResetStats(
		int32& OutGenerated,
		int32& OutCandidates,
		int32& OutNoHit,
		int32& OutSlope,
		int32& OutProbability,
		int32& OutLayerAvoidance,
		int32& OutExclusionVolume);

#if WITH_EDITOR
	bool BakeAsSingleStaticMesh(AActor*& OutBakedActor);
	bool BakeAsSeparateStaticMeshActors(TArray<AActor*>& OutBakedActors);
#endif
};

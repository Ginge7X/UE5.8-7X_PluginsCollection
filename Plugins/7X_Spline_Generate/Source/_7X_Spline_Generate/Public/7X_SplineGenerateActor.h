#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "GameFramework/Actor.h"
#include "7X_SplineGenerateActor.generated.h"

class UInstancedStaticMeshComponent;
class USceneComponent;
class USplineComponent;
class UStaticMesh;

USTRUCT(BlueprintType)
struct _7X_SPLINE_GENERATE_API F7X_SplineGenerateMeshSlot
{
	GENERATED_BODY()

	/** 沿样条克隆使用的 Static Mesh 或 Blueprint Actor。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="01 模型",
		meta=(DisplayName="模型", AllowedClasses="/Script/Engine.StaticMesh,/Script/Engine.Blueprint"))
	TObjectPtr<UObject> ModelAsset;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="01 模型",
		meta=(DisplayName="启用"))
	bool bEnabled = true;

	/** 沿样条每隔多少厘米生成一个克隆实例。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="02 克隆",
		meta=(DisplayName="沿样条间距", ClampMin="1.0", UIMin="1.0", Units="cm"))
	float Spacing = 250.0f;

	/** 从样条起点跳过多少距离后开始生成。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="02 克隆",
		meta=(DisplayName="起点偏移", ClampMin="0.0", Units="cm"))
	float StartOffset = 0.0f;

	/** 在样条终点前停止生成的距离。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="02 克隆",
		meta=(DisplayName="终点内缩", ClampMin="0.0", Units="cm"))
	float EndOffset = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="02 克隆",
		meta=(DisplayName="生成概率", ClampMin="0.0", ClampMax="1.0", UIMin="0.0", UIMax="1.0"))
	float PlacementProbability = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="02 克隆",
		meta=(DisplayName="反转样条方向"))
	bool bReverseAlongSpline = false;

	/** 是否让模型朝向跟随样条的切线方向。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="02 克隆",
		meta=(DisplayName="跟随样条方向"))
	bool bAlignToSpline = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="03 变换",
		meta=(DisplayName="旋转", Units="deg"))
	FRotator BaseRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="03 变换",
		meta=(DisplayName="缩放", ClampMin="0.001"))
	FVector BaseScale = FVector::OneVector;

	/** 在模型最终旋转空间中应用的偏移。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="03 变换",
		meta=(DisplayName="偏移", Units="cm"))
	FVector MeshOffset = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 随机",
		meta=(DisplayName="启用随机缩放"))
	bool bEnableRandomScale = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 随机",
		meta=(DisplayName="随机缩放范围", ClampMin="0.001", EditCondition="bEnableRandomScale", EditConditionHides))
	FVector2D RandomScaleRange = FVector2D(0.75f, 1.25f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 随机",
		meta=(DisplayName="启用随机旋转"))
	bool bEnableRandomRotation = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 随机",
		meta=(DisplayName="随机旋转最小值", Units="deg", EditCondition="bEnableRandomRotation", EditConditionHides))
	FRotator RandomRotationMin = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 随机",
		meta=(DisplayName="随机旋转最大值", Units="deg", EditCondition="bEnableRandomRotation", EditConditionHides))
	FRotator RandomRotationMax = FRotator(0.0f, 360.0f, 0.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 随机",
		meta=(DisplayName="启用随机位置"))
	bool bEnableRandomPosition = false;

	/** X 沿样条切线，Y 沿样条右侧，Z 沿样条上方向。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 随机",
		meta=(DisplayName="随机位置最小值", Units="cm", EditCondition="bEnableRandomPosition", EditConditionHides))
	FVector RandomPositionMin = FVector(-50.0f, -50.0f, 0.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 随机",
		meta=(DisplayName="随机位置最大值", Units="cm", EditCondition="bEnableRandomPosition", EditConditionHides))
	FVector RandomPositionMax = FVector(50.0f, 50.0f, 0.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="06 表面",
		meta=(DisplayName="模型底部贴地"))
	bool bGroundToSurface = false;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="10 统计",
		meta=(DisplayName="本层生成数量"))
	int32 GeneratedCount = 0;
};

UCLASS(BlueprintType, Blueprintable, meta=(DisplayName="7X 样条克隆生成器"))
class _7X_SPLINE_GENERATE_API A7X_SplineGenerateActor : public AActor
{
	GENERATED_BODY()

public:
	A7X_SplineGenerateActor();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="00 组件",
		meta=(DisplayName="场景根组件"))
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="00 组件",
		meta=(DisplayName="克隆样条"))
	TObjectPtr<USplineComponent> CloneSpline;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="00 组件",
		meta=(DisplayName="生成的实例组件"))
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> GeneratedInstanceComponents;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="01 模型",
		meta=(DisplayName="模型插槽", TitleProperty="ModelAsset"))
	TArray<F7X_SplineGenerateMeshSlot> MeshSlots;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="05 样条",
		meta=(DisplayName="闭合样条"))
	bool bClosedSpline = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="06 表面",
		meta=(DisplayName="吸附到地面"))
	bool bSnapToGround = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="06 表面",
		meta=(DisplayName="贴合表面法线", EditCondition="bSnapToGround"))
	bool bAlignToSurfaceNormal = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="06 表面",
		meta=(DisplayName="表面偏移", Units="cm"))
	float SurfaceOffset = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="06 表面",
		meta=(DisplayName="最大坡度角", ClampMin="0.0", ClampMax="89.9", UIMin="0.0", UIMax="89.9", Units="deg", EditCondition="bSnapToGround"))
	float MaxSlopeAngle = 45.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="06 表面",
		meta=(DisplayName="射线起始高度", ClampMin="0.0", Units="cm", EditCondition="bSnapToGround"))
	float TraceStartHeight = 1000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="06 表面",
		meta=(DisplayName="射线追踪距离", ClampMin="1.0", UIMin="1.0", Units="cm", EditCondition="bSnapToGround"))
	float TraceDistance = 5000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="06 表面",
		meta=(DisplayName="表面追踪通道", EditCondition="bSnapToGround"))
	TEnumAsByte<ECollisionChannel> SurfaceTraceChannel = ECC_Visibility;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="06 表面",
		meta=(DisplayName="复杂碰撞追踪", EditCondition="bSnapToGround"))
	bool bTraceComplex = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="07 避让",
		meta=(DisplayName="启用避让"))
	bool bEnableAvoidance = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="07 避让",
		meta=(DisplayName="避让间距", ClampMin="0.0", UIMin="0.0", Units="cm", EditCondition="bEnableAvoidance", EditConditionHides))
	float AvoidancePadding = 20.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="07 避让",
		meta=(DisplayName="同一层内也避让", EditCondition="bEnableAvoidance", EditConditionHides))
	bool bAvoidWithinSameSlot = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="08 排除区域",
		meta=(DisplayName="排除球体/模型 Actor"))
	TArray<TObjectPtr<AActor>> ExclusionActors;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="08 排除区域",
		meta=(DisplayName="排除范围外扩", ClampMin="0.0", UIMin="0.0", Units="cm"))
	float ExclusionPadding = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="02 克隆",
		meta=(DisplayName="随机种子", ClampMin="1"))
	int32 RandomSeed = 1337;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="02 克隆",
		meta=(DisplayName="最大实例总数", ClampMin="1", UIMin="1"))
	int32 MaxInstances = 20000;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="02 克隆",
		meta=(DisplayName="最大候选点计算数", ClampMin="1"))
	int32 MaxCandidateEvaluations = 1000000;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="02 克隆",
		meta=(DisplayName="编辑器中自动重新生成"))
	bool bAutoRegenerateInEditor = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="02 克隆",
		meta=(DisplayName="运行时开始时生成"))
	bool bGenerateOnBeginPlay = true;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="10 统计",
		meta=(DisplayName="实例总数"))
	int32 GeneratedInstanceCount = 0;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="10 统计",
		meta=(DisplayName="候选点数量"))
	int32 CandidateCount = 0;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="10 统计",
		meta=(DisplayName="未命中表面的数量"))
	int32 SkippedNoSurfaceHit = 0;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="10 统计",
		meta=(DisplayName="坡度超限跳过数量"))
	int32 SkippedBySlope = 0;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="10 统计",
		meta=(DisplayName="概率过滤跳过数量"))
	int32 SkippedByProbability = 0;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="10 统计",
		meta=(DisplayName="避让跳过数量"))
	int32 SkippedByAvoidance = 0;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="10 统计",
		meta=(DisplayName="排除区域跳过数量"))
	int32 SkippedByExclusionVolume = 0;

#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="09 烘焙静态网格体",
		meta=(DisplayName="烘焙成整体"))
	bool bBakeAsSingleMesh = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="09 烘焙静态网格体",
		meta=(DisplayName="拆分生成多个 Actor"))
	bool bBakeAsSeparateActors = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="09 烘焙静态网格体",
		meta=(DisplayName="整体烘焙资源目录", LongPackageName))
	FString BakeFolder = TEXT("/Game/7X_Spline_Generated");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="09 烘焙静态网格体",
		meta=(DisplayName="整体烘焙资源名前缀"))
	FString BakeAssetNamePrefix = TEXT("7X_SplineGenerated");

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="10 统计",
		meta=(DisplayName="上次烘焙结果"))
	FString LastBakeResult;
#endif

	UFUNCTION(BlueprintCallable, CallInEditor, Category="7X|生成",
		meta=(DisplayName="重新生成"))
	void Regenerate();

	UFUNCTION(BlueprintPure, Category="7X|生成",
		meta=(DisplayName="获取克隆样条"))
	USplineComponent* GetCloneSpline() const { return CloneSpline; }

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
	bool IsLocationInsideExclusion(const FVector& WorldLocation) const;

	static void ResetStats(
		int32& OutGenerated,
		int32& OutCandidates,
		int32& OutNoHit,
		int32& OutSlope,
		int32& OutProbability,
		int32& OutAvoidance,
		int32& OutExclusionVolume);

#if WITH_EDITOR
	bool BakeAsSingleStaticMesh(AActor*& OutBakedActor);
	bool BakeAsSeparateStaticMeshActors(TArray<AActor*>& OutBakedActors);
#endif
};

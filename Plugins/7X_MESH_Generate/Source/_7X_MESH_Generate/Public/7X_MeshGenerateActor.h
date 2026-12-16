#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "7X_MeshGenerateActor.generated.h"

class UInstancedStaticMeshComponent;
class USceneComponent;
class UStaticMesh;

/** 克隆点在源模型表面的分布方式，对应 C4D 对象克隆。 */
UENUM(BlueprintType)
enum class E7X_MeshDistributionMode : uint8
{
	SurfaceRandom UMETA(DisplayName = "表面随机"),
	Points UMETA(DisplayName = "点"),
	PolygonCenters UMETA(DisplayName = "多边形中心")
};

/** 多个模型插槽分配到克隆点时的混合方式。 */
UENUM(BlueprintType)
enum class E7X_MeshMixingMode : uint8
{
	Iterate UMETA(DisplayName = "迭代"),
	Blend UMETA(DisplayName = "混合"),
	Random UMETA(DisplayName = "随机")
};

/** 迭代模式下克隆点编号的排列方式。顺序循环即 C4D 原生迭代。 */
UENUM(BlueprintType)
enum class E7X_MeshIterationPattern : uint8
{
	Sequential UMETA(DisplayName = "顺序循环"),
	Checkerboard UMETA(DisplayName = "棋盘交错"),
	ByColumn UMETA(DisplayName = "按表面列")
};

USTRUCT(BlueprintType)
struct _7X_MESH_GENERATE_API F7X_MeshGenerateSlot
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "01 模型",
		meta = (DisplayName = "模型", AllowedClasses = "/Script/Engine.StaticMesh,/Script/Engine.Blueprint"))
	TObjectPtr<UObject> ModelAsset;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "01 模型",
		meta = (DisplayName = "启用"))
	bool bEnabled = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "01 模型",
		meta = (DisplayName = "插槽权重", ClampMin = "0.0", UIMin = "0.0"))
	float Weight = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "01 模型",
		meta = (DisplayName = "每点生成概率", ClampMin = "0.0", ClampMax = "1.0", UIMin = "0.0", UIMax = "1.0"))
	float Probability = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "02 变换",
		meta = (DisplayName = "贴合表面法线"))
	bool bAlignToNormal = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "02 变换",
		meta = (DisplayName = "基础旋转", Units = "deg"))
	FRotator BaseRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "02 变换",
		meta = (DisplayName = "基础缩放", ClampMin = "0.001"))
	FVector BaseScale = FVector::OneVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "02 变换",
		meta = (DisplayName = "偏移", Units = "cm"))
	FVector Offset = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "03 随机",
		meta = (DisplayName = "启用随机缩放"))
	bool bRandomScale = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "03 随机",
		meta = (DisplayName = "随机缩放范围", ClampMin = "0.001", EditCondition = "bRandomScale", EditConditionHides))
	FVector2D RandomScaleRange = FVector2D(0.8f, 1.2f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "03 随机",
		meta = (DisplayName = "启用随机旋转"))
	bool bRandomRotation = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "03 随机",
		meta = (DisplayName = "随机旋转最小值", Units = "deg", EditCondition = "bRandomRotation", EditConditionHides))
	FRotator RandomRotationMin = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "03 随机",
		meta = (DisplayName = "随机旋转最大值", Units = "deg", EditCondition = "bRandomRotation", EditConditionHides))
	FRotator RandomRotationMax = FRotator(0.0f, 360.0f, 0.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "03 随机",
		meta = (DisplayName = "启用随机位置"))
	bool bRandomPosition = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "03 随机",
		meta = (DisplayName = "随机位置最小值", Units = "cm", EditCondition = "bRandomPosition", EditConditionHides))
	FVector RandomPositionMin = FVector(-10.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "03 随机",
		meta = (DisplayName = "随机位置最大值", Units = "cm", EditCondition = "bRandomPosition", EditConditionHides))
	FVector RandomPositionMax = FVector(10.0f);

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "06 统计",
		meta = (DisplayName = "本插槽生成数量"))
	int32 GeneratedCount = 0;
};

UCLASS(BlueprintType, Blueprintable, meta = (DisplayName = "7X 模型表面克隆生成器"))
class _7X_MESH_GENERATE_API A7X_MeshGenerateActor : public AActor
{
	GENERATED_BODY()

public:
	A7X_MeshGenerateActor();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "00 组件",
		meta = (DisplayName = "场景根组件"))
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "00 组件",
		meta = (DisplayName = "生成的实例组件"))
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> GeneratedComponents;

	/** 可指定一个或多个场景 Actor 作为克隆源表面；为空时使用源表面网格。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "04 克隆源",
		meta = (DisplayName = "源表面 Actor"))
	TArray<TObjectPtr<AActor>> SurfaceActors;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "04 克隆源",
		meta = (DisplayName = "源表面网格", AllowedClasses = "/Script/Engine.StaticMesh"))
	TObjectPtr<UStaticMesh> SurfaceMeshAsset;

	/** 默认多边形中心，配合默认迭代模式即可得到 C4D 式规律交错克隆。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "04 克隆源",
		meta = (DisplayName = "分布方式"))
	E7X_MeshDistributionMode DistributionMode = E7X_MeshDistributionMode::PolygonCenters;

	/** 源网格绕序导致法线朝内时开启，让克隆模型朝表面外侧。只反转采样法线，不修改源资源。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "04 克隆源",
		meta = (DisplayName = "翻转表面法线"))
	bool bFlipSurfaceNormals = true;

	/** 源网格只有三角数据时，把共享最长边的两个三角面恢复为一个逻辑面，避免一个四边形生成两个实例。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "04 克隆源",
		meta = (DisplayName = "合并三角化面"))
	bool bMergeTriangulatedFaces = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "04 克隆源",
		meta = (DisplayName = "表面随机数量", ClampMin = "0", UIMin = "0"))
	int32 CloneCount = 128;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "04 克隆源",
		meta = (DisplayName = "最大实例总数", ClampMin = "1", UIMin = "1"))
	int32 MaxInstances = 20000;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "04 克隆源",
		meta = (DisplayName = "随机种子", ClampMin = "1"))
	int32 RandomSeed = 1337;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "05 插槽分配",
		meta = (DisplayName = "混合方式"))
	E7X_MeshMixingMode MixingMode = E7X_MeshMixingMode::Iterate;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "05 插槽分配",
		meta = (DisplayName = "迭代排列"))
	E7X_MeshIterationPattern IterationPattern = E7X_MeshIterationPattern::Sequential;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "05 插槽分配",
		meta = (DisplayName = "混合起始值", ClampMin = "0.0", ClampMax = "1.0"))
	float BlendStart = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "05 插槽分配",
		meta = (DisplayName = "混合结束值", ClampMin = "0.0", ClampMax = "1.0"))
	float BlendEnd = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "01 模型",
		meta = (DisplayName = "模型插槽", TitleProperty = "ModelAsset"))
	TArray<F7X_MeshGenerateSlot> MeshSlots;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "05 插槽分配",
		meta = (DisplayName = "编辑器中自动重新生成"))
	bool bAutoRegenerateInEditor = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "05 插槽分配",
		meta = (DisplayName = "运行时开始时生成"))
	bool bGenerateOnBeginPlay = true;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "06 统计",
		meta = (DisplayName = "实例总数"))
	int32 GeneratedInstanceCount = 0;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "06 统计",
		meta = (DisplayName = "可用表面数量"))
	int32 SurfaceComponentCount = 0;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "06 统计",
		meta = (DisplayName = "可用采样数量"))
	int32 SourceSampleCount = 0;

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "7X|生成",
		meta = (DisplayName = "重新生成"))
	void Regenerate();

	UFUNCTION(BlueprintPure, Category = "7X|生成",
		meta = (DisplayName = "获取实例组件"))
	TArray<UInstancedStaticMeshComponent*> GetInstanceComponents() const;

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual void PostEditMove(bool bFinished) override;
	virtual void PostEditUndo() override;
#endif

private:
	void ClearAllComponents();
	void RemoveOrphanComponents();
	UInstancedStaticMeshComponent* CreateComponentForSlot(int32 SlotIndex, int32 PartIndex, UStaticMesh* Mesh);
};

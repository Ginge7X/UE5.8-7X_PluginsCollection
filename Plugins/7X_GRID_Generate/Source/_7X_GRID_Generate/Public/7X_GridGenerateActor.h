#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "7X_GridGenerateActor.generated.h"

class UInstancedStaticMeshComponent;
class USceneComponent;
class UStaticMesh;

UENUM(BlueprintType)
enum class E7X_GridCloneMixingMode : uint8
{
	Iterate UMETA(DisplayName="迭代"),
	Blend UMETA(DisplayName="参数混合"),
	Random UMETA(DisplayName="随机")
};

UENUM(BlueprintType)
enum class E7X_GridSizeMode : uint8
{
	Spacing UMETA(DisplayName="间距"),
	Endpoint UMETA(DisplayName="端点/整体尺寸")
};

UENUM(BlueprintType)
enum class E7X_GridIterationOrder : uint8
{
	XYZ UMETA(DisplayName="X → Y → Z"),
	XZY UMETA(DisplayName="X → Z → Y"),
	YXZ UMETA(DisplayName="Y → X → Z"),
	YZX UMETA(DisplayName="Y → Z → X"),
	ZXY UMETA(DisplayName="Z → X → Y"),
	ZYX UMETA(DisplayName="Z → Y → X")
};

USTRUCT(BlueprintType)
struct _7X_GRID_GENERATE_API F7X_GridGenerateMeshSlot
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="01 模型",
		meta=(DisplayName="模型", AllowedClasses="/Script/Engine.StaticMesh,/Script/Engine.Blueprint"))
	TObjectPtr<UObject> ModelAsset;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="01 模型",
		meta=(DisplayName="启用"))
	bool bEnabled = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="01 模型",
		meta=(DisplayName="插槽权重", ClampMin="0.0", UIMin="0.0"))
	float MixWeight = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="01 模型",
		meta=(DisplayName="每点生成概率", ClampMin="0.0", ClampMax="1.0", UIMin="0.0", UIMax="1.0"))
	float PlacementProbability = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="02 变换",
		meta=(DisplayName="旋转", Units="deg"))
	FRotator BaseRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="02 变换",
		meta=(DisplayName="缩放", ClampMin="0.001"))
	FVector BaseScale = FVector::OneVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="02 变换",
		meta=(DisplayName="偏移", Units="cm"))
	FVector MeshOffset = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="03 随机",
		meta=(DisplayName="启用随机缩放"))
	bool bEnableRandomScale = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="03 随机",
		meta=(DisplayName="随机缩放范围", ClampMin="0.001",
			EditCondition="bEnableRandomScale", EditConditionHides))
	FVector2D RandomScaleRange = FVector2D(0.8f, 1.2f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="03 随机",
		meta=(DisplayName="启用随机旋转"))
	bool bEnableRandomRotation = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="03 随机",
		meta=(DisplayName="随机旋转最小值", Units="deg",
			EditCondition="bEnableRandomRotation", EditConditionHides))
	FRotator RandomRotationMin = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="03 随机",
		meta=(DisplayName="随机旋转最大值", Units="deg",
			EditCondition="bEnableRandomRotation", EditConditionHides))
	FRotator RandomRotationMax = FRotator(0.0f, 360.0f, 0.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="03 随机",
		meta=(DisplayName="启用随机位置"))
	bool bEnableRandomPosition = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="03 随机",
		meta=(DisplayName="随机位置最小值", Units="cm",
			EditCondition="bEnableRandomPosition", EditConditionHides))
	FVector RandomPositionMin = FVector(-10.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="03 随机",
		meta=(DisplayName="随机位置最大值", Units="cm",
			EditCondition="bEnableRandomPosition", EditConditionHides))
	FVector RandomPositionMax = FVector(10.0f);

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="06 统计",
		meta=(DisplayName="本插槽生成数量"))
	int32 GeneratedCount = 0;
};

UCLASS(BlueprintType, Blueprintable, meta=(DisplayName="7X 网格排列克隆生成器"))
class _7X_GRID_GENERATE_API A7X_GridGenerateActor : public AActor
{
	GENERATED_BODY()

public:
	A7X_GridGenerateActor();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="00 组件",
		meta=(DisplayName="场景根组件"))
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="00 组件",
		meta=(DisplayName="生成的实例组件"))
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> GeneratedInstanceComponents;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 网格排列",
		meta=(DisplayName="数量 XYZ", ClampMin="1", UIMin="1"))
	FIntVector GridCounts = FIntVector(10, 10, 1);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 网格排列",
		meta=(DisplayName="尺寸模式"))
	E7X_GridSizeMode GridSizeMode =
		E7X_GridSizeMode::Spacing;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 网格排列",
		meta=(DisplayName="尺寸 / 间距 XYZ", Units="cm"))
	FVector GridSpacing = FVector(200.0f, 200.0f, 200.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 网格排列",
		meta=(DisplayName="居中排列"))
	bool bCenterGrid = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 网格排列",
		meta=(DisplayName="网格局部偏移", Units="cm"))
	FVector GridLocalOffset = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 网格排列",
		meta=(DisplayName="遍历顺序"))
	E7X_GridIterationOrder IterationOrder =
		E7X_GridIterationOrder::XYZ;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 网格排列",
		meta=(DisplayName="最大实例总数", ClampMin="1", UIMin="1"))
	int32 MaxInstances = 100000;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 网格排列",
		meta=(DisplayName="随机种子", ClampMin="1"))
	int32 RandomSeed = 1337;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 网格排列",
		meta=(DisplayName="插槽分配方式"))
	E7X_GridCloneMixingMode MixingMode =
		E7X_GridCloneMixingMode::Iterate;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 网格排列",
		meta=(DisplayName="参数混合起始值", ClampMin="0.0", ClampMax="1.0"))
	float ParameterBlendStart = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="04 网格排列",
		meta=(DisplayName="参数混合结束值", ClampMin="0.0", ClampMax="1.0"))
	float ParameterBlendEnd = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="01 模型",
		meta=(DisplayName="模型插槽", TitleProperty="ModelAsset"))
	TArray<F7X_GridGenerateMeshSlot> MeshSlots;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="05 生成设置",
		meta=(DisplayName="编辑器中自动重新生成"))
	bool bAutoRegenerateInEditor = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="05 生成设置",
		meta=(DisplayName="运行时开始时生成"))
	bool bGenerateOnBeginPlay = true;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="06 统计",
		meta=(DisplayName="网格请求数量"))
	int32 RequestedGridCount = 0;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="06 统计",
		meta=(DisplayName="实例总数"))
	int32 GeneratedInstanceCount = 0;

	UFUNCTION(BlueprintCallable, CallInEditor, Category="7X|生成",
		meta=(DisplayName="重新生成"))
	void Regenerate();

	UFUNCTION(BlueprintPure, Category="7X|生成",
		meta=(DisplayName="获取实例组件"))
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
	void ClearInstanceComponents();
	void RemoveOrphanInstanceComponents();
	UInstancedStaticMeshComponent* CreateInstanceComponentForSlot(
		int32 SlotIndex,
		int32 PartIndex,
		UStaticMesh* Mesh);
};

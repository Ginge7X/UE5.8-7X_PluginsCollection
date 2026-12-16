#include "7X_GridGenerateActor.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Blueprint.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"

namespace _7X_GRID_Generate
{
	constexpr float MinimumScale = 0.001f;

	struct FResolvedModelPart
	{
		TObjectPtr<UStaticMesh> Mesh;
		FTransform RelativeTransform = FTransform::Identity;
		TArray<TObjectPtr<UMaterialInterface>> Materials;
	};

	bool ResolveModelParts(
		UObject* ModelAsset,
		UWorld* World,
		TArray<FResolvedModelPart>& OutParts)
	{
		OutParts.Reset();
		if (!ModelAsset || !World)
		{
			return false;
		}

		if (UStaticMesh* StaticMesh = Cast<UStaticMesh>(ModelAsset))
		{
			FResolvedModelPart& Part = OutParts.AddDefaulted_GetRef();
			Part.Mesh = StaticMesh;
			return true;
		}

		UBlueprint* Blueprint = Cast<UBlueprint>(ModelAsset);
		if (!Blueprint || !Blueprint->GeneratedClass ||
			!Blueprint->GeneratedClass->IsChildOf(AActor::StaticClass()))
		{
			return false;
		}

		FActorSpawnParameters SpawnParameters;
		SpawnParameters.SpawnCollisionHandlingOverride =
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SpawnParameters.ObjectFlags |= RF_Transient;
		AActor* TemporaryActor = World->SpawnActor<AActor>(
			Blueprint->GeneratedClass,
			FTransform::Identity,
			SpawnParameters);
		if (!TemporaryActor)
		{
			return false;
		}

		const FTransform ActorTransform = TemporaryActor->GetActorTransform();
		TArray<UStaticMeshComponent*> StaticMeshComponents;
		TemporaryActor->GetComponents(StaticMeshComponents);
		for (UStaticMeshComponent* Component : StaticMeshComponents)
		{
			if (!Component || !Component->GetStaticMesh())
			{
				continue;
			}

			FResolvedModelPart& Part = OutParts.AddDefaulted_GetRef();
			Part.Mesh = Component->GetStaticMesh();
			Part.RelativeTransform =
				Component->GetComponentTransform().GetRelativeTransform(ActorTransform);
			for (int32 MaterialIndex = 0;
				MaterialIndex < Component->GetNumMaterials();
				++MaterialIndex)
			{
				Part.Materials.Add(Component->GetMaterial(MaterialIndex));
			}
		}
		TemporaryActor->Destroy();
		return !OutParts.IsEmpty();
	}
}

A7X_GridGenerateActor::A7X_GridGenerateActor()
{
	PrimaryActorTick.bCanEverTick = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SceneRoot->SetMobility(EComponentMobility::Static);
	SetRootComponent(SceneRoot);
	MeshSlots.Emplace();
}

void A7X_GridGenerateActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
}

void A7X_GridGenerateActor::BeginPlay()
{
	Super::BeginPlay();
	if (bGenerateOnBeginPlay)
	{
		Regenerate();
	}
}

#if WITH_EDITOR
void A7X_GridGenerateActor::PostEditChangeProperty(
	FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	if (bAutoRegenerateInEditor &&
		!HasAnyFlags(RF_ClassDefaultObject) &&
		PropertyChangedEvent.ChangeType != EPropertyChangeType::Interactive)
	{
		Regenerate();
	}
}

void A7X_GridGenerateActor::PostEditMove(bool bFinished)
{
	Super::PostEditMove(bFinished);
	if (bFinished && bAutoRegenerateInEditor &&
		!HasAnyFlags(RF_ClassDefaultObject))
	{
		Regenerate();
	}
}

void A7X_GridGenerateActor::PostEditUndo()
{
	Super::PostEditUndo();
	if (bAutoRegenerateInEditor && !HasAnyFlags(RF_ClassDefaultObject))
	{
		Regenerate();
	}
}
#endif

TArray<UInstancedStaticMeshComponent*> A7X_GridGenerateActor::GetInstanceComponents() const
{
	TArray<UInstancedStaticMeshComponent*> Result;
	Result.Reserve(GeneratedInstanceComponents.Num());
	for (const TObjectPtr<UInstancedStaticMeshComponent>& Component :
		GeneratedInstanceComponents)
	{
		if (Component)
		{
			Result.Add(Component);
		}
	}
	return Result;
}

void A7X_GridGenerateActor::ClearInstanceComponents()
{
	const TArray<TObjectPtr<UInstancedStaticMeshComponent>> ComponentsToDestroy =
		GeneratedInstanceComponents;
	GeneratedInstanceComponents.Reset();
	for (const TObjectPtr<UInstancedStaticMeshComponent>& Component :
		ComponentsToDestroy)
	{
		if (Component)
		{
			Component->ClearInstances();
			Component->DestroyComponent();
		}
	}
}

void A7X_GridGenerateActor::RemoveOrphanInstanceComponents()
{
	TArray<UInstancedStaticMeshComponent*> ComponentsOnActor;
	GetComponents(ComponentsOnActor);
	for (UInstancedStaticMeshComponent* Component : ComponentsOnActor)
	{
		if (!Component ||
			!Component->GetFName().ToString().StartsWith(TEXT("7X_GridSlot_")) ||
			GeneratedInstanceComponents.Contains(Component))
		{
			continue;
		}
		Component->ClearInstances();
		Component->DestroyComponent();
	}
}

UInstancedStaticMeshComponent* A7X_GridGenerateActor::CreateInstanceComponentForSlot(
	int32 SlotIndex,
	int32 PartIndex,
	UStaticMesh* Mesh)
{
	if (!SceneRoot || !Mesh)
	{
		return nullptr;
	}

	const FName BaseName(*FString::Printf(
		TEXT("7X_GridSlot_%03d_Part_%03d"),
		SlotIndex + 1,
		PartIndex + 1));
	const FName ComponentName = MakeUniqueObjectName(
		this,
		UInstancedStaticMeshComponent::StaticClass(),
		BaseName);
	UInstancedStaticMeshComponent* Component =
		NewObject<UInstancedStaticMeshComponent>(this, ComponentName);
	if (!Component)
	{
		return nullptr;
	}

	Component->SetFlags(RF_Transactional);
	Component->SetupAttachment(SceneRoot);
	Component->SetMobility(EComponentMobility::Static);
	Component->SetGenerateOverlapEvents(false);
	Component->SetCollisionProfileName(TEXT("BlockAll"));
	Component->SetCanEverAffectNavigation(false);
	Component->SetStaticMesh(Mesh);
	AddInstanceComponent(Component);
	Component->RegisterComponent();
	return Component;
}

void A7X_GridGenerateActor::Regenerate()
{
	GeneratedInstanceCount = 0;
	RequestedGridCount = 0;
	for (F7X_GridGenerateMeshSlot& Slot : MeshSlots)
	{
		Slot.GeneratedCount = 0;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	struct FSlotRuntime
	{
		int32 SlotIndex = INDEX_NONE;
		float Weight = 0.0f;
		TArray<_7X_GRID_Generate::FResolvedModelPart> Parts;
		TArray<UInstancedStaticMeshComponent*> Components;
	};

	TArray<FSlotRuntime> RuntimeSlots;
	for (int32 SlotIndex = 0; SlotIndex < MeshSlots.Num(); ++SlotIndex)
	{
		const F7X_GridGenerateMeshSlot& Slot = MeshSlots[SlotIndex];
		if (!Slot.bEnabled || !Slot.ModelAsset)
		{
			continue;
		}

		FSlotRuntime RuntimeSlot;
		RuntimeSlot.SlotIndex = SlotIndex;
		RuntimeSlot.Weight = FMath::Max(Slot.MixWeight, 0.0f);
		if (_7X_GRID_Generate::ResolveModelParts(
			Slot.ModelAsset,
			World,
			RuntimeSlot.Parts))
		{
			RuntimeSlots.Add(MoveTemp(RuntimeSlot));
		}
	}

	if (RuntimeSlots.IsEmpty())
	{
		ClearInstanceComponents();
		UE_LOG(LogTemp, Warning,
			TEXT("7X_GRID_Generate: Add at least one valid model slot."));
		return;
	}

	bool bAllWeightsZero = true;
	for (const FSlotRuntime& RuntimeSlot : RuntimeSlots)
	{
		if (RuntimeSlot.Weight > 0.0f)
		{
			bAllWeightsZero = false;
			break;
		}
	}
	if (bAllWeightsZero)
	{
		for (FSlotRuntime& RuntimeSlot : RuntimeSlots)
		{
			RuntimeSlot.Weight = 1.0f;
		}
	}

	RemoveOrphanInstanceComponents();
	for (const TObjectPtr<UInstancedStaticMeshComponent>& Component :
		GeneratedInstanceComponents)
	{
		if (Component)
		{
			Component->ClearInstances();
			Component->MarkRenderStateDirty();
		}
	}

	int32 ComponentCursor = 0;
	for (FSlotRuntime& RuntimeSlot : RuntimeSlots)
	{
		RuntimeSlot.Components.SetNum(RuntimeSlot.Parts.Num());
		for (int32 PartIndex = 0;
			PartIndex < RuntimeSlot.Parts.Num();
			++PartIndex)
		{
			const _7X_GRID_Generate::FResolvedModelPart& Part =
				RuntimeSlot.Parts[PartIndex];
			UInstancedStaticMeshComponent* InstanceComponent =
				ComponentCursor < GeneratedInstanceComponents.Num()
					? GeneratedInstanceComponents[ComponentCursor].Get()
					: nullptr;
			if (!InstanceComponent)
			{
				InstanceComponent = CreateInstanceComponentForSlot(
					RuntimeSlot.SlotIndex,
					PartIndex,
					Part.Mesh);
				if (InstanceComponent)
				{
					if (ComponentCursor < GeneratedInstanceComponents.Num())
					{
						GeneratedInstanceComponents[ComponentCursor] =
							InstanceComponent;
					}
					else
					{
						GeneratedInstanceComponents.Add(InstanceComponent);
					}
				}
			}
			if (!InstanceComponent)
			{
				++ComponentCursor;
				continue;
			}

			InstanceComponent->SetStaticMesh(Part.Mesh);
			for (int32 MaterialIndex = 0;
				MaterialIndex < Part.Materials.Num();
				++MaterialIndex)
			{
				InstanceComponent->SetMaterial(
					MaterialIndex,
					Part.Materials[MaterialIndex]);
			}
			RuntimeSlot.Components[PartIndex] = InstanceComponent;
			++ComponentCursor;
		}
	}

	const FIntVector Counts(
		FMath::Max(GridCounts.X, 1),
		FMath::Max(GridCounts.Y, 1),
		FMath::Max(GridCounts.Z, 1));
	const int64 TotalGridCount =
		static_cast<int64>(Counts.X) *
		static_cast<int64>(Counts.Y) *
		static_cast<int64>(Counts.Z);
	const int32 CloneLimit = FMath::Min(
		static_cast<int32>(FMath::Min<int64>(
			TotalGridCount,
			TNumericLimits<int32>::Max())),
		FMath::Max(MaxInstances, 1));
	RequestedGridCount = CloneLimit;

	FRandomStream Random(RandomSeed);
	float TotalWeight = 0.0f;
	for (const FSlotRuntime& RuntimeSlot : RuntimeSlots)
	{
		TotalWeight += RuntimeSlot.Weight;
	}

	auto ChooseDiscreteSlotIndex = [
		this,
		&RuntimeSlots,
		&Random,
		TotalWeight](int32 CloneIndex)
	{
		if (MixingMode == E7X_GridCloneMixingMode::Iterate)
		{
			return CloneIndex % RuntimeSlots.Num();
		}

		float Pick = Random.FRandRange(0.0f, TotalWeight);
		for (int32 RuntimeIndex = 0;
			RuntimeIndex < RuntimeSlots.Num();
			++RuntimeIndex)
		{
			Pick -= RuntimeSlots[RuntimeIndex].Weight;
			if (Pick <= 0.0f)
			{
				return RuntimeIndex;
			}
		}
		return RuntimeSlots.Num() - 1;
	};

	auto ResolveParameterBlend = [
		this,
		&RuntimeSlots,
		TotalWeight](
			int32 CloneIndex,
			int32 CloneCount,
			int32& OutSlotIndex,
			int32& OutNextSlotIndex,
			float& OutBlendAlpha)
	{
		const float RawPosition = CloneCount > 1
			? static_cast<float>(CloneIndex) /
				static_cast<float>(CloneCount)
			: 0.0f;
		const float BlendStart = FMath::Clamp(
			ParameterBlendStart,
			0.0f,
			1.0f);
		const float BlendEnd = FMath::Clamp(
			ParameterBlendEnd,
			0.0f,
			1.0f);
		const float BlendRange = BlendEnd - BlendStart;
		const float NormalizedPosition =
			FMath::Abs(BlendRange) <= KINDA_SMALL_NUMBER
				? (RawPosition < BlendStart ? 0.0f : 1.0f)
				: FMath::Clamp(
					(RawPosition - BlendStart) / BlendRange,
					0.0f,
					1.0f);

		float SegmentStart = 0.0f;
		float SegmentEnd = 0.0f;
		for (int32 RuntimeIndex = 0;
			RuntimeIndex < RuntimeSlots.Num();
			++RuntimeIndex)
		{
			SegmentEnd = SegmentStart +
				RuntimeSlots[RuntimeIndex].Weight / TotalWeight;
			if (RuntimeIndex == RuntimeSlots.Num() - 1 ||
				NormalizedPosition < SegmentEnd)
			{
				OutSlotIndex = RuntimeIndex;
				OutNextSlotIndex =
					(RuntimeIndex + 1) % RuntimeSlots.Num();
				OutBlendAlpha = FMath::Clamp(
					(NormalizedPosition - SegmentStart) /
						FMath::Max(
							SegmentEnd - SegmentStart,
							KINDA_SMALL_NUMBER),
					0.0f,
					1.0f);
				return;
			}
			SegmentStart = SegmentEnd;
		}

		OutSlotIndex = RuntimeSlots.Num() - 1;
		OutNextSlotIndex = 0;
		OutBlendAlpha = 0.0f;
	};

	FVector EffectiveSpacing = GridSpacing;
	if (GridSizeMode == E7X_GridSizeMode::Endpoint)
	{
		EffectiveSpacing.X = Counts.X > 1
			? GridSpacing.X / static_cast<float>(Counts.X - 1)
			: 0.0f;
		EffectiveSpacing.Y = Counts.Y > 1
			? GridSpacing.Y / static_cast<float>(Counts.Y - 1)
			: 0.0f;
		EffectiveSpacing.Z = Counts.Z > 1
			? GridSpacing.Z / static_cast<float>(Counts.Z - 1)
			: 0.0f;
	}

	for (int32 CloneIndex = 0;
		CloneIndex < CloneLimit;
		++CloneIndex)
	{
		int32 RuntimeSlotIndex = INDEX_NONE;
		int32 NextRuntimeSlotIndex = INDEX_NONE;
		float ParameterBlendAlpha = 0.0f;
		if (MixingMode == E7X_GridCloneMixingMode::Blend)
		{
			ResolveParameterBlend(
				CloneIndex,
				CloneLimit,
				RuntimeSlotIndex,
				NextRuntimeSlotIndex,
				ParameterBlendAlpha);
		}
		else
		{
			RuntimeSlotIndex = ChooseDiscreteSlotIndex(CloneIndex);
			NextRuntimeSlotIndex = RuntimeSlotIndex;
		}

		FSlotRuntime& RuntimeSlot = RuntimeSlots[RuntimeSlotIndex];
		F7X_GridGenerateMeshSlot& Slot =
			MeshSlots[RuntimeSlot.SlotIndex];
		const F7X_GridGenerateMeshSlot& NextSlot =
			MeshSlots[RuntimeSlots[NextRuntimeSlotIndex].SlotIndex];

		if (Random.FRand() >
			FMath::Clamp(Slot.PlacementProbability, 0.0f, 1.0f))
		{
			continue;
		}

		UInstancedStaticMeshComponent* const* PrimaryComponentPtr =
			RuntimeSlot.Components.FindByPredicate(
				[](const UInstancedStaticMeshComponent* Component)
				{
					return Component != nullptr;
				});
		if (!PrimaryComponentPtr || !*PrimaryComponentPtr)
		{
			continue;
		}

		int32 FirstIndex = 0;
		int32 SecondIndex = 0;
		int32 ThirdIndex = 0;
		int32 FirstCount = Counts.X;
		int32 SecondCount = Counts.Y;
		switch (IterationOrder)
		{
		case E7X_GridIterationOrder::XZY:
			FirstCount = Counts.X;
			SecondCount = Counts.Z;
			break;
		case E7X_GridIterationOrder::YXZ:
			FirstCount = Counts.Y;
			SecondCount = Counts.X;
			break;
		case E7X_GridIterationOrder::YZX:
			FirstCount = Counts.Y;
			SecondCount = Counts.Z;
			break;
		case E7X_GridIterationOrder::ZXY:
			FirstCount = Counts.Z;
			SecondCount = Counts.X;
			break;
		case E7X_GridIterationOrder::ZYX:
			FirstCount = Counts.Z;
			SecondCount = Counts.Y;
			break;
		default:
			break;
		}
		FirstIndex = CloneIndex % FirstCount;
		SecondIndex = (CloneIndex / FirstCount) % SecondCount;
		ThirdIndex =
			CloneIndex / (FirstCount * SecondCount);

		int32 XIndex = 0;
		int32 YIndex = 0;
		int32 ZIndex = 0;
		switch (IterationOrder)
		{
		case E7X_GridIterationOrder::XZY:
			XIndex = FirstIndex;
			ZIndex = SecondIndex;
			YIndex = ThirdIndex;
			break;
		case E7X_GridIterationOrder::YXZ:
			YIndex = FirstIndex;
			XIndex = SecondIndex;
			ZIndex = ThirdIndex;
			break;
		case E7X_GridIterationOrder::YZX:
			YIndex = FirstIndex;
			ZIndex = SecondIndex;
			XIndex = ThirdIndex;
			break;
		case E7X_GridIterationOrder::ZXY:
			ZIndex = FirstIndex;
			XIndex = SecondIndex;
			YIndex = ThirdIndex;
			break;
		case E7X_GridIterationOrder::ZYX:
			ZIndex = FirstIndex;
			YIndex = SecondIndex;
			XIndex = ThirdIndex;
			break;
		default:
			XIndex = FirstIndex;
			YIndex = SecondIndex;
			ZIndex = ThirdIndex;
			break;
		}
		FVector GridLocation(
			static_cast<float>(XIndex) * EffectiveSpacing.X,
			static_cast<float>(YIndex) * EffectiveSpacing.Y,
			static_cast<float>(ZIndex) * EffectiveSpacing.Z);
		if (bCenterGrid)
		{
			GridLocation.X -=
				static_cast<float>(Counts.X - 1) * EffectiveSpacing.X * 0.5f;
			GridLocation.Y -=
				static_cast<float>(Counts.Y - 1) * EffectiveSpacing.Y * 0.5f;
			GridLocation.Z -=
				static_cast<float>(Counts.Z - 1) * EffectiveSpacing.Z * 0.5f;
		}
		GridLocation += GridLocalOffset;

		if (Slot.bEnableRandomScale &&
			FMath::Abs(
				Slot.RandomScaleRange.X -
				Slot.RandomScaleRange.Y) <= KINDA_SMALL_NUMBER)
		{
			const float CenterScale = FMath::Max(
				static_cast<float>(Slot.RandomScaleRange.X),
				_7X_GRID_Generate::MinimumScale);
			Slot.RandomScaleRange.X = FMath::Max(
				CenterScale * 0.75f,
				_7X_GRID_Generate::MinimumScale);
			Slot.RandomScaleRange.Y = CenterScale * 1.25f;
		}
		const bool bRandomRotationCollapsed =
			FMath::IsNearlyEqual(
				Slot.RandomRotationMin.Pitch,
				Slot.RandomRotationMax.Pitch) &&
			FMath::IsNearlyEqual(
				Slot.RandomRotationMin.Yaw,
				Slot.RandomRotationMax.Yaw) &&
			FMath::IsNearlyEqual(
				Slot.RandomRotationMin.Roll,
				Slot.RandomRotationMax.Roll);
		if (Slot.bEnableRandomRotation && bRandomRotationCollapsed)
		{
			Slot.RandomRotationMax.Yaw =
				Slot.RandomRotationMin.Yaw + 360.0f;
		}

		const float ScaleA =
			static_cast<float>(Slot.RandomScaleRange.X);
		const float ScaleB =
			static_cast<float>(Slot.RandomScaleRange.Y);
		const float MinRandomScale = FMath::Max(
			FMath::Min(ScaleA, ScaleB),
			_7X_GRID_Generate::MinimumScale);
		const float MaxRandomScale = FMath::Max(
			FMath::Max(ScaleA, ScaleB),
			MinRandomScale);
		const float RandomScale = Slot.bEnableRandomScale
			? Random.FRandRange(MinRandomScale, MaxRandomScale)
			: 1.0f;

		const FVector BaseScale(
			FMath::Max(
				static_cast<float>(Slot.BaseScale.X),
				_7X_GRID_Generate::MinimumScale),
			FMath::Max(
				static_cast<float>(Slot.BaseScale.Y),
				_7X_GRID_Generate::MinimumScale),
			FMath::Max(
				static_cast<float>(Slot.BaseScale.Z),
				_7X_GRID_Generate::MinimumScale));
		const FVector NextBaseScale(
			FMath::Max(
				static_cast<float>(NextSlot.BaseScale.X),
				_7X_GRID_Generate::MinimumScale),
			FMath::Max(
				static_cast<float>(NextSlot.BaseScale.Y),
				_7X_GRID_Generate::MinimumScale),
			FMath::Max(
				static_cast<float>(NextSlot.BaseScale.Z),
				_7X_GRID_Generate::MinimumScale));
		const FVector InstanceScale =
			FMath::Lerp(
				BaseScale,
				NextBaseScale,
				ParameterBlendAlpha) *
			RandomScale;

		FQuat InstanceRotation = FQuat::Slerp(
			Slot.BaseRotation.Quaternion(),
			NextSlot.BaseRotation.Quaternion(),
			ParameterBlendAlpha);
		if (Slot.bEnableRandomRotation)
		{
			const float PitchA = FMath::Min(
				Slot.RandomRotationMin.Pitch,
				Slot.RandomRotationMax.Pitch);
			const float PitchB = FMath::Max(
				Slot.RandomRotationMin.Pitch,
				Slot.RandomRotationMax.Pitch);
			const float YawA = FMath::Min(
				Slot.RandomRotationMin.Yaw,
				Slot.RandomRotationMax.Yaw);
			const float YawB = FMath::Max(
				Slot.RandomRotationMin.Yaw,
				Slot.RandomRotationMax.Yaw);
			const float RollA = FMath::Min(
				Slot.RandomRotationMin.Roll,
				Slot.RandomRotationMax.Roll);
			const float RollB = FMath::Max(
				Slot.RandomRotationMin.Roll,
				Slot.RandomRotationMax.Roll);
			const FRotator RandomRotation(
				Random.FRandRange(PitchA, PitchB),
				Random.FRandRange(YawA, YawB),
				Random.FRandRange(RollA, RollB));
			InstanceRotation =
				RandomRotation.Quaternion() * InstanceRotation;
		}

		FVector RandomPositionOffset = FVector::ZeroVector;
		if (Slot.bEnableRandomPosition)
		{
			RandomPositionOffset = FVector(
				Random.FRandRange(
					FMath::Min(
						Slot.RandomPositionMin.X,
						Slot.RandomPositionMax.X),
					FMath::Max(
						Slot.RandomPositionMin.X,
						Slot.RandomPositionMax.X)),
				Random.FRandRange(
					FMath::Min(
						Slot.RandomPositionMin.Y,
						Slot.RandomPositionMax.Y),
					FMath::Max(
						Slot.RandomPositionMin.Y,
						Slot.RandomPositionMax.Y)),
				Random.FRandRange(
					FMath::Min(
						Slot.RandomPositionMin.Z,
						Slot.RandomPositionMax.Z),
					FMath::Max(
						Slot.RandomPositionMin.Z,
						Slot.RandomPositionMax.Z)));
		}

		const FVector BlendedOffset = FMath::Lerp(
			Slot.MeshOffset,
			NextSlot.MeshOffset,
			ParameterBlendAlpha);
		const FVector InstanceLocation =
			GridLocation +
			InstanceRotation.RotateVector(
				BlendedOffset + RandomPositionOffset);
		const FTransform RootTransform(
			InstanceRotation,
			InstanceLocation,
			InstanceScale);
		for (int32 PartIndex = 0;
			PartIndex < RuntimeSlot.Parts.Num();
			++PartIndex)
		{
			UInstancedStaticMeshComponent* Component =
				RuntimeSlot.Components[PartIndex];
			if (!Component)
			{
				continue;
			}
			Component->AddInstance(
				RootTransform *
					RuntimeSlot.Parts[PartIndex].RelativeTransform,
				false);
		}

		++Slot.GeneratedCount;
		++GeneratedInstanceCount;
	}

	for (int32 ComponentIndex =
		GeneratedInstanceComponents.Num() - 1;
		ComponentIndex >= ComponentCursor;
		--ComponentIndex)
	{
		if (UInstancedStaticMeshComponent* Component =
			GeneratedInstanceComponents[ComponentIndex])
		{
			Component->ClearInstances();
			Component->DestroyComponent();
		}
		GeneratedInstanceComponents.RemoveAt(ComponentIndex);
	}

	for (const TObjectPtr<UInstancedStaticMeshComponent>& Component :
		GeneratedInstanceComponents)
	{
		if (Component)
		{
			Component->MarkRenderStateDirty();
		}
	}
}

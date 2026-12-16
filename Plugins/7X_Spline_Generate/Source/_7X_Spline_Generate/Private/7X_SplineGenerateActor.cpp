#include "7X_SplineGenerateActor.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "Components/SplineComponent.h"
#include "Engine/Blueprint.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "Editor.h"
#include "MeshMerge/MeshMergingSettings.h"
#include "MeshMergeModule.h"
#include "Misc/PackageName.h"
#include "ScopedTransaction.h"
#include "UObject/SavePackage.h"
#endif



namespace _7X_Spline_Generate
{
	constexpr float MinimumScale = 0.001f;

	struct FResolvedMeshPart
	{
		TObjectPtr<UStaticMesh> Mesh;
		FTransform RelativeTransform = FTransform::Identity;
		TArray<TObjectPtr<UMaterialInterface>> Materials;
	};

	bool ResolveModelParts(
		UObject* ModelAsset,
		UWorld* World,
		TArray<FResolvedMeshPart>& OutParts)
	{
		OutParts.Reset();
		if (!ModelAsset || !World)
		{
			return false;
		}

		if (UStaticMesh* StaticMesh = Cast<UStaticMesh>(ModelAsset))
		{
			FResolvedMeshPart& Part = OutParts.AddDefaulted_GetRef();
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

			FResolvedMeshPart& Part = OutParts.AddDefaulted_GetRef();
			Part.Mesh = Component->GetStaticMesh();
			Part.RelativeTransform = Component->GetComponentTransform().GetRelativeTransform(ActorTransform);
			for (int32 MaterialIndex = 0; MaterialIndex < Component->GetNumMaterials(); ++MaterialIndex)
			{
				Part.Materials.Add(Component->GetMaterial(MaterialIndex));
			}
		}

		TemporaryActor->Destroy();
		return !OutParts.IsEmpty();
	}

	float CalculateBoundsGroundOffset(
		const TArray<FResolvedMeshPart>& Parts,
		const FVector& SurfaceNormal,
		const FQuat& InstanceRotation,
		const FVector& InstanceScale)
	{
		bool bHasPoint = false;
		float MinimumProjection = 0.0f;

		for (const FResolvedMeshPart& Part : Parts)
		{
			if (!Part.Mesh)
			{
				continue;
			}

			const FBox Bounds = Part.Mesh->GetBounds().GetBox();
			for (int32 X = 0; X < 2; ++X)
			{
				for (int32 Y = 0; Y < 2; ++Y)
				{
					for (int32 Z = 0; Z < 2; ++Z)
					{
						const FVector Corner(
							X == 0 ? Bounds.Min.X : Bounds.Max.X,
							Y == 0 ? Bounds.Min.Y : Bounds.Max.Y,
							Z == 0 ? Bounds.Min.Z : Bounds.Max.Z);
						const FVector PartPosition = Part.RelativeTransform.TransformPosition(Corner) * InstanceScale;
						const float Projection = static_cast<float>(FVector::DotProduct(
							InstanceRotation.RotateVector(PartPosition),
							SurfaceNormal));
						if (!bHasPoint || Projection < MinimumProjection)
						{
							MinimumProjection = Projection;
							bHasPoint = true;
						}
					}
				}
			}
		}

		return bHasPoint ? MinimumProjection : 0.0f;
	}

	float CalculateBoundsSphereRadius(
		const TArray<FResolvedMeshPart>& Parts,
		const FVector& InstanceScale)
	{
		float MaxRadiusSquared = 0.0f;
		for (const FResolvedMeshPart& Part : Parts)
		{
			if (!Part.Mesh)
			{
				continue;
			}

			const FBox Bounds = Part.Mesh->GetBounds().GetBox();
			for (int32 X = 0; X < 2; ++X)
			{
				for (int32 Y = 0; Y < 2; ++Y)
				{
					for (int32 Z = 0; Z < 2; ++Z)
					{
						const FVector Corner(
							X == 0 ? Bounds.Min.X : Bounds.Max.X,
							Y == 0 ? Bounds.Min.Y : Bounds.Max.Y,
							Z == 0 ? Bounds.Min.Z : Bounds.Max.Z);
						const FVector PartPosition =
							Part.RelativeTransform.TransformPosition(Corner) * InstanceScale;
						MaxRadiusSquared = FMath::Max(
							MaxRadiusSquared,
							static_cast<float>(PartPosition.SizeSquared()));
					}
				}
			}
		}

		return FMath::Sqrt(MaxRadiusSquared);
	}

	float CalculateBoundsPlaneRadius(
		const TArray<FResolvedMeshPart>& Parts,
		const FVector& PlaneAxisU,
		const FVector& PlaneAxisV,
		const FQuat& InstanceRotation,
		const FVector& InstanceScale)
	{
		float MaxPlaneRadiusSquared = 0.0f;
		for (const FResolvedMeshPart& Part : Parts)
		{
			if (!Part.Mesh)
			{
				continue;
			}

			const FBox Bounds = Part.Mesh->GetBounds().GetBox();
			for (int32 X = 0; X < 2; ++X)
			{
				for (int32 Y = 0; Y < 2; ++Y)
				{
					for (int32 Z = 0; Z < 2; ++Z)
					{
						const FVector Corner(
							X == 0 ? Bounds.Min.X : Bounds.Max.X,
							Y == 0 ? Bounds.Min.Y : Bounds.Max.Y,
							Z == 0 ? Bounds.Min.Z : Bounds.Max.Z);
						const FVector PartPosition =
							InstanceRotation.RotateVector(
								Part.RelativeTransform.TransformPosition(Corner) * InstanceScale);
						const FVector2D PlanePosition(
							FVector::DotProduct(PartPosition, PlaneAxisU),
							FVector::DotProduct(PartPosition, PlaneAxisV));
						MaxPlaneRadiusSquared = FMath::Max(
							MaxPlaneRadiusSquared,
							static_cast<float>(PlanePosition.SizeSquared()));
					}
				}
			}
		}

		return FMath::Sqrt(MaxPlaneRadiusSquared);
	}

}

A7X_SplineGenerateActor::A7X_SplineGenerateActor()
{
	PrimaryActorTick.bCanEverTick = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SceneRoot->SetMobility(EComponentMobility::Static);
	SetRootComponent(SceneRoot);

	CloneSpline = CreateDefaultSubobject<USplineComponent>(TEXT("CloneSpline"));
	CloneSpline->SetupAttachment(SceneRoot);
	CloneSpline->SetClosedLoop(false, false);
	CloneSpline->ClearSplinePoints(false);
	CloneSpline->AddSplinePoint(FVector(-800.0f, 0.0f, 0.0f), ESplineCoordinateSpace::Local, false);
	CloneSpline->AddSplinePoint(FVector(-250.0f, 0.0f, 0.0f), ESplineCoordinateSpace::Local, false);
	CloneSpline->AddSplinePoint(FVector(300.0f, 0.0f, 0.0f), ESplineCoordinateSpace::Local, false);
	CloneSpline->AddSplinePoint(FVector(850.0f, 0.0f, 0.0f), ESplineCoordinateSpace::Local, false);
	for (int32 Index = 0; Index < CloneSpline->GetNumberOfSplinePoints(); ++Index)
	{
		CloneSpline->SetSplinePointType(Index, ESplinePointType::Linear, false);
	}
	CloneSpline->UpdateSpline();

	MeshSlots.Emplace();
}

void A7X_SplineGenerateActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
}

void A7X_SplineGenerateActor::BeginPlay()
{
	Super::BeginPlay();

	if (bGenerateOnBeginPlay)
	{
		Regenerate();
	}
}

#if WITH_EDITOR
void A7X_SplineGenerateActor::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FName PropertyName = PropertyChangedEvent.GetPropertyName();
	if (PropertyName == GET_MEMBER_NAME_CHECKED(A7X_SplineGenerateActor, bClosedSpline) && CloneSpline)
	{
		CloneSpline->SetClosedLoop(bClosedSpline, false);
		CloneSpline->UpdateSpline();
	}

	if (PropertyName == GET_MEMBER_NAME_CHECKED(A7X_SplineGenerateActor, bBakeAsSingleMesh) &&
		bBakeAsSingleMesh)
	{
		bBakeAsSeparateActors = false;
	}
	else if (PropertyName == GET_MEMBER_NAME_CHECKED(A7X_SplineGenerateActor, bBakeAsSeparateActors) &&
		bBakeAsSeparateActors)
	{
		bBakeAsSingleMesh = false;
	}

	if (bAutoRegenerateInEditor &&
		!HasAnyFlags(RF_ClassDefaultObject) &&
		PropertyChangedEvent.ChangeType != EPropertyChangeType::Interactive)
	{
		Regenerate();
	}
}

void A7X_SplineGenerateActor::PostEditMove(bool bFinished)
{
	Super::PostEditMove(bFinished);

	if (bFinished && bAutoRegenerateInEditor && !HasAnyFlags(RF_ClassDefaultObject))
	{
		Regenerate();
	}
}

void A7X_SplineGenerateActor::PostEditUndo()
{
	Super::PostEditUndo();

	if (bAutoRegenerateInEditor && !HasAnyFlags(RF_ClassDefaultObject))
	{
		Regenerate();
	}
}
#endif

TArray<UInstancedStaticMeshComponent*> A7X_SplineGenerateActor::GetInstanceComponents() const
{
	TArray<UInstancedStaticMeshComponent*> Result;
	Result.Reserve(GeneratedInstanceComponents.Num());
	for (const TObjectPtr<UInstancedStaticMeshComponent>& Component : GeneratedInstanceComponents)
	{
		if (Component)
		{
			Result.Add(Component);
		}
	}
	return Result;
}

void A7X_SplineGenerateActor::ClearInstanceComponents()
{
	const TArray<TObjectPtr<UInstancedStaticMeshComponent>> ComponentsToDestroy = GeneratedInstanceComponents;
	GeneratedInstanceComponents.Reset();

	for (const TObjectPtr<UInstancedStaticMeshComponent>& Component : ComponentsToDestroy)
	{
		if (Component)
		{
			Component->ClearInstances();
			Component->DestroyComponent();
		}
	}
}

void A7X_SplineGenerateActor::RemoveOrphanInstanceComponents()
{
	TArray<UInstancedStaticMeshComponent*> ComponentsOnActor;
	GetComponents(ComponentsOnActor);

	for (UInstancedStaticMeshComponent* Component : ComponentsOnActor)
	{
		if (!Component ||
			!Component->GetFName().ToString().StartsWith(TEXT("7X_Slot_")) ||
			GeneratedInstanceComponents.Contains(Component))
		{
			continue;
		}

		Component->ClearInstances();
		Component->DestroyComponent();
	}
}

UInstancedStaticMeshComponent* A7X_SplineGenerateActor::CreateInstanceComponentForSlot(
	int32 SlotIndex,
	int32 PartIndex,
	UStaticMesh* Mesh)
{
	if (!SceneRoot || !Mesh)
	{
		return nullptr;
	}

	const FName BaseName(*FString::Printf(
		TEXT("7X_Slot_%03d_Part_%03d"),
		SlotIndex + 1,
		PartIndex + 1));
	const FName ComponentName = MakeUniqueObjectName(this, UInstancedStaticMeshComponent::StaticClass(), BaseName);
	UInstancedStaticMeshComponent* Component = NewObject<UInstancedStaticMeshComponent>(this, ComponentName);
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

bool A7X_SplineGenerateActor::IsLocationInsideExclusion(const FVector& WorldLocation) const
{
	const float Padding = FMath::Max(ExclusionPadding, 0.0f);
	constexpr float ExclusionContactTolerance = 1.0f;
	for (const TObjectPtr<AActor>& ExclusionActor : ExclusionActors)
	{
		if (!IsValid(ExclusionActor))
		{
			continue;
		}

		TArray<USphereComponent*> SphereComponents;
		ExclusionActor->GetComponents<USphereComponent>(SphereComponents);
		for (const USphereComponent* SphereComponent : SphereComponents)
		{
			if (!SphereComponent || !SphereComponent->IsRegistered())
			{
				continue;
			}

			const float Radius =
				SphereComponent->GetScaledSphereRadius() + Padding + ExclusionContactTolerance;
			if (FVector::DistSquared(WorldLocation, SphereComponent->GetComponentLocation()) <=
				FMath::Square(Radius))
			{
				return true;
			}
		}

		FVector BoundsOrigin = FVector::ZeroVector;
		FVector BoundsExtent = FVector::ZeroVector;
		ExclusionActor->GetActorBounds(false, BoundsOrigin, BoundsExtent);
		const float SphereRadius =
			FMath::Max(BoundsExtent.GetMax(), 0.0f) + Padding + ExclusionContactTolerance;
		if (SphereRadius > 0.0f &&
			FVector::DistSquared(WorldLocation, BoundsOrigin) <= FMath::Square(SphereRadius))
		{
			return true;
		}
	}

	return false;
}

void A7X_SplineGenerateActor::ResetStats(
	int32& OutGenerated,
	int32& OutCandidates,
	int32& OutNoHit,
	int32& OutSlope,
	int32& OutProbability,
	int32& OutLayerAvoidance,
	int32& OutExclusionVolume)
{
	OutGenerated = 0;
	OutCandidates = 0;
	OutNoHit = 0;
	OutSlope = 0;
	OutProbability = 0;
	OutLayerAvoidance = 0;
	OutExclusionVolume = 0;
}

void A7X_SplineGenerateActor::Regenerate()
{
	ResetStats(
		GeneratedInstanceCount,
		CandidateCount,
		SkippedNoSurfaceHit,
		SkippedBySlope,
		SkippedByProbability,
		SkippedByAvoidance,
		SkippedByExclusionVolume);

	for (F7X_SplineGenerateMeshSlot& Slot : MeshSlots)
	{
		Slot.GeneratedCount = 0;
	}

	UWorld* World = GetWorld();
	if (!World || !CloneSpline)
	{
		UE_LOG(LogTemp, Warning, TEXT("7X_Spline_Generate: World or CloneSpline is missing."));
		return;
	}

	CloneSpline->SetClosedLoop(bClosedSpline, false);
	CloneSpline->UpdateSpline();

	const float SplineLength = CloneSpline->GetSplineLength();
	if (SplineLength <= KINDA_SMALL_NUMBER)
	{
		ClearInstanceComponents();
		UE_LOG(LogTemp, Warning, TEXT("7X_Spline_Generate: CloneSpline length is zero."));
		return;
	}

	struct FSlotRuntime
	{
		int32 SlotIndex = INDEX_NONE;
		float MaxAvoidanceRadius = 0.0f;
		TArray<_7X_Spline_Generate::FResolvedMeshPart> Parts;
		TArray<UInstancedStaticMeshComponent*> Components;
	};

	TArray<FSlotRuntime> RuntimeSlots;
	for (int32 SlotIndex = 0; SlotIndex < MeshSlots.Num(); ++SlotIndex)
	{
		const F7X_SplineGenerateMeshSlot& Slot = MeshSlots[SlotIndex];
		if (!Slot.bEnabled || !Slot.ModelAsset)
		{
			continue;
		}

		FSlotRuntime RuntimeSlot;
		RuntimeSlot.SlotIndex = SlotIndex;
		if (!_7X_Spline_Generate::ResolveModelParts(Slot.ModelAsset, World, RuntimeSlot.Parts))
		{
			continue;
		}

		const float MaxRandomScale = Slot.bEnableRandomScale
			? FMath::Max(
				static_cast<float>(Slot.RandomScaleRange.X),
				static_cast<float>(Slot.RandomScaleRange.Y))
			: 1.0f;
		const FVector MaxScale(
			FMath::Max(static_cast<float>(Slot.BaseScale.X), _7X_Spline_Generate::MinimumScale) *
				FMath::Max(MaxRandomScale, _7X_Spline_Generate::MinimumScale),
			FMath::Max(static_cast<float>(Slot.BaseScale.Y), _7X_Spline_Generate::MinimumScale) *
				FMath::Max(MaxRandomScale, _7X_Spline_Generate::MinimumScale),
			FMath::Max(static_cast<float>(Slot.BaseScale.Z), _7X_Spline_Generate::MinimumScale) *
				FMath::Max(MaxRandomScale, _7X_Spline_Generate::MinimumScale));
		RuntimeSlot.MaxAvoidanceRadius =
			_7X_Spline_Generate::CalculateBoundsSphereRadius(RuntimeSlot.Parts, MaxScale);
		RuntimeSlots.Add(MoveTemp(RuntimeSlot));
	}

	if (RuntimeSlots.IsEmpty())
	{
		ClearInstanceComponents();
		UE_LOG(LogTemp, Warning,
			TEXT("7X_Spline_Generate: Add at least one slot with a Static Mesh or Blueprint Actor."));
		return;
	}

	RemoveOrphanInstanceComponents();
	for (const TObjectPtr<UInstancedStaticMeshComponent>& Component : GeneratedInstanceComponents)
	{
		if (Component)
		{
			Component->ClearInstances();
			Component->MarkRenderStateDirty();
		}
	}

	const FTransform ActorTransform = GetActorTransform();
	const FVector ActorScale = ActorTransform.GetScale3D();
	const FVector WorldTraceAxis = ActorTransform.TransformVectorNoScale(FVector::UpVector).GetSafeNormal();
	const float MaxSlopeRadians = FMath::DegreesToRadians(FMath::Clamp(MaxSlopeAngle, 0.0f, 89.9f));
	const float MinimumNormalDot = FMath::Cos(MaxSlopeRadians);

	FRandomStream Random(RandomSeed);
	bool bReachedCandidateLimit = false;

	FCollisionQueryParams QueryParams;
	QueryParams.bTraceComplex = bTraceComplex;
	QueryParams.AddIgnoredActor(this);
	int32 ComponentCursor = 0;

	struct FPlacedPoint
	{
		FVector2D Position = FVector2D::ZeroVector;
		int32 SlotIndex = INDEX_NONE;
		float BoundsRadius = 0.0f;
	};

	float MaxInstanceAvoidanceRadius = 0.0f;
	for (const FSlotRuntime& RuntimeSlot : RuntimeSlots)
	{
		const float MaxAxisScale = FMath::Max3(
			FMath::Abs(ActorScale.X),
			FMath::Abs(ActorScale.Y),
			FMath::Abs(ActorScale.Z));
		MaxInstanceAvoidanceRadius = FMath::Max(
			MaxInstanceAvoidanceRadius,
			RuntimeSlot.MaxAvoidanceRadius * MaxAxisScale);
	}
	const float AvoidancePaddingValue = FMath::Max(this->AvoidancePadding, 0.0f);
	const float AvoidanceCellSize = FMath::Max(
		MaxInstanceAvoidanceRadius * 2.0f + AvoidancePaddingValue,
		1.0f);
	const bool bAvoidanceEnabled = bEnableAvoidance;
	const bool bAvoidSameSlot = bAvoidWithinSameSlot;
	TMap<FIntPoint, TArray<FPlacedPoint>> PlacedPointGrid;

	auto GetAvoidanceCell = [AvoidanceCellSize](const FVector2D& Position)
	{
		return FIntPoint(
			FMath::FloorToInt(Position.X / AvoidanceCellSize),
			FMath::FloorToInt(Position.Y / AvoidanceCellSize));
	};

	auto HasAvoidanceConflict = [&PlacedPointGrid, AvoidancePaddingValue, bAvoidanceEnabled,
		bAvoidSameSlot, &GetAvoidanceCell](
		const FVector2D& Position,
		int32 SlotIndex,
		float BoundsRadius)
	{
		if (!bAvoidanceEnabled)
		{
			return false;
		}

		const FIntPoint CenterCell = GetAvoidanceCell(Position);
		for (int32 CellX = CenterCell.X - 1; CellX <= CenterCell.X + 1; ++CellX)
		{
			for (int32 CellY = CenterCell.Y - 1; CellY <= CenterCell.Y + 1; ++CellY)
			{
				const TArray<FPlacedPoint>* CellPoints =
					PlacedPointGrid.Find(FIntPoint(CellX, CellY));
				if (!CellPoints)
				{
					continue;
				}

				for (const FPlacedPoint& PlacedPoint : *CellPoints)
				{
					const float MinimumDistance =
						BoundsRadius + PlacedPoint.BoundsRadius + AvoidancePaddingValue;
					if ((bAvoidSameSlot || PlacedPoint.SlotIndex != SlotIndex) &&
						FVector2D::DistSquared(PlacedPoint.Position, Position) <
							FMath::Square(MinimumDistance))
					{
						return true;
					}
				}
			}
		}

		return false;
	};

	auto AddPlacedPoint = [&PlacedPointGrid, &GetAvoidanceCell](
		const FVector2D& Position,
		int32 SlotIndex,
		float BoundsRadius)
	{
		FPlacedPoint& PlacedPoint =
			PlacedPointGrid.FindOrAdd(GetAvoidanceCell(Position)).AddDefaulted_GetRef();
		PlacedPoint.Position = Position;
		PlacedPoint.SlotIndex = SlotIndex;
		PlacedPoint.BoundsRadius = BoundsRadius;
	};

	for (FSlotRuntime& RuntimeSlot : RuntimeSlots)
	{
		F7X_SplineGenerateMeshSlot& Slot = MeshSlots[RuntimeSlot.SlotIndex];
		RuntimeSlot.Components.SetNum(RuntimeSlot.Parts.Num());
		for (int32 PartIndex = 0; PartIndex < RuntimeSlot.Parts.Num(); ++PartIndex)
		{
			const _7X_Spline_Generate::FResolvedMeshPart& Part = RuntimeSlot.Parts[PartIndex];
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
						GeneratedInstanceComponents[ComponentCursor] = InstanceComponent;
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
			for (int32 MaterialIndex = 0; MaterialIndex < Part.Materials.Num(); ++MaterialIndex)
			{
				InstanceComponent->SetMaterial(MaterialIndex, Part.Materials[MaterialIndex]);
			}
			QueryParams.AddIgnoredComponent(InstanceComponent);
			RuntimeSlot.Components[PartIndex] = InstanceComponent;
			++ComponentCursor;
		}

		const bool bHasInstanceComponent = RuntimeSlot.Components.ContainsByPredicate(
			[](const UInstancedStaticMeshComponent* Component)
			{
				return Component != nullptr;
			});
		if (!bHasInstanceComponent)
		{
			continue;
		}
		const FTransform ComponentTransform = RuntimeSlot.Components[0]->GetComponentTransform();

		if (Slot.bEnableRandomScale &&
			FMath::Abs(Slot.RandomScaleRange.X - Slot.RandomScaleRange.Y) <= KINDA_SMALL_NUMBER)
		{
			const float CenterScale = FMath::Max(
				static_cast<float>(Slot.RandomScaleRange.X),
				_7X_Spline_Generate::MinimumScale);
			Slot.RandomScaleRange.X = FMath::Max(
				CenterScale * 0.75f,
				_7X_Spline_Generate::MinimumScale);
			Slot.RandomScaleRange.Y = CenterScale * 1.25f;
		}
		const bool bRandomRotationCollapsed =
			FMath::IsNearlyEqual(Slot.RandomRotationMin.Pitch, Slot.RandomRotationMax.Pitch) &&
			FMath::IsNearlyEqual(Slot.RandomRotationMin.Yaw, Slot.RandomRotationMax.Yaw) &&
			FMath::IsNearlyEqual(Slot.RandomRotationMin.Roll, Slot.RandomRotationMax.Roll);
		if (Slot.bEnableRandomRotation && bRandomRotationCollapsed)
		{
			Slot.RandomRotationMax.Yaw = Slot.RandomRotationMin.Yaw + 360.0f;
		}

		const float Spacing = FMath::Max(Slot.Spacing, 1.0f);
		const float StartDistance = Slot.bReverseAlongSpline
			? FMath::Clamp(SplineLength - FMath::Max(Slot.EndOffset, 0.0f), 0.0f, SplineLength)
			: FMath::Clamp(Slot.StartOffset, 0.0f, SplineLength);
		const float EndDistance = Slot.bReverseAlongSpline
			? FMath::Clamp(Slot.StartOffset, 0.0f, SplineLength)
			: FMath::Clamp(SplineLength - FMath::Max(Slot.EndOffset, 0.0f), 0.0f, SplineLength);
		if (FMath::Abs(EndDistance - StartDistance) < KINDA_SMALL_NUMBER)
		{
			continue;
		}
		const float Direction = EndDistance >= StartDistance ? 1.0f : -1.0f;
		const int32 SampleCount = FMath::Max(
			1,
			FMath::FloorToInt(FMath::Abs(EndDistance - StartDistance) / Spacing) + 1);

		float ScaleA = static_cast<float>(Slot.RandomScaleRange.X);
		float ScaleB = static_cast<float>(Slot.RandomScaleRange.Y);
		const float MinRandomScale = FMath::Max(
			FMath::Min(ScaleA, ScaleB),
			_7X_Spline_Generate::MinimumScale);
		const float MaxRandomScale = FMath::Max(FMath::Max(ScaleA, ScaleB), MinRandomScale);
		const float Probability = FMath::Clamp(Slot.PlacementProbability, 0.0f, 1.0f);
		const FVector BaseScale(
			FMath::Max(static_cast<float>(Slot.BaseScale.X), _7X_Spline_Generate::MinimumScale),
			FMath::Max(static_cast<float>(Slot.BaseScale.Y), _7X_Spline_Generate::MinimumScale),
			FMath::Max(static_cast<float>(Slot.BaseScale.Z), _7X_Spline_Generate::MinimumScale));
		const float RandomPitchMin = FMath::Min(Slot.RandomRotationMin.Pitch, Slot.RandomRotationMax.Pitch);
		const float RandomPitchMax = FMath::Max(Slot.RandomRotationMin.Pitch, Slot.RandomRotationMax.Pitch);
		const float RandomYawMin = FMath::Min(Slot.RandomRotationMin.Yaw, Slot.RandomRotationMax.Yaw);
		const float RandomYawMax = FMath::Max(Slot.RandomRotationMin.Yaw, Slot.RandomRotationMax.Yaw);
		const float RandomRollMin = FMath::Min(Slot.RandomRotationMin.Roll, Slot.RandomRotationMax.Roll);
		const float RandomRollMax = FMath::Max(Slot.RandomRotationMin.Roll, Slot.RandomRotationMax.Roll);
		const FVector RandomPositionMin(
			FMath::Min(Slot.RandomPositionMin.X, Slot.RandomPositionMax.X),
			FMath::Min(Slot.RandomPositionMin.Y, Slot.RandomPositionMax.Y),
			FMath::Min(Slot.RandomPositionMin.Z, Slot.RandomPositionMax.Z));
		const FVector RandomPositionMax(
			FMath::Max(Slot.RandomPositionMin.X, Slot.RandomPositionMax.X),
			FMath::Max(Slot.RandomPositionMin.Y, Slot.RandomPositionMax.Y),
			FMath::Max(Slot.RandomPositionMin.Z, Slot.RandomPositionMax.Z));

		for (int32 SampleIndex = 0;
			SampleIndex < SampleCount && GeneratedInstanceCount < MaxInstances;
			++SampleIndex)
		{
			float Distance = StartDistance + Direction * Spacing * static_cast<float>(SampleIndex);
			if (bClosedSpline)
			{
				Distance = FMath::Fmod(Distance + SplineLength, SplineLength);
				if (SampleIndex > 0)
				{
					const float WrappedStart = FMath::Fmod(StartDistance + SplineLength, SplineLength);
					const float DirectDifference = FMath::Abs(Distance - WrappedStart);
					const float WrappedDifference = SplineLength - DirectDifference;
					if (FMath::Min(DirectDifference, WrappedDifference) <= KINDA_SMALL_NUMBER)
					{
						break;
					}
				}
			}
			else if ((Direction > 0.0f && Distance > EndDistance + KINDA_SMALL_NUMBER) ||
				(Direction < 0.0f && Distance < EndDistance - KINDA_SMALL_NUMBER))
			{
				break;
			}

			++CandidateCount;
			if (CandidateCount > MaxCandidateEvaluations)
			{
				bReachedCandidateLimit = true;
				break;
			}
			if (Random.FRand() > Probability)
			{
				++SkippedByProbability;
				continue;
			}

			const FTransform SplineTransform = CloneSpline->GetTransformAtDistanceAlongSpline(
				Distance,
				ESplineCoordinateSpace::Local,
				false);
			const FQuat SplineRotation = SplineTransform.GetRotation();
			FVector LocalSampleLocation = SplineTransform.GetLocation();
			FQuat PathRotation = SplineRotation;
			if (Slot.bReverseAlongSpline)
			{
				PathRotation = FQuat(FVector::UpVector, PI) * PathRotation;
			}

			FVector RandomPositionOffset = FVector::ZeroVector;
			if (Slot.bEnableRandomPosition)
			{
				RandomPositionOffset = FVector(
					Random.FRandRange(RandomPositionMin.X, RandomPositionMax.X),
					Random.FRandRange(RandomPositionMin.Y, RandomPositionMax.Y),
					Random.FRandRange(RandomPositionMin.Z, RandomPositionMax.Z));
				LocalSampleLocation += PathRotation.RotateVector(RandomPositionOffset);
			}

			const FVector WorldSample = ActorTransform.TransformPosition(LocalSampleLocation);
			FVector LocalSurfaceNormal = FVector::UpVector;
			FVector WorldHitLocation = WorldSample;
			if (bSnapToGround)
			{
				const FVector TraceStart = WorldSample + WorldTraceAxis * TraceStartHeight;
				const FVector TraceEnd = WorldSample - WorldTraceAxis * TraceDistance;
				FHitResult Hit;
				if (!World->LineTraceSingleByChannel(
					Hit,
					TraceStart,
					TraceEnd,
					SurfaceTraceChannel,
					QueryParams))
				{
					++SkippedNoSurfaceHit;
					continue;
				}

				LocalSurfaceNormal = ActorTransform.InverseTransformVectorNoScale(Hit.ImpactNormal).GetSafeNormal();
				if (LocalSurfaceNormal.IsNearlyZero() ||
					FMath::Abs(FVector::DotProduct(LocalSurfaceNormal, FVector::UpVector)) < MinimumNormalDot)
				{
					++SkippedBySlope;
					continue;
				}
				WorldHitLocation = Hit.ImpactPoint + Hit.ImpactNormal * SurfaceOffset;
			}

			if (IsLocationInsideExclusion(WorldHitLocation))
			{
				++SkippedByExclusionVolume;
				continue;
			}

			FQuat InstanceRotation = Slot.bAlignToSpline
				? PathRotation * Slot.BaseRotation.Quaternion()
				: Slot.BaseRotation.Quaternion();
			if (Slot.bEnableRandomRotation)
			{
				const FRotator RandomRotation(
					Random.FRandRange(RandomPitchMin, RandomPitchMax),
					Random.FRandRange(RandomYawMin, RandomYawMax),
					Random.FRandRange(RandomRollMin, RandomRollMax));
				InstanceRotation = RandomRotation.Quaternion() * InstanceRotation;
			}
			if (bSnapToGround && bAlignToSurfaceNormal)
			{
				const FQuat Alignment = FQuat::FindBetweenNormals(FVector::UpVector, LocalSurfaceNormal);
				InstanceRotation = Alignment * InstanceRotation;
			}

			const float RandomScale = Slot.bEnableRandomScale
				? Random.FRandRange(MinRandomScale, MaxRandomScale)
				: 1.0f;
			const FVector InstanceScale = BaseScale * RandomScale;
			const FQuat WorldInstanceRotation = ActorTransform.GetRotation() * InstanceRotation;
			const FVector WorldInstanceScale = InstanceScale * ActorScale;
			const float InstanceAvoidanceRadius =
				_7X_Spline_Generate::CalculateBoundsPlaneRadius(
					RuntimeSlot.Parts,
					FVector::ForwardVector,
					FVector::RightVector,
					WorldInstanceRotation,
					WorldInstanceScale);
			const FVector2D AvoidancePosition(WorldHitLocation.X, WorldHitLocation.Y);
			if (HasAvoidanceConflict(
				AvoidancePosition,
				RuntimeSlot.SlotIndex,
				InstanceAvoidanceRadius))
			{
				++SkippedByAvoidance;
				continue;
			}

			const float BoundsGroundOffset = Slot.bGroundToSurface
				? _7X_Spline_Generate::CalculateBoundsGroundOffset(
					RuntimeSlot.Parts,
					LocalSurfaceNormal,
					InstanceRotation,
					InstanceScale)
				: 0.0f;
			const FVector LocalOffset =
				InstanceRotation.RotateVector(Slot.MeshOffset) -
				LocalSurfaceNormal * BoundsGroundOffset;
			const FVector LocalHitLocation = ComponentTransform.InverseTransformPosition(WorldHitLocation);
			const FTransform RootInstanceTransform(
				InstanceRotation,
				LocalHitLocation + LocalOffset,
				InstanceScale);

			for (int32 PartIndex = 0; PartIndex < RuntimeSlot.Parts.Num(); ++PartIndex)
			{
				UInstancedStaticMeshComponent* InstanceComponent = RuntimeSlot.Components[PartIndex];
				if (!InstanceComponent)
				{
					continue;
				}
				const FTransform PartTransform =
					RootInstanceTransform * RuntimeSlot.Parts[PartIndex].RelativeTransform;
				InstanceComponent->AddInstance(PartTransform, false);
			}

			if (bAvoidanceEnabled)
			{
				AddPlacedPoint(
					AvoidancePosition,
					RuntimeSlot.SlotIndex,
					InstanceAvoidanceRadius);
			}
			++Slot.GeneratedCount;
			++GeneratedInstanceCount;
		}

		if (bReachedCandidateLimit)
		{
			break;
		}
	}

	for (int32 ComponentIndex = GeneratedInstanceComponents.Num() - 1;
		ComponentIndex >= ComponentCursor;
		--ComponentIndex)
	{
		if (UInstancedStaticMeshComponent* Component = GeneratedInstanceComponents[ComponentIndex])
		{
			Component->ClearInstances();
			Component->DestroyComponent();
		}
		GeneratedInstanceComponents.RemoveAt(ComponentIndex);
	}

	for (const TObjectPtr<UInstancedStaticMeshComponent>& Component : GeneratedInstanceComponents)
	{
		if (Component)
		{
			Component->MarkRenderStateDirty();
		}
	}

	if (bReachedCandidateLimit)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("7X_Spline_Generate: Stopped at MaxCandidateEvaluations (%d)."),
			MaxCandidateEvaluations);
	}
	if (GeneratedInstanceCount >= MaxInstances)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("7X_Spline_Generate: Stopped at MaxInstances (%d)."),
			MaxInstances);
	}
}
#if WITH_EDITOR
bool A7X_SplineGenerateActor::BakeAsSingleStaticMesh(AActor*& OutBakedActor)
{
	OutBakedActor = nullptr;

	UWorld* World = GetWorld();
	if (!World || GeneratedInstanceComponents.IsEmpty())
	{
		return false;
	}

	FString OutputFolder = BakeFolder.TrimStartAndEnd();
	OutputFolder.RemoveFromEnd(TEXT("/"));
	if (OutputFolder.IsEmpty())
	{
		OutputFolder = TEXT("/Game/7X_Baked");
	}
	if (!OutputFolder.StartsWith(TEXT("/Game/")))
	{
		UE_LOG(LogTemp, Error,
			TEXT("7X_Spline_Generate: 烘焙资源目录必须位于 /Game/ 下。"));
		return false;
	}

	FString AssetToken = BakeAssetNamePrefix.TrimStartAndEnd();
	AssetToken.ReplaceInline(TEXT(" "), TEXT("_"));
	if (AssetToken.IsEmpty())
	{
		AssetToken = TEXT("7X_Baked");
	}
	const FString Timestamp = FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"));
	const FString BasePackageName = FString::Printf(
		TEXT("%s/%s_%s"),
		*OutputFolder,
		*AssetToken,
		*Timestamp);

	FActorSpawnParameters TemporarySpawnParameters;
	TemporarySpawnParameters.SpawnCollisionHandlingOverride =
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	TemporarySpawnParameters.ObjectFlags |= RF_Transient;
	TemporarySpawnParameters.OverrideLevel = GetLevel();

	AActor* TemporaryOwner = World->SpawnActor<AActor>(
		AActor::StaticClass(),
		FTransform::Identity,
		TemporarySpawnParameters);
	if (!TemporaryOwner)
	{
		return false;
	}

	USceneComponent* TemporaryRoot = NewObject<USceneComponent>(
		TemporaryOwner,
		TEXT("7X_BakeTempRoot"));
	TemporaryOwner->SetRootComponent(TemporaryRoot);
	TemporaryRoot->RegisterComponent();
	TemporaryOwner->SetActorEnableCollision(false);
	TemporaryOwner->SetActorHiddenInGame(true);

	TArray<UPrimitiveComponent*> ComponentsToMerge;
	for (const TObjectPtr<UInstancedStaticMeshComponent>& SourceComponent :
		GeneratedInstanceComponents)
	{
		if (!SourceComponent || !SourceComponent->GetStaticMesh())
		{
			continue;
		}

		for (int32 InstanceIndex = 0;
			InstanceIndex < SourceComponent->GetInstanceCount();
			++InstanceIndex)
		{
			FTransform InstanceWorldTransform;
			if (!SourceComponent->GetInstanceTransform(InstanceIndex, InstanceWorldTransform, true))
			{
				continue;
			}

			UStaticMeshComponent* TemporaryComponent = NewObject<UStaticMeshComponent>(
				TemporaryOwner);
			TemporaryComponent->SetMobility(EComponentMobility::Movable);
			TemporaryComponent->SetupAttachment(TemporaryRoot);
			TemporaryComponent->SetStaticMesh(SourceComponent->GetStaticMesh());
			TemporaryComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			for (int32 MaterialIndex = 0;
				MaterialIndex < SourceComponent->GetNumMaterials();
				++MaterialIndex)
			{
				TemporaryComponent->SetMaterial(
					MaterialIndex,
					SourceComponent->GetMaterial(MaterialIndex));
			}
			TemporaryComponent->RegisterComponent();
			TemporaryComponent->SetWorldTransform(InstanceWorldTransform);
			ComponentsToMerge.Add(TemporaryComponent);
		}
	}

	if (ComponentsToMerge.IsEmpty())
	{
		TemporaryOwner->Destroy();
		return false;
	}

	FMeshMergingSettings MergeSettings;
	MergeSettings.LODSelectionType = EMeshLODSelectionType::AllLODs;
	MergeSettings.bGenerateLightMapUV = false;
	MergeSettings.bMergePhysicsData = true;
	MergeSettings.bMergeMaterials = false;
	MergeSettings.bBakeVertexDataToMesh = true;
	MergeSettings.bMergeMeshSockets = false;
	MergeSettings.PivotType = EMeshMergePivotType::WorldOrigin;

	const IMeshMergeUtilities& MeshMergeUtilities =
		FModuleManager::Get().LoadModuleChecked<IMeshMergeModule>(
			TEXT("MeshMergeUtilities")).GetUtilities();
	TArray<UObject*> CreatedAssets;
	FVector MergedActorLocation = FVector::ZeroVector;
	MeshMergeUtilities.MergeComponentsToStaticMesh(
		ComponentsToMerge,
		World,
		MergeSettings,
		nullptr,
		nullptr,
		BasePackageName,
		CreatedAssets,
		MergedActorLocation,
		TNumericLimits<float>::Max(),
		true);

	TemporaryOwner->Destroy();

	UStaticMesh* MergedMesh = nullptr;
	if (!CreatedAssets.FindItemByClass(&MergedMesh) || !MergedMesh)
	{
		UE_LOG(LogTemp, Error,
			TEXT("7X_Spline_Generate: 整体烘焙未生成静态网格资源。"));
		return false;
	}

	FAssetRegistryModule& AssetRegistryModule =
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	for (UObject* CreatedAsset : CreatedAssets)
	{
		if (!CreatedAsset)
		{
			continue;
		}

		AssetRegistryModule.Get().AssetCreated(CreatedAsset);
		UPackage* AssetPackage = CreatedAsset->GetOutermost();
		AssetPackage->MarkPackageDirty();
		const FString PackageFileName = FPackageName::LongPackageNameToFilename(
			AssetPackage->GetName(),
			FPackageName::GetAssetPackageExtension());
		FSavePackageArgs SaveArguments;
		SaveArguments.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArguments.SaveFlags = SAVE_NoError;
		UPackage::SavePackage(
			AssetPackage,
			CreatedAsset,
			*PackageFileName,
			SaveArguments);
	}

	FActorSpawnParameters BakedSpawnParameters;
	BakedSpawnParameters.SpawnCollisionHandlingOverride =
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	BakedSpawnParameters.OverrideLevel = GetLevel();
	AStaticMeshActor* BakedActor = World->SpawnActor<AStaticMeshActor>(
		AStaticMeshActor::StaticClass(),
		MergedActorLocation,
		FRotator::ZeroRotator,
		BakedSpawnParameters);
	if (!BakedActor)
	{
		return false;
	}

	UStaticMeshComponent* BakedComponent = BakedActor->GetStaticMeshComponent();
	BakedComponent->SetStaticMesh(MergedMesh);
	BakedComponent->SetCollisionProfileName(TEXT("BlockAll"));
	BakedActor->SetActorLabel(FString::Printf(
		TEXT("7X_Baked_%s"),
		*Timestamp));
	BakedActor->Tags.Add(FName(TEXT("7X_Baked")));
	OutBakedActor = BakedActor;
	return true;
}

bool A7X_SplineGenerateActor::BakeAsSeparateStaticMeshActors(
	TArray<AActor*>& OutBakedActors)
{
	OutBakedActors.Reset();

	UWorld* World = GetWorld();
	if (!World || GeneratedInstanceComponents.IsEmpty())
	{
		return false;
	}

	for (int32 SlotIndex = 0; SlotIndex < MeshSlots.Num(); ++SlotIndex)
	{
		const FString SlotPrefix = FString::Printf(
			TEXT("7X_Slot_%03d_"),
			SlotIndex + 1);
		TArray<UInstancedStaticMeshComponent*> SlotComponents;
		for (const TObjectPtr<UInstancedStaticMeshComponent>& Component :
			GeneratedInstanceComponents)
		{
			if (Component &&
				Component->GetStaticMesh() &&
				Component->GetFName().ToString().StartsWith(SlotPrefix))
			{
				SlotComponents.Add(Component);
			}
		}

		if (SlotComponents.IsEmpty())
		{
			continue;
		}

		SlotComponents.Sort([](
			const UInstancedStaticMeshComponent& A,
			const UInstancedStaticMeshComponent& B)
		{
			return A.GetName() < B.GetName();
		});

		int32 InstanceCount = MAX_int32;
		for (const UInstancedStaticMeshComponent* Component : SlotComponents)
		{
			InstanceCount = FMath::Min(InstanceCount, Component->GetInstanceCount());
		}
		if (InstanceCount <= 0 || InstanceCount == MAX_int32)
		{
			continue;
		}

		for (int32 InstanceIndex = 0; InstanceIndex < InstanceCount; ++InstanceIndex)
		{
			FTransform RootWorldTransform;
			if (!SlotComponents[0]->GetInstanceTransform(
				InstanceIndex,
				RootWorldTransform,
				true))
			{
				continue;
			}

			FActorSpawnParameters BakedSpawnParameters;
			BakedSpawnParameters.SpawnCollisionHandlingOverride =
				ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			BakedSpawnParameters.OverrideLevel = GetLevel();
			AStaticMeshActor* BakedActor = World->SpawnActor<AStaticMeshActor>(
				AStaticMeshActor::StaticClass(),
				RootWorldTransform.GetLocation(),
				RootWorldTransform.Rotator(),
				BakedSpawnParameters);
			if (!BakedActor)
			{
				continue;
			}

			BakedActor->SetActorScale3D(RootWorldTransform.GetScale3D());
			UStaticMeshComponent* BakedRootComponent = BakedActor->GetStaticMeshComponent();
			BakedRootComponent->SetMobility(EComponentMobility::Movable);
			BakedRootComponent->SetStaticMesh(SlotComponents[0]->GetStaticMesh());
			BakedRootComponent->SetCollisionProfileName(TEXT("BlockAll"));
			for (int32 MaterialIndex = 0;
				MaterialIndex < SlotComponents[0]->GetNumMaterials();
				++MaterialIndex)
			{
				BakedRootComponent->SetMaterial(
					MaterialIndex,
					SlotComponents[0]->GetMaterial(MaterialIndex));
			}

			TArray<UStaticMeshComponent*> BakedComponents;
			BakedComponents.Add(BakedRootComponent);
			for (int32 PartIndex = 1; PartIndex < SlotComponents.Num(); ++PartIndex)
			{
				FTransform PartWorldTransform;
				if (!SlotComponents[PartIndex]->GetInstanceTransform(
					InstanceIndex,
					PartWorldTransform,
					true))
				{
					continue;
				}

				UStaticMeshComponent* PartComponent = NewObject<UStaticMeshComponent>(
					BakedActor);
				PartComponent->SetMobility(EComponentMobility::Movable);
				PartComponent->SetupAttachment(BakedRootComponent);
				PartComponent->SetStaticMesh(SlotComponents[PartIndex]->GetStaticMesh());
				PartComponent->SetCollisionProfileName(TEXT("BlockAll"));
				for (int32 MaterialIndex = 0;
					MaterialIndex < SlotComponents[PartIndex]->GetNumMaterials();
					++MaterialIndex)
				{
					PartComponent->SetMaterial(
						MaterialIndex,
						SlotComponents[PartIndex]->GetMaterial(MaterialIndex));
				}
				PartComponent->RegisterComponent();
				PartComponent->SetWorldTransform(PartWorldTransform);
				BakedComponents.Add(PartComponent);
			}

			for (UStaticMeshComponent* BakedComponent : BakedComponents)
			{
				BakedComponent->SetMobility(EComponentMobility::Static);
			}

			BakedActor->SetActorLabel(FString::Printf(
				TEXT("7X_Baked_%03d_%05d"),
				SlotIndex + 1,
				InstanceIndex + 1));
			BakedActor->Tags.Add(FName(TEXT("7X_Baked")));
			OutBakedActors.Add(BakedActor);
		}
	}

	return !OutBakedActors.IsEmpty();
}

void A7X_SplineGenerateActor::BakeStaticMeshes()
{
	LastBakeResult.Reset();

	if (bBakeAsSingleMesh == bBakeAsSeparateActors)
	{
		LastBakeResult = TEXT("请只开启“烘焙成整体”或“拆分生成多个 Actor”中的一个。");
		UE_LOG(LogTemp, Warning, TEXT("7X_Spline_Generate: %s"), *LastBakeResult);
		return;
	}

	Regenerate();
	if (GeneratedInstanceCount <= 0)
	{
		LastBakeResult = TEXT("当前没有可烘焙的生成实例。");
		UE_LOG(LogTemp, Warning, TEXT("7X_Spline_Generate: %s"), *LastBakeResult);
		return;
	}

	FScopedTransaction BakeTransaction(
		FText::FromString(TEXT("7X 烘焙静态网格体")));
	Modify();

	if (bBakeAsSingleMesh)
	{
		AActor* BakedActor = nullptr;
		if (!BakeAsSingleStaticMesh(BakedActor) || !BakedActor)
		{
			LastBakeResult = TEXT("整体烘焙失败，请检查输出目录、资源和编译输出日志。");
			UE_LOG(LogTemp, Error, TEXT("7X_Spline_Generate: %s"), *LastBakeResult);
			return;
		}

		if (GEditor)
		{
			GEditor->SelectNone(false, true, false);
			GEditor->SelectActor(BakedActor, true, false);
			GEditor->NoteSelectionChange();
		}

		const AStaticMeshActor* BakedMeshActor = Cast<AStaticMeshActor>(BakedActor);
		const UStaticMesh* BakedMesh = BakedMeshActor && BakedMeshActor->GetStaticMeshComponent()
			? BakedMeshActor->GetStaticMeshComponent()->GetStaticMesh()
			: nullptr;
		LastBakeResult = FString::Printf(
			TEXT("整体烘焙完成：%s"),
			BakedMesh ? *BakedMesh->GetPathName() : TEXT("已生成静态网格 Actor"));
	}
	else
	{
		TArray<AActor*> BakedActors;
		if (!BakeAsSeparateStaticMeshActors(BakedActors))
		{
			LastBakeResult = TEXT("拆分烘焙失败，请检查当前生成实例。");
			UE_LOG(LogTemp, Error, TEXT("7X_Spline_Generate: %s"), *LastBakeResult);
			return;
		}

		if (GEditor && BakedActors.Num() <= 200)
		{
			GEditor->SelectNone(false, true, false);
			for (AActor* BakedActor : BakedActors)
			{
				GEditor->SelectActor(BakedActor, true, false);
			}
			GEditor->NoteSelectionChange();
		}

		LastBakeResult = FString::Printf(
			TEXT("拆分烘焙完成：生成 %d 个静态网格 Actor。"),
			BakedActors.Num());
	}

	UE_LOG(LogTemp, Display, TEXT("7X_Spline_Generate: %s"), *LastBakeResult);
}
#endif


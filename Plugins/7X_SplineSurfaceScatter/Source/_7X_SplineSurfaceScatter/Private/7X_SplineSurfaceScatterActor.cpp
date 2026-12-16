#include "7X_SplineSurfaceScatterActor.h"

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

namespace _7X_SplineSurfaceScatter
{
	constexpr double PolygonTolerance = 0.01;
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

	void BuildPlaneAxes(const FVector& SourceNormal, FVector& OutAxisU, FVector& OutAxisV)
	{
		FVector Normal = SourceNormal.GetSafeNormal();
		if (Normal.IsNearlyZero())
		{
			Normal = FVector::UpVector;
		}

		const FVector ReferenceAxis = FMath::Abs(Normal.Z) < 0.9 ? FVector::UpVector : FVector::ForwardVector;
		OutAxisU = (ReferenceAxis - Normal * FVector::DotProduct(ReferenceAxis, Normal)).GetSafeNormal();
		if (OutAxisU.IsNearlyZero())
		{
			OutAxisU = FVector::ForwardVector;
		}

		OutAxisV = FVector::CrossProduct(Normal, OutAxisU).GetSafeNormal();
	}

	bool IsPointOnSegment(const FVector2D& Point, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D Segment = B - A;
		const FVector2D ToPoint = Point - A;
		const double Cross = Segment.X * ToPoint.Y - Segment.Y * ToPoint.X;
		if (FMath::Abs(Cross) > PolygonTolerance)
		{
			return false;
		}

		const double Dot = FVector2D::DotProduct(ToPoint, Segment);
		return Dot >= -PolygonTolerance && Dot <= Segment.SizeSquared() + PolygonTolerance;
	}
}

A7X_SplineSurfaceScatterActor::A7X_SplineSurfaceScatterActor()
{
	PrimaryActorTick.bCanEverTick = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SceneRoot->SetMobility(EComponentMobility::Static);
	SetRootComponent(SceneRoot);

	BoundarySpline = CreateDefaultSubobject<USplineComponent>(TEXT("BoundarySpline"));
	BoundarySpline->SetupAttachment(SceneRoot);
	BoundarySpline->SetClosedLoop(true, false);
	BoundarySpline->ClearSplinePoints(false);
	BoundarySpline->AddSplinePoint(FVector(-500.0f, -500.0f, 0.0f), ESplineCoordinateSpace::Local, false);
	BoundarySpline->AddSplinePoint(FVector(500.0f, -500.0f, 0.0f), ESplineCoordinateSpace::Local, false);
	BoundarySpline->AddSplinePoint(FVector(500.0f, 500.0f, 0.0f), ESplineCoordinateSpace::Local, false);
	BoundarySpline->AddSplinePoint(FVector(-500.0f, 500.0f, 0.0f), ESplineCoordinateSpace::Local, false);
	BoundarySpline->UpdateSpline();

	MeshSlots.Emplace();
}

void A7X_SplineSurfaceScatterActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
}

void A7X_SplineSurfaceScatterActor::BeginPlay()
{
	Super::BeginPlay();

	if (bGenerateOnBeginPlay)
	{
		Regenerate();
	}
}

#if WITH_EDITOR
void A7X_SplineSurfaceScatterActor::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FName PropertyName = PropertyChangedEvent.GetPropertyName();
	if (PropertyName == GET_MEMBER_NAME_CHECKED(A7X_SplineSurfaceScatterActor, bClosedBoundary) && BoundarySpline)
	{
		BoundarySpline->SetClosedLoop(bClosedBoundary, false);
		BoundarySpline->UpdateSpline();
	}

	if (PropertyName == GET_MEMBER_NAME_CHECKED(A7X_SplineSurfaceScatterActor, bBakeAsSingleMesh) &&
		bBakeAsSingleMesh)
	{
		bBakeAsSeparateActors = false;
	}
	else if (PropertyName == GET_MEMBER_NAME_CHECKED(A7X_SplineSurfaceScatterActor, bBakeAsSeparateActors) &&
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

void A7X_SplineSurfaceScatterActor::PostEditMove(bool bFinished)
{
	Super::PostEditMove(bFinished);

	if (bFinished && bAutoRegenerateInEditor && !HasAnyFlags(RF_ClassDefaultObject))
	{
		Regenerate();
	}
}

void A7X_SplineSurfaceScatterActor::PostEditUndo()
{
	Super::PostEditUndo();

	if (bAutoRegenerateInEditor && !HasAnyFlags(RF_ClassDefaultObject))
	{
		Regenerate();
	}
}
#endif

TArray<UInstancedStaticMeshComponent*> A7X_SplineSurfaceScatterActor::GetInstanceComponents() const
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

void A7X_SplineSurfaceScatterActor::ClearInstanceComponents()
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

void A7X_SplineSurfaceScatterActor::RemoveOrphanInstanceComponents()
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

UInstancedStaticMeshComponent* A7X_SplineSurfaceScatterActor::CreateInstanceComponentForSlot(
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

bool A7X_SplineSurfaceScatterActor::BuildBoundaryPolygon(
	TArray<FVector2D>& OutPolygon,
	FVector& OutPlaneNormal,
	FVector& OutAxisU,
	FVector& OutAxisV) const
{
	OutPolygon.Reset();
	OutPlaneNormal = BoundaryPlaneNormal.GetSafeNormal();
	if (OutPlaneNormal.IsNearlyZero())
	{
		OutPlaneNormal = FVector::UpVector;
	}
	_7X_SplineSurfaceScatter::BuildPlaneAxes(OutPlaneNormal, OutAxisU, OutAxisV);

	if (!BoundarySpline)
	{
		return false;
	}

	const int32 SplinePointCount = BoundarySpline->GetNumberOfSplinePoints();
	const float SplineLength = BoundarySpline->GetSplineLength();
	if (SplinePointCount < 3 || SplineLength <= KINDA_SMALL_NUMBER)
	{
		return false;
	}

	const int32 RequestedSamples = FMath::CeilToInt(SplineLength / FMath::Max(BoundarySampleSpacing, 1.0f));
	const int32 SampleCount = FMath::Clamp(RequestedSamples, 16, 8192);
	OutPolygon.Reserve(SampleCount);

	for (int32 SampleIndex = 0; SampleIndex < SampleCount; ++SampleIndex)
	{
		const float Distance = bClosedBoundary
			? SplineLength * static_cast<float>(SampleIndex) / static_cast<float>(SampleCount)
			: SplineLength * static_cast<float>(SampleIndex) / static_cast<float>(FMath::Max(1, SampleCount - 1));

		const FVector SplineLocation = BoundarySpline->GetLocationAtDistanceAlongSpline(
			Distance,
			ESplineCoordinateSpace::Local);

		const FVector ProjectedLocation = SplineLocation - OutPlaneNormal * FVector::DotProduct(SplineLocation, OutPlaneNormal);
		OutPolygon.Emplace(
			FVector::DotProduct(ProjectedLocation, OutAxisU),
			FVector::DotProduct(ProjectedLocation, OutAxisV));
	}

	if (!bClosedBoundary)
	{
		const FVector EndLocation = BoundarySpline->GetLocationAtDistanceAlongSpline(
			SplineLength,
			ESplineCoordinateSpace::Local);
		const FVector ProjectedEnd = EndLocation - OutPlaneNormal * FVector::DotProduct(EndLocation, OutPlaneNormal);
		OutPolygon.Emplace(
			FVector::DotProduct(ProjectedEnd, OutAxisU),
			FVector::DotProduct(ProjectedEnd, OutAxisV));
	}

	return OutPolygon.Num() >= 3;
}

bool A7X_SplineSurfaceScatterActor::IsPointInsidePolygon(const FVector2D& Point, const TArray<FVector2D>& Polygon)
{
	if (Polygon.Num() < 3)
	{
		return false;
	}

	bool bInside = false;
	for (int32 CurrentIndex = 0, PreviousIndex = Polygon.Num() - 1;
		CurrentIndex < Polygon.Num();
		PreviousIndex = CurrentIndex++)
	{
		const FVector2D& Current = Polygon[CurrentIndex];
		const FVector2D& Previous = Polygon[PreviousIndex];

		if (_7X_SplineSurfaceScatter::IsPointOnSegment(Point, Previous, Current))
		{
			return true;
		}

		const bool bCrossesRay = (Current.Y > Point.Y) != (Previous.Y > Point.Y);
		if (!bCrossesRay)
		{
			continue;
		}

		const double EdgeX = (Previous.X - Current.X) * (Point.Y - Current.Y) /
			(Previous.Y - Current.Y) + Current.X;
		if (Point.X < EdgeX)
		{
			bInside = !bInside;
		}
	}

	return bInside;
}

void A7X_SplineSurfaceScatterActor::ResetStats(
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

void A7X_SplineSurfaceScatterActor::Regenerate()
{
	ResetStats(
		GeneratedInstanceCount,
		CandidateCount,
		SkippedNoSurfaceHit,
		SkippedBySlope,
		SkippedByProbability,
		SkippedByLayerAvoidance,
		SkippedByExclusionVolume);

	for (F7X_ScatterMeshSlot& Slot : MeshSlots)
	{
		Slot.GeneratedCount = 0;
	}

	UWorld* World = GetWorld();
	if (!World || !BoundarySpline)
	{
		UE_LOG(LogTemp, Warning, TEXT("7X_SplineSurfaceScatter: World or BoundarySpline is missing."));
		return;
	}

	BoundarySpline->SetClosedLoop(bClosedBoundary, false);
	BoundarySpline->UpdateSpline();

	TArray<FVector2D> BoundaryPolygon;
	FVector PlaneNormal = FVector::UpVector;
	FVector AxisU = FVector::ForwardVector;
	FVector AxisV = FVector::RightVector;
	if (!BuildBoundaryPolygon(BoundaryPolygon, PlaneNormal, AxisU, AxisV))
	{
		UE_LOG(LogTemp, Warning, TEXT("7X_SplineSurfaceScatter: The boundary needs at least three valid spline points."));
		return;
	}

	struct FSlotRuntime
	{
		int32 SlotIndex = INDEX_NONE;
		float MaxAvoidanceRadius = 0.0f;
		TArray<_7X_SplineSurfaceScatter::FResolvedMeshPart> Parts;
		TArray<UInstancedStaticMeshComponent*> Components;
	};

	TArray<FSlotRuntime> RuntimeSlots;
	for (int32 SlotIndex = 0; SlotIndex < MeshSlots.Num(); ++SlotIndex)
	{
		const F7X_ScatterMeshSlot& Slot = MeshSlots[SlotIndex];
		if (!Slot.bEnabled || !Slot.ModelAsset)
		{
			continue;
		}

		FSlotRuntime RuntimeSlot;
		RuntimeSlot.SlotIndex = SlotIndex;
		if (_7X_SplineSurfaceScatter::ResolveModelParts(Slot.ModelAsset, World, RuntimeSlot.Parts))
		{
			const float MaxRandomScale = Slot.bEnableRandomScale
				? FMath::Max(
					static_cast<float>(Slot.RandomScaleRange.X),
					static_cast<float>(Slot.RandomScaleRange.Y))
				: 1.0f;
			const FVector MaxScale(
				FMath::Max(static_cast<float>(Slot.BaseScale.X), _7X_SplineSurfaceScatter::MinimumScale) *
					FMath::Max(MaxRandomScale, _7X_SplineSurfaceScatter::MinimumScale),
				FMath::Max(static_cast<float>(Slot.BaseScale.Y), _7X_SplineSurfaceScatter::MinimumScale) *
					FMath::Max(MaxRandomScale, _7X_SplineSurfaceScatter::MinimumScale),
				FMath::Max(static_cast<float>(Slot.BaseScale.Z), _7X_SplineSurfaceScatter::MinimumScale) *
					FMath::Max(MaxRandomScale, _7X_SplineSurfaceScatter::MinimumScale));
			RuntimeSlot.MaxAvoidanceRadius =
				_7X_SplineSurfaceScatter::CalculateBoundsSphereRadius(
					RuntimeSlot.Parts,
					MaxScale);
			RuntimeSlots.Add(MoveTemp(RuntimeSlot));
		}
	}

	if (RuntimeSlots.IsEmpty())
	{
		ClearInstanceComponents();
		UE_LOG(LogTemp, Warning,
			TEXT("7X_SplineSurfaceScatter: Add at least one slot with a Static Mesh or Blueprint Actor."));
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
	const FVector WorldPlaneNormal = ActorTransform.TransformVectorNoScale(PlaneNormal).GetSafeNormal();
	const FVector PlaneOrigin = PlaneNormal * BoundaryPlaneOffset;
	const float MaxSlopeRadians = FMath::DegreesToRadians(FMath::Clamp(MaxSlopeAngle, 0.0f, 89.9f));
	const float MinimumNormalDot = FMath::Cos(MaxSlopeRadians);

	FRandomStream Random(RandomSeed);
	bool bReachedCandidateLimit = false;

	FCollisionQueryParams QueryParams;
	QueryParams.bTraceComplex = bTraceComplex;
	QueryParams.AddIgnoredActor(this);

	// Cache the selected geometry once per rebuild, independently of instance spacing.
	TArray<FSphere> ExcludedSpheres;
	TArray<FBox> ExcludedBoxes;
	const double Padding = FMath::Max(0.f, ExclusionPadding);
	if (bEnableActorExclusion)
	{
		for (AActor* Target : ExclusionActors)
		{
			if (!IsValid(Target) || Target == this) continue;
			QueryParams.AddIgnoredActor(Target);
			TInlineComponentArray<USphereComponent*> Spheres(Target);
			const int32 Previous = ExcludedSpheres.Num();
			for (const USphereComponent* Sphere : Spheres)
			{
				if (Sphere->IsRegistered())
				{
					ExcludedSpheres.Emplace(Sphere->GetComponentLocation(), Sphere->GetScaledSphereRadius() + Padding);
				}
			}
			if (ExcludedSpheres.Num() != Previous) continue;

			const FBox Box = Target->GetComponentsBoundingBox(true);
			if (!Box.IsValid) continue;
			const AStaticMeshActor* MeshActor = Cast<AStaticMeshActor>(Target);
			const UStaticMesh* Mesh = MeshActor ? MeshActor->GetStaticMeshComponent()->GetStaticMesh() : nullptr;
			if (Mesh && Mesh->GetPathName() == TEXT("/Engine/BasicShapes/Sphere.Sphere"))
			{
				const auto* Component = MeshActor->GetStaticMeshComponent();
				const auto Bounds = Mesh->GetBounds();
				ExcludedSpheres.Emplace(Component->GetComponentTransform().TransformPosition(Bounds.Origin),
					Bounds.BoxExtent.GetMax() * Component->GetComponentScale().GetAbsMax() + Padding);
			}
			else
			{
				ExcludedBoxes.Add(Box.ExpandBy(Padding));
			}
		}
	}
	auto IntersectsExclusion = [&](const FBox& Instance)
	{
		for (const FSphere& Sphere : ExcludedSpheres)
		{
			FVector Point = Sphere.Center;
			if (bProjectExclusionsToGround) Point.Z = Instance.GetCenter().Z;
			if (Instance.ComputeSquaredDistanceToPoint(Point) <= FMath::Square(Sphere.W)) return true;
		}
		for (const FBox& Box : ExcludedBoxes)
		{
			if (bProjectExclusionsToGround ? Box.IntersectXY(Instance) : Box.Intersect(Instance)) return true;
		}
		return false;
	};
	int32 ComponentCursor = 0;

	struct FPlacedLayerPoint
	{
		FVector2D Position = FVector2D::ZeroVector;
		int32 SlotIndex = INDEX_NONE;
		float BoundsRadius = 0.0f;
	};

	const float AvoidanceRadius = FMath::Max(LayerAvoidanceRadius, 0.0f);
	float MaxInstanceAvoidanceRadius = 0.0f;
	for (const FSlotRuntime& RuntimeSlot : RuntimeSlots)
	{
		MaxInstanceAvoidanceRadius = FMath::Max(
			MaxInstanceAvoidanceRadius,
			RuntimeSlot.MaxAvoidanceRadius);
	}
	const float AvoidanceCellSize = FMath::Max(
		MaxInstanceAvoidanceRadius * 2.0f + AvoidanceRadius,
		1.0f);
	const bool bAvoidanceEnabled = bEnableAvoidance;
	const bool bAvoidSameSlot = bAvoidWithinSameSlot;
	TMap<FIntPoint, TArray<FPlacedLayerPoint>> PlacedPointGrid;

	auto GetAvoidanceCell = [AvoidanceCellSize](const FVector2D& Position)
	{
		return FIntPoint(
			FMath::FloorToInt(Position.X / AvoidanceCellSize),
			FMath::FloorToInt(Position.Y / AvoidanceCellSize));
	};

	auto HasLayerConflict = [&PlacedPointGrid, AvoidanceRadius, bAvoidanceEnabled, bAvoidSameSlot,
		&GetAvoidanceCell](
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
				const TArray<FPlacedLayerPoint>* CellPoints =
					PlacedPointGrid.Find(FIntPoint(CellX, CellY));
				if (!CellPoints)
				{
					continue;
				}

				for (const FPlacedLayerPoint& PlacedPoint : *CellPoints)
				{
					const float MinimumDistance =
						BoundsRadius + PlacedPoint.BoundsRadius + AvoidanceRadius;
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

	auto AddPlacedLayerPoint = [&PlacedPointGrid, &GetAvoidanceCell](
		const FVector2D& Position,
		int32 SlotIndex,
		float BoundsRadius)
	{
		FPlacedLayerPoint& PlacedPoint =
			PlacedPointGrid.FindOrAdd(GetAvoidanceCell(Position)).AddDefaulted_GetRef();
		PlacedPoint.Position = Position;
		PlacedPoint.SlotIndex = SlotIndex;
		PlacedPoint.BoundsRadius = BoundsRadius;
	};

	for (FSlotRuntime& RuntimeSlot : RuntimeSlots)
	{
		F7X_ScatterMeshSlot& Slot = MeshSlots[RuntimeSlot.SlotIndex];
		RuntimeSlot.Components.SetNum(RuntimeSlot.Parts.Num());
		for (int32 PartIndex = 0; PartIndex < RuntimeSlot.Parts.Num(); ++PartIndex)
		{
			const _7X_SplineSurfaceScatter::FResolvedMeshPart& Part = RuntimeSlot.Parts[PartIndex];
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

		const float SpacingU = FMath::Max(static_cast<float>(Slot.Spacing.X), 1.0f);
		const float SpacingV = FMath::Max(static_cast<float>(Slot.Spacing.Y), 1.0f);
		const float GridAngle = FMath::DegreesToRadians(Slot.GridRotation);
		const float GridCos = FMath::Cos(GridAngle);
		const float GridSin = FMath::Sin(GridAngle);
		const FVector2D GridAxisUInPlane(GridCos, GridSin);
		const FVector2D GridAxisVInPlane(-GridSin, GridCos);

		FVector2D GridMinBound(FLT_MAX, FLT_MAX);
		FVector2D GridMaxBound(-FLT_MAX, -FLT_MAX);
		for (const FVector2D& BoundaryPoint : BoundaryPolygon)
		{
			const FVector2D GridPoint(
				FVector2D::DotProduct(BoundaryPoint, GridAxisUInPlane),
				FVector2D::DotProduct(BoundaryPoint, GridAxisVInPlane));
			GridMinBound.X = FMath::Min(GridMinBound.X, GridPoint.X);
			GridMinBound.Y = FMath::Min(GridMinBound.Y, GridPoint.Y);
			GridMaxBound.X = FMath::Max(GridMaxBound.X, GridPoint.X);
			GridMaxBound.Y = FMath::Max(GridMaxBound.Y, GridPoint.Y);
		}

		const float GridOffsetU = static_cast<float>(Slot.GridOffset.X);
		const float GridOffsetV = static_cast<float>(Slot.GridOffset.Y);
		const float StartU = FMath::CeilToFloat(
			(static_cast<float>(GridMinBound.X) - GridOffsetU) / SpacingU) * SpacingU + GridOffsetU;
		const float StartV = FMath::CeilToFloat(
			(static_cast<float>(GridMinBound.Y) - GridOffsetV) / SpacingV) * SpacingV + GridOffsetV;

		if (Slot.bEnableRandomScale &&
			FMath::Abs(Slot.RandomScaleRange.X - Slot.RandomScaleRange.Y) <= KINDA_SMALL_NUMBER)
		{
			const float CenterScale = FMath::Max(
				static_cast<float>(Slot.RandomScaleRange.X),
				_7X_SplineSurfaceScatter::MinimumScale);
			Slot.RandomScaleRange.X = FMath::Max(
				CenterScale * 0.75f,
				_7X_SplineSurfaceScatter::MinimumScale);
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

		const float ScaleA = static_cast<float>(Slot.RandomScaleRange.X);
		const float ScaleB = static_cast<float>(Slot.RandomScaleRange.Y);
		float MinRandomScale = FMath::Max(
			FMath::Min(ScaleA, ScaleB),
			_7X_SplineSurfaceScatter::MinimumScale);
		float MaxRandomScale = FMath::Max(FMath::Max(ScaleA, ScaleB), MinRandomScale);
		if (Slot.bEnableRandomScale && MaxRandomScale - MinRandomScale <= KINDA_SMALL_NUMBER)
		{
			MinRandomScale = FMath::Max(
				MinRandomScale * 0.75f,
				_7X_SplineSurfaceScatter::MinimumScale);
			MaxRandomScale = MinRandomScale * (1.25f / 0.75f);
		}
		const float Probability = FMath::Clamp(Slot.PlacementProbability, 0.0f, 1.0f);
		const FVector BaseScale(
			FMath::Max(static_cast<float>(Slot.BaseScale.X), _7X_SplineSurfaceScatter::MinimumScale),
			FMath::Max(static_cast<float>(Slot.BaseScale.Y), _7X_SplineSurfaceScatter::MinimumScale),
			FMath::Max(static_cast<float>(Slot.BaseScale.Z), _7X_SplineSurfaceScatter::MinimumScale));
		const FRotator BaseRotation(
			Slot.BaseRotation.Pitch,
			Slot.BaseRotation.Yaw + Slot.BaseYaw,
			Slot.BaseRotation.Roll);
		const float RandomPitchMin = FMath::Min(Slot.RandomRotationMin.Pitch, Slot.RandomRotationMax.Pitch);
		const float RandomPitchMax = FMath::Max(Slot.RandomRotationMin.Pitch, Slot.RandomRotationMax.Pitch);
		float RandomYawMin = FMath::Min(Slot.RandomRotationMin.Yaw, Slot.RandomRotationMax.Yaw);
		float RandomYawMax = FMath::Max(Slot.RandomRotationMin.Yaw, Slot.RandomRotationMax.Yaw);
		const float RandomRollMin = FMath::Min(Slot.RandomRotationMin.Roll, Slot.RandomRotationMax.Roll);
		const float RandomRollMax = FMath::Max(Slot.RandomRotationMin.Roll, Slot.RandomRotationMax.Roll);
		if (Slot.bEnableRandomRotation &&
			RandomPitchMax - RandomPitchMin <= KINDA_SMALL_NUMBER &&
			RandomYawMax - RandomYawMin <= KINDA_SMALL_NUMBER &&
			RandomRollMax - RandomRollMin <= KINDA_SMALL_NUMBER)
		{
			RandomYawMax = RandomYawMin + 360.0f;
		}
		const FVector RandomPositionMin(
			FMath::Min(Slot.RandomPositionMin.X, Slot.RandomPositionMax.X),
			FMath::Min(Slot.RandomPositionMin.Y, Slot.RandomPositionMax.Y),
			FMath::Min(Slot.RandomPositionMin.Z, Slot.RandomPositionMax.Z));
		const FVector RandomPositionMax(
			FMath::Max(Slot.RandomPositionMin.X, Slot.RandomPositionMax.X),
			FMath::Max(Slot.RandomPositionMin.Y, Slot.RandomPositionMax.Y),
			FMath::Max(Slot.RandomPositionMin.Z, Slot.RandomPositionMax.Z));

		int32 RowIndex = 0;
		for (float CurrentV = StartV;
			CurrentV <= static_cast<float>(GridMaxBound.Y) + SpacingV * 0.001f &&
				GeneratedInstanceCount < MaxInstances;
			CurrentV += SpacingV, ++RowIndex)
		{
			const float StaggeredV = CurrentV +
				(RowIndex % 2 == 0 ? 0.0f : SpacingV * FMath::Clamp(Slot.RowStagger, 0.0f, 0.95f));

			for (float CurrentU = StartU;
				CurrentU <= static_cast<float>(GridMaxBound.X) + SpacingU * 0.001f &&
					GeneratedInstanceCount < MaxInstances;
				CurrentU += SpacingU)
			{
				FVector2D Probe2D(
					GridCos * CurrentU - GridSin * StaggeredV,
					GridSin * CurrentU + GridCos * StaggeredV);

				FVector RandomPositionOffset = FVector::ZeroVector;
				if (Slot.bEnableRandomPosition)
				{
					RandomPositionOffset = FVector(
						Random.FRandRange(RandomPositionMin.X, RandomPositionMax.X),
						Random.FRandRange(RandomPositionMin.Y, RandomPositionMax.Y),
						Random.FRandRange(RandomPositionMin.Z, RandomPositionMax.Z));
					Probe2D += FVector2D(
						FVector::DotProduct(RandomPositionOffset, AxisU),
						FVector::DotProduct(RandomPositionOffset, AxisV));
				}
				const float RandomNormalOffset = Slot.bEnableRandomPosition
					? FVector::DotProduct(RandomPositionOffset, PlaneNormal)
					: 0.0f;

				if (!IsPointInsidePolygon(Probe2D, BoundaryPolygon))
				{
					continue;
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

				const FVector LocalProbe = PlaneOrigin + AxisU * Probe2D.X + AxisV * Probe2D.Y;
				const FVector WorldProbe = ActorTransform.TransformPosition(LocalProbe);
				FVector LocalSurfaceNormal = PlaneNormal;
				FVector WorldHitLocation = WorldProbe + WorldPlaneNormal * (SurfaceOffset + RandomNormalOffset);
				FVector LocalHitLocation = LocalProbe + PlaneNormal * (SurfaceOffset + RandomNormalOffset);

				if (bSnapToGround)
				{
					const FVector TraceStart = WorldProbe + WorldPlaneNormal * TraceStartHeight;
					const FVector TraceEnd = WorldProbe - WorldPlaneNormal * TraceDistance;

					FHitResult Hit;
					const bool bHit = World->LineTraceSingleByChannel(
						Hit,
						TraceStart,
						TraceEnd,
						SurfaceTraceChannel,
						QueryParams);

					if (!bHit)
					{
						++SkippedNoSurfaceHit;
						continue;
					}

					LocalSurfaceNormal = ComponentTransform.InverseTransformVectorNoScale(Hit.ImpactNormal)
						.GetSafeNormal();
					if (LocalSurfaceNormal.IsNearlyZero() ||
						FMath::Abs(FVector::DotProduct(LocalSurfaceNormal, PlaneNormal)) < MinimumNormalDot)
					{
						++SkippedBySlope;
						continue;
					}

					WorldHitLocation = Hit.ImpactPoint + Hit.ImpactNormal * SurfaceOffset +
						WorldPlaneNormal * RandomNormalOffset;
					LocalHitLocation = ComponentTransform.InverseTransformPosition(WorldHitLocation);
				}

				if (IntersectsExclusion(FBox(WorldHitLocation, WorldHitLocation)))
				{
					++SkippedByExclusionVolume;
					continue;
				}

				FQuat InstanceRotation = BaseRotation.Quaternion();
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
				const float InstanceAvoidanceRadius =
					_7X_SplineSurfaceScatter::CalculateBoundsPlaneRadius(
						RuntimeSlot.Parts,
						AxisU,
						AxisV,
						InstanceRotation,
						InstanceScale);
				if (HasLayerConflict(
					Probe2D,
					RuntimeSlot.SlotIndex,
					InstanceAvoidanceRadius))
				{
					++SkippedByLayerAvoidance;
					continue;
				}
				const float BoundsGroundOffset = Slot.bGroundToSurface
					? _7X_SplineSurfaceScatter::CalculateBoundsGroundOffset(
						RuntimeSlot.Parts,
						LocalSurfaceNormal,
						InstanceRotation,
						InstanceScale)
					: 0.0f;
				const FVector LocalOffset =
					InstanceRotation.RotateVector(Slot.MeshOffset) -
					LocalSurfaceNormal * BoundsGroundOffset;
				const FTransform RootInstanceTransform(
					InstanceRotation,
					LocalHitLocation + LocalOffset,
					InstanceScale);

				// Reject the whole clone before adding any of its mesh parts.
				if ((!ExcludedSpheres.IsEmpty() || !ExcludedBoxes.IsEmpty()) &&
					RuntimeSlot.Parts.ContainsByPredicate([&](const auto& Part)
					{
						const FTransform PartWorld = (RootInstanceTransform * Part.RelativeTransform) * ComponentTransform;
						return IntersectsExclusion(Part.Mesh->GetBounds().GetBox().TransformBy(PartWorld));
					}))
				{
					++SkippedByExclusionVolume;
					continue;
				}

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
					AddPlacedLayerPoint(
						Probe2D,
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
			TEXT("7X_SplineSurfaceScatter: Stopped at MaxCandidateEvaluations (%d). Increase the limit or reduce the boundary bounds."),
			MaxCandidateEvaluations);
	}

	if (GeneratedInstanceCount >= MaxInstances)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("7X_SplineSurfaceScatter: Stopped at MaxInstances (%d)."),
			MaxInstances);
	}
}

#if WITH_EDITOR
bool A7X_SplineSurfaceScatterActor::BakeAsSingleStaticMesh(AActor*& OutBakedActor)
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
			TEXT("7X_SplineSurfaceScatter: 烘焙资源目录必须位于 /Game/ 下。"));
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
			TEXT("7X_SplineSurfaceScatter: 整体烘焙未生成静态网格资源。"));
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

bool A7X_SplineSurfaceScatterActor::BakeAsSeparateStaticMeshActors(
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

void A7X_SplineSurfaceScatterActor::BakeStaticMeshes()
{
	LastBakeResult.Reset();

	if (bBakeAsSingleMesh == bBakeAsSeparateActors)
	{
		LastBakeResult = TEXT("请只开启“烘焙成整体”或“拆分生成多个 Actor”中的一个。");
		UE_LOG(LogTemp, Warning, TEXT("7X_SplineSurfaceScatter: %s"), *LastBakeResult);
		return;
	}

	Regenerate();
	if (GeneratedInstanceCount <= 0)
	{
		LastBakeResult = TEXT("当前没有可烘焙的生成实例。");
		UE_LOG(LogTemp, Warning, TEXT("7X_SplineSurfaceScatter: %s"), *LastBakeResult);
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
			UE_LOG(LogTemp, Error, TEXT("7X_SplineSurfaceScatter: %s"), *LastBakeResult);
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
			UE_LOG(LogTemp, Error, TEXT("7X_SplineSurfaceScatter: %s"), *LastBakeResult);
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

	UE_LOG(LogTemp, Display, TEXT("7X_SplineSurfaceScatter: %s"), *LastBakeResult);
}
#endif

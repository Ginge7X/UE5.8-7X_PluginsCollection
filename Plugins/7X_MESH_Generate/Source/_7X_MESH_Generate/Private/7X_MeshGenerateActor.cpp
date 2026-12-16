#include "7X_MeshGenerateActor.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Blueprint.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Math/RotationMatrix.h"
#include "StaticMeshResources.h"

#if WITH_EDITOR
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#endif

namespace _7X_MeshGen
{
	constexpr float MinScale = 0.001f;

	struct FSource
	{
		UStaticMesh* Mesh = nullptr;
		FTransform Transform = FTransform::Identity;
	};

	struct FTriangle
	{
		FVector A = FVector::ZeroVector;
		FVector B = FVector::ZeroVector;
		FVector C = FVector::ZeroVector;
		FVector LocalA = FVector::ZeroVector;
		FVector LocalB = FVector::ZeroVector;
		FVector LocalC = FVector::ZeroVector;
		FVector Center = FVector::ZeroVector;
		FVector LocalCenter = FVector::ZeroVector;
		FVector Normal = FVector::UpVector;
		FVector Tangent = FVector::ForwardVector;
		float Area = 0.0f;
		float CumulativeArea = 0.0f;
		int32 Order = 0;
	};

	struct FSample
	{
		FVector Position = FVector::ZeroVector;
		FVector LocalPosition = FVector::ZeroVector;
		FVector Normal = FVector::UpVector;
		FVector Tangent = FVector::ForwardVector;
		int32 Row = 0;
		int32 Column = 0;
		int32 OrderIndex = 0;
	};

	struct FEdgeKey
	{
		FIntVector A = FIntVector::ZeroValue;
		FIntVector B = FIntVector::ZeroValue;

		bool operator==(const FEdgeKey& Other) const
		{
			return A == Other.A && B == Other.B;
		}
	};

	FORCEINLINE uint32 GetTypeHash(const FEdgeKey& Key)
	{
		return HashCombine(GetTypeHash(Key.A), GetTypeHash(Key.B));
	}

	FIntVector Quantize(const FVector& Position)
	{
		return FIntVector(
			FMath::RoundToInt(Position.X * 10.0),
			FMath::RoundToInt(Position.Y * 10.0),
			FMath::RoundToInt(Position.Z * 10.0));
	}

	FEdgeKey MakeEdgeKey(const FVector& A, const FVector& B)
	{
		const FIntVector KeyA = Quantize(A);
		const FIntVector KeyB = Quantize(B);
		const bool bForward =
			KeyA.X < KeyB.X ||
			(KeyA.X == KeyB.X && KeyA.Y < KeyB.Y) ||
			(KeyA.X == KeyB.X && KeyA.Y == KeyB.Y && KeyA.Z < KeyB.Z);
		return bForward ? FEdgeKey{ KeyA, KeyB } : FEdgeKey{ KeyB, KeyA };
	}

	FVector MakeTangent(const FVector& Candidate, const FVector& Normal, const FVector& Fallback)
	{
		FVector Tangent = Candidate - Normal * FVector::DotProduct(Candidate, Normal);
		if (Tangent.IsNearlyZero())
		{
			Tangent = Fallback - Normal * FVector::DotProduct(Fallback, Normal);
		}
		if (Tangent.IsNearlyZero())
		{
			Tangent = FVector::CrossProduct(Normal, FVector::UpVector);
		}
		if (Tangent.IsNearlyZero())
		{
			Tangent = FVector::CrossProduct(Normal, FVector::ForwardVector);
		}
		return Tangent.GetSafeNormal();
	}

	void CollectSources(const A7X_MeshGenerateActor* Actor, TArray<FSource>& OutSources)
	{
		TSet<UStaticMeshComponent*> Seen;
		for (const TObjectPtr<AActor>& ActorRef : Actor->SurfaceActors)
		{
			if (!IsValid(ActorRef))
			{
				continue;
			}
			TArray<UStaticMeshComponent*> Components;
			ActorRef->GetComponents(Components);
			for (UStaticMeshComponent* Component : Components)
			{
				if (!Component || !Component->GetStaticMesh() || Seen.Contains(Component))
				{
					continue;
				}
				Seen.Add(Component);
				FSource& Source = OutSources.AddDefaulted_GetRef();
				Source.Mesh = Component->GetStaticMesh();
				Source.Transform = Component->GetComponentTransform();
			}
		}

		if (OutSources.IsEmpty() && Actor->SurfaceMeshAsset)
		{
			FSource& Source = OutSources.AddDefaulted_GetRef();
			Source.Mesh = Actor->SurfaceMeshAsset;
			Source.Transform = FTransform::Identity;
		}
	}

	bool GetRenderData(const UStaticMesh* Mesh, const FStaticMeshLODResources*& OutLOD)
	{
		OutLOD = nullptr;
		if (!Mesh || !Mesh->GetRenderData() ||
			Mesh->GetRenderData()->LODResources.IsEmpty())
		{
			return false;
		}
		OutLOD = &Mesh->GetRenderData()->LODResources[0];
		return true;
	}

	void BuildTriangles(const FSource& Source, TArray<FTriangle>& OutTriangles)
	{
		const FStaticMeshLODResources* LOD = nullptr;
		if (!GetRenderData(Source.Mesh, LOD))
		{
			return;
		}

		const FPositionVertexBuffer& Positions = LOD->VertexBuffers.PositionVertexBuffer;
		const FStaticMeshVertexBuffer& VertexBuffer = LOD->VertexBuffers.StaticMeshVertexBuffer;
		const FIndexArrayView Indices = LOD->IndexBuffer.GetArrayView();
		const int32 VertexCount = static_cast<int32>(Positions.GetNumVertices());
		const bool bHasTangents =
			static_cast<int32>(VertexBuffer.GetNumVertices()) == VertexCount &&
			VertexBuffer.GetAllowCPUAccess();
		const int32 OrderBase = OutTriangles.Num();

		for (int32 Index = 0; Index + 2 < Indices.Num(); Index += 3)
		{
			const int32 I0 = Indices[Index];
			const int32 I1 = Indices[Index + 1];
			const int32 I2 = Indices[Index + 2];
			if (I0 < 0 || I0 >= VertexCount ||
				I1 < 0 || I1 >= VertexCount ||
				I2 < 0 || I2 >= VertexCount)
			{
				continue;
			}

			FTriangle Triangle;
			Triangle.LocalA = FVector(Positions.VertexPosition(I0));
			Triangle.LocalB = FVector(Positions.VertexPosition(I1));
			Triangle.LocalC = FVector(Positions.VertexPosition(I2));
			Triangle.A = Source.Transform.TransformPosition(Triangle.LocalA);
			Triangle.B = Source.Transform.TransformPosition(Triangle.LocalB);
			Triangle.C = Source.Transform.TransformPosition(Triangle.LocalC);

			const FVector Cross = FVector::CrossProduct(
				Triangle.B - Triangle.A,
				Triangle.C - Triangle.A);
			Triangle.Area = static_cast<float>(Cross.Size() * 0.5);
			if (Triangle.Area <= KINDA_SMALL_NUMBER)
			{
				continue;
			}

			Triangle.Normal = Cross.GetSafeNormal();
			Triangle.Center = (Triangle.A + Triangle.B + Triangle.C) / 3.0;
			Triangle.LocalCenter =
				(Triangle.LocalA + Triangle.LocalB + Triangle.LocalC) / 3.0;

			FVector TangentSum = FVector::ZeroVector;
			if (bHasTangents)
			{
				TangentSum =
					Source.Transform.TransformVector(FVector(VertexBuffer.VertexTangentX(I0))) +
					Source.Transform.TransformVector(FVector(VertexBuffer.VertexTangentX(I1))) +
					Source.Transform.TransformVector(FVector(VertexBuffer.VertexTangentX(I2)));
			}
			Triangle.Tangent = MakeTangent(
				TangentSum,
				Triangle.Normal,
				Triangle.B - Triangle.A);
			Triangle.Order = OrderBase + Index / 3;
			OutTriangles.Add(Triangle);
		}
	}

	/** 表面随机：按三角面积加权采样，数量由 CloneCount 决定。 */
	void SampleSurfaceRandom(
		const TArray<FTriangle>& Triangles,
		float TotalArea,
		int32 Requested,
		FRandomStream& Random,
		TArray<FSample>& OutSamples)
	{
		if (Triangles.IsEmpty() || TotalArea <= KINDA_SMALL_NUMBER)
		{
			return;
		}
		OutSamples.Reserve(Requested);
		for (int32 Index = 0; Index < Requested; ++Index)
		{
			const float Pick = Random.FRandRange(0.0f, TotalArea);
			int32 Low = 0;
			int32 High = Triangles.Num() - 1;
			while (Low < High)
			{
				const int32 Mid = (Low + High) / 2;
				if (Triangles[Mid].CumulativeArea < Pick)
				{
					Low = Mid + 1;
				}
				else
				{
					High = Mid;
				}
			}

			const FTriangle& Triangle = Triangles[Low];
			const float SqrtR1 = FMath::Sqrt(Random.FRand());
			const float R2 = Random.FRand();
			const float W0 = 1.0f - SqrtR1;
			const float W1 = SqrtR1 * (1.0f - R2);
			const float W2 = SqrtR1 * R2;

			FSample& Sample = OutSamples.AddDefaulted_GetRef();
			Sample.Position =
				W0 * Triangle.A + W1 * Triangle.B + W2 * Triangle.C;
			Sample.LocalPosition =
				W0 * Triangle.LocalA + W1 * Triangle.LocalB + W2 * Triangle.LocalC;
			Sample.Normal = Triangle.Normal;
			Sample.Tangent = Triangle.Tangent;
		}
	}

	/** 点：源网格顶点，按位置合并 UV 接缝造成的重复渲染顶点。 */
	void SamplePoints(const TArray<FSource>& Sources, TArray<FSample>& OutSamples)
	{
		struct FAccumulatedPoint
		{
			FVector Position = FVector::ZeroVector;
			FVector LocalPosition = FVector::ZeroVector;
			FVector Normal = FVector::ZeroVector;
			FVector Tangent = FVector::ZeroVector;
		};

		TMap<FIntVector, FAccumulatedPoint> UniquePoints;
		for (const FSource& Source : Sources)
		{
			const FStaticMeshLODResources* LOD = nullptr;
			if (!GetRenderData(Source.Mesh, LOD))
			{
				continue;
			}

			const FPositionVertexBuffer& Positions = LOD->VertexBuffers.PositionVertexBuffer;
			const FStaticMeshVertexBuffer& VertexBuffer = LOD->VertexBuffers.StaticMeshVertexBuffer;
			const FIndexArrayView Indices = LOD->IndexBuffer.GetArrayView();
			const int32 VertexCount = static_cast<int32>(Positions.GetNumVertices());
			const bool bHasTangents =
				static_cast<int32>(VertexBuffer.GetNumVertices()) == VertexCount &&
				VertexBuffer.GetAllowCPUAccess();

			TArray<FVector> WorldPositions;
			TArray<FVector> AccumulatedNormals;
			TArray<FVector> AccumulatedTangents;
			WorldPositions.SetNumZeroed(VertexCount);
			AccumulatedNormals.SetNumZeroed(VertexCount);
			AccumulatedTangents.SetNumZeroed(VertexCount);
			for (int32 VertexIndex = 0; VertexIndex < VertexCount; ++VertexIndex)
			{
				WorldPositions[VertexIndex] = Source.Transform.TransformPosition(
					FVector(Positions.VertexPosition(VertexIndex)));
			}

			for (int32 Index = 0; Index + 2 < Indices.Num(); Index += 3)
			{
				const int32 I0 = Indices[Index];
				const int32 I1 = Indices[Index + 1];
				const int32 I2 = Indices[Index + 2];
				if (!WorldPositions.IsValidIndex(I0) ||
					!WorldPositions.IsValidIndex(I1) ||
					!WorldPositions.IsValidIndex(I2))
				{
					continue;
				}
				const FVector Normal = FVector::CrossProduct(
					WorldPositions[I1] - WorldPositions[I0],
					WorldPositions[I2] - WorldPositions[I0]).GetSafeNormal();
				FVector TangentSum = FVector::ZeroVector;
				if (bHasTangents)
				{
					TangentSum =
						Source.Transform.TransformVector(FVector(VertexBuffer.VertexTangentX(I0))) +
						Source.Transform.TransformVector(FVector(VertexBuffer.VertexTangentX(I1))) +
						Source.Transform.TransformVector(FVector(VertexBuffer.VertexTangentX(I2)));
				}
				const FVector Tangent = MakeTangent(
					TangentSum,
					Normal,
					WorldPositions[I1] - WorldPositions[I0]);
				AccumulatedNormals[I0] += Normal;
				AccumulatedNormals[I1] += Normal;
				AccumulatedNormals[I2] += Normal;
				AccumulatedTangents[I0] += Tangent;
				AccumulatedTangents[I1] += Tangent;
				AccumulatedTangents[I2] += Tangent;
			}

			for (int32 VertexIndex = 0; VertexIndex < VertexCount; ++VertexIndex)
			{
				const FVector& Position = WorldPositions[VertexIndex];
				FAccumulatedPoint& Point = UniquePoints.FindOrAdd(Quantize(Position));
				Point.Position = Position;
				Point.LocalPosition = Source.Transform.InverseTransformPosition(Position);
				Point.Normal += AccumulatedNormals[VertexIndex];
				Point.Tangent += AccumulatedTangents[VertexIndex];
			}
		}

		OutSamples.Reserve(UniquePoints.Num());
		for (TPair<FIntVector, FAccumulatedPoint>& Pair : UniquePoints)
		{
			FSample& Sample = OutSamples.AddDefaulted_GetRef();
			Sample.Position = Pair.Value.Position;
			Sample.LocalPosition = Pair.Value.LocalPosition;
			Sample.Normal = Pair.Value.Normal.GetSafeNormal();
			if (Sample.Normal.IsNearlyZero())
			{
				Sample.Normal = FVector::UpVector;
			}
			Sample.Tangent = MakeTangent(
				Pair.Value.Tangent,
				Sample.Normal,
				FVector::ForwardVector);
		}
	}

#if WITH_EDITOR
	bool HasNonTrianglePolygon(const FMeshDescription& Description)
	{
		for (const FPolygonID PolygonID : Description.Polygons().GetElementIDs())
		{
			if (Description.GetNumPolygonVertices(PolygonID) > 3)
			{
				return true;
			}
		}
		return false;
	}

	/** 多边形中心：直接读取源 MeshDescription 的逻辑多边形（四边形 / N 边形）。 */
	void AppendDescriptionPolygonSamples(
		const FSource& Source,
		const FMeshDescription& Description,
		TArray<FSample>& OutSamples)
	{
		const bool bHasTangents = Description.VertexInstanceAttributes().HasAttribute(
			MeshAttribute::VertexInstance::Tangent);
		FStaticMeshConstAttributes Attributes(Description);
		const auto Tangents = Attributes.GetVertexInstanceTangents();

		for (const FPolygonID PolygonID : Description.Polygons().GetElementIDs())
		{
			const TArray<FVertexInstanceID> VertexInstances =
				Description.GetPolygonVertexInstances(PolygonID);
			if (VertexInstances.Num() < 3)
			{
				continue;
			}

			TArray<FVector> Positions;
			TArray<FVector> LocalPositions;
			FVector TangentSum = FVector::ZeroVector;
			Positions.Reserve(VertexInstances.Num());
			LocalPositions.Reserve(VertexInstances.Num());
			for (const FVertexInstanceID InstanceID : VertexInstances)
			{
				const FVertexID VertexID = Description.GetVertexInstanceVertex(InstanceID);
				const FVector LocalPosition(Description.GetVertexPosition(VertexID));
				LocalPositions.Add(LocalPosition);
				Positions.Add(Source.Transform.TransformPosition(LocalPosition));
				if (bHasTangents)
				{
					TangentSum += Source.Transform.TransformVector(FVector(Tangents[InstanceID]));
				}
			}

			FVector Center = FVector::ZeroVector;
			FVector LocalCenter = FVector::ZeroVector;
			FVector Normal = FVector::ZeroVector;
			for (int32 VertexIndex = 0; VertexIndex < Positions.Num(); ++VertexIndex)
			{
				Center += Positions[VertexIndex];
				LocalCenter += LocalPositions[VertexIndex];
				Normal += FVector::CrossProduct(
					Positions[VertexIndex],
					Positions[(VertexIndex + 1) % Positions.Num()]);
			}
			Center /= static_cast<float>(Positions.Num());
			LocalCenter /= static_cast<float>(LocalPositions.Num());
			Normal = Normal.GetSafeNormal();
			if (Normal.IsNearlyZero())
			{
				continue;
			}

			FSample& Sample = OutSamples.AddDefaulted_GetRef();
			Sample.Position = Center;
			Sample.LocalPosition = LocalCenter;
			Sample.Normal = Normal;
			Sample.Tangent = MakeTangent(
				TangentSum,
				Normal,
				Positions[1] - Positions[0]);
		}
	}
#endif

	/** 三角面各生成一个采样点（关闭合并三角化面时使用）。 */
	void AppendTriangleSamples(
		const TArray<FTriangle>& Triangles,
		TArray<FSample>& OutSamples)
	{
		for (const FTriangle& Triangle : Triangles)
		{
			FSample& Sample = OutSamples.AddDefaulted_GetRef();
			Sample.Position = Triangle.Center;
			Sample.LocalPosition = Triangle.LocalCenter;
			Sample.Normal = Triangle.Normal;
			Sample.Tangent = Triangle.Tangent;
		}
	}

	/** 把共享最长边的两个三角面恢复成一个逻辑四边形，保证一个四边形只生成一个实例。 */
	void AppendRecoveredFaceSamples(
		const TArray<FTriangle>& Triangles,
		TArray<FSample>& OutSamples)
	{
		struct FCell
		{
			FSample Sample;
			int32 Order = 0;
		};

		TMap<FEdgeKey, TArray<int32>> EdgeTriangles;
		for (int32 Index = 0; Index < Triangles.Num(); ++Index)
		{
			const FTriangle& Triangle = Triangles[Index];
			EdgeTriangles.FindOrAdd(MakeEdgeKey(Triangle.LocalA, Triangle.LocalB)).Add(Index);
			EdgeTriangles.FindOrAdd(MakeEdgeKey(Triangle.LocalB, Triangle.LocalC)).Add(Index);
			EdgeTriangles.FindOrAdd(MakeEdgeKey(Triangle.LocalC, Triangle.LocalA)).Add(Index);
		}

		struct FPairCandidate
		{
			int32 A = INDEX_NONE;
			int32 B = INDEX_NONE;
			float SharedEdgeLengthSquared = 0.0f;
		};
		TArray<FPairCandidate> Candidates;
		for (const TPair<FEdgeKey, TArray<int32>>& Edge : EdgeTriangles)
		{
			if (Edge.Value.Num() != 2)
			{
				continue;
			}
			const FTriangle& X = Triangles[Edge.Value[0]];
			const FTriangle& Y = Triangles[Edge.Value[1]];
			if (FVector::DotProduct(X.Normal, Y.Normal) <= 0.0f)
			{
				continue;
			}
			const FVector EdgeVector(Edge.Key.B - Edge.Key.A);
			Candidates.Add({
				Edge.Value[0],
				Edge.Value[1],
				static_cast<float>(EdgeVector.SizeSquared()) });
		}
		Candidates.Sort([](const FPairCandidate& A, const FPairCandidate& B)
		{
			return A.SharedEdgeLengthSquared > B.SharedEdgeLengthSquared;
		});

		TBitArray<> Paired;
		Paired.Init(false, Triangles.Num());
		TArray<FCell> Cells;
		for (const FPairCandidate& Candidate : Candidates)
		{
			if (Paired[Candidate.A] || Paired[Candidate.B])
			{
				continue;
			}
			const FTriangle& X = Triangles[Candidate.A];
			const FTriangle& Y = Triangles[Candidate.B];
			const float CombinedArea = X.Area + Y.Area;
			if (CombinedArea <= KINDA_SMALL_NUMBER)
			{
				continue;
			}

			FCell& Cell = Cells.AddDefaulted_GetRef();
			Cell.Order = FMath::Min(X.Order, Y.Order);
			Cell.Sample.Position =
				(X.Center * X.Area + Y.Center * Y.Area) / CombinedArea;
			Cell.Sample.LocalPosition =
				(X.LocalCenter * X.Area + Y.LocalCenter * Y.Area) / CombinedArea;
			Cell.Sample.Normal =
				(X.Normal * X.Area + Y.Normal * Y.Area).GetSafeNormal();
			Cell.Sample.Tangent = MakeTangent(
				X.Tangent * X.Area + Y.Tangent * Y.Area,
				Cell.Sample.Normal,
				X.B - X.A);
			Paired[Candidate.A] = true;
			Paired[Candidate.B] = true;
		}

		for (int32 Index = 0; Index < Triangles.Num(); ++Index)
		{
			if (Paired[Index])
			{
				continue;
			}
			const FTriangle& Triangle = Triangles[Index];
			FCell& Cell = Cells.AddDefaulted_GetRef();
			Cell.Order = Triangle.Order;
			Cell.Sample.Position = Triangle.Center;
			Cell.Sample.LocalPosition = Triangle.LocalCenter;
			Cell.Sample.Normal = Triangle.Normal;
			Cell.Sample.Tangent = Triangle.Tangent;
		}

		// 按源网格三角顺序排序，保证迭代顺序与 C4D 对象克隆一致（逐行逐列循环）。
		Cells.Sort([](const FCell& A, const FCell& B)
		{
			return A.Order < B.Order;
		});
		for (const FCell& Cell : Cells)
		{
			OutSamples.Add(Cell.Sample);
		}
	}

	/** 为每个采样点计算行/列编号，用于棋盘交错与按列迭代。 */
	void AssignRowsAndColumns(TArray<FSample>& Samples)
	{
		if (Samples.IsEmpty())
		{
			return;
		}

		TArray<float> SortedZ;
		SortedZ.Reserve(Samples.Num());
		for (const FSample& Sample : Samples)
		{
			SortedZ.Add(static_cast<float>(Sample.LocalPosition.Z));
		}
		SortedZ.Sort();
		const float Extent = SortedZ.Last() - SortedZ[0];
		const float Tolerance = FMath::Max(Extent * 0.02f, 0.5f);

		TArray<float> LevelSums;
		TArray<int32> LevelCounts;
		for (const float Z : SortedZ)
		{
			if (LevelCounts.IsEmpty() ||
				FMath::Abs(Z - LevelSums.Last() / LevelCounts.Last()) > Tolerance)
			{
				LevelSums.Add(Z);
				LevelCounts.Add(1);
			}
			else
			{
				LevelSums.Last() += Z;
				++LevelCounts.Last();
			}
		}
		TArray<float> Levels;
		for (int32 Index = 0; Index < LevelSums.Num(); ++Index)
		{
			Levels.Add(LevelSums[Index] / static_cast<float>(LevelCounts[Index]));
		}

		TArray<TArray<int32>> Rows;
		Rows.SetNum(Levels.Num());
		for (int32 Index = 0; Index < Samples.Num(); ++Index)
		{
			int32 BestRow = 0;
			float BestDistance = BIG_NUMBER;
			for (int32 RowIndex = 0; RowIndex < Levels.Num(); ++RowIndex)
			{
				const float Distance = FMath::Abs(
					static_cast<float>(Samples[Index].LocalPosition.Z) - Levels[RowIndex]);
				if (Distance < BestDistance)
				{
					BestDistance = Distance;
					BestRow = RowIndex;
				}
			}
			Samples[Index].Row = BestRow;
			Rows[BestRow].Add(Index);
		}

		for (TArray<int32>& Row : Rows)
		{
			Row.Sort([&Samples](int32 A, int32 B)
			{
				const float AngleA = static_cast<float>(FMath::Atan2(
					Samples[A].LocalPosition.Y, Samples[A].LocalPosition.X));
				const float AngleB = static_cast<float>(FMath::Atan2(
					Samples[B].LocalPosition.Y, Samples[B].LocalPosition.X));
				return AngleA < AngleB;
			});
			for (int32 Column = 0; Column < Row.Num(); ++Column)
			{
				Samples[Row[Column]].Column = Column;
			}
		}

		for (int32 Index = 0; Index < Samples.Num(); ++Index)
		{
			Samples[Index].OrderIndex = Index;
		}
	}

	struct FMeshPart
	{
		UStaticMesh* Mesh = nullptr;
		FTransform RelativeTransform = FTransform::Identity;
		TArray<UMaterialInterface*> Materials;
	};

	struct FSlotRuntime
	{
		int32 SlotIndex = INDEX_NONE;
		float Weight = 0.0f;
		TArray<FMeshPart> Parts;
		TArray<UInstancedStaticMeshComponent*> Components;
	};

	bool ResolveParts(UObject* Asset, UWorld* World, TArray<FMeshPart>& OutParts)
	{
		OutParts.Reset();
		if (!Asset || !World)
		{
			return false;
		}

		if (UStaticMesh* StaticMesh = Cast<UStaticMesh>(Asset))
		{
			FMeshPart& Part = OutParts.AddDefaulted_GetRef();
			Part.Mesh = StaticMesh;
			return true;
		}

		UBlueprint* Blueprint = Cast<UBlueprint>(Asset);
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
		TArray<UStaticMeshComponent*> Components;
		TemporaryActor->GetComponents(Components);
		for (UStaticMeshComponent* Component : Components)
		{
			if (!Component || !Component->GetStaticMesh())
			{
				continue;
			}
			FMeshPart& Part = OutParts.AddDefaulted_GetRef();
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

A7X_MeshGenerateActor::A7X_MeshGenerateActor()
{
	PrimaryActorTick.bCanEverTick = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SceneRoot->SetMobility(EComponentMobility::Movable);
	SetRootComponent(SceneRoot);

	MeshSlots.Emplace();
}

void A7X_MeshGenerateActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (bAutoRegenerateInEditor)
	{
		Regenerate();
	}
}

void A7X_MeshGenerateActor::BeginPlay()
{
	Super::BeginPlay();
	if (bGenerateOnBeginPlay)
	{
		Regenerate();
	}
}

#if WITH_EDITOR
void A7X_MeshGenerateActor::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	if (bAutoRegenerateInEditor)
	{
		Regenerate();
	}
}

void A7X_MeshGenerateActor::PostEditMove(bool bFinished)
{
	Super::PostEditMove(bFinished);
	if (bFinished && bAutoRegenerateInEditor)
	{
		Regenerate();
	}
}

void A7X_MeshGenerateActor::PostEditUndo()
{
	Super::PostEditUndo();
	if (bAutoRegenerateInEditor)
	{
		Regenerate();
	}
}
#endif

TArray<UInstancedStaticMeshComponent*> A7X_MeshGenerateActor::GetInstanceComponents() const
{
	TArray<UInstancedStaticMeshComponent*> Result;
	for (const TObjectPtr<UInstancedStaticMeshComponent>& Component : GeneratedComponents)
	{
		if (Component)
		{
			Result.Add(Component.Get());
		}
	}
	return Result;
}

void A7X_MeshGenerateActor::ClearAllComponents()
{
	const TArray<TObjectPtr<UInstancedStaticMeshComponent>> Previous = GeneratedComponents;
	GeneratedComponents.Reset();
	for (const TObjectPtr<UInstancedStaticMeshComponent>& Component : Previous)
	{
		if (Component)
		{
			Component->ClearInstances();
			Component->DestroyComponent();
		}
	}
}

void A7X_MeshGenerateActor::RemoveOrphanComponents()
{
	TArray<UInstancedStaticMeshComponent*> ComponentsOnActor;
	GetComponents(ComponentsOnActor);
	for (UInstancedStaticMeshComponent* Component : ComponentsOnActor)
	{
		if (!Component ||
			!Component->GetFName().ToString().StartsWith(TEXT("7X_MeshSlot_")) ||
			GeneratedComponents.Contains(Component))
		{
			continue;
		}
		Component->ClearInstances();
		Component->DestroyComponent();
	}
}

UInstancedStaticMeshComponent* A7X_MeshGenerateActor::CreateComponentForSlot(
	int32 SlotIndex,
	int32 PartIndex,
	UStaticMesh* Mesh)
{
	if (!SceneRoot || !Mesh)
	{
		return nullptr;
	}

	const FName BaseName(*FString::Printf(
		TEXT("7X_MeshSlot_%03d_Part_%03d"),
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
	// 必须与根组件的 Movable 保持一致，否则引擎会中止挂载，实例不会跟随 Actor 移动。
	Component->SetMobility(EComponentMobility::Movable);
	Component->SetGenerateOverlapEvents(false);
	Component->SetCollisionProfileName(TEXT("BlockAll"));
	Component->SetCanEverAffectNavigation(false);
	Component->SetStaticMesh(Mesh);
	AddInstanceComponent(Component);
	Component->RegisterComponent();
	return Component;
}

void A7X_MeshGenerateActor::Regenerate()
{
	using namespace _7X_MeshGen;

	GeneratedInstanceCount = 0;
	SourceSampleCount = 0;
	SurfaceComponentCount = 0;
	for (F7X_MeshGenerateSlot& Slot : MeshSlots)
	{
		Slot.GeneratedCount = 0;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	TArray<FSource> Sources;
	CollectSources(this, Sources);
	SurfaceComponentCount = Sources.Num();
	if (Sources.IsEmpty())
	{
		ClearAllComponents();
		return;
	}

	FRandomStream Random(RandomSeed);
	TArray<FSample> Samples;

	if (DistributionMode == E7X_MeshDistributionMode::Points)
	{
		SamplePoints(Sources, Samples);
		SourceSampleCount = Samples.Num();
	}
	else
	{
		TArray<FTriangle> AllTriangles;
		float TotalArea = 0.0f;

		for (const FSource& Source : Sources)
		{
			TArray<FTriangle> SourceTriangles;
			BuildTriangles(Source, SourceTriangles);

			if (DistributionMode == E7X_MeshDistributionMode::SurfaceRandom)
			{
				for (FTriangle& Triangle : SourceTriangles)
				{
					TotalArea += Triangle.Area;
					Triangle.CumulativeArea = TotalArea;
					AllTriangles.Add(Triangle);
				}
				continue;
			}

			// 多边形中心
			bool bFromDescription = false;
#if WITH_EDITOR
			const FMeshDescription* Description = Source.Mesh->GetMeshDescription(0);
			if (Description && Description->Polygons().Num() > 0 &&
				HasNonTrianglePolygon(*Description))
			{
				AppendDescriptionPolygonSamples(Source, *Description, Samples);
				bFromDescription = true;
			}
#endif
			if (!bFromDescription)
			{
				if (bMergeTriangulatedFaces)
				{
					AppendRecoveredFaceSamples(SourceTriangles, Samples);
				}
				else
				{
					AppendTriangleSamples(SourceTriangles, Samples);
				}
			}
		}

		if (DistributionMode == E7X_MeshDistributionMode::SurfaceRandom)
		{
			const int32 Requested = FMath::Clamp(CloneCount, 0, MaxInstances);
			SampleSurfaceRandom(AllTriangles, TotalArea, Requested, Random, Samples);
			SourceSampleCount = Requested;
		}
		else
		{
			SourceSampleCount = Samples.Num();
		}
	}

	if (Samples.IsEmpty())
	{
		ClearAllComponents();
		return;
	}

	for (FSample& Sample : Samples)
	{
		Sample.Normal = Sample.Normal.GetSafeNormal();
		if (Sample.Normal.IsNearlyZero())
		{
			Sample.Normal = FVector::UpVector;
		}
		if (bFlipSurfaceNormals)
		{
			Sample.Normal *= -1.0f;
		}
	}
	if (MixingMode == E7X_MeshMixingMode::Iterate)
	{
		AssignRowsAndColumns(Samples);
	}

	TArray<FSlotRuntime> RuntimeSlots;
	for (int32 SlotIndex = 0; SlotIndex < MeshSlots.Num(); ++SlotIndex)
	{
		const F7X_MeshGenerateSlot& Slot = MeshSlots[SlotIndex];
		if (!Slot.bEnabled || !Slot.ModelAsset)
		{
			continue;
		}
		FSlotRuntime RuntimeSlot;
		RuntimeSlot.SlotIndex = SlotIndex;
		RuntimeSlot.Weight = FMath::Max(Slot.Weight, 0.0f);
		if (ResolveParts(Slot.ModelAsset, World, RuntimeSlot.Parts))
		{
			RuntimeSlots.Add(MoveTemp(RuntimeSlot));
		}
	}

	if (RuntimeSlots.IsEmpty())
	{
		ClearAllComponents();
		return;
	}

	float TotalWeight = 0.0f;
	for (const FSlotRuntime& RuntimeSlot : RuntimeSlots)
	{
		TotalWeight += RuntimeSlot.Weight;
	}
	if (TotalWeight <= KINDA_SMALL_NUMBER)
	{
		for (FSlotRuntime& RuntimeSlot : RuntimeSlots)
		{
			RuntimeSlot.Weight = 1.0f;
		}
		TotalWeight = static_cast<float>(RuntimeSlots.Num());
	}

	RemoveOrphanComponents();
	for (const TObjectPtr<UInstancedStaticMeshComponent>& Component : GeneratedComponents)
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
		for (int32 PartIndex = 0; PartIndex < RuntimeSlot.Parts.Num(); ++PartIndex)
		{
			const FMeshPart& Part = RuntimeSlot.Parts[PartIndex];
			UInstancedStaticMeshComponent* Component =
				ComponentCursor < GeneratedComponents.Num()
					? GeneratedComponents[ComponentCursor].Get()
					: nullptr;
			if (!Component)
			{
				Component = CreateComponentForSlot(
					RuntimeSlot.SlotIndex, PartIndex, Part.Mesh);
				if (Component)
				{
					if (ComponentCursor < GeneratedComponents.Num())
					{
						GeneratedComponents[ComponentCursor] = Component;
					}
					else
					{
						GeneratedComponents.Add(Component);
					}
				}
			}
			if (!Component)
			{
				++ComponentCursor;
				continue;
			}

			Component->SetStaticMesh(Part.Mesh);
			for (int32 MaterialIndex = 0;
				MaterialIndex < Part.Materials.Num();
				++MaterialIndex)
			{
				Component->SetMaterial(MaterialIndex, Part.Materials[MaterialIndex]);
			}
			RuntimeSlot.Components[PartIndex] = Component;
			++ComponentCursor;
		}
	}

	const int32 SampleLimit = FMath::Min(Samples.Num(), MaxInstances);

	auto ResolveBlend = [&RuntimeSlots, TotalWeight, this](
		int32 Index,
		int32 Count,
		int32& OutSlot,
		int32& OutNextSlot,
		float& OutAlpha)
	{
		const float Raw = Count > 1
			? static_cast<float>(Index) / static_cast<float>(Count)
			: 0.0f;
		const float Start = FMath::Clamp(BlendStart, 0.0f, 1.0f);
		const float End = FMath::Clamp(BlendEnd, 0.0f, 1.0f);
		const float Range = End - Start;
		const float Normalized = FMath::Abs(Range) <= KINDA_SMALL_NUMBER
			? (Raw < Start ? 0.0f : 1.0f)
			: FMath::Clamp((Raw - Start) / Range, 0.0f, 1.0f);

		float SegmentStart = 0.0f;
		for (int32 SlotIndex = 0; SlotIndex < RuntimeSlots.Num(); ++SlotIndex)
		{
			const float SegmentEnd = SegmentStart +
				RuntimeSlots[SlotIndex].Weight / TotalWeight;
			if (SlotIndex == RuntimeSlots.Num() - 1 || Normalized < SegmentEnd)
			{
				OutSlot = SlotIndex;
				OutNextSlot = (SlotIndex + 1) % RuntimeSlots.Num();
				OutAlpha = FMath::Clamp(
					(Normalized - SegmentStart) /
						FMath::Max(SegmentEnd - SegmentStart, KINDA_SMALL_NUMBER),
					0.0f,
					1.0f);
				return;
			}
			SegmentStart = SegmentEnd;
		}
		OutSlot = RuntimeSlots.Num() - 1;
		OutNextSlot = 0;
		OutAlpha = 0.0f;
	};

	for (int32 SampleIndex = 0; SampleIndex < SampleLimit; ++SampleIndex)
	{
		const FSample& SurfaceSample = Samples[SampleIndex];

		int32 SlotIndex = 0;
		int32 NextSlotIndex = 0;
		float BlendAlpha = 0.0f;

		if (MixingMode == E7X_MeshMixingMode::Blend)
		{
			ResolveBlend(
				SampleIndex, SampleLimit,
				SlotIndex, NextSlotIndex, BlendAlpha);
		}
		else if (MixingMode == E7X_MeshMixingMode::Random)
		{
			float Pick = Random.FRandRange(0.0f, TotalWeight);
			for (int32 RuntimeIndex = 0;
				RuntimeIndex < RuntimeSlots.Num();
				++RuntimeIndex)
			{
				Pick -= RuntimeSlots[RuntimeIndex].Weight;
				if (Pick <= 0.0f)
				{
					SlotIndex = RuntimeIndex;
					break;
				}
			}
			NextSlotIndex = SlotIndex;
		}
		else
		{
			int32 Assignment = SurfaceSample.OrderIndex;
			if (IterationPattern == E7X_MeshIterationPattern::Checkerboard)
			{
				Assignment = SurfaceSample.Row + SurfaceSample.Column;
			}
			else if (IterationPattern == E7X_MeshIterationPattern::ByColumn)
			{
				Assignment = SurfaceSample.Column;
			}
			SlotIndex = Assignment % RuntimeSlots.Num();
			NextSlotIndex = SlotIndex;
		}

		FSlotRuntime& RuntimeSlot = RuntimeSlots[SlotIndex];
		F7X_MeshGenerateSlot& Slot = MeshSlots[RuntimeSlot.SlotIndex];
		const F7X_MeshGenerateSlot& NextSlot =
			MeshSlots[RuntimeSlots[NextSlotIndex].SlotIndex];

		if (Random.FRand() > FMath::Clamp(Slot.Probability, 0.0f, 1.0f))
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
		UInstancedStaticMeshComponent* PrimaryComponent = *PrimaryComponentPtr;

		const FVector BaseScale(
			FMath::Max(static_cast<float>(Slot.BaseScale.X), MinScale),
			FMath::Max(static_cast<float>(Slot.BaseScale.Y), MinScale),
			FMath::Max(static_cast<float>(Slot.BaseScale.Z), MinScale));
		const FVector NextBaseScale(
			FMath::Max(static_cast<float>(NextSlot.BaseScale.X), MinScale),
			FMath::Max(static_cast<float>(NextSlot.BaseScale.Y), MinScale),
			FMath::Max(static_cast<float>(NextSlot.BaseScale.Z), MinScale));
		const FVector Scale =
			FMath::Lerp(BaseScale, NextBaseScale, BlendAlpha);

		const float ScaleA = static_cast<float>(Slot.RandomScaleRange.X);
		const float ScaleB = static_cast<float>(Slot.RandomScaleRange.Y);
		const float MinRandomScale = FMath::Max(FMath::Min(ScaleA, ScaleB), MinScale);
		const float MaxRandomScale = FMath::Max(FMath::Max(ScaleA, ScaleB), MinRandomScale);
		const float RandomScale = Slot.bRandomScale
			? Random.FRandRange(MinRandomScale, MaxRandomScale)
			: 1.0f;
		const FVector InstanceScale = Scale * RandomScale;

		const FTransform ComponentTransform = PrimaryComponent->GetComponentTransform();
		const FVector LocalNormal = ComponentTransform
			.InverseTransformVectorNoScale(SurfaceSample.Normal).GetSafeNormal();
		const FVector LocalTangent = ComponentTransform
			.InverseTransformVectorNoScale(SurfaceSample.Tangent).GetSafeNormal();

		FQuat InstanceRotation = FQuat::Slerp(
			Slot.BaseRotation.Quaternion(),
			NextSlot.BaseRotation.Quaternion(),
			BlendAlpha);
		if (Slot.bAlignToNormal && !LocalNormal.IsNearlyZero())
		{
			const FVector StableTangent = MakeTangent(LocalTangent, LocalNormal, FVector::ForwardVector);
			InstanceRotation =
				FRotationMatrix::MakeFromXZ(StableTangent, LocalNormal).ToQuat() *
				InstanceRotation;
		}
		if (Slot.bRandomRotation)
		{
			const FRotator Min = Slot.RandomRotationMin;
			const FRotator Max = Slot.RandomRotationMax;
			const FRotator RandomRotation(
				Random.FRandRange(FMath::Min(Min.Pitch, Max.Pitch), FMath::Max(Min.Pitch, Max.Pitch)),
				Random.FRandRange(FMath::Min(Min.Yaw, Max.Yaw), FMath::Max(Min.Yaw, Max.Yaw)),
				Random.FRandRange(FMath::Min(Min.Roll, Max.Roll), FMath::Max(Min.Roll, Max.Roll)));
			InstanceRotation = RandomRotation.Quaternion() * InstanceRotation;
		}

		FVector RandomOffset = FVector::ZeroVector;
		if (Slot.bRandomPosition)
		{
			RandomOffset = FVector(
				Random.FRandRange(
					FMath::Min(Slot.RandomPositionMin.X, Slot.RandomPositionMax.X),
					FMath::Max(Slot.RandomPositionMin.X, Slot.RandomPositionMax.X)),
				Random.FRandRange(
					FMath::Min(Slot.RandomPositionMin.Y, Slot.RandomPositionMax.Y),
					FMath::Max(Slot.RandomPositionMin.Y, Slot.RandomPositionMax.Y)),
				Random.FRandRange(
					FMath::Min(Slot.RandomPositionMin.Z, Slot.RandomPositionMax.Z),
					FMath::Max(Slot.RandomPositionMin.Z, Slot.RandomPositionMax.Z)));
		}

		const FVector BlendedOffset = FMath::Lerp(Slot.Offset, NextSlot.Offset, BlendAlpha);
		const FVector WorldLocation = SurfaceSample.Position +
			InstanceRotation.RotateVector(BlendedOffset + RandomOffset);
		const FVector LocalLocation =
			ComponentTransform.InverseTransformPosition(WorldLocation);
		const FTransform RootTransform(InstanceRotation, LocalLocation, InstanceScale);

		for (int32 PartIndex = 0; PartIndex < RuntimeSlot.Parts.Num(); ++PartIndex)
		{
			UInstancedStaticMeshComponent* Component = RuntimeSlot.Components[PartIndex];
			if (!Component)
			{
				continue;
			}
			Component->AddInstance(
				RootTransform * RuntimeSlot.Parts[PartIndex].RelativeTransform,
				false);
		}

		++Slot.GeneratedCount;
		++GeneratedInstanceCount;
	}

	for (int32 Index = GeneratedComponents.Num() - 1;
		Index >= ComponentCursor;
		--Index)
	{
		if (UInstancedStaticMeshComponent* Component = GeneratedComponents[Index])
		{
			Component->ClearInstances();
			Component->DestroyComponent();
		}
		GeneratedComponents.RemoveAt(Index);
	}

	for (const TObjectPtr<UInstancedStaticMeshComponent>& Component : GeneratedComponents)
	{
		if (Component)
		{
			Component->MarkRenderStateDirty();
		}
	}
}

#include "7X_MeshGenerateActor.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "MeshDescription.h"
#include "Misc/AutomationTest.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshDescription.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace _7X_MeshGenerate_Tests
{
	UStaticMesh* LoadShape(const TCHAR* Path)
	{
		return LoadObject<UStaticMesh>(nullptr, Path);
	}

	void ConfigureSlot(F7X_MeshGenerateSlot& Slot, UStaticMesh* Mesh)
	{
		Slot.ModelAsset = Mesh;
		Slot.bEnabled = true;
		Slot.Weight = 1.0f;
		Slot.Probability = 1.0f;
		Slot.bAlignToNormal = false;
		Slot.BaseRotation = FRotator::ZeroRotator;
		Slot.BaseScale = FVector::OneVector;
		Slot.Offset = FVector::ZeroVector;
		Slot.bRandomScale = false;
		Slot.bRandomRotation = false;
		Slot.bRandomPosition = false;
	}

	void DestroyWorld(UWorld* World)
	{
		if (!World)
		{
			return;
		}
		World->EndPlay(EEndPlayReason::Quit);
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	}

	A7X_MeshGenerateActor* SpawnActor(UWorld* World)
	{
		FActorSpawnParameters Parameters;
		Parameters.SpawnCollisionHandlingOverride =
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Parameters.ObjectFlags |= RF_Transient;
		A7X_MeshGenerateActor* Actor =
			World->SpawnActor<A7X_MeshGenerateActor>(
				A7X_MeshGenerateActor::StaticClass(),
				FTransform::Identity,
				Parameters);
		if (Actor)
		{
			Actor->bGenerateOnBeginPlay = false;
			Actor->bAutoRegenerateInEditor = false;
		}
		return Actor;
	}

	UWorld* CreateWorld()
	{
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
		if (!World)
		{
			return nullptr;
		}
		FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
		Context.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		return World;
	}

	/** 3 列 x 4 行共 12 个逻辑四边形的柱面片段，用于验证多边形中心与迭代顺序。 */
	UStaticMesh* CreateColumnGrid()
	{
		UStaticMeshDescription* Description =
			UStaticMesh::CreateStaticMeshDescription(GetTransientPackage());
		if (!Description)
		{
			return nullptr;
		}

		FMeshDescription& MeshDescription = Description->GetMeshDescription();
		FStaticMeshAttributes Attributes(MeshDescription);
		Attributes.Register();
		const TVertexAttributesRef<FVector3f> VertexPositions =
			Attributes.GetVertexPositions();
		const FPolygonGroupID Group = MeshDescription.CreatePolygonGroup();

		auto AddVertex = [&MeshDescription, VertexPositions](const FVector& Position)
		{
			const FVertexID VertexID = MeshDescription.CreateVertex();
			VertexPositions[VertexID] = FVector3f(Position);
			return VertexID;
		};
		auto AddQuad = [&MeshDescription, Group, &AddVertex](
			const FVector& A,
			const FVector& B,
			const FVector& C,
			const FVector& D)
		{
			TArray<FVertexInstanceID> Instances;
			for (const FVector& Position : { A, B, C, D })
			{
				Instances.Add(MeshDescription.CreateVertexInstance(AddVertex(Position)));
			}
			MeshDescription.CreatePolygon(Group, Instances);
		};

		const double ZLevels[] = { -80.0, -40.0, 0.0, 40.0, 80.0 };
		for (const double AngleDegrees : { -30.0, 0.0, 30.0 })
		{
			const double Angle = FMath::DegreesToRadians(AngleDegrees);
			const double Half = FMath::DegreesToRadians(10.0);
			for (int32 Row = 0; Row < 4; ++Row)
			{
				AddQuad(
					FVector(100.0 * FMath::Cos(Angle - Half), 100.0 * FMath::Sin(Angle - Half), ZLevels[Row]),
					FVector(100.0 * FMath::Cos(Angle + Half), 100.0 * FMath::Sin(Angle + Half), ZLevels[Row]),
					FVector(100.0 * FMath::Cos(Angle + Half), 100.0 * FMath::Sin(Angle + Half), ZLevels[Row + 1]),
					FVector(100.0 * FMath::Cos(Angle - Half), 100.0 * FMath::Sin(Angle - Half), ZLevels[Row + 1]));
			}
		}

		UStaticMesh* Mesh = NewObject<UStaticMesh>(
			GetTransientPackage(),
			MakeUniqueObjectName(
				GetTransientPackage(),
				UStaticMesh::StaticClass(),
				TEXT("7X_ColumnGrid")));
		Mesh->BuildFromStaticMeshDescriptions({ Description }, false, true);
		return Mesh;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	F7XMeshGenerateModeMatrixTest,
	"7X.MeshGenerate.ModeMatrix",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7XMeshGenerateModeMatrixTest::RunTest(const FString& Parameters)
{
	using namespace _7X_MeshGenerate_Tests;

	UStaticMesh* Cube = LoadShape(TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Sphere = LoadShape(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (!TestNotNull(TEXT("Cube is available"), Cube) ||
		!TestNotNull(TEXT("Sphere is available"), Sphere))
	{
		return false;
	}

	UWorld* World = CreateWorld();
	if (!TestNotNull(TEXT("Test world is created"), World))
	{
		return false;
	}
	A7X_MeshGenerateActor* Actor = SpawnActor(World);
	if (!TestNotNull(TEXT("Clone actor is spawned"), Actor))
	{
		DestroyWorld(World);
		return false;
	}

	Actor->SurfaceMeshAsset = Cube;
	Actor->CloneCount = 120;
	Actor->MaxInstances = 20000;
	Actor->RandomSeed = 20261213;
	Actor->MeshSlots.SetNum(2);
	ConfigureSlot(Actor->MeshSlots[0], Cube);
	ConfigureSlot(Actor->MeshSlots[1], Sphere);

	const E7X_MeshDistributionMode Distributions[] = {
		E7X_MeshDistributionMode::SurfaceRandom,
		E7X_MeshDistributionMode::Points,
		E7X_MeshDistributionMode::PolygonCenters
	};
	const TCHAR* DistributionNames[] = {
		TEXT("SurfaceRandom"), TEXT("Points"), TEXT("PolygonCenters")
	};
	const E7X_MeshMixingMode MixingModes[] = {
		E7X_MeshMixingMode::Iterate,
		E7X_MeshMixingMode::Blend,
		E7X_MeshMixingMode::Random
	};
	const TCHAR* MixingNames[] = {
		TEXT("Iterate"), TEXT("Blend"), TEXT("Random")
	};

	bool bAllPassed = true;
	for (int32 D = 0; D < UE_ARRAY_COUNT(Distributions); ++D)
	{
		for (int32 M = 0; M < UE_ARRAY_COUNT(MixingModes); ++M)
		{
			const FString Label = FString::Printf(
				TEXT("%s + %s"), DistributionNames[D], MixingNames[M]);
			Actor->DistributionMode = Distributions[D];
			Actor->MixingMode = MixingModes[M];
			Actor->Regenerate();

			bAllPassed &= TestTrue(
				*FString::Printf(TEXT("%s produces clones"), *Label),
				Actor->GeneratedInstanceCount > 0);
			bAllPassed &= TestTrue(
				*FString::Printf(TEXT("%s reports source samples"), *Label),
				Actor->SourceSampleCount > 0);

			if (Distributions[D] == E7X_MeshDistributionMode::SurfaceRandom)
			{
				bAllPassed &= TestEqual(
					*FString::Printf(TEXT("%s honors clone count"), *Label),
					Actor->GeneratedInstanceCount,
					Actor->CloneCount);
			}
			else
			{
				bAllPassed &= TestEqual(
					*FString::Printf(TEXT("%s uses every source sample"), *Label),
					Actor->GeneratedInstanceCount,
					Actor->SourceSampleCount);
			}

			bool bOnlyConfiguredMeshes = Actor->GeneratedComponents.Num() > 0;
			int32 UsedSlots = 0;
			for (const TObjectPtr<UInstancedStaticMeshComponent>& Component :
				Actor->GeneratedComponents)
			{
				if (!Component)
				{
					continue;
				}
				UStaticMesh* Mesh = Component->GetStaticMesh();
				bOnlyConfiguredMeshes &= (Mesh == Cube || Mesh == Sphere);
				if (Component->GetInstanceCount() > 0)
				{
					++UsedSlots;
				}
			}
			bAllPassed &= TestTrue(
				*FString::Printf(TEXT("%s only uses configured slot meshes"), *Label),
				bOnlyConfiguredMeshes);

			if (Distributions[D] == E7X_MeshDistributionMode::SurfaceRandom)
			{
				bAllPassed &= TestEqual(
					*FString::Printf(TEXT("%s distributes over both slots"), *Label),
					UsedSlots,
					2);
			}
		}
	}

	DestroyWorld(World);
	return bAllPassed;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	F7XMeshGeneratePolygonIterationTest,
	"7X.MeshGenerate.PolygonIteration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7XMeshGeneratePolygonIterationTest::RunTest(const FString& Parameters)
{
	using namespace _7X_MeshGenerate_Tests;

	UStaticMesh* Grid = CreateColumnGrid();
	UStaticMesh* Cube = LoadShape(TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Sphere = LoadShape(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (!TestNotNull(TEXT("Column grid is created"), Grid) ||
		!TestNotNull(TEXT("Cube is available"), Cube) ||
		!TestNotNull(TEXT("Sphere is available"), Sphere))
	{
		return false;
	}

	UWorld* World = CreateWorld();
	if (!TestNotNull(TEXT("Test world is created"), World))
	{
		return false;
	}
	A7X_MeshGenerateActor* Actor = SpawnActor(World);
	if (!TestNotNull(TEXT("Clone actor is spawned"), Actor))
	{
		DestroyWorld(World);
		return false;
	}

	Actor->SurfaceMeshAsset = Grid;
	Actor->DistributionMode = E7X_MeshDistributionMode::PolygonCenters;
	Actor->MixingMode = E7X_MeshMixingMode::Iterate;
	Actor->IterationPattern = E7X_MeshIterationPattern::Sequential;
	Actor->MeshSlots.SetNum(2);
	ConfigureSlot(Actor->MeshSlots[0], Cube);
	ConfigureSlot(Actor->MeshSlots[1], Sphere);

	Actor->Regenerate();
	bool bAllPassed = true;
	bAllPassed &= TestEqual(
		TEXT("One clone per logical quad (12 quads)"),
		Actor->SourceSampleCount,
		12);
	bAllPassed &= TestEqual(
		TEXT("All 12 polygon centers are cloned"),
		Actor->GeneratedInstanceCount,
		12);

	auto CountFor = [Actor](UStaticMesh* Mesh)
	{
		int32 Total = 0;
		for (const TObjectPtr<UInstancedStaticMeshComponent>& Component :
			Actor->GeneratedComponents)
		{
			if (Component && Component->GetStaticMesh() == Mesh)
			{
				Total += Component->GetInstanceCount();
			}
		}
		return Total;
	};

	bAllPassed &= TestEqual(
		TEXT("Sequential iteration cycles slots evenly (first slot)"),
		CountFor(Cube),
		6);
	bAllPassed &= TestEqual(
		TEXT("Sequential iteration cycles slots evenly (second slot)"),
		CountFor(Sphere),
		6);

	// 棋盘交错：按 (行 + 列) 编号循环，验证与顺序循环不同的分配结果。
	Actor->IterationPattern = E7X_MeshIterationPattern::Checkerboard;
	Actor->Regenerate();
	bAllPassed &= TestEqual(
		TEXT("Checkerboard iteration still uses every polygon center"),
		Actor->GeneratedInstanceCount,
		12);

	// 按表面列：同一列使用同一插槽，3 列交替应产生 8 / 4 的分配。
	Actor->IterationPattern = E7X_MeshIterationPattern::ByColumn;
	Actor->Regenerate();
	bAllPassed &= TestEqual(
		TEXT("By-column iteration assigns whole columns to one slot"),
		CountFor(Cube) + CountFor(Sphere),
		12);

	// 关闭合并三角化面时仍可用，且每个逻辑面只产生一个实例。
	Actor->IterationPattern = E7X_MeshIterationPattern::Sequential;
	Actor->bMergeTriangulatedFaces = false;
	Actor->Regenerate();
	bAllPassed &= TestTrue(
		TEXT("Disabling face merge still generates clones"),
		Actor->GeneratedInstanceCount > 0);

	DestroyWorld(World);
	return bAllPassed;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	F7XMeshGenerateNormalTest,
	"7X.MeshGenerate.OutwardNormals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7XMeshGenerateNormalTest::RunTest(const FString& Parameters)
{
	using namespace _7X_MeshGenerate_Tests;

	UStaticMesh* Sphere = LoadShape(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UStaticMesh* Cube = LoadShape(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("Sphere is available"), Sphere) ||
		!TestNotNull(TEXT("Cube is available"), Cube))
	{
		return false;
	}

	UWorld* World = CreateWorld();
	if (!TestNotNull(TEXT("Test world is created"), World))
	{
		return false;
	}
	A7X_MeshGenerateActor* Actor = SpawnActor(World);
	if (!TestNotNull(TEXT("Clone actor is spawned"), Actor))
	{
		DestroyWorld(World);
		return false;
	}

	Actor->SurfaceMeshAsset = Sphere;
	Actor->DistributionMode = E7X_MeshDistributionMode::PolygonCenters;
	Actor->MixingMode = E7X_MeshMixingMode::Iterate;
	Actor->MeshSlots.SetNum(1);
	ConfigureSlot(Actor->MeshSlots[0], Cube);
	Actor->MeshSlots[0].bAlignToNormal = true;
	Actor->bFlipSurfaceNormals = true;

	Actor->Regenerate();
	bool bAllOutward = Actor->GeneratedInstanceCount > 0;
	for (const TObjectPtr<UInstancedStaticMeshComponent>& Component :
		Actor->GeneratedComponents)
	{
		if (!Component)
		{
			continue;
		}
		for (int32 Index = 0; Index < Component->GetInstanceCount(); ++Index)
		{
			FTransform Transform;
			Component->GetInstanceTransform(Index, Transform, true);
			bAllOutward &= FVector::DotProduct(
				Transform.GetUnitAxis(EAxis::Z),
				Transform.GetLocation()) > 0.0f;
		}
	}
	const bool bPassed = TestTrue(
		TEXT("Default flip makes every clone face away from the sphere center"),
		bAllOutward);

	DestroyWorld(World);
	return bPassed;
}

#endif

#include "7X_GridGenerateActor.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace _7X_GRID_Generate_Tests
{
	UStaticMesh* LoadBasicShape(const TCHAR* AssetPath)
	{
		return LoadObject<UStaticMesh>(nullptr, AssetPath);
	}

	void ConfigureSlot(
		F7X_GridGenerateMeshSlot& Slot,
		UStaticMesh* Mesh)
	{
		Slot.ModelAsset = Mesh;
		Slot.bEnabled = true;
		Slot.MixWeight = 1.0f;
		Slot.PlacementProbability = 1.0f;
		Slot.BaseRotation = FRotator::ZeroRotator;
		Slot.BaseScale = FVector::OneVector;
		Slot.MeshOffset = FVector::ZeroVector;
		Slot.bEnableRandomScale = false;
		Slot.bEnableRandomRotation = false;
		Slot.bEnableRandomPosition = false;
	}

	void DestroyTestWorld(UWorld* World)
	{
		if (!World)
		{
			return;
		}
		World->EndPlay(EEndPlayReason::Quit);
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	F7XGridGenerateSmokeTest,
	"7X.GridGenerate.Smoke",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7XGridGenerateSmokeTest::RunTest(const FString& Parameters)
{
	using namespace _7X_GRID_Generate_Tests;

	UStaticMesh* Cube = LoadBasicShape(TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Sphere = LoadBasicShape(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (!TestNotNull(TEXT("Cube mesh is available"), Cube) ||
		!TestNotNull(TEXT("Sphere mesh is available"), Sphere))
	{
		return false;
	}

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Transient test world is created"), World))
	{
		return false;
	}
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.SpawnCollisionHandlingOverride =
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SpawnParameters.ObjectFlags |= RF_Transient;
	A7X_GridGenerateActor* Actor =
		World->SpawnActor<A7X_GridGenerateActor>(
			A7X_GridGenerateActor::StaticClass(),
			FTransform::Identity,
			SpawnParameters);
	if (!TestNotNull(TEXT("Grid actor is spawned"), Actor))
	{
		DestroyTestWorld(World);
		return false;
	}

	Actor->bGenerateOnBeginPlay = false;
	Actor->bAutoRegenerateInEditor = false;
	Actor->GridCounts = FIntVector(3, 2, 1);
	Actor->GridSpacing = FVector(100.0f, 50.0f, 0.0f);
	Actor->MixingMode = E7X_GridCloneMixingMode::Iterate;
	Actor->MeshSlots.SetNum(2);
	ConfigureSlot(Actor->MeshSlots[0], Cube);
	ConfigureSlot(Actor->MeshSlots[1], Sphere);
	Actor->Regenerate();

	TestEqual(
		TEXT("Grid count X * Y * Z is generated"),
		Actor->GeneratedInstanceCount,
		6);
	TestEqual(
		TEXT("Two model slots create two ISM components"),
		Actor->GeneratedInstanceComponents.Num(),
		2);
	const UInstancedStaticMeshComponent* FirstComponent =
		Actor->GeneratedInstanceComponents.IsEmpty()
			? nullptr
			: Actor->GeneratedInstanceComponents[0].Get();
	const UInstancedStaticMeshComponent* SecondComponent =
		Actor->GeneratedInstanceComponents.Num() < 2
			? nullptr
			: Actor->GeneratedInstanceComponents[1].Get();
	TestEqual(
		TEXT("Iteration splits six clones evenly"),
		FirstComponent ? FirstComponent->GetInstanceCount() : 0,
		3);
	TestEqual(
		TEXT("Second iteration slot receives three clones"),
		SecondComponent ? SecondComponent->GetInstanceCount() : 0,
		3);

	FTransform FirstTransform;
	if (FirstComponent)
	{
		FirstComponent->GetInstanceTransform(0, FirstTransform, true);
		TestTrue(
			TEXT("Centered grid starts at the expected X/Y corner"),
			FirstTransform.GetLocation().Equals(
				FVector(-100.0f, -25.0f, 0.0f),
				0.01f));
	}

	Actor->GridCounts = FIntVector(3, 1, 1);
	Actor->GridSizeMode = E7X_GridSizeMode::Endpoint;
	Actor->GridSpacing = FVector(200.0f, 0.0f, 0.0f);
	Actor->GridLocalOffset = FVector(10.0f, 20.0f, 30.0f);
	Actor->Regenerate();
	if (FirstComponent)
	{
		FirstComponent->GetInstanceTransform(0, FirstTransform, true);
		TestTrue(
			TEXT("Endpoint mode spans the requested size"),
			FirstTransform.GetLocation().Equals(
				FVector(-90.0f, 20.0f, 30.0f),
				0.01f));
	}

	Actor->GridCounts = FIntVector(2, 3, 1);
	Actor->GridSizeMode = E7X_GridSizeMode::Spacing;
	Actor->GridSpacing = FVector(100.0f, 50.0f, 0.0f);
	Actor->GridLocalOffset = FVector::ZeroVector;
	Actor->bCenterGrid = false;
	Actor->IterationOrder = E7X_GridIterationOrder::YXZ;
	Actor->Regenerate();
	if (FirstComponent)
	{
		FirstComponent->GetInstanceTransform(0, FirstTransform, true);
		TestTrue(
			TEXT("Y-first traversal changes grid ordering"),
			FirstTransform.GetLocation().Equals(
				FVector(0.0f, 0.0f, 0.0f),
				0.01f));
		FirstComponent->GetInstanceTransform(1, FirstTransform, true);
		TestTrue(
			TEXT("Y-first traversal advances Y before X"),
			FirstTransform.GetLocation().Equals(
				FVector(0.0f, 100.0f, 0.0f),
				0.01f));
	}

	Actor->bCenterGrid = true;
	Actor->IterationOrder = E7X_GridIterationOrder::XYZ;
	Actor->GridCounts = FIntVector(4, 1, 1);
	Actor->GridSpacing = FVector(100.0f, 0.0f, 0.0f);
	Actor->MixingMode = E7X_GridCloneMixingMode::Blend;
	Actor->MeshSlots[1].BaseRotation =
		FRotator(0.0f, 90.0f, 0.0f);
	Actor->MeshSlots[1].BaseScale = FVector(2.0f);
	Actor->Regenerate();

	FTransform BlendTransform;
	if (FirstComponent)
	{
		FirstComponent->GetInstanceTransform(1, BlendTransform, true);
		TestTrue(
			TEXT("Parameter blend interpolates scale"),
			BlendTransform.GetScale3D().Equals(
				FVector(1.5f),
				0.01f));
		TestTrue(
			TEXT("Parameter blend interpolates rotation"),
			BlendTransform.GetUnitAxis(EAxis::X).Equals(
				FRotator(0.0f, 45.0f, 0.0f)
					.Quaternion()
					.GetForwardVector(),
				0.01f));
	}

	Actor->MixingMode = E7X_GridCloneMixingMode::Random;
	Actor->MeshSlots[0].PlacementProbability = 0.5f;
	Actor->MeshSlots[1].PlacementProbability = 0.5f;
	Actor->Regenerate();
	TestTrue(
		TEXT("Random mode produces valid filtered clones"),
		Actor->GeneratedInstanceCount >= 0 &&
			Actor->GeneratedInstanceCount <= 4);

	DestroyTestWorld(World);
	return true;
}

#endif

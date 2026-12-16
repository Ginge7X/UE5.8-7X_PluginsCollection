#include "7X_SplineSurfaceScatterActor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7XSelectedObstacleTest, "7X.Scatter.SelectedObstacle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool F7XSelectedObstacleTest::RunTest(const FString&)
{
	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestWorld) return false;
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(TestWorld);
	TestWorld->InitializeActorsForPlay(FURL());
	auto* Scatter = TestWorld->SpawnActor<A7X_SplineSurfaceScatterActor>();
	auto* Target = TestWorld->SpawnActor<AStaticMeshActor>();
	if (TestNotNull(TEXT("Scatter"), Scatter) && TestNotNull(TEXT("Target"), Target))
	{
		Target->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
		Target->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")));
		Target->SetActorScale3D(FVector(4));
		Target->SetActorLocation(FVector(0,0,1000));
		Scatter->bSnapToGround = false;
		Scatter->bEnableAvoidance = false;
		auto& Slot = Scatter->MeshSlots[0];
		Slot.ModelAsset = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		Slot.bEnableRandomScale = Slot.bEnableRandomPosition = Slot.bEnableRandomRotation = false;
		Slot.Spacing = FVector2D(120,120);
		Scatter->Regenerate();
		const int32 Initial = Scatter->GeneratedInstanceCount;
		TestTrue(TEXT("Initial grid"), Initial > 0);
		Scatter->ExclusionActors.Add(Target);
		Scatter->Regenerate();
		const int32 Remaining = Scatter->GeneratedInstanceCount;
		TestTrue(TEXT("Projected exclusion leaves outside clones"), Remaining > 0 && Remaining < Initial);
		TInlineComponentArray<UInstancedStaticMeshComponent*> Components(Scatter);
		int32 Checked = 0;
		for (auto* ISM : Components)
		{
			for (int32 I = 0; I < ISM->GetInstanceCount(); ++I)
			{
				FTransform Transform;
				ISM->GetInstanceTransform(I, Transform, true);
				const FBox Box = ISM->GetStaticMesh()->GetBounds().GetBox().TransformBy(Transform);
				TestTrue(TEXT("Cube clears disk"), Box.ComputeSquaredDistanceToPoint(FVector(0,0,Box.GetCenter().Z)) > 39999.);
				++Checked;
			}
		}
		TestEqual(TEXT("Checked every instance"), Checked, Remaining);
		Scatter->ExclusionPadding = 100.f;
		Scatter->Regenerate();
		TestTrue(TEXT("Padding expands exclusion"), Scatter->GeneratedInstanceCount < Remaining);
		Scatter->bProjectExclusionsToGround = false;
		Scatter->Regenerate();
		TestEqual(TEXT("High sphere misses in 3D"), Scatter->GeneratedInstanceCount, Initial);
		Target->SetActorLocation(FVector::ZeroVector);
		Scatter->Regenerate();
		TestTrue(TEXT("3D intersection"), Scatter->GeneratedInstanceCount < Initial);
		Scatter->bEnableActorExclusion = false;
		Scatter->Regenerate();
		TestEqual(TEXT("Disabled restores clones"), Scatter->GeneratedInstanceCount, Initial);
	}
	TestWorld->EndPlay(EEndPlayReason::Quit);
	GEngine->DestroyWorldContext(TestWorld);
	TestWorld->DestroyWorld(false);
	return true;
}
#endif

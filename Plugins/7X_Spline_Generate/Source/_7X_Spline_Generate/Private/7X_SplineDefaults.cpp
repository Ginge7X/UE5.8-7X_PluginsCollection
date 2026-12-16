#include "7X_SplineGenerateActor.h"
#include "Components/SplineComponent.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7XSplineDefaults, "7X.Spline.Defaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool F7XSplineDefaults::RunTest(const FString&)
{
	const auto* Actor = GetDefault<A7X_SplineGenerateActor>();
	const auto* Spline = Actor->GetCloneSpline();
	TestFalse(TEXT("Open"), Spline->IsClosedLoop());
	TestTrue(TEXT("Has length"), Spline->GetSplineLength() > 0);
	for (int32 I = 0; I < Spline->GetNumberOfSplinePoints(); ++I)
	{
		const FVector P = Spline->GetLocationAtSplinePoint(I, ESplineCoordinateSpace::Local);
		TestTrue(TEXT("Straight X"), P.Y == 0 && P.Z == 0 && Spline->GetSplinePointType(I) == ESplinePointType::Linear);
	}
	const F7X_SplineGenerateMeshSlot Slot;
	for (const auto& Item : {Slot, Actor->MeshSlots[0]})
		TestFalse(TEXT("Random transforms off"), Item.bEnableRandomScale || Item.bEnableRandomPosition || Item.bEnableRandomRotation);
	return true;
}
#endif

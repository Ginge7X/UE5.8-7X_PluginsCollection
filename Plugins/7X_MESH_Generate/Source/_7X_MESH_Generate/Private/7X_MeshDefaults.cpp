#include "7X_MeshGenerateActor.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(F7XMeshDefaults, "7X.MeshGenerate.Defaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool F7XMeshDefaults::RunTest(const FString&)
{
	const F7X_MeshGenerateSlot Slot;
	for (const auto& Item : {Slot, GetDefault<A7X_MeshGenerateActor>()->MeshSlots[0]})
		TestFalse(TEXT("Random transforms off"), Item.bRandomScale || Item.bRandomRotation || Item.bRandomPosition);
	return true;
}
#endif

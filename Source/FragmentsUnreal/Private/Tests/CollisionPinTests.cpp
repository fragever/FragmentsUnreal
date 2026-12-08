// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
#include "Misc/AutomationTest.h"
#include "Fragment/Fragment.h"
#include "Spatial/FragmentRegistrationManager.h"
#include "Spatial/FragmentCollisionCook.h"
#include "Engine/World.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS

// Once the importer frees a model's template CPU copies (r.Fragments.ReleaseTemplateCpuData), its collision cannot be
// cooked again from the meshes, so it pins the model's collision: the distance uncook must leave it alone.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFragmentCollisionPinFollowsRegistrationTest,
	"FragmentsUnreal.CollisionCook.PinFollowsTheRegistration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFragmentCollisionPinFollowsRegistrationTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Editor, /*bInformEngineOfWorld=*/false);
	if (!TestNotNull(TEXT("test world"), World)) { return false; }
	ON_SCOPE_EXIT { World->DestroyWorld(false); };

	const FString Guid = FGuid::NewGuid().ToString();
	auto MakeRoot = [World, &Guid]()
	{
		AFragment* Root = World->SpawnActor<AFragment>();
		Root->SetAsBucketRoot(true);
		Root->SetModelGuid(Guid);
		return Root;
	};

	UFragmentRegistrationManager* RegMgr = NewObject<UFragmentRegistrationManager>(GetTransientPackage());
	AFragment* First = MakeRoot();
	RegMgr->RegisterModel(First);

	TestFalse(TEXT("a fresh registration is not pinned"), RegMgr->IsModelCollisionPinned(Guid));
	TestTrue(TEXT("pinning a registered model succeeds"), RegMgr->PinModelCollision(Guid));
	TestTrue(TEXT("pinning sets it"), RegMgr->IsModelCollisionPinned(Guid));

	// Clearing a click promotion must not release the pin: the CPU copies are still gone.
	RegMgr->PromoteAllCellsForModel(Guid);
	RegMgr->ClearHotPromoteOverridesForModel(Guid);
	TestTrue(TEXT("clearing promotion overrides keeps the pin"), RegMgr->IsModelCollisionPinned(Guid));

	// A reimport builds new templates with their CPU copies, so its registration starts unpinned.
	RegMgr->UnregisterModel(First);
	RegMgr->RegisterModel(MakeRoot());
	TestFalse(TEXT("a reimported model's registration starts unpinned"), RegMgr->IsModelCollisionPinned(Guid));

	TestFalse(TEXT("pinning an unknown GUID fails"), RegMgr->PinModelCollision(TEXT("no-such-model")));
	TestFalse(TEXT("unknown GUID reads false"), RegMgr->IsModelCollisionPinned(TEXT("no-such-model")));
	return true;
}

// The uncook decision the registration update makes for a pinned model (it passes bPromoteOverride || bCollisionPinned):
// far away with the cooldown long over, collision stays.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFragmentCollisionPinnedNeverUncooksTest,
	"FragmentsUnreal.CollisionCook.PinnedNeverUncooks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFragmentCollisionPinnedNeverUncooksTest::RunTest(const FString& Parameters)
{
	using namespace UE::Fragments::CollisionCook;
	const float Pad = 1000.f;
	const bool bPromoteOverride = false;
	const bool bPinned = true;
	TestEqual(TEXT("pinned, far, no cooldown: none started"),
		NextUncookStep(bPromoteOverride || bPinned, 50000.f, Pad, 0.f, 300.f), EUncookStep::None);
	TestEqual(TEXT("pinned, far, cooldown long over: never uncooked"),
		NextUncookStep(bPromoteOverride || bPinned, 50000.f, Pad, 60.f, 300.f), EUncookStep::Cancel);
	TestEqual(TEXT("unpinned control, far, cooldown over: uncooked"),
		NextUncookStep(bPromoteOverride, 50000.f, Pad, 60.f, 300.f), EUncookStep::Uncook);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

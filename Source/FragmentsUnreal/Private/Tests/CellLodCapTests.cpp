// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
#include "Misc/AutomationTest.h"
#include "Components/StaticMeshComponent.h"
#include "ConvexVolume.h"
#include "Spatial/FragmentCellLodCombine.h"

#if WITH_DEV_AUTOMATION_TESTS

using UE::Fragments::CellLod::DecideTargetState;
using UE::Fragments::CellLod::FDecideRules;

// r.Fragments.LOD.CapAtLOD1: cells stay at LOD1 however close the camera comes; only a clicked
// (hot-promoted) cell goes to LOD0. r.Fragments.ShowAll: the caller stops frustum-testing, so a cell
// out of view is still drawn.

namespace
{
	constexpr float CapTestPromoteCm = 1500.0f;   // shell defaults
	constexpr float CapTestHysteresisCm = 500.0f;

	/** A 2 m cell centred at X, with a merged mesh ready unless bMerged is false. */
	FCellRegistrationData MakeCell(double X, bool bMerged = true)
	{
		FCellRegistrationData Cell;
		Cell.WorldBounds = FBox(FVector(X - 100.0, -100.0, -100.0), FVector(X + 100.0, 100.0, 100.0));
		Cell.LodState = ECellLodState::Merged_LOD1;
		if (bMerged)
		{
			Cell.MergedComponent = NewObject<UStaticMeshComponent>(GetTransientPackage());
		}
		return Cell;
	}

	/** Everything at X < 0 is in view, X > 0 is not. */
	FConvexVolume HalfSpaceFrustum()
	{
		TArray<FPlane, TInlineAllocator<6>> Planes;
		Planes.Add(FPlane(FVector(1.0, 0.0, 0.0), 0.0));
		return FConvexVolume(Planes);
	}

	ECellLodState Decide(const FCellRegistrationData& Cell, bool bDoFrustum, bool bCap)
	{
		FDecideRules Rules;
		Rules.bCapAtLOD1 = bCap;
		// Camera right next to the cell: well inside the promote distance.
		return DecideTargetState(Cell, Cell.WorldBounds.GetCenter() + FVector(0.0, 150.0, 0.0),
			HalfSpaceFrustum(), bDoFrustum, CapTestPromoteCm, CapTestHysteresisCm, Rules);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCellLodCapKeepsNearCellAtLod1,
	"FragmentsUnreal.Spatial.CellLodCap.NearCellStaysLod1",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCellLodCapKeepsNearCellAtLod1::RunTest(const FString& Parameters)
{
	const FCellRegistrationData Cell = MakeCell(-1000.0);
	TestTrue(TEXT("without the cap a near cell promotes to LOD0"),
		Decide(Cell, true, false) == ECellLodState::Active_LOD0);
	TestTrue(TEXT("with the cap the same cell stays LOD1"),
		Decide(Cell, true, true) == ECellLodState::Merged_LOD1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCellLodCapClickedCellPromotes,
	"FragmentsUnreal.Spatial.CellLodCap.ClickedCellStillPromotes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCellLodCapClickedCellPromotes::RunTest(const FString& Parameters)
{
	FCellRegistrationData Cell = MakeCell(-1000.0);
	Cell.HotPromoteOverride = true;
	TestTrue(TEXT("a clicked cell goes to LOD0 under the cap"),
		Decide(Cell, true, true) == ECellLodState::Active_LOD0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCellLodCapUnmergedCellPinned,
	"FragmentsUnreal.Spatial.CellLodCap.CellWithoutMergedMeshStaysLod0",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCellLodCapUnmergedCellPinned::RunTest(const FString& Parameters)
{
	// LOD0 is the only geometry such a cell has: capping it would draw nothing.
	const FCellRegistrationData Cell = MakeCell(-1000.0, false);
	TestTrue(TEXT("no merged mesh: LOD0 under the cap"),
		Decide(Cell, true, true) == ECellLodState::Active_LOD0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCellLodCapKeepsFloorFilter,
	"FragmentsUnreal.Spatial.CellLodCap.FloorFilterStillHides",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCellLodCapKeepsFloorFilter::RunTest(const FString& Parameters)
{
	FCellRegistrationData Cell = MakeCell(-1000.0);
	Cell.bFilterHidden = true;
	TestTrue(TEXT("a filtered-out floor stays hidden under the cap"),
		Decide(Cell, true, true) == ECellLodState::Skipped);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCellLodShowAllDrawsOutOfView,
	"FragmentsUnreal.Spatial.CellLodCap.NoFrustumTestDrawsCellsOutOfView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCellLodShowAllDrawsOutOfView::RunTest(const FString& Parameters)
{
	const FCellRegistrationData Cell = MakeCell(1000.0);
	TestTrue(TEXT("out of view with the frustum test: skipped"),
		Decide(Cell, true, true) == ECellLodState::Skipped);
	TestTrue(TEXT("out of view without it (ShowAll): drawn at LOD1"),
		Decide(Cell, false, true) == ECellLodState::Merged_LOD1);
	return true;
}

#endif

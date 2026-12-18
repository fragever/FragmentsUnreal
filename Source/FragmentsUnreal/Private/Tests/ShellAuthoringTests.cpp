// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
#include "Misc/AutomationTest.h"
#include "Spatial/FragmentShellAuthoring.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "Importer/FragmentModelWrapper.h"
#include "Utils/FragmentsUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace ShellAuthoringTestsPrivate
{
	// A single flat 100x100 quad in the XY plane, as one 4-point profile.
	FragmentShellAuthoring::FShellSource MakeQuadSource()
	{
		FragmentShellAuthoring::FShellSource Src;
		Src.Points = {
			FVector(0, 0, 0), FVector(100, 0, 0),
			FVector(100, 100, 0), FVector(0, 100, 0)
		};
		Src.Profiles.Add(TArray<int32>{ 0, 1, 2, 3 });
		return Src;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FShellAuthoringQuadTest,
	"FragmentsUnreal.ShellAuthoring.AuthorShellMeshDescription_TessellatesQuad",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FShellAuthoringQuadTest::RunTest(const FString& Parameters)
{
	using namespace ShellAuthoringTestsPrivate;

	const FragmentShellAuthoring::FShellSource Src = MakeQuadSource();
	FMeshDescription MD;
	TArray<FVector3f> CollisionPositions;
	TArray<uint32> CollisionIndices;

	const bool bOk = FragmentShellAuthoring::AuthorShellMeshDescription(
		Src, FColor(10, 20, 30, 255), MD, CollisionPositions, CollisionIndices);

	TestTrue(TEXT("authoring succeeded"), bOk);
	TestEqual(TEXT("quad tessellates to 2 triangles"), MD.Triangles().Num(), 2);
	TestEqual(TEXT("one polygon group"), MD.PolygonGroups().Num(), 1);
	TestEqual(TEXT("collision indices match triangles"), CollisionIndices.Num(), 6);
	TestEqual(TEXT("collision positions populated"), CollisionPositions.Num(), MD.Vertices().Num());

	// Normals must be computed (non-zero) and vertex color carried through.
	FStaticMeshAttributes Attributes(MD);
	TVertexInstanceAttributesConstRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
	TVertexInstanceAttributesConstRef<FVector4f> Colors = Attributes.GetVertexInstanceColors();
	bool bAllNormalsValid = MD.VertexInstances().Num() > 0;
	bool bAllColorsMatch = MD.VertexInstances().Num() > 0;
	const FVector4f Expected = FVector4f(FLinearColor(FColor(10, 20, 30, 255)));
	for (const FVertexInstanceID VIID : MD.VertexInstances().GetElementIDs())
	{
		if (Normals.Get(VIID).IsNearlyZero()) { bAllNormalsValid = false; }
		if (!Colors.Get(VIID).Equals(Expected, 0.001f)) { bAllColorsMatch = false; }
	}
	TestTrue(TEXT("normals computed"), bAllNormalsValid);
	TestTrue(TEXT("vertex colors carried"), bAllColorsMatch);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FShellAuthoringEmptySourceTest,
	"FragmentsUnreal.ShellAuthoring.AuthorShellMeshDescription_RejectsEmptySource",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FShellAuthoringEmptySourceTest::RunTest(const FString& Parameters)
{
	FragmentShellAuthoring::FShellSource Empty;
	FMeshDescription MD;
	TArray<FVector3f> CollisionPositions;
	TArray<uint32> CollisionIndices;

	TestFalse(TEXT("empty source rejected"),
		FragmentShellAuthoring::AuthorShellMeshDescription(
			Empty, FColor::White, MD, CollisionPositions, CollisionIndices));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FShellAuthoringUniqueNameTest,
	"FragmentsUnreal.ShellAuthoring.MakeUniqueShellAssetName_IsUnique",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FShellAuthoringUniqueNameTest::RunTest(const FString& Parameters)
{
	const FString A = FragmentShellAuthoring::MakeUniqueShellAssetName();
	const FString B = FragmentShellAuthoring::MakeUniqueShellAssetName();
	TestNotEqual(TEXT("successive names differ"), A, B);
	TestTrue(TEXT("name has expected prefix"), A.StartsWith(TEXT("Shell_FB_")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModelBufferPinTest,
	"FragmentsUnreal.ShellAuthoring.ModelBufferPin_OutlivesReload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModelBufferPinTest::RunTest(const FString& Parameters)
{
	UFragmentModelWrapper* Wrapper = NewObject<UFragmentModelWrapper>(GetTransientPackage());
	Wrapper->AddToRoot();

	TArray<uint8> Buffer;
	Buffer.SetNumZeroed(64);
	Buffer[0] = 0xAB;
	Wrapper->LoadModel(MoveTemp(Buffer));

	FModelBufferPin Pin = Wrapper->GetBufferPin();
	TestTrue(TEXT("pin is valid"), Pin.IsValid());
	if (Pin.IsValid())
	{
		TestEqual(TEXT("pin sees the loaded bytes"), (*Pin)[0], (uint8)0xAB);
	}

	// Reload with different content: the old pin must still hold the old bytes, proving the worker's view cannot be pulled out from under it.
	TArray<uint8> Second;
	Second.SetNumZeroed(64);
	Second[0] = 0xCD;
	Wrapper->LoadModel(MoveTemp(Second));

	if (Pin.IsValid())
	{
		TestEqual(TEXT("old pin unchanged after reload"), (*Pin)[0], (uint8)0xAB);
	}

	FModelBufferPin NewPin = Wrapper->GetBufferPin();
	TestTrue(TEXT("new pin is valid"), NewPin.IsValid());
	if (NewPin.IsValid())
	{
		TestEqual(TEXT("new pin sees new bytes"), (*NewPin)[0], (uint8)0xCD);
	}

	Wrapper->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FShellAuthoringExtractTest,
	"FragmentsUnreal.ShellAuthoring.ExtractMeshData_MatchesAuthoredMesh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FShellAuthoringExtractTest::RunTest(const FString& Parameters)
{
	using namespace ShellAuthoringTestsPrivate;

	const FragmentShellAuthoring::FShellSource Src = MakeQuadSource();
	FMeshDescription MD;
	TArray<FVector3f> CollisionPositions;
	TArray<uint32> CollisionIndices;
	const FColor Color(10, 20, 30, 255);

	TestTrue(TEXT("authoring succeeded"),
		FragmentShellAuthoring::AuthorShellMeshDescription(
			Src, Color, MD, CollisionPositions, CollisionIndices));

	FFragmentMeshData Data;
	FragmentShellAuthoring::ExtractMeshData(MD, Color, Data);

	TestTrue(TEXT("extract is valid"), Data.bIsValid);
	TestEqual(TEXT("one vertex per vertex instance"), Data.Vertices.Num(), MD.VertexInstances().Num());
	TestEqual(TEXT("index count matches triangles"), Data.Indices.Num(), MD.Triangles().Num() * 3);
	if (Data.Vertices.Num() > 0)
	{
		TestEqual(TEXT("color carried"), Data.Vertices[0].Color, Color);
	}

	// Quad spans (0,0,0)-(100,100,0) in local space (no world transform applied).
	TestTrue(TEXT("bounds min"), Data.BoundingBox.Min.Equals(FVector3f(0, 0, 0), 0.01f));
	TestTrue(TEXT("bounds max"), Data.BoundingBox.Max.Equals(FVector3f(100, 100, 0), 0.01f));

	// Every index must address a real vertex.
	bool bIndicesInRange = true;
	for (uint32 Idx : Data.Indices)
	{
		if ((int32)Idx >= Data.Vertices.Num()) { bIndicesInRange = false; break; }
	}
	TestTrue(TEXT("indices in range"), bIndicesInRange);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellThinTriangleTest,
	"FragmentsUnreal.ShellAuthoring.ThinTrianglesPreserveGeometryAndWinding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FShellThinTriangleTest::RunTest(const FString& Parameters)
{
	const TArray<TArray<FVector>> Cases = {
		{FVector(0,0,0), FVector(0.0005,0,0), FVector(0,1,0)},
		{FVector(0,0,0), FVector(100,0,0), FVector(200,0.0005,0)},
		{FVector(0,0,0), FVector(0,1,0), FVector(0.0005,0,0)}
	};
	for (const auto& Points : Cases)
	{
		TArray<FVector> Vertices;
		TArray<int32> Indices;
		TestTrue(TEXT("valid thin triangle survives"), FragmentShellAuthoring::TriangulatePolygonWithHoles(Points, {0,1,2}, {}, Vertices, Indices));
		TestEqual(TEXT("one triangle retained"), Indices.Num(), 3);
		if (Vertices.Num() == 3)
		{
			for (int32 I=0; I<3; ++I) TestTrue(TEXT("original coordinate preserved"), Vertices[I] == Points[I]);
			const FVector Before = FVector::CrossProduct(Points[1]-Points[0], Points[2]-Points[0]);
			const FVector After = FVector::CrossProduct(Vertices[1]-Vertices[0], Vertices[2]-Vertices[0]);
			TestTrue(TEXT("winding preserved"), FVector::DotProduct(Before, After) > 0);
		}
		FragmentShellAuthoring::FShellSource Src;
		Src.Points = Points; Src.Profiles.Add({0,1,2});
		FMeshDescription Mesh;
		TArray<FVector3f> Positions; TArray<uint32> Triangles;
		FragmentShellAuthoring::FShellAuthorStats Stats;
		TestTrue(TEXT("thin triangle builds native mesh"), FragmentShellAuthoring::AuthorShellMeshDescription(Src,FColor::White,Mesh,Positions,Triangles,&Stats));
		TestEqual(TEXT("no failed profiles"), Stats.FailedProfiles, 0);
		TestEqual(TEXT("triangle collision geometry retained"), Triangles.Num(), 3);
	}
	TArray<FVector> Vertices; TArray<int32> Indices;
	TestFalse(TEXT("collinear triangle rejected"), FragmentShellAuthoring::TriangulatePolygonWithHoles({FVector(0,0,0),FVector(1,0,0),FVector(2,0,0)}, {0,1,2}, {}, Vertices, Indices));
	TestFalse(TEXT("float-collapsed triangle rejected"), FragmentShellAuthoring::TriangulatePolygonWithHoles({FVector(100000,0,0),FVector(100000.0005,0,0),FVector(100000,1,0)}, {0,1,2}, {}, Vertices, Indices));
	TestFalse(TEXT("rounding must not resurrect a collinear source"), FragmentShellAuthoring::TriangulatePolygonWithHoles({FVector(1000000,1000000,0),FVector(1000000.03125,1000000.0625,0),FVector(1000000.0625,1000000.125,0)}, {0,1,2}, {}, Vertices, Indices));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

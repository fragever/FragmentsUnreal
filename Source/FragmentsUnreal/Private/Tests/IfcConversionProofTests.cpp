// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "Serialization/JsonSerializer.h"
#include "Importer/FragmentsImporter.h"
#include "Importer/FragmentModelWrapper.h"
#include "Index/fragments361_generated.h"
#include "Spatial/FragmentShellAuthoring.h"
#include "MeshDescription.h"

#if WITH_DEV_AUTOMATION_TESTS
// Opt-in: conversion outputs are developer artifacts, not required plugin content.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FIfcConversionProofTest, "FragmentsUnreal.Importer.IfcProof",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FIfcConversionProofTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	FString Directory;
	if (!FParse::Value(FCommandLine::Get(), TEXT("FragmentsIfcProofDir="), Directory)) return;
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(Directory, TEXT("*.frag")), true, false);
	Files.Sort();
	if (Files.IsEmpty())
	{
		OutBeautifiedNames.Add(TEXT("MissingConversionOutputs"));
		OutTestCommands.Add(FString());
	}
	for (const FString& File : Files)
	{
		OutBeautifiedNames.Add(FPaths::GetBaseFilename(File));
		OutTestCommands.Add(FPaths::Combine(Directory, File));
	}
}

bool FIfcConversionProofTest::RunTest(const FString& Parameters)
{
	if (Parameters.IsEmpty())
	{
		AddError(TEXT("No .frag outputs in -FragmentsIfcProofDir. Run Tools/IfcConverter/proof.mjs first."));
		return false;
	}
	FString ManifestJson;
	TSharedPtr<FJsonObject> Manifest;
	if (!TestTrue(TEXT("conversion manifest exists"), FFileHelper::LoadFileToString(ManifestJson, *(Parameters + TEXT(".conversion.json")))) ||
		!TestTrue(TEXT("conversion manifest parses"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(ManifestJson), Manifest))) return false;
	FString TargetSchema;
	TestTrue(TEXT("manifest targets supported schema"), Manifest->TryGetStringField(TEXT("targetSchema"), TargetSchema) && TargetSchema == TEXT("3.6.1"));
	const TSharedPtr<FJsonObject>* Dependencies = nullptr;
	if (!TestTrue(TEXT("dependency provenance exists"), Manifest->TryGetObjectField(TEXT("dependencies"), Dependencies))) return false;
	FString ProducerVersion;
	bool bNativeProof = false;
	Manifest->TryGetBoolField(TEXT("nativeProof"), bNativeProof);
	if (bNativeProof)
	{
		FString Generator;
		TestTrue(TEXT("native proof identifies its own producer"), Manifest->TryGetStringField(TEXT("generator"), Generator) &&
			(Generator == TEXT("FragmentsUnreal/native-wall-proof") || Generator == TEXT("FragmentsUnreal/native-ifc-experimental")));
		TestTrue(TEXT("native proof uses pinned IFC engine"), (*Dependencies)->TryGetStringField(TEXT("web-ifc"), ProducerVersion) && ProducerVersion == TEXT("0.0.77"));
	}
	else
	{
		TestTrue(TEXT("producer is pinned to 3.6.1"), (*Dependencies)->TryGetStringField(TEXT("@thatopen/fragments"), ProducerVersion) && ProducerVersion == TEXT("3.6.1"));
	}

	TArray<uint8> Bytes;
	FString Error;
	if (!TestTrue(TEXT("existing loader reads and inflates conversion"), UFragmentsImporter::ReadAndInflate(Parameters, Bytes, Error)))
	{
		AddError(Error);
		return false;
	}
	// IfcImporter 3.6.1 can omit the optional four-byte file identifier. Verify the
	// entire pinned schema with a null identifier, exactly as FragmentSchema::Identify does.
	flatbuffers::Verifier Verifier(Bytes.GetData(), Bytes.Num());
	if (!TestTrue(TEXT("output passes independent strict 3.6.1 schema verifier"),
		Verifier.VerifyBuffer<Fragments361::Model>(nullptr))) return false;
	const auto Format = FragmentSchema::Identify(Bytes.GetData(), Bytes.Num());
	if (!TestTrue(TEXT("plugin accepts current schema or shared layout"),
		Format == EFragmentSchemaFormat::Fragments361 || Format == EFragmentSchemaFormat::Shared)) return false;

	UFragmentsImporter* Importer = NewObject<UFragmentsImporter>();
	const FString Guid = Importer->LoadFragmentFromBuffer(MoveTemp(Bytes), Parameters, FFragmentLoadOptions());
	if (!TestFalse(TEXT("conversion imports through the existing pipeline"), Guid.IsEmpty())) return false;
	UFragmentModelWrapper* const* Entry = Importer->GetFragmentModels().Find(Guid);
	if (!TestNotNull(TEXT("imported wrapper is registered"), Entry)) return false;
	UFragmentModelWrapper* Wrapper = *Entry;
	const Model* Parsed = Wrapper->GetParsedModel();
	TestTrue(TEXT("converted model contains elements"), Parsed->local_ids()->size() > 0);
	double ExpectedSamples = -1;
	if (Manifest->TryGetNumberField(TEXT("proofExpectedSamples"), ExpectedSamples))
		TestEqual(TEXT("geometry instance count matches the comparison harness"), static_cast<double>(Parsed->meshes()->samples()->size()), ExpectedSamples);
	else TestTrue(TEXT("converted model contains geometry instances"), Parsed->meshes()->samples()->size() > 0);
	TestTrue(TEXT("converted model contains IFC categories"), Parsed->categories()->size() > 0);
	TestTrue(TEXT("converted model contains IFC GUIDs"), Parsed->guids()->size() > 0);
	TestTrue(TEXT("converted model contains BIM attributes"), Parsed->attributes() && Parsed->attributes()->size() > 0);
	TestNotNull(TEXT("spatial structure retained"), Parsed->spatial_structure());

	int32 AuthoredShells = 0;
	int32 FailedProfiles = 0, SkippedTriangles = 0, AuthoredTriangles = 0;
	for (const Shell* ShellRef : *Parsed->meshes()->shells())
	{
		FragmentShellAuthoring::FShellSource Source;
		if (!TestTrue(TEXT("converted shell is readable"), FragmentShellAuthoring::ReadShellSource(ShellRef, Source))) break;
		FMeshDescription Mesh;
		TArray<FVector3f> CollisionPositions;
		TArray<uint32> CollisionIndices;
		FragmentShellAuthoring::FShellAuthorStats Stats;
		int32 ValidNativeTriangles = 0;
		if (bNativeProof)
		{
			for (int32 ProfileIndex=0; ProfileIndex<Source.Profiles.Num(); ++ProfileIndex)
			{
				const auto& Profile = Source.Profiles[ProfileIndex];
				if (!TestTrue(TEXT("native shell profiles are triangles without holes"), Profile.Num()==3 && !Source.ProfileHoles.Contains(ProfileIndex))) return false;
				const FVector A=Source.Points[Profile[0]], B=Source.Points[Profile[1]], C=Source.Points[Profile[2]];
				const FVector StoredA{FVector3f{A}}, StoredB{FVector3f{B}}, StoredC{FVector3f{C}};
				if (FVector::CrossProduct(B-A,C-A).SizeSquared()>0 && FVector::CrossProduct(StoredB-StoredA,StoredC-StoredA).SizeSquared()>0) ++ValidNativeTriangles;
			}
		}
		if (!TestTrue(TEXT("converted shell builds a native Unreal mesh"), FragmentShellAuthoring::AuthorShellMeshDescription(
			Source, FColor::White, Mesh, CollisionPositions, CollisionIndices, &Stats))) break;
		FailedProfiles += Stats.FailedProfiles;
		SkippedTriangles += Stats.SkippedDegenerateTriangles;
		AuthoredTriangles += CollisionIndices.Num() / 3;
		if (bNativeProof) TestEqual(TEXT("every nondegenerate native triangle survives mesh authoring"), CollisionIndices.Num()/3, ValidNativeTriangles);
		TestTrue(TEXT("authored shell contains triangles"), CollisionIndices.Num() >= 3);
		++AuthoredShells;
	}
	TestEqual(TEXT("all shells authored"), AuthoredShells, static_cast<int32>(Parsed->meshes()->shells()->size()));
	AddInfo(FString::Printf(TEXT("Tessellation: authoredTriangles=%d failedProfiles=%d skippedTriangles=%d"), AuthoredTriangles, FailedProfiles, SkippedTriangles));

	if (FPaths::GetBaseFilename(Parameters).StartsWith(TEXT("proof-wall-")))
	{
		FFragmentItem* Wall = Wrapper->FindItemByLocalId(40);
		if (TestNotNull(TEXT("known IFC wall ID survives conversion"), Wall))
		{
			TestEqual(TEXT("wall category retained"), Wall->Category, FString(TEXT("IFCWALL")));
			TestEqual(TEXT("wall IFC GUID retained"), Wall->Guid, FString(TEXT("0000000000000000000040")));
			TestTrue(TEXT("wall has geometry samples"), Wall->Samples.Num() > 0);
		}
		bool bFoundPropertySet = false;
		for (const FItemAttribute& Property : Importer->GetItemPropertySets(40, Guid))
			bFoundPropertySet |= Property.Key == TEXT("PhaseOne") && Property.Value == TEXT("Preserved IFC property") &&
				Property.PropertySet == TEXT("Pset_ConversionProof");
		TestTrue(TEXT("property set is available through the existing native API"), bFoundPropertySet);
	}
	if (FPaths::GetBaseFilename(Parameters).StartsWith(TEXT("native-building")))
	{
		for (const int64 LocalId : {40LL, 60LL})
		{
			const TArray<FItemAttribute> Properties = Importer->GetItemPropertySets(LocalId, Guid);
			for (const TPair<FString, FString>& Expected : {
				TPair<FString, FString>(TEXT("PhaseOne"), TEXT("Preserved IFC property")),
				TPair<FString, FString>(TEXT("Conductivity"), TEXT("0.625")),
				TPair<FString, FString>(TEXT("Count"), TEXT("7")),
				TPair<FString, FString>(TEXT("FireRated"), TEXT("false"))})
			{
				TestTrue(FString::Printf(TEXT("item %lld property %s is queryable"), LocalId, *Expected.Key),
					Properties.ContainsByPredicate([&](const FItemAttribute& P) { return P.Key == Expected.Key && P.Value == Expected.Value && P.PropertySet == TEXT("Pset_ConversionProof"); }));
			}
		}
	}
	AddInfo(FString::Printf(TEXT("IFC proof: %s; schema=%s; elements=%u; instances=%u; shells=%d"),
		*Parameters, FragmentSchema::Name(Format), Parsed->local_ids()->size(), Parsed->meshes()->samples()->size(), AuthoredShells));
	Importer->UnloadFragment(Guid);
	return !HasAnyErrors();
}
#endif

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
	TestTrue(TEXT("producer is pinned to 3.6.1"), (*Dependencies)->TryGetStringField(TEXT("@thatopen/fragments"), ProducerVersion) && ProducerVersion == TEXT("3.6.1"));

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
	TestTrue(TEXT("converted model contains geometry instances"), Parsed->meshes()->samples()->size() > 0);
	TestTrue(TEXT("converted model contains IFC categories"), Parsed->categories()->size() > 0);
	TestTrue(TEXT("converted model contains IFC GUIDs"), Parsed->guids()->size() > 0);
	TestTrue(TEXT("converted model contains BIM attributes"), Parsed->attributes() && Parsed->attributes()->size() > 0);
	TestNotNull(TEXT("spatial structure retained"), Parsed->spatial_structure());

	int32 AuthoredShells = 0;
	for (const Shell* ShellRef : *Parsed->meshes()->shells())
	{
		FragmentShellAuthoring::FShellSource Source;
		if (!TestTrue(TEXT("converted shell is readable"), FragmentShellAuthoring::ReadShellSource(ShellRef, Source))) break;
		FMeshDescription Mesh;
		TArray<FVector3f> CollisionPositions;
		TArray<uint32> CollisionIndices;
		if (!TestTrue(TEXT("converted shell builds a native Unreal mesh"), FragmentShellAuthoring::AuthorShellMeshDescription(
			Source, FColor::White, Mesh, CollisionPositions, CollisionIndices))) break;
		TestTrue(TEXT("authored shell contains triangles"), CollisionIndices.Num() >= 3);
		++AuthoredShells;
	}
	TestEqual(TEXT("all shells authored"), AuthoredShells, static_cast<int32>(Parsed->meshes()->shells()->size()));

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
	AddInfo(FString::Printf(TEXT("IFC proof: %s; schema=%s; elements=%u; instances=%u; shells=%d"),
		*Parameters, FragmentSchema::Name(Format), Parsed->local_ids()->size(), Parsed->meshes()->samples()->size(), AuthoredShells));
	Importer->UnloadFragment(Guid);
	return !HasAnyErrors();
}
#endif

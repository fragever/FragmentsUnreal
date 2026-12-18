// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
#include "Misc/AutomationTest.h"
#include "Editor.h"
#include "EditorSubsystems/FragmentsImporterEditorSubsystem.h"
#include "Importer/FragmentModelWrapper.h"
#include "Interfaces/IPluginManager.h"
#include "Tests/AutomationEditorCommon.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Serialization/JsonSerializer.h"
#include "Engine/World.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS
namespace
{
	class FIfcEditorImportScenario : public IAutomationLatentCommand
	{
		FAutomationTestBase& Test;
		TWeakObjectPtr<UFragmentsImporterEditorSubsystem> WeakSubsystem;
		TArray<FFragmentsCachedModel> OriginalCache;
		TSet<FString> TestModels;
		FString Directory, Input, FragInput, InvalidInput, First, ActiveCancel;
		FDelegateHandle CompleteHandle;
		TArray<FString> Completed;
		TArray<FString> Failed;
		int32 Step = 0;
		double Started = FPlatformTime::Seconds();
		double PauseAt = 0;
		FString Error;
	public:
		explicit FIfcEditorImportScenario(FAutomationTestBase& InTest) : Test(InTest) {}
		~FIfcEditorImportScenario()
		{
			if (auto* Subsystem = WeakSubsystem.Get())
			{
				Subsystem->OnProcessLoadedFragmentComplete().Remove(CompleteHandle);
				Subsystem->CancelAllImports();
				for (const FString& Guid : TestModels) Subsystem->UnloadFragment(Guid);
				for (const auto& Model : Subsystem->GetCachedModels())
				{
					if (Model.IfcSourcePath == Input)
					{
						const FString OutputDirectory = FPaths::GetPath(Model.Path);
						const FString Allowed = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Fragments/IfcImports")));
						if (FPaths::IsSamePath(FPaths::GetPath(OutputDirectory), Allowed)) IFileManager::Get().DeleteDirectory(*OutputDirectory, false, true);
					}
				}
				Subsystem->SetCachedModelsForTests(OriginalCache);
			}
			const FString Allowed = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectIntermediateDir(), TEXT("IfcEditorTests")));
			if (!Directory.IsEmpty() && FPaths::IsSamePath(FPaths::GetPath(Directory), Allowed)) IFileManager::Get().DeleteDirectory(*Directory, false, true);
		}
		virtual bool Update() override
		{
			if (FPlatformTime::Seconds() - Started > 90.) { Test.AddError(TEXT("Editor IFC import scenario timed out.")); return true; }
			auto* Subsystem = Step == 0 ? GEditor->GetEditorSubsystem<UFragmentsImporterEditorSubsystem>() : WeakSubsystem.Get();
			if (!Subsystem) { Test.AddError(TEXT("Editor importer subsystem is unavailable.")); return true; }
			if (Step == 0)
			{
				WeakSubsystem = Subsystem;
				OriginalCache = Subsystem->GetCachedModels();
				FAutomationEditorCommonUtils::CreateNewMap();
				const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("FragmentsUnreal"));
				Directory = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectIntermediateDir(), TEXT("IfcEditorTests"), FGuid::NewGuid().ToString(EGuidFormats::Digits)));
				IFileManager::Get().MakeDirectory(*Directory, true);
				Input = FPaths::Combine(Directory, TEXT("wall stěna space.ifc"));
				FragInput = FPaths::Combine(Directory, TEXT("legacy.frag"));
				InvalidInput = FPaths::Combine(Directory, TEXT("invalid.ifc"));
				if (!Plugin || IFileManager::Get().Copy(*Input, *FPaths::Combine(Plugin->GetBaseDir(), TEXT("Tools/IfcConverter/test/fixtures/wall.ifc"))) != COPY_OK ||
					IFileManager::Get().Copy(*FragInput, *FPaths::Combine(Plugin->GetContentDir(), TEXT("Resources/small_test.frag"))) != COPY_OK)
				{ Test.AddError(TEXT("Could not prepare IFC editor test fixtures.")); return true; }
				TArray<uint8> LegacyBytes;
				if (!UFragmentsImporter::ReadAndInflate(FragInput, LegacyBytes, Error)) { Test.AddError(Error); return true; }
				// Isolate the legacy sample's identity from other editor tests and their override states.
				const auto* Model = GetModel(LegacyBytes.GetData());
				const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens);
				FTCHARToUTF8 UniqueUtf8(*Unique);
				if (!Test.TestEqual(TEXT("legacy fixture GUID has replaceable length"), static_cast<int32>(Model->guid()->size()), UniqueUtf8.Length())) return true;
				FMemory::Memcpy(const_cast<char*>(Model->guid()->c_str()), UniqueUtf8.Get(), UniqueUtf8.Length());
				FFileHelper::SaveArrayToFile(LegacyBytes, *FragInput);
				FFileHelper::SaveStringToFile(TEXT("invalid IFC input"), *InvalidInput);
				CompleteHandle = Subsystem->OnProcessLoadedFragmentComplete().AddLambda([this](bool Success, const FString&, const FString& Guid)
				{
					if (Success) { Completed.Add(Guid); TestModels.Add(Guid); }
					else Failed.Add(Guid);
				});
				First = Subsystem->QueueModelImport(Input, EFragmentOriginMode::UseWorldOrigin, Error);
				Test.TestFalse(TEXT("IFC has a job ID immediately"), First.IsEmpty());
				Test.TestEqual(TEXT("duplicate source selection reuses the pending operation"), Subsystem->QueueModelImport(Input, EFragmentOriginMode::UseWorldOrigin, Error), First);
				const FString Queued = Subsystem->QueueModelImport(FragInput, EFragmentOriginMode::UseWorldOrigin, Error);
				Test.TestEqual(TEXT("mixed IFC/Fragments batch is queued"), Subsystem->GetImportingCount(), 2);
				Test.TestTrue(TEXT("queued second job can be cancelled"), Subsystem->CancelImport(Queued));
				Test.TestEqual(TEXT("cancelling queued job preserves first job"), Subsystem->GetImportingCount(), 1);
				Step = 1;
			}
			else if (Step == 1 && Subsystem->GetImportingCount() == 0)
			{
				if (!Test.TestEqual(TEXT("IFC converts and streams into the editor"), Completed.Num(), 1)) return true;
				const FString Guid = Completed[0];
				Test.TestTrue(TEXT("success registers a native model"), Subsystem->IsFragmentLoaded(Guid));
				FFragmentsCachedModel Cached;
				Test.TestTrue(TEXT("success persists the derived source"), Subsystem->GetCachedModelByGuid(Guid, Cached));
				Test.TestEqual(TEXT("original IFC path is retained"), Cached.IfcSourcePath, Input);
				Test.TestTrue(TEXT("derived file remains available after completion"), FPaths::FileExists(Cached.Path));
				if (IConsoleManager::Get().FindConsoleVariable(TEXT("r.Fragments.Editor.IfcUseLegacyConverter"))->GetInt() == 0)
				{
					FString Json, Generator;
					TSharedPtr<FJsonObject> Manifest;
					Test.TestTrue(TEXT("native converter produced the imported file"),
						FFileHelper::LoadFileToString(Json, *(Cached.Path + TEXT(".conversion.json"))) &&
						FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Manifest) &&
						Manifest->TryGetStringField(TEXT("generator"), Generator) && Generator == TEXT("FragmentsUnreal/native-ifc-experimental"));
				}
				FFragmentItem* Wall = Subsystem->GetFragmentItemByLocalId(40, Guid);
				if (Test.TestNotNull(TEXT("converted wall is queryable"), Wall)) Test.TestEqual(TEXT("IFC GUID retained"), Wall->Guid, FString(TEXT("0000000000000000000040")));
				bool PropertyFound = false;
				for (const auto& Property : Subsystem->GetItemPropertySets(40, Guid)) PropertyFound |= Property.Key == TEXT("PhaseOne") && Property.Value == TEXT("Preserved IFC property");
				Test.TestTrue(TEXT("converted property set is queryable"), PropertyFound);
				ActiveCancel = Subsystem->QueueModelImport(Input, EFragmentOriginMode::UseWorldOrigin, Error);
				Step = 2;
			}
			else if (Step == 2 && !Subsystem->GetImportStageText(ActiveCancel).ToString().Equals(TEXT("Queued")))
			{
				Test.TestTrue(TEXT("active conversion can be cancelled"), Subsystem->CancelImport(ActiveCancel));
				Test.TestEqual(TEXT("active cancellation clears the operation"), Subsystem->GetImportingCount(), 0);
				const FString Output = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Fragments/IfcImports"), ActiveCancel);
				Test.TestFalse(TEXT("cancel removes owned output directory"), FPaths::DirectoryExists(Output));
				PauseAt = FPlatformTime::Seconds(); Step = 3;
			}
			else if (Step == 3 && FPlatformTime::Seconds() - PauseAt > 1.)
			{
				Test.TestEqual(TEXT("cancelled conversion cannot complete late"), Completed.Num(), 1);
				Subsystem->QueueModelImport(InvalidInput, EFragmentOriginMode::UseWorldOrigin, Error);
				Subsystem->QueueModelImport(FragInput, EFragmentOriginMode::UseWorldOrigin, Error);
				Step = 4;
			}
			else if (Step == 4 && Subsystem->GetImportingCount() == 0)
			{
				Test.TestEqual(TEXT("invalid IFC reports failure once"), Failed.Num(), 1);
				Test.TestEqual(TEXT("batch continues to the valid Fragments file"), Completed.Num(), 2);
				ActiveCancel = Subsystem->QueueModelImport(Input, EFragmentOriginMode::UseWorldOrigin, Error);
				Step = 5;
			}
			else if (Step == 5 && !Subsystem->GetImportStageText(ActiveCancel).ToString().Equals(TEXT("Queued")))
			{
				FAutomationEditorCommonUtils::CreateNewMap();
				Test.TestEqual(TEXT("map replacement cancels conversion jobs"), Subsystem->GetImportingCount(), 0);
				PauseAt = FPlatformTime::Seconds(); Step = 6;
			}
			else if (Step == 6 && FPlatformTime::Seconds() - PauseAt > 1.)
			{
				Test.TestEqual(TEXT("old map jobs cannot populate the new world"), Completed.Num(), 2);
				Test.TestEqual(TEXT("new world has no stale model registrations"), Subsystem->GetFragmentModels().Num(), 0);
				return true;
			}
			return false;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIfcEditorImportTest, "FragmentsUnreal.Editor.IfcImport.EndToEndAndCancellation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FIfcEditorImportTest::RunTest(const FString& Parameters)
{
	if (!GEditor) return false;
	ADD_LATENT_AUTOMATION_COMMAND(FIfcEditorImportScenario(*this));
	return true;
}
#endif

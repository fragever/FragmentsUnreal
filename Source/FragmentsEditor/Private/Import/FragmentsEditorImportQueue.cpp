// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
#include "Import/FragmentsEditorImportQueue.h"
#include "Import/IfcConverterProcess.h"
#include "Import/FragmentImportProgressMath.h"
#include "EditorSubsystems/FragmentsImporterEditorSubsystem.h"
#include "Importer/FragmentsImporter.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Containers/Ticker.h"
#include "Serialization/JsonSerializer.h"
#include "Async/Async.h"
#include "Utils/FragmentsLog.h"
#include <atomic>

static TAutoConsoleVariable<float> CVarIfcTimeout(TEXT("r.Fragments.Editor.IfcTimeoutSeconds"), 600.f,
	TEXT("Maximum converter process duration per IFC import, including bundle verification."), ECVF_Default);
static TAutoConsoleVariable<int32> CVarIfcLegacy(TEXT("r.Fragments.Editor.IfcUseLegacyConverter"), 0,
	TEXT("Use the optional legacy Node converter instead of the bundled native converter."), ECVF_Default);
static TAutoConsoleVariable<FString> CVarIfcNativeExecutable(TEXT("r.Fragments.Editor.NativeIfcExecutable"), TEXT(""),
	TEXT("Development override for the native executable. Empty uses the bundled executable."), ECVF_Default);

struct FFragmentsEditorImportQueue::FState
{
	enum class EPhase { Queued, Converting, Reading, Streaming };
	struct FReadResult
	{
		std::atomic<bool> Ready{false};
		std::atomic<bool> Cancelled{false};
		TArray<uint8> Bytes;
		FString Error;
	};
	struct FJob : FFragmentsEditorImportJob
	{
		EPhase Phase = EPhase::Queued;
		FString OwnedDirectory;
		TUniquePtr<FIfcConverterProcess> Process;
		TArray<uint8> ProtocolBytes;
		TArray<uint8> Diagnostics;
		bool bCompletedEvent = false;
		bool bNativeConverter = true;
		FString ProcessError;
		double StartedAt = 0.;
		TSharedPtr<FReadResult, ESPMode::ThreadSafe> Read;
	};
	UFragmentsImporterEditorSubsystem& Owner;
	TArray<TSharedPtr<FJob>> Jobs;
	FTSTicker::FDelegateHandle TickHandle;
	TArray<TFuture<void>> Workers;
	bool bStopping = false;
	explicit FState(UFragmentsImporterEditorSubsystem& InOwner) : Owner(InOwner)
	{
		TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FState::Tick));
	}
	~FState()
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
		// Module shutdown cannot unload worker code while a read is finishing.
		for (auto& Worker : Workers) Worker.Wait();
	}

	TSharedPtr<FJob> Find(const FString& Id) const
	{
		for (const auto& Job : Jobs) if (Job->Id == Id || (!Job->ModelGuid.IsEmpty() && Job->ModelGuid == Id)) return Job;
		return nullptr;
	}
	void Update(const TSharedPtr<FJob>& Job, const FText& Stage, float Fraction)
	{
		const float Progress = FMath::Max(Job->Fraction, FMath::Clamp(Fraction, 0.f, 1.f));
		if (Job->Stage.EqualTo(Stage) && FMath::IsNearlyEqual(Job->Fraction, Progress)) return;
		Job->Stage = Stage; Job->Fraction = Progress;
		Owner.GetImportProgress().UpdateExternalTracking(Job->Id, Job->Fraction, Stage);
	}
	void DeleteOutput(const TSharedPtr<FJob>& Job)
	{
		if (Job->OwnedDirectory.IsEmpty()) return;
		const FString Allowed = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Fragments/IfcImports")));
		const FString Directory = FPaths::ConvertRelativePathToFull(Job->OwnedDirectory);
		// Only a direct, uniquely generated child of our output root may be removed.
		if (FPaths::IsSamePath(FPaths::GetPath(Directory), Allowed) && FPaths::GetCleanFilename(Directory) == Job->Id)
			IFileManager::Get().DeleteDirectory(*Directory, false, true);
	}
	void Finish(const TSharedPtr<FJob>& Job, bool bSuccess, const FString& Error, bool bCancelled = false)
	{
		Jobs.Remove(Job); // Remove first: unloading/broadcasts can re-enter queue methods.
		if (Job->Read && !bSuccess) Job->Read->Cancelled = true;
		Job->Process.Reset();
		if (!bSuccess)
		{
			if (!Job->ModelGuid.IsEmpty()) Owner.UnloadFragment(Job->ModelGuid);
			// A read can still hold the output file. Its worker removes the owned directory
			// after observing cancellation; conversion cancellation has no read in flight.
			if (!Job->Read || Job->Read->Ready) DeleteOutput(Job);
		}
		if (bCancelled) Owner.GetImportProgress().CancelTracking(Job->Id);
		else Owner.GetImportProgress().EndTracking(Job->Id, bSuccess, Error);
		if (!bSuccess && !bCancelled) UE_LOG(LogFragments, Warning, TEXT("[ImportJob] %s: %s"), *Job->SourcePath, *Error);
		Owner.ModelUnloaded.Broadcast(Job->Id);
		if (!bCancelled && !bSuccess) Owner.ProcessLoadedFragmentComplete.Broadcast(false, Error, Job->Id);
	}
	void BeginRead(const TSharedPtr<FJob>& Job)
	{
		Job->Phase = EPhase::Reading;
		Update(Job, NSLOCTEXT("FragmentsImport", "ReadingModel", "Reading and verifying model"), 0.55f);
		Job->Read = MakeShared<FReadResult, ESPMode::ThreadSafe>();
		const auto Result = Job->Read;
		const FString Path = Job->FragmentPath;
		const FString Directory = Job->OwnedDirectory;
		const FString JobId = Job->Id;
		const bool bIfc = !Directory.IsEmpty();
		const bool bNative = Job->bNativeConverter;
		Workers.Add(Async(EAsyncExecution::ThreadPool, [Result, Path, Directory, JobId, bIfc, bNative]()
		{
			if (!UFragmentsImporter::ReadAndInflate(Path, Result->Bytes, Result->Error) && Result->Error.IsEmpty())
				Result->Error = TEXT("Could not read the generated Fragments file.");
			if (Result->Error.IsEmpty() && FragmentSchema::Identify(Result->Bytes.GetData(), Result->Bytes.Num()) == EFragmentSchemaFormat::Invalid)
				Result->Error = TEXT("The file is not a supported Fragments model.");
			if (bIfc && Result->Error.IsEmpty())
			{
				FString Json;
				TSharedPtr<FJsonObject> Manifest;
				const TSharedPtr<FJsonObject>* Deps = nullptr;
				FString Target, Producer, Generator, Version;
				const bool bManifestOk = FFileHelper::LoadFileToString(Json, *(Path + TEXT(".conversion.json"))) &&
					FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Manifest) &&
					Manifest->TryGetStringField(TEXT("targetSchema"), Target) && Target == TEXT("3.6.1") &&
					Manifest->TryGetObjectField(TEXT("dependencies"), Deps) &&
					(bNative ?
						(Manifest->TryGetStringField(TEXT("generator"), Generator) && Generator == TEXT("FragmentsUnreal/native-ifc-experimental") &&
						 Manifest->TryGetStringField(TEXT("version"), Version) && Version == TEXT("0.2.0") &&
						 (*Deps)->TryGetStringField(TEXT("web-ifc"), Producer) && Producer == TEXT("0.0.77")) :
						((*Deps)->TryGetStringField(TEXT("@thatopen/fragments"), Producer) && Producer == TEXT("3.6.1")));
				if (!bManifestOk || !FragmentSchema::VerifyIfc361(Result->Bytes.GetData(), Result->Bytes.Num()))
					Result->Error = TEXT("IFC converter output does not satisfy the pinned Fragments 3.6.1 contract.");
			}
			Result->Ready = true;
			if (Result->Cancelled && !Directory.IsEmpty())
			{
				const FString Allowed = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Fragments/IfcImports")));
				if (FPaths::IsSamePath(FPaths::GetPath(Directory), Allowed) && FPaths::GetCleanFilename(Directory) == JobId)
					IFileManager::Get().DeleteDirectory(*Directory, false, true);
			}
		}));
	}
	void ConsumeProtocol(const TSharedPtr<FJob>& Job)
	{
		int32 Consumed = 0;
		for (int32 Index = 0; Index < Job->ProtocolBytes.Num(); ++Index)
		{
			if (Job->ProtocolBytes[Index] != '\n') continue;
			FUTF8ToTCHAR Line(reinterpret_cast<const ANSICHAR*>(Job->ProtocolBytes.GetData() + Consumed), Index - Consumed);
			const FString Text(Line.Length(), Line.Get()); Consumed = Index + 1;
			TSharedPtr<FJsonObject> Event;
			FString Type;
			double Protocol = 0;
			if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Event) ||
				!Event->TryGetNumberField(TEXT("protocolVersion"), Protocol) || Protocol != 1 || !Event->TryGetStringField(TEXT("type"), Type))
			{
				Job->ProcessError = TEXT("IFC converter returned an invalid progress message."); break;
			}
			if (Type == TEXT("failed")) Event->TryGetStringField(TEXT("message"), Job->ProcessError);
			else if (Type == TEXT("completed")) Job->bCompletedEvent = true;
			else if (Type == TEXT("progress"))
			{
				double Fraction = 0;
				if (Event->TryGetNumberField(TEXT("fraction"), Fraction) && FMath::IsFinite(Fraction))
					Update(Job, FText::Format(NSLOCTEXT("FragmentsImport", "ConvertingIfc", "Converting IFC ({0}%)"),
						FText::AsNumber(FMath::RoundToInt(FMath::Clamp(Fraction, 0., 1.) * 100.))), Fraction * 0.5f);
			}
		}
		if (Consumed) Job->ProtocolBytes.RemoveAt(0, Consumed, EAllowShrinking::No);
		if (Job->ProtocolBytes.Num() > 64 * 1024) Job->ProcessError = TEXT("IFC converter progress message exceeded its limit.");
	}
	bool Tick(float)
	{
		Workers.RemoveAll([](const TFuture<void>& Worker) { return Worker.IsReady(); });
		if (!bStopping && Owner.GetImporter()) Owner.GetImporter()->TickEditorImport();
		if (bStopping || Jobs.IsEmpty()) return true;
		const auto Job = Jobs[0]; // Shared ownership survives synchronous completion callbacks.
		if (Job->Phase == EPhase::Queued)
		{
			// A cancelled disk read must drain before another job allocates a model buffer.
			if (Workers.Num() > 0) return true;
			if (Owner.PendingCacheEntries.Num() > 0) return true;
			if (Job->OwnedDirectory.IsEmpty()) { BeginRead(Job); return true; }
			const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("FragmentsUnreal"));
			const FString Root = Plugin ? FPaths::ConvertRelativePathToFull(Plugin->GetBaseDir()) : FString();
			Job->bNativeConverter = CVarIfcLegacy.GetValueOnGameThread() == 0;
			FString Node, Script;
			if (Job->bNativeConverter)
			{
				Node = CVarIfcNativeExecutable.GetValueOnGameThread();
				if (Node.IsEmpty()) Node = FPaths::Combine(Root, TEXT("Binaries/ThirdParty/IfcConverter/Native/Win64/FragmentsIfcConverter.exe"));
				Node = FPaths::ConvertRelativePathToFull(Node);
			}
			else
			{
				Node = FPaths::Combine(Root, TEXT("Binaries/ThirdParty/IfcConverter/Win64/node.exe"));
				Script = FPaths::Combine(Root, TEXT("Binaries/ThirdParty/IfcConverter/Win64/app/launch.mjs"));
			}
			if (!Plugin || !FPaths::FileExists(Node) || (!Script.IsEmpty() && !FPaths::FileExists(Script)))
			{
				Finish(Job, false, Job->bNativeConverter ?
					TEXT("The native IFC converter is missing. Install a Win64 plugin release containing it, or build Tools/IfcConverter/Build-NativeBundle.ps1 for a source checkout.") :
					TEXT("The optional legacy IFC converter is missing. Build Tools/IfcConverter/Build-Bundle.ps1.")); return true;
			}
			IFileManager::Get().MakeDirectory(*Job->OwnedDirectory, true);
			Job->Process = MakeUnique<FIfcConverterProcess>();
			FString Error;
			if (!Job->Process->Start(Node, Script, Job->SourcePath, Job->FragmentPath, Error)) { Finish(Job, false, Error); return true; }
			Job->Phase = EPhase::Converting; Job->StartedAt = FPlatformTime::Seconds();
			Update(Job, NSLOCTEXT("FragmentsImport", "PreparingIfc", "Preparing IFC converter"), 0.f);
		}
		else if (Job->Phase == EPhase::Converting)
		{
			TArray<uint8> Out, Err;
			Job->Process->Read(Out, Err);
			Job->ProtocolBytes.Append(Out); Job->Diagnostics.Append(Err);
			if (Job->Diagnostics.Num() > 64 * 1024) Job->Diagnostics.RemoveAt(0, Job->Diagnostics.Num() - 64 * 1024, EAllowShrinking::No);
			ConsumeProtocol(Job);
			if (FPlatformTime::Seconds() - Job->StartedAt > FMath::Max(1.f, CVarIfcTimeout.GetValueOnGameThread()))
				Job->ProcessError = TEXT("IFC conversion timed out. See r.Fragments.Editor.IfcTimeoutSeconds.");
			int32 Code = 0;
			if (!Job->ProcessError.IsEmpty()) { Finish(Job, false, Job->ProcessError); return true; }
			if (Job->Process->HasExited(Code) && Out.IsEmpty() && Err.IsEmpty())
			{
				Job->Process.Reset();
				if (Code != 0 || !Job->bCompletedEvent || !Job->ProtocolBytes.IsEmpty())
				{
					Job->Diagnostics.Add(0);
					Finish(Job, false, FString::Printf(TEXT("IFC conversion failed (exit %d). %s"), Code,
						UTF8_TO_TCHAR(reinterpret_cast<const ANSICHAR*>(Job->Diagnostics.GetData())))); return true;
				}
				BeginRead(Job);
			}
		}
		else if (Job->Phase == EPhase::Reading && Job->Read->Ready)
		{
			if (!Job->Read->Error.IsEmpty()) { Finish(Job, false, Job->Read->Error); return true; }
			if (Owner.PendingCacheEntries.Num() > 0) return true;
			Job->Phase = EPhase::Streaming;
			Update(Job, NSLOCTEXT("FragmentsImport", "LoadingGeometry", "Loading geometry"), 0.6f);
			FString Error;
			if (!Owner.LoadQueuedFragment(*Job, MoveTemp(Job->Read->Bytes), Error)) Finish(Job, false, Error);
		}
		else if (Job->Phase == EPhase::Streaming)
		{
			const auto Snapshot = Owner.GetImporter()->GetImportProgressSnapshot(Job->ModelGuid);
			const auto Units = FragmentImportProgress::ComputeWorkUnits(Snapshot);
			Update(Job, FragmentImportProgress::MakeStageText(Snapshot), 0.6f + 0.4f * Units.WorkDone / FMath::Max(1, Units.WorkToDo));
		}
		return true;
	}
};

FFragmentsEditorImportQueue::FFragmentsEditorImportQueue(UFragmentsImporterEditorSubsystem& Owner) : State(MakeUnique<FState>(Owner)) {}
FFragmentsEditorImportQueue::~FFragmentsEditorImportQueue() { CancelAll(); }

FString FFragmentsEditorImportQueue::Enqueue(const FString& Path, EFragmentOriginMode Mode, FString& Error)
{
	Error.Reset();
	FString Full = FPaths::ConvertRelativePathToFull(Path); FPaths::NormalizeFilename(Full);
	const FString Extension = FPaths::GetExtension(Full).ToLower();
	if (State->bStopping || !State->Owner.GetEditorWorld()) Error = TEXT("Editor world is not available for import.");
	else if (Extension != TEXT("ifc") && Extension != TEXT("frag")) Error = TEXT("Choose an .ifc or .frag file.");
	else if (!FPaths::FileExists(Full)) Error = FString::Printf(TEXT("Model file not found:\n%s"), *Full);
	else for (const auto& Job : State->Jobs) if (FPaths::IsSamePath(Job->SourcePath, Full)) return Job->Id;
	if (!Error.IsEmpty()) return FString();
#if !PLATFORM_WINDOWS
	if (Extension == TEXT("ifc")) { Error = TEXT("IFC conversion currently requires Windows Editor (x64)."); return FString(); }
#endif
	const auto Job = MakeShared<FState::FJob>();
	Job->Id = FGuid::NewGuid().ToString(EGuidFormats::Digits); Job->SourcePath = Full; Job->FragmentPath = Full; Job->OriginMode = Mode;
	Job->Stage = NSLOCTEXT("FragmentsImport", "QueuedImport", "Queued");
	if (Extension == TEXT("ifc"))
	{
		Job->OwnedDirectory = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Fragments/IfcImports"), Job->Id));
		Job->FragmentPath = FPaths::Combine(Job->OwnedDirectory, FPaths::GetBaseFilename(Full) + TEXT(".frag"));
	}
	State->Jobs.Add(Job);
	State->Owner.GetImportProgress().BeginExternalTracking(Job->Id, FPaths::GetBaseFilename(Full));
	State->Owner.ModelImportStarted.Broadcast(Job->Id);
	return Job->Id;
}
bool FFragmentsEditorImportQueue::Cancel(const FString& Id, FString& Name)
{
	const auto Job = State->Find(Id); if (!Job) return false;
	Name = FPaths::GetBaseFilename(Job->SourcePath); State->Finish(Job, false, FString(), true); return true;
}
void FFragmentsEditorImportQueue::CancelAll()
{
	TGuardValue<bool> Guard(State->bStopping, true);
	const auto Jobs = State->Jobs;
	for (const auto& Job : Jobs) State->Finish(Job, false, FString(), true);
}
bool FFragmentsEditorImportQueue::CompleteModel(const FString& Guid, bool Success, const FString& Error)
{
	const auto Job = State->Find(Guid); if (!Job) return false;
	State->Finish(Job, Success, Error); return true;
}
bool FFragmentsEditorImportQueue::Contains(const FString& Id) const { return State->Find(Id).IsValid(); }
bool FFragmentsEditorImportQueue::OwnsModel(const FString& Guid) const
{
	if (Guid.IsEmpty()) return false;
	for (const auto& Job : State->Jobs) if (Job->ModelGuid == Guid) return true;
	return false;
}
FString FFragmentsEditorImportQueue::StreamingModelGuid() const
{
	for (const auto& Job : State->Jobs) if (Job->Phase == FState::EPhase::Streaming) return Job->ModelGuid;
	return FString();
}
int32 FFragmentsEditorImportQueue::Num() const { return State->Jobs.Num(); }
void FFragmentsEditorImportQueue::GetJobs(TArray<FFragmentsEditorImportJob>& Out) const
{
	for (const auto& Job : State->Jobs) Out.Add(*Job);
}
FText FFragmentsEditorImportQueue::StageText(const FString& Id) const
{
	const auto Job = State->Find(Id); return Job ? Job->Stage : FText::GetEmpty();
}

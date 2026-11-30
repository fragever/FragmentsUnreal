// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
#pragma once
#include "CoreMinimal.h"
#include "Utils/FragmentsUtils.h"

class UFragmentsImporterEditorSubsystem;

/** One editor operation, with an ID that exists before IFC conversion produces a model GUID. */
struct FFragmentsEditorImportJob
{
	FString Id;
	FString SourcePath;
	FString FragmentPath;
	FString ModelGuid;
	EFragmentOriginMode OriginMode = EFragmentOriginMode::UseWorldOrigin;
	FText Stage;
	float Fraction = 0.f;
};

/** Editor-only serialized conversion/read/spawn queue. Worker results never call into UObjects. */
class FRAGMENTSEDITOR_API FFragmentsEditorImportQueue
{
public:
	explicit FFragmentsEditorImportQueue(UFragmentsImporterEditorSubsystem& InOwner);
	~FFragmentsEditorImportQueue();
	FString Enqueue(const FString& Path, EFragmentOriginMode Mode, FString& OutError);
	bool Cancel(const FString& IdOrModelGuid, FString& OutName);
	void CancelAll();
	bool CompleteModel(const FString& Guid, bool bSuccess, const FString& Error);
	bool Contains(const FString& IdOrModelGuid) const;
	bool OwnsModel(const FString& Guid) const;
	FString StreamingModelGuid() const;
	int32 Num() const;
	void GetJobs(TArray<FFragmentsEditorImportJob>& Out) const;
	FText StageText(const FString& IdOrModelGuid) const;
private:
	struct FState;
	TUniquePtr<FState> State;
};

// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
#pragma once
#include "CoreMinimal.h"

/** Hidden process with an isolated Node environment and kill-on-close ownership. No shell. */
class FIfcConverterProcess
{
public:
	FIfcConverterProcess();
	~FIfcConverterProcess();
	bool Start(const FString& Node, const FString& Script, const FString& Input, const FString& Output, FString& Error);
	void Read(TArray<uint8>& Stdout, TArray<uint8>& Stderr);
	bool HasExited(int32& Code) const;
	void Stop();
private:
	struct FImpl;
	TUniquePtr<FImpl> Impl;
};

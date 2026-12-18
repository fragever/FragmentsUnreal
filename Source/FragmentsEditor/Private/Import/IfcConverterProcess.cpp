// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
#include "Import/IfcConverterProcess.h"
#include "Misc/Paths.h"
#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include "Windows/WindowsHWrapper.h"
#endif

struct FIfcConverterProcess::FImpl
{
#if PLATFORM_WINDOWS
	HANDLE Process = nullptr;
	HANDLE Job = nullptr;
	HANDLE Out = nullptr;
	HANDLE Err = nullptr;
#endif
};

FIfcConverterProcess::FIfcConverterProcess() : Impl(MakeUnique<FImpl>()) {}
FIfcConverterProcess::~FIfcConverterProcess() { Stop(); }

bool FIfcConverterProcess::Start(const FString& Node, const FString& Script, const FString& Input, const FString& Output, FString& Error)
{
#if PLATFORM_WINDOWS
	Stop();
	SECURITY_ATTRIBUTES Security{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
	HANDLE OutWrite = nullptr, ErrWrite = nullptr;
	HANDLE InputHandle = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &Security, OPEN_EXISTING, 0, nullptr);
	if (InputHandle == INVALID_HANDLE_VALUE) { Error = TEXT("Cannot open converter input handle."); return false; }
	auto CloseChildHandles = [&]()
	{
		if (OutWrite) CloseHandle(OutWrite);
		if (ErrWrite) CloseHandle(ErrWrite);
		CloseHandle(InputHandle);
	};
	if (!CreatePipe(&Impl->Out, &OutWrite, &Security, 0) || !CreatePipe(&Impl->Err, &ErrWrite, &Security, 0))
	{
		Error = TEXT("Cannot create converter output pipes."); CloseChildHandles(); Stop(); return false;
	}
	SetHandleInformation(Impl->Out, HANDLE_FLAG_INHERIT, 0);
	SetHandleInformation(Impl->Err, HANDLE_FLAG_INHERIT, 0);
	// Per-child environment: never mutate the editor's process-wide environment.
	TArray<TCHAR> Environment;
	LPWCH Block = GetEnvironmentStringsW();
	if (!Block) { Error = TEXT("Cannot read converter environment."); CloseChildHandles(); Stop(); return false; }
	for (const TCHAR* Entry = Block; *Entry; Entry += FCString::Strlen(Entry) + 1)
	{
		const FString Value(Entry);
		if (Value.StartsWith(TEXT("NODE_OPTIONS="), ESearchCase::IgnoreCase) || Value.StartsWith(TEXT("NODE_PATH="), ESearchCase::IgnoreCase)) continue;
		Environment.Append(Entry, FCString::Strlen(Entry) + 1);
	}
	FreeEnvironmentStringsW(Block);
	Environment.Add(0);
	STARTUPINFOEXW Startup{};
	Startup.StartupInfo.cb = sizeof(Startup);
	Startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
	Startup.StartupInfo.hStdOutput = OutWrite;
	Startup.StartupInfo.hStdError = ErrWrite;
	Startup.StartupInfo.hStdInput = InputHandle;
	SIZE_T AttributeBytes = 0;
	InitializeProcThreadAttributeList(nullptr, 1, 0, &AttributeBytes);
	TArray<uint8> Attributes;
	Attributes.SetNumUninitialized(static_cast<int32>(AttributeBytes));
	Startup.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(Attributes.GetData());
	HANDLE Inherited[] = {OutWrite, ErrWrite, InputHandle};
	if (!InitializeProcThreadAttributeList(Startup.lpAttributeList, 1, 0, &AttributeBytes))
	{
		Error = TEXT("Cannot initialize converter handle isolation."); CloseChildHandles(); Stop(); return false;
	}
	const bool bAttributesOk = UpdateProcThreadAttribute(Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
		Inherited, sizeof(Inherited), nullptr, nullptr) != FALSE;
	FString Command = FString::Printf(TEXT("\"%s\""), *Node);
	if (!Script.IsEmpty()) Command += FString::Printf(TEXT(" \"%s\""), *Script);
	Command += FString::Printf(TEXT(" --input \"%s\" --output \"%s\""), *Input, *Output);
	PROCESS_INFORMATION Process{};
	const FString Directory = FPaths::GetPath(Node);
	const bool bCreated = bAttributesOk && CreateProcessW(*Node, Command.GetCharArray().GetData(), nullptr, nullptr, TRUE,
		CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT,
		Environment.GetData(), *Directory, &Startup.StartupInfo, &Process);
	const DWORD CreationError = GetLastError();
	DeleteProcThreadAttributeList(Startup.lpAttributeList);
	CloseChildHandles();
	if (!bCreated) { Error = FString::Printf(TEXT("Cannot start bundled IFC converter (Windows error %u)."), CreationError); Stop(); return false; }
	Impl->Process = Process.hProcess;
	Impl->Job = CreateJobObjectW(nullptr, nullptr);
	JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits{};
	Limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
	const bool bOwned = Impl->Job && SetInformationJobObject(Impl->Job, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits)) &&
		AssignProcessToJobObject(Impl->Job, Impl->Process);
	if (!bOwned || ResumeThread(Process.hThread) == static_cast<DWORD>(-1))
	{
		TerminateProcess(Impl->Process, 1); CloseHandle(Process.hThread); Stop();
		Error = TEXT("Cannot establish converter process ownership."); return false;
	}
	CloseHandle(Process.hThread);
	return true;
#else
	Error = TEXT("IFC conversion currently requires Windows Editor (x64)."); return false;
#endif
}

void FIfcConverterProcess::Read(TArray<uint8>& Stdout, TArray<uint8>& Stderr)
{
#if PLATFORM_WINDOWS
	auto Drain = [](HANDLE Pipe, TArray<uint8>& Bytes)
	{
		DWORD Available = 0;
		int32 Budget = 128 * 1024;
		while (Pipe && Budget > 0 && PeekNamedPipe(Pipe, nullptr, 0, nullptr, &Available, nullptr) && Available > 0)
		{
			uint8 Buffer[16384]; DWORD ReadBytes = 0;
			const DWORD Count = FMath::Min<DWORD>(Available, FMath::Min(Budget, static_cast<int32>(sizeof(Buffer))));
			if (!ReadFile(Pipe, Buffer, Count, &ReadBytes, nullptr) || ReadBytes == 0) break;
			Bytes.Append(Buffer, ReadBytes); Budget -= ReadBytes;
		}
	};
	Drain(Impl->Out, Stdout); Drain(Impl->Err, Stderr);
#endif
}

bool FIfcConverterProcess::HasExited(int32& Code) const
{
#if PLATFORM_WINDOWS
	if (Impl->Process && WaitForSingleObject(Impl->Process, 0) == WAIT_OBJECT_0)
	{
		DWORD Exit = 1; GetExitCodeProcess(Impl->Process, &Exit); Code = static_cast<int32>(Exit); return true;
	}
#endif
	return false;
}

void FIfcConverterProcess::Stop()
{
#if PLATFORM_WINDOWS
	if (Impl->Job) { CloseHandle(Impl->Job); Impl->Job = nullptr; }
	if (Impl->Process)
	{
		if (WaitForSingleObject(Impl->Process, 0) == WAIT_TIMEOUT) TerminateProcess(Impl->Process, 1);
		WaitForSingleObject(Impl->Process, 5000);
		CloseHandle(Impl->Process); Impl->Process = nullptr;
	}
	if (Impl->Out) { CloseHandle(Impl->Out); Impl->Out = nullptr; }
	if (Impl->Err) { CloseHandle(Impl->Err); Impl->Err = nullptr; }
#endif
}

#if PLATFORM_WINDOWS
#include "Windows/HideWindowsPlatformTypes.h"
#endif

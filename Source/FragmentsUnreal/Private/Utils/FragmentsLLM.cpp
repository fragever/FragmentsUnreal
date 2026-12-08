// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
// See FragmentsLLM.h.
#include "Utils/FragmentsLLM.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMemory.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "PhysicsEngine/BodySetup.h"
#include "UObject/UObjectIterator.h"
#include "RenderingThread.h"

LLM_DEFINE_TAG(FragFile);
LLM_DEFINE_TAG(FragParse);
LLM_DEFINE_TAG(FragItems);
LLM_DEFINE_TAG(FragProperties);
LLM_DEFINE_TAG(FragHISM);
LLM_DEFINE_TAG(FragMesh);
LLM_DEFINE_TAG(FragCollision);
LLM_DEFINE_TAG(FragMerge);
LLM_DEFINE_TAG(FragProxy);
LLM_DEFINE_TAG(FragRegistration);

namespace UE::Fragments::HeapScope
{
	static TAutoConsoleVariable<int32> CVarHeapScopes(TEXT("r.Fragments.HeapScopes"), 0,
		TEXT("1: FRAG_MEM_SCOPE adds each game-thread scope's change in live heap bytes to its tag (diagnostic; slow). ")
		TEXT("Fragments.HeapScopes prints the totals."));

	static const TCHAR* const Names[Num] = { TEXT("FragFile"), TEXT("FragParse"), TEXT("FragItems"), TEXT("FragProperties"),
		TEXT("FragHISM"), TEXT("FragMesh"), TEXT("FragCollision"), TEXT("FragMerge"), TEXT("FragProxy"), TEXT("FragRegistration") };

	struct FFrame { int32 Tag; int64 Start; int64 Children; };
	static int64 GBytes[Num] = {};
	static int64 GCalls[Num] = {};
	static TArray<FFrame> GStack;
	static int64 GFirstUsed = -1;

	static int64 Used() { return int64(FPlatformMemory::GetStats().UsedPhysical); }

	FScope::FScope(int32 InTag)
	{
		bActive = CVarHeapScopes.GetValueOnAnyThread() != 0 && IsInGameThread() && InTag >= 0 && InTag < Num;
		if (!bActive) return;
		if (GStack.Max() < 64) GStack.Reserve(64);
		const int64 Now = Used();
		if (GFirstUsed < 0) GFirstUsed = Now;
		GStack.Push({ InTag, Now, 0 });
	}

	FScope::~FScope()
	{
		if (!bActive || GStack.Num() == 0) return;
		const FFrame F = GStack.Pop(EAllowShrinking::No);
		const int64 Delta = Used() - F.Start;
		GBytes[F.Tag] += Delta - F.Children;
		++GCalls[F.Tag];
		if (GStack.Num() > 0) GStack.Last().Children += Delta;
	}

	static FAutoConsoleCommand GPrint(TEXT("Fragments.HeapScopes"),
		TEXT("Prints the live heap bytes each FragmentsUnreal tag added while r.Fragments.HeapScopes was 1."),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			const int64 Now = Used();
			int64 Sum = 0;
			for (int32 i = 0; i < Num; ++i)
			{
				Sum += GBytes[i];
				UE_LOG(LogTemp, Display, TEXT("HEAPSCOPE %-17s %9.1f MB  %8lld scope(s)"), Names[i], double(GBytes[i]) / 1048576.0, GCalls[i]);
			}
			const double SinceFirst = GFirstUsed >= 0 ? double(Now - GFirstUsed) / 1048576.0 : 0.0;
			UE_LOG(LogTemp, Display, TEXT("HEAPSCOPE tagged %.1f MB; live heap %.1f MB, %.1f MB since the first scope (the rest of that is untagged)"),
				double(Sum) / 1048576.0, double(Now) / 1048576.0, SinceFirst);
		}));

	// Which runtime meshes still hold CPU copies after their upload. Groups: transient meshes with bAllowCPUAccess
	// (LOD0 templates), transient without (merged LOD1 cells, proxies), cooked assets. Index bytes are exact (a discard empties
	// the storage); vertex bytes are what the buffers would hold (their pointer is not cleared on a discard), so the probe below
	// measures them by freeing.
	static FAutoConsoleCommand GMeshCensus(TEXT("Fragments.MeshCpuCensus"),
		TEXT("Logs index bytes still held on the CPU and vertex sizes for transient (runtime) and cooked static meshes."),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			struct FGroup { int32 Meshes = 0; int64 IndexHeld = 0; int64 VertexSize = 0; int32 BodySetups = 0; };
			FGroup G[3]; const TCHAR* GN[3] = { TEXT("runtime, CPU access"), TEXT("runtime, no CPU access"), TEXT("cooked asset") };
			for (TObjectIterator<UStaticMesh> It; It; ++It)
			{
				UStaticMesh* M = *It;
				const FStaticMeshRenderData* RD = M ? M->GetRenderData() : nullptr;
				if (!RD) continue;
				const int32 K = M->HasAnyFlags(RF_Transient) ? (M->bAllowCPUAccess ? 0 : 1) : 2;
				++G[K].Meshes;
				if (M->GetBodySetup()) ++G[K].BodySetups;
				for (const FStaticMeshLODResources& L : RD->LODResources)
				{
					G[K].IndexHeld += L.IndexBuffer.GetAllocatedSize() + L.DepthOnlyIndexBuffer.GetAllocatedSize();
					G[K].VertexSize += int64(L.VertexBuffers.PositionVertexBuffer.GetNumVertices()) * L.VertexBuffers.PositionVertexBuffer.GetStride()
						+ L.VertexBuffers.StaticMeshVertexBuffer.GetResourceSize()
						+ int64(L.VertexBuffers.ColorVertexBuffer.GetNumVertices()) * L.VertexBuffers.ColorVertexBuffer.GetStride();
				}
			}
			for (int32 k = 0; k < 3; ++k)
			{
				UE_LOG(LogTemp, Display, TEXT("MESHCPU %-24s %6d mesh(es)  index bytes held %8.1f MB  vertex size %8.1f MB  %d with a BodySetup"),
					GN[k], G[k].Meshes, double(G[k].IndexHeld) / 1048576.0, double(G[k].VertexSize) / 1048576.0, G[k].BodySetups);
			}
		}));

	static FAutoConsoleCommand GProbeRelease(TEXT("Fragments.ProbeReleaseMeshCpu"),
		TEXT("Frees the vertex CPU copies of runtime meshes without CPU access (bAllowCPUAccess false) and logs the live heap ")
		TEXT("before and after. If they were already discarded, nothing changes. Diagnostic."),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			FlushRenderingCommands();
			const int64 Before = Used();
			int32 N = 0;
			for (TObjectIterator<UStaticMesh> It; It; ++It)
			{
				UStaticMesh* M = *It;
				FStaticMeshRenderData* RD = M ? M->GetRenderData() : nullptr;
				if (!RD || !M->HasAnyFlags(RF_Transient) || M->bAllowCPUAccess) continue;
				ENQUEUE_RENDER_COMMAND(FragProbeReleaseMeshCpu)([RD](FRHICommandListImmediate&)
				{
					for (FStaticMeshLODResources& L : RD->LODResources)
					{
						L.VertexBuffers.PositionVertexBuffer.CleanUp();
						L.VertexBuffers.StaticMeshVertexBuffer.CleanUp();
						L.VertexBuffers.ColorVertexBuffer.CleanUp();
					}
				});
				++N;
			}
			FlushRenderingCommands();
			const int64 After = Used();
			UE_LOG(LogTemp, Display, TEXT("MESHCPU probe: %d runtime mesh(es) without CPU access; live heap %.1f -> %.1f MB (%.1f MB freed)"),
				N, double(Before) / 1048576.0, double(After) / 1048576.0, double(Before - After) / 1048576.0);
		}));
}

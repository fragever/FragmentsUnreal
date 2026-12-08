// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
// Where FragmentsUnreal's import memory goes.
// - LLM tags for an -llm run on Win64 (the web platform has no LLM). Each tag covers the allocations made inside its scope,
//   tasks launched there included; an inner scope wins. Compiles to nothing without LLM.
// - Heap scopes for the web: with r.Fragments.HeapScopes 1, each FRAG_MEM_SCOPE adds the change in the allocator's live
//   bytes (FPlatformMemory::GetStats().UsedPhysical, emmalloc's in-use figure on Wasm) over its game-thread scope to its tag,
//   minus what nested scopes took. On the phone path (-nothreading) the import runs on the game thread, so the totals name
//   what each part holds. Fragments.HeapScopes prints them. Off by default: GetStats walks the allocator's free lists.
#pragma once
#include "CoreMinimal.h"
#include "HAL/LowLevelMemTracker.h"

LLM_DECLARE_TAG(FragFile);          // .frag read and inflate (the decompressed buffer the model keeps)
LLM_DECLARE_TAG(FragParse);         // LoadFragmentFromBuffer: flatbuffer views, model wrapper, item maps
LLM_DECLARE_TAG(FragItems);         // ProcessLoadedFragment / SpawnFragmentModel: item trees, actors
LLM_DECLARE_TAG(FragProperties);    // property sets collected per item
LLM_DECLARE_TAG(FragHISM);          // HISM spawn queue, buckets and instances
LLM_DECLARE_TAG(FragMesh);          // shell mesh builds and render data (LOD0 templates, CPU copies included)
LLM_DECLARE_TAG(FragCollision);     // runtime complex collision (tri-mesh cook and BodySetups)
LLM_DECLARE_TAG(FragMerge);         // LOD1 cell merges
LLM_DECLARE_TAG(FragProxy);         // far proxy builds
LLM_DECLARE_TAG(FragRegistration);  // registration manager: cells, promotions, filters

namespace UE::Fragments::HeapScope
{
	enum ETag : int32 { FragFile, FragParse, FragItems, FragProperties, FragHISM, FragMesh, FragCollision, FragMerge, FragProxy, FragRegistration, Num };

	struct FScope
	{
		explicit FScope(int32 InTag);
		~FScope();
		bool bActive = false;
	};
}

#define FRAG_MEM_SCOPE(Tag) \
	LLM_SCOPE_BYTAG(Tag); \
	UE::Fragments::HeapScope::FScope PREPROCESSOR_JOIN(FragHeapScope_, __LINE__)(UE::Fragments::HeapScope::Tag)

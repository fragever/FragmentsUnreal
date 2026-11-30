// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant

#pragma once

#include "CoreMinimal.h"
#include "Utils/FragmentsUtils.h"

class UFragmentModelWrapper;

namespace UE::Fragments::Metadata
{
	/** The attribute that holds a property's or quantity's value, never its Name or Description. Null when there is none. */
	const FItemAttribute* FindPropertyValue(const TArray<FItemAttribute>& Attributes);

	/** Property sets, materials, classifications and type for one local id. Read from the FlatBuffer on demand. */
	struct FGatheredElement
	{
		TArray<FFragmentPropertySetGroup> Sets;
		TArray<FFragmentMaterialInfo> Materials;
		TArray<FFragmentClassificationInfo> Classifications;
		FString TypeName;
		int64 TypeLocalId = INDEX_NONE;
	};

	FGatheredElement Gather(UFragmentModelWrapper* Wrapper, int64 LocalId);
}

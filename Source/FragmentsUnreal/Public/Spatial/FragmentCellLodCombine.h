// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
#pragma once

#include "CoreMinimal.h"
#include "Spatial/FragmentRegistrationManager.h"   // ECellLodState, FCellRegistrationData

struct FConvexVolume;

namespace UE::Fragments::CellLod
{
    /** Combine one cell's per-view target states into the single state to apply. */
    bool CombineTargetStates(TConstArrayView<ECellLodState> PerViewStates, ECellLodState& OutCombined);

    /** Distance gate for an in-frustum cell that has a merged mesh: LOD1 beyond UpperCm, LOD0 inside LowerCm. */
    FRAGMENTSUNREAL_API ECellLodState ResolveDistanceBand(
        ECellLodState Current, double DistCm, float LowerCm, float UpperCm);

    /** The console-variable rules DecideTargetState follows, passed in so tests can set them. */
    struct FDecideRules
    {
        /** r.Fragments.LODDebug.ForceAllToLOD1: every cell with a merged mesh at LOD1, no frustum, no filter. */
        bool bForceAllToLOD1 = false;
        /** r.Fragments.LOD.CapAtLOD1: no distance promotion to LOD0; only a clicked (hot-promoted) cell gets it. */
        bool bCapAtLOD1 = false;
    };

    /** One cell's target state for one view. bDoFrustum false draws cells out of view (r.Fragments.ShowAll). */
    FRAGMENTSUNREAL_API ECellLodState DecideTargetState(
        const FCellRegistrationData& Cell, const FVector& CameraLocation, const FConvexVolume& ViewFrustum,
        bool bDoFrustum, float PromoteCm, float HysteresisCm, const FDecideRules& Rules);

    /** A cell's state once its merge settles (finished or failed). */
    FRAGMENTSUNREAL_API ECellLodState StateWhenMergeSettles(ECellLodState Current);
}

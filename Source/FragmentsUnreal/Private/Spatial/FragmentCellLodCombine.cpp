// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
#include "Spatial/FragmentCellLodCombine.h"
#include "Components/StaticMeshComponent.h"
#include "ConvexVolume.h"

namespace UE::Fragments::CellLod
{
    bool CombineTargetStates(TConstArrayView<ECellLodState> PerViewStates, ECellLodState& OutCombined)
    {
        if (PerViewStates.IsEmpty())
        {
            return false;
        }

        // MIN, not max -- the enum runs Active_LOD0=0, Merged_LOD1=1, Skipped=2, so the numerically smallest value is the most detailed one.
        uint8 Best = static_cast<uint8>(PerViewStates[0]);
        for (const ECellLodState S : PerViewStates)
        {
            Best = FMath::Min(Best, static_cast<uint8>(S));
        }
        OutCombined = static_cast<ECellLodState>(Best);
        return true;
    }

    ECellLodState ResolveDistanceBand(ECellLodState Current, double DistCm, float LowerCm, float UpperCm)
    {
        if (DistCm > UpperCm) { return ECellLodState::Merged_LOD1; }
        if (DistCm < LowerCm) { return ECellLodState::Active_LOD0; }
        // Hysteresis holds only between the two visible states.
        if (Current == ECellLodState::Active_LOD0 || Current == ECellLodState::Merged_LOD1) { return Current; }
        return DistCm < 0.5 * (static_cast<double>(LowerCm) + UpperCm)
            ? ECellLodState::Active_LOD0 : ECellLodState::Merged_LOD1;
    }

    ECellLodState DecideTargetState(
        const FCellRegistrationData& Cell, const FVector& CameraLocation, const FConvexVolume& ViewFrustum,
        bool bDoFrustum, float PromoteCm, float HysteresisCm, const FDecideRules& Rules)
    {
        const bool bHasMerged = IsValid(Cell.MergedComponent) && !Cell.bMergeInFlight;

        // Debug override: force every cell with an available merged component into Merged_LOD1, bypassing frustum + distance gates.
        if (Rules.bForceAllToLOD1)
        {
            return bHasMerged ? ECellLodState::Merged_LOD1 : ECellLodState::Active_LOD0;
        }

        // User-driven floor filter wins over distance and HotPromoteOverride.
        if (Cell.bFilterHidden)
        {
            return ECellLodState::Skipped;
        }

        // Defensive clamp: if a user sets HysteresisCm >= PromoteCm, the lower band edge (PromoteCm - HysteresisCm) goes ≤0 and a Merged_LOD1 cell in that range can never demote back to Active_LOD0 (distance is always ≥0).
        const float ClampedHysteresisCm = FMath::Min(HysteresisCm, PromoteCm * 0.5f);

        // Reject cells outside the view frustum.
        if (bDoFrustum && Cell.WorldBounds.IsValid &&
            !ViewFrustum.IntersectBox(
                Cell.WorldBounds.GetCenter(), Cell.WorldBounds.GetExtent()))
        {
            return ECellLodState::Skipped;
        }

        // Keep explicitly promoted cells at full detail.
        if (Cell.HotPromoteOverride)
        {
            return ECellLodState::Active_LOD0;
        }

        // No merged mesh available → pin at Active_LOD0 regardless of distance.
        if (!bHasMerged)
        {
            return ECellLodState::Active_LOD0;
        }

        // Capped: LOD1 however close the camera is. Only the click above reaches LOD0.
        if (Rules.bCapAtLOD1)
        {
            return ECellLodState::Merged_LOD1;
        }

        // Apply the distance gate with hysteresis.
        const double DistSq = Cell.WorldBounds.IsValid
            ? Cell.WorldBounds.ComputeSquaredDistanceToPoint(CameraLocation)
            : 0.0;
        const double Dist = FMath::Sqrt(DistSq);

        const float UpperBound = PromoteCm + ClampedHysteresisCm;
        const float LowerBound = PromoteCm - ClampedHysteresisCm;

        return ResolveDistanceBand(Cell.LodState, Dist, LowerBound, UpperBound);
    }

    ECellLodState StateWhenMergeSettles(ECellLodState Current)
    {
        return Current == ECellLodState::Merged_LOD1 ? ECellLodState::Skipped : Current;
    }
}

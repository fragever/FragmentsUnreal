# Unreal tessellation: cause, fix and verification

## Cause

Native files store shell triangles directly. Unreal sent those already-triangulated
faces back through the general polygon projection/cleanup/libtess2 path. Its
collinearity, normalization and contour tolerances rejected thin valid triangles;
projection also introduced unnecessary precision loss. Native output contains more
triangle profiles than the web converter's merged polygon output, so it was
affected more often. This was an Unreal authoring-path issue, not missing IFC data.

Some profiles are genuinely zero-area or collapse in Unreal's float-centimetre
vertex storage. They must be rejected explicitly rather than turned into fabricated
triangles by rounding. Not every previously failed profile was recoverable.

## Fix

`FragmentShellAuthoring::TriangulatePolygonWithHoles` now preserves three-point,
hole-free triangles directly, with their original coordinates and winding. It
rejects invalid indices/non-finite values and triangles with zero cross product in
either source coordinates or final float vertex storage. No arbitrary minimum
triangle area is imposed. Polygons with holes and other contours still use libtess2.

This changes Unreal mesh authoring for both producers, not their serialized files.
Warnings were not disabled or downgraded. Source/float-degenerate profiles remain
counted in `FShellAuthorStats::FailedProfiles`.

## Measured results

Same four input files, same Unreal 5.7.4 editor target, before/after authoring fix:

| Model / producer | Warnings before → after | Triangles authored before → after | Failed profiles before → after |
| --- | ---: | ---: | ---: |
| School native | **48 → 0** | **124,248 → 125,974** | 2,905 → 1,179 |
| School web/reference | **2 → 1** | **40,663 → 42,967** | 2,411 → 107 |
| Office native | **17 → 0** | **28,672 → 28,682** | 64 → 54 |
| Office web/reference | **0 → 0** | **23,247 → 23,247** | 0 → 0 |

Native therefore meets or improves on web/reference warning counts for both models.
The remaining native rejected profiles are degenerate under the explicit source
or float-storage tests. The proof asserts that **every native triangle passing
those validity checks survives mesh authoring**, rather than merely checking logs.
The remaining reference warning is an 11-point polygon, outside the triangle path.

## Regression coverage

- Tiny short-edge triangle, thin/sliver triangle, reversed winding and exact
  coordinate preservation.
- Collinear triangles, float-collapsed triangles and source-collinear triangles
  that float rounding would incorrectly turn into nonzero-area triangles.
- Real native files assert retained valid-triangle counts; normal polygon, mesh
  extraction, import and lifecycle regression tests still pass.
- **Full `FragmentsUnreal` suite: 179 tests, zero failures** (159 clean successes,
  20 successes with warnings, including expected warnings from other tests).

Evidence under `Intermediate/NativeIfcProof`:

- Baseline: `TessBaselineReport/index.json`, `TessBaseline.log`.
- Final: `TessFinalReport/index.json`, `TessFinal.log`.
- Inputs: `TessellationInputs` (unchanged between measurements).
- Additional classifier: `tess-triangle-classification.json` and
  `diagnose-tessellation.mjs`. JavaScript and compiled floating-point predicates
  can differ on near-collinear data; Unreal's actual counters/assertions are the
  acceptance evidence.

Rebuild/restart Unreal to use the fix. Optional manual verification: import native
and reference school/office `.frag` files from `TessellationInputs`, compare the
same close-up views, and check faces, winding and materials. Headless checks do
not replace viewport/lighting validation.

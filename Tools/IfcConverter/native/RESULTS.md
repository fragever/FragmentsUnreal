# Native converter comparison — 2026-12-18

Windows x64, MSVC 19.38 / Visual Studio 2022, native web-ifc 0.0.77, reference
`@thatopen/fragments` 3.6.1 / web-ifc 0.0.77. Both producers wrote raw 3.6.1 files.
The executable ran from the user-designated debug folder; Defender settings were
not changed. The production plugin converter was not replaced.

## Targeted follow-up: critical wall fixed

The 60 cm open-house discrepancy was **our exporter's cache identity bug**, not a
native/WASM boolean engine discrepancy. A trace showed that walls 268 and 281 both
use geometry ID 252 but generate different cut meshes: native raw areas were
46.1895844 and 44.5043844 m². The cache reused wall 268's mesh for wall 281 because
its key included only source ID and scale. The earlier engine diagnosis was wrong.

The cache now also fingerprints the processed vertex/index contents and separates
reinforcing-bar representation mode. The targeted comparison matches wall 281
within the existing tolerances; open-house geometry passes **33/35** elements,
with only the two known reference roof-face differences remaining. The new mapped
walls regression, assembly regression and BIG-shell regression pass.

Evidence: `Intermediate/NativeIfcProof/openhouse-trace.log` and
`CacheFixOpenHouse/0-IfcOpenHouse_IFC4/comparison.json`. The nine-file totals and
timings below are the **pre-fix baseline**. The full suite has not been rerun after
this narrowly scoped fix; no updated global mismatch total is claimed.

## Real-model suite

**School/duplex follow-up:** all five remaining school/duplex differences are also
confirmed reference transform-rounding effects. With rounding disabled only in a
diagnostic reference process, full comparisons pass for school (1,526 geometry
elements) and duplex (236). See [SCHOOL-DUPLEX-DIAGNOSIS.md](SCHOOL-DUPLEX-DIAGNOSIS.md).
The latest user-run normal suite's twelve differences are now accounted for:
ten transform-rounding effects and two reference roof-face losses.

**Office follow-up:** all 11 office differences are now explained. Six came from
an uninitialized native winding matrix and are fixed; five come from reference
transform rounding. Office now passes 897/902 checks against the normal exporter,
and 902/902 against a diagnostic reference preserving exact transforms. See
[OFFICE-DIAGNOSIS.md](OFFICE-DIAGNOSIS.md). Totals below remain the original baseline.

Every exported item's ID, category, GUID and attributes, every serialized relation,
the spatial hierarchy and source header/CRS metadata match across all nine inputs:
**38,749 items**, with no missing/extra items or data mismatches.

Of **2,831 geometry-bearing elements**, **2,812 pass** the documented geometry
checks and **19 differ**. Sample counts agree in every model. Comparisons cover
shell surfaces and analytic reinforcing-bar parameters; sampled surface checks
are not exhaustive geometric/visual equivalence.

| Input | Schema | Items | Samples | Geometry passing / total | Result |
| --- | --- | ---: | ---: | ---: | --- |
| just_wall | IFC4 | 34 | 1 | 1 / 1 | Match |
| dedup_repro | IFC4 | 9 | 2 | 2 / 2 | Match |
| property-values | IFC4 | 10 | 0 | 0 / 0 | Match; properties only |
| school_str | IFC4 | 13,357 | 1,529 | 1,523 / 1,526 | 3 geometry differences |
| AC20-FZK-Haus | IFC4 | 8,400 | 252 | 90 / 90 | Match |
| IfcOpenHouse_IFC4 | IFC4 | 51 | 38 | 32 / 35 | 3 geometry differences |
| duplex | IFC2x3 | 7,156 | 713 | 234 / 236 | 2 geometry differences |
| Office_A_20110811 | IFC2x3 | 9,116 | 1,560 | 891 / 902 | 11 geometry differences |
| KIT-Simple-Road-Test-Web-IFC4x3_RC2 | IFC4x3 RC2 | 616 | 39 | 39 / 39 | Match |

Inputs are identified by SHA-256 in `model-suite.json`; the five public house/road
inputs come from the already pinned web-ifc source archive. External models are
not added to plugin source/distribution. Raw reports are under
`Intermediate/NativeIfcProof/RealModelsFinal`.

## Remaining geometry differences

- School: IDs **10122, 13411, 13866**, maximum sampled distances about **3.08 mm,
  0.53 mm, 0.53 mm**. Raw web-ifc/WASM surface areas agree closely with native;
  differences appear during the reference's Fragments profile processing.
- Duplex: IDs **32096, 32115**, about **1.42 mm**. Raw web-ifc/WASM area also agrees
  closely with native rather than the processed reference.
- Open house: roof IDs **189, 190** differ because reference Fragments shells
  contain four faces instead of six: native and raw web-ifc/WASM have 12 triangles
  and approximately 93.0969 m²; the processed reference has 8 triangles and
  85.7529 m². Native retains those source faces. Wall **281** has a separate
  initially appeared to have a native/WASM geometry discrepancy: raw WASM and processed reference area were
  approximately 44.5044 m², versus native 46.1896 m², with a sampled surface
  difference up to **0.60 m**. This is now resolved by the cache fix above.
- Office: IDs **180, 829, 950, 961, 982, 1001, 1128, 42268, 42271, 42272, 42273**.
  Detailed metrics are in the report. Raw WASM diagnostics are retained for further
  isolation; these cases are not declared acceptable or silently filtered.

`Run-ModelSuite.ps1` therefore returns nonzero. Known IDs in `model-suite.json`
document the current baseline rather than turn differences into passes.

## Validation

**Tessellation follow-up:** the Unreal triangle-preservation fix reduces native
school/office warnings to **0/0**, versus reference **1/0**, and restores 1,726/10
native triangles. All 179 regression tests pass. Degenerate profiles stay counted.
See [TESSELLATION-RESULTS.md](TESSELLATION-RESULTS.md); warning counts below are
historical measurements before this authoring fix.

- Original and altered wall proofs pass, including GUID/ID changes, Unicode,
  dimensions/properties, strict 3.6.1 verification and negative cases.
- Node comparator and native integration regressions pass. The project-owned
  assembly covers six samples across wall/slab/beam/column/door classes, rotated
  instances, geometry reuse, string/integer/real/boolean/logical/list properties,
  quantities, type/material links and projected CRS/map-conversion metadata.
- A generated 66,000-point IFC creates a BIG shell and passes the model comparison.
  This tests index width, not large-building performance limits.
- Unreal 5.7.4 editor target builds. **20 importer proof tests pass**, with
  17 clean successes and 3 successes with warnings, zero failures. These cover
  both producers' nine real-model outputs and the initial assembly outputs,
  strict schema/semantic acceptance, actual loading, all shell authoring and the
  assembly's existing typed property-query API. Property-only models assert
  expected zero samples. Native school/office runs logged **48/17** libtess2
  zero-vertex profile warnings; reference school logged **2**. A successful shell
  build does not prove every triangle survived Unreal tessellation. These warnings
  must be resolved or explained during renderer validation, not hidden by the
  serialized-file comparison.
- The updated logical/CRS assembly also passed a final two-test Unreal run with
  no warnings or failures (`UnrealAssemblyFinalReport/index.json`).

Evidence: `Intermediate/NativeIfcProof/UnrealExpandedReport/index.json`,
`ExpandedWallsVerified/comparison-summary.json`, `RealModelsFinal/comparison-summary.json`,
and the `*-raw-geometry.json` files under `Intermediate/NativeIfcProof`.

## Size/performance observations

Single-run process wall times include startup and are development observations,
not performance guarantees. School conversion took about **379 ms native** versus
**1,506 ms reference** in this run. Native raw output was **8,461,880 bytes** versus
**2,645,144 bytes**, with 884 native shells versus 297 reference shells. Source-ID
geometry reuse is implemented; upstream geometry hashing, coplanar merging and
compact serialization optimizations are not. No native peak-memory or viewport
performance guarantee is made.

## Before replacing the production converter

1. Rerun the full suite after the cache fix and review remaining geometry
   differences against source and rendered models. Agreement with a reference
   that drops faces is not itself a reason to drop native faces.
2. Validate curve mesh rendering, further materials/units/georeferencing cases,
   malformed files, larger datasets and other supported Unreal versions.
3. Port remaining grid/alignment curves or define explicit supported scope;
   they currently fail with a clear error.
4. Add compression/size optimization and production IPC, progress, cancellation,
   manifests, distribution and editor-provider integration while preserving the
   existing model handle/reimport behavior.

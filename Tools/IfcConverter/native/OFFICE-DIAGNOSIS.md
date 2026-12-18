# Office model: all 11 differences explained

Input: pinned `Office_A_20110811.ifc` from `model-suite.json`. Investigation
compared native output, normal Fragments 3.6.1 output, raw web-ifc/WASM triangles,
and diagnostic exports disabling individual reference processing stages.

## Six reversed elements: native uninitialized matrix, fixed

IDs: **829, 950, 961, 982, 1001, 1128**. Surface positions agreed within roughly
3–10 micrometres, but signed volumes had opposite signs. Raw WASM triangle winding
agreed with the reference exporter. Matrices had positive determinant, so these
were not intentional reflected instances. Disabling geometry hashing did not help.

In the pinned native web-ifc `IfcGeometryProcessor::AddComposedMeshToFlatMesh`,
`IfcPlacedGeometry geometry;` leaves its GLM matrix uninitialized. The code calls
`geometry.testReverse()` before assigning `geometry.transformation`. That reads
uninitialized memory and can reverse faces incorrectly on native builds.

CMake now generates a build copy that initializes the matrix to
`_coordinationMatrix * newMatrix` immediately after declaration, before the
winding test. The verified source extraction remains unchanged. This is a local
native-engine patch, not a change to the installed reference converter.

The fix removes all six winding differences. Regression coverage checks that these
IDs do not reappear, alongside the mapped-opening, shared-instance and BIG-shell
regressions.

## Five small deviations: reference transform rounding, confirmed

IDs: **180, 42268, 42271, 42272, 42273**. Maximum sampled deviations are approximately
**0.271, 0.364, 0.364, 0.379, 0.379 mm** respectively.

The reference `IfcFileReader.decompose()` rounds the first transform basis column
to three decimal places and other components/positions to five. Native retains
the original transform precision. Disabling that rounding in a diagnostic-only
reference process removes all five differences. Native output is not deliberately
rounded to reproduce this loss of precision.

## Controlled results

| Native winding fix | Reference diagnostic | Office geometry checks passing |
| --- | --- | ---: |
| Before | Normal exporter | 891 / 902 |
| Before | Disable geometry hash deduplication | 891 / 902 |
| Before | Preserve exact transforms | 896 / 902 |
| After | Normal exporter | 897 / 902 |
| After | Preserve exact transforms | **902 / 902** |
| After | Exact transforms + no hash deduplication | **902 / 902** |

Data and source metadata match in the final diagnostic comparison too. No
comparison tolerances were relaxed. The normal exporter still produces the five
rounding differences, so the normal comparison correctly returns a nonzero exit.

Evidence under `Intermediate/NativeIfcProof`:

- `OfficeWindingFixed/0-Office_A_20110811/comparison.json`
- `office-winding-raw.json`
- `office-diagnosis.json` (before native fix)
- `office-diagnosis-fixed.json` (after native fix)

`diagnose-reference.mjs` supports `--no-hash-dedup` and `--exact-transforms` for
reproduction. Its files are explicitly marked diagnostic, not normal exports.
This focused investigation does not constitute a new full nine-model or viewport
validation run.

# School and duplex: reference transform rounding confirmed

The remaining five differences have the same cause as the five small office
deviations: reference `IfcFileReader.decompose()` rounds the first transform basis
column to 3 decimal places and other components/positions to 5. This introduces
small placement/orientation distortions; native preserves the source precision.

| Model / entity | Normal reference: maximum sampled difference | Unrounded reference |
| --- | ---: | --- |
| school 10122 | 3.078 mm | Pass |
| school 13411 | 0.525 mm | Pass |
| school 13866 | 0.525 mm | Pass |
| duplex 32096 | 1.417 mm | Pass |
| duplex 32115 | 1.417 mm | Pass |

Controlled test: regenerate native output with the current fixed executable, then
generate reference output with `diagnose-reference.mjs --exact-transforms`.
Geometry hashing, profile processing, IFC input and comparison tolerances remain
unchanged. Compare both outputs using `readModel` / `compareModels` from
`model-comparison.mjs`.

Results:

- School: all **1,526/1,526** geometry elements pass; full model comparison matches.
- Duplex: all **236/236** geometry elements pass; full model comparison matches.
- No missing/extra items, changed attributes or other data mismatches.
- No native code or comparison-tolerance changes were required for this result.

Evidence: `Intermediate/NativeIfcProof/SchoolDuplexDiagnosis/analysis.json`, native
files and diagnostic reference files in that directory. The diagnostic reference
files are explicitly marked as modified processing, not normal converter output.

Together with the office diagnosis, ten of the twelve differences in the latest
normal nine-model run are confirmed reference transform-rounding effects. The
other two are the already diagnosed reference roof-face losses. This explains
that comparison suite; it does not replace viewport/renderer validation or resolve
the previously recorded Unreal tessellation warnings.

# Experimental native IFC converter

Standalone C++ IFC → raw Fragments **3.6.1**, using the same pinned **web-ifc
0.0.77** source revision as the current converter. The wall proof now handles
multiple elements, instances, materials, properties and real buildings. It
identifies itself as `FragmentsUnreal/native-ifc-experimental` version 0.2.0.

**Windows Editor imports now use this converter by default.** Nine IFC models
have been compared: data matches in all nine; five pass all geometry checks and
four retain differences. See [RESULTS.md](RESULTS.md) for measurements and gaps.

Unreal triangle preservation now removes native school/office tessellation
warnings and restores valid faces; see [TESSELLATION-RESULTS.md](TESSELLATION-RESULTS.md).

## Implemented and exercised

- IFC2x3, IFC4 and IFC4x3 schema tables; pinned default exporter class filters
  (149 geometry classes, 325 total data/geometry classes).
- Multiple elements and placed samples; rotation, translation, scale, shared
  geometry, per-instance material and transparent-space behavior.
- Triangulated shells, including **BIG shells with more than 65,535 points**.
  Upstream coplanar profile reconstruction and geometry hashing are not ported.
- Reinforcing-bar circle extrusions, straight axes and analytic circular arcs.
  Non-uniform scale for circle extrusions and sheared instances fail explicitly.
- IDs, GUIDs, categories, schema-defined attributes, typed scalar values,
  booleans/logical values, numeric measures, lists, bounded/enumerated/table
  properties, quantities and material/type/property links.
- Default inverse relationships, spatial hierarchy, unit scaling, source header
  metadata, storey/site elevations and projected CRS/map-conversion metadata.
- Independent strict 3.6.1 verification before output. Existing paths rejected.
  The verifier uses Unreal's table traversal budget rather than FlatBuffers'
  default one-million-table limit: large triangle-profile models can exceed that
  default while remaining valid. Depth, alignment and structural checks remain enabled.

Grid and alignment curve export is explicitly rejected pending its own port.
The editor uses protocol-v1 progress and its existing process cancellation,
derived Fragments paths and model handles. `../Build-NativeBundle.ps1` builds the
standalone executable and corresponding-source/license bundle; releases include
it without requiring Node, downloads or end-user scripts. Compressed output,
content-keyed reimport caching and visual-fidelity acceptance remain pending. Matching these
fixtures does not establish support for every entity in the three schema families.

## Build and run

Windows x64, Visual Studio 2022 C++ tools, a Windows SDK and CMake are required.
From the plugin root:

```powershell
.\Tools\IfcConverter\native\Build-Proof.ps1
```

Downloads and generated binaries stay under `Intermediate/NativeIfcProof`.
`-Offline` reuses cached archives; `-CMake <path>` overrides CMake discovery.
Archives are SHA-256 checked. Seven native header dependencies retain the
revisions from web-ifc 0.0.77's CMake file in `dependencies.json`. Native upstream
source extraction remains unchanged. CMake applies a narrowly scoped matrix
initialization fix to a build copy of `IfcGeometryProcessor.cpp`; see
[OFFICE-DIAGNOSIS.md](OFFICE-DIAGNOSIS.md). Source/license files remain in prepared trees.
This is not a self-contained release distribution.

The executable has **no Node, JavaScript, npm or WASM runtime dependency**:

```powershell
.\Intermediate\NativeIfcProof\build-vs2022\Release\native-ifc-proof.exe C:/Models/building.ifc C:/Models/building.frag
```

On this machine the user-designated executable test folder is
`C:\Users\jairo.picott\debug`. Defender blocked launches from Intermediate, while
the test copy ran without changing Defender settings. The current copy is recorded
in ignored `Intermediate/NativeIfcProof/debug-executable.txt`. Update that copy
after rebuilding and pass it with `--executable` below. This local arrangement is
not an end-user installation requirement.

## Compare with the current converter

Node is used **only by developer tooling to run the reference and compare files**.
Prepare the existing bundle and source tool's locked npm dependencies as described
in the parent README. Use a fresh output directory for each run:

```powershell
.\Binaries\ThirdParty\IfcConverter\Win64\node.exe .\Tools\IfcConverter\native\compare-models.mjs --executable C:/Users/jairo.picott/debug/<test-folder>/native-ifc-proof.exe --output-dir Intermediate/NativeIfcProof/MyComparison --input C:/Models/building.ifc
```

Repeat `--input` for a batch. Both files are strict-schema verified before reading.
The report compares every exported item, attribute, GUID, relationship, hierarchy
edge and source metadata field, excluding producer/version identity. Geometry is
compared by element across representation partitions:

- Shells are triangulated with their holes; standard and BIG profiles are read.
- Bounds use an absolute 0.1 mm distance limit; surface area and oriented volume
  use relative `1e-4` with a unit-sized absolute floor. Material surface areas
  are checked too.
- Bidirectional sampled surface distance must be at most 0.1 mm. Up to 256
  triangles per direction contribute vertices and centroids, using a local BVH.
  This is a sampled test, not exhaustive surface equivalence or visual QA.
- Circle-extrusion radii, ordered world-space axes, arc parameters and assigned
  materials are compared numerically, not converted into shell triangles.

File bytes, model GUIDs, timestamps, profile/triangle counts and deduplication are
expected to differ. `comparison-summary.json` and per-case `comparison.json` retain
all mismatching IDs and metrics. **Differences return a nonzero exit code**, even
when they are already known; they are not silently accepted as a passing suite.

Reproduce the nine-file suite with source-hash validation:

```powershell
.\Tools\IfcConverter\native\Run-ModelSuite.ps1 -Executable C:/Users/jairo.picott/debug/<test-folder>/native-ifc-proof.exe -FragmentsCheckout C:/Source/engine_fragments -OutputDirectory Intermediate/NativeIfcProof/ModelSuite
```

Four fixtures are read from the Fragments checkout. Five are extracted from the
verified, cached web-ifc source archive. External IFCs stay ignored developer
artifacts; hashes and known difference IDs are in `model-suite.json`. `-ListOnly`
prepares/checks inputs without executing the comparison.

`inspect-raw-ifc.mjs --input <ifc> --ids <comma-separated IDs> --output <json>`
measures raw web-ifc/WASM geometry before Fragments processing, helping distinguish
native/WASM geometry differences from upstream profile-processing differences.

## Regression and Unreal checks

```powershell
$env:FRAGMENTS_NATIVE_PROOF_EXE = 'C:/Users/jairo.picott/debug/<test-folder>/native-ifc-proof.exe'
.\Binaries\ThirdParty\IfcConverter\Win64\node.exe --test .\Tools\IfcConverter\native\compare.test.mjs .\Tools\IfcConverter\native\integration.test.mjs
```

Integration tests skip explicitly if the executable variable is absent. They
exercise a project-owned assembly with six rotated/shared samples, typed
properties, quantities, material/type links and projected CRS; a generated IFC
also verifies a 66,000-point BIG shell. Comparator tests reject deliberately
changed identity, property, relation, hierarchy, material and geometry data.

`run-proof.mjs --executable <exe> --output-dir <new-folder>` retains the original
and altered wall proofs plus invalid-input, unsupported-grid, missing-file and
no-overwrite checks. `--reference-only` deliberately reports native parity unrun.

The opt-in Unreal `FragmentsUnreal.Importer.IfcProof` test accepts a flat folder of
raw `.frag` files/manifests via `-FragmentsIfcProofDir=<absolute folder>`. It checks
schema acceptance, actual importer loading and all shell mesh authoring. Assembly
filenames beginning with `native-building` additionally check typed properties on
both the original and rotated wall through the existing importer API.
`proofExpectedSamples` permits property-only IFCs and asserts actual sample counts.
Curve parameter parity is checked by the comparison tool; rendering of curve
meshes and representative viewport appearance remain separate validation.

## Schema-table maintenance

`schema_metadata.h` is committed generated data. `generate-metadata.mjs` derives
field definitions from pinned web-ifc declarations and default class/relation
configuration from the pinned Fragments importer. It is a developer generation
step; users/builds consume the header directly without Node. Changes to dependency
versions require regenerating/reviewing the table and rerunning comparisons.

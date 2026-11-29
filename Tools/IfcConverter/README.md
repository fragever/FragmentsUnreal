# IFC import delivery plan

The intended workflow is: select an IFC in Unreal, convert locally to a supported
Fragments file, and feed the result into the existing import pipeline. This first
implementation is a developer proof, with no editor UI or runtime distribution.

| Phase | Deliverable / exit condition | Estimated engineering days |
| --- | --- | --- |
| 1. Conversion proof | Pin the published converter, generate Fragments, verify against the strict 3.6.1 schema, import through Unreal and build native meshes. Record measurements and limitations. | 2–3 |
| 2. Distribution | Bundle an appropriate Node runtime, converter dependencies, matching WASM and third-party notices. Clean Win64 installation converts offline without a user-installed runtime. | 1–2 |
| 3. Editor integration | Asynchronous process service and IFC selection in the existing panel, unified job IDs, progress, cancellation, error handling and shutdown cleanup. | 4–6 |
| 4. Cache and reimport | Content/version/settings cache keys; original IFC and derived Fragments paths; regeneration; stable project references; defined override preservation rules. | 2–4 |
| 5. Release validation | Representative-model and engine-version checks, large-model limits, release packaging and user documentation. | 3–5 |

Total initial estimate: 12–20 engineering days for Win64 Editor import. Packaged
applications accepting new IFC files are separate scope. Estimates will be revised
after representative-model testing; completing this proof is not release readiness.

## Phase 1 tools

Install a supported Node.js runtime (22 or newer). This is a development prerequisite
until phase 2 bundles one. From this directory:

```powershell
npm.cmd ci --ignore-scripts --no-audit --no-fund
npm.cmd test
node convert.mjs --input C:/Models/building.ifc --output C:/Models/building.frag
```

The output directory must already exist. Existing output or manifest files are
never overwritten. Use `--raw` for uncompressed output; default output is zlib
compressed. Each successful invocation creates:

- A `.frag` file.
- A `.frag.conversion.json` provenance and measurement record.
- JSONL events on stdout: `started`, `progress`, `completed` or `failed`, each
  with `protocolVersion: 1`. Upstream diagnostics go to stderr.

The tool runs `IfcImporter` directly; it needs neither a browser nor the viewer's
Fragments worker. WASM comes from the installed `web-ifc` package. Tests block
network access and exercise real conversion, Unicode filenames, alternate working
directories, raw/compressed output, hashes, invalid input and overwrite refusal.

### Version contract

Exact direct dependencies are `@thatopen/fragments` **3.6.1**, `web-ifc` **0.0.77**
and `three` **0.182.0**. The committed npm lockfile pins transitive packages with
registry integrity hashes. Use `npm ci`, not dependency updates, for reproduction.
The converter checks installed package versions before loading them, and records
the Node version, input/output SHA-256 and Node WASM SHA-256 in each manifest.

The conversion profile `thatopen-3.6.1-defaults-v1` uses the pinned importer's
default element classes, relations and geometry settings. Coordinate-to-origin
and the default distance threshold remain upstream defaults. Geometry is converted
using IFC units; alignment/georeferencing still needs representative-model review.
It does not promise all IFC entities, properties or advanced materials are retained.

`targetSchema` records the intended wire schema, not a claim inferred from the
file identifier. Schemas share the identifier and some files have a shared layout.
The converter leaves `validation: pending-native-verification`: its `completed`
event means conversion and file publication succeeded. The native proof below is
required before treating the output as verified by this plugin.

### Reproduce the native proof

From the plugin root, generate the synthetic IFC4 wall in both encodings, plus any
available representative IFCs. Choose a new directory for each run:

```powershell
node Tools/IfcConverter/proof.mjs --output-dir Intermediate/IfcProof --input C:/Models/school.ifc
```

The synthetic wall fixture is original project test data: a 4 m × 0.2 m × 3 m
wall in millimetre units, a site/building/storey hierarchy, known IFC IDs and a
property set. External models are read from supplied paths and are not copied
into this repository. Each model runs in its own process. The proof runner records
events, stderr and `conversion-summary.json`; external conversions have a ten-minute
timeout. On failure it exits nonzero; inspect the per-model logs and discard that
run before retrying in a new directory.

Build your Development Editor target with this plugin enabled, then run its
`UnrealEditor-Cmd.exe` (substitute your absolute paths):

```powershell
& 'C:/Program Files/Epic Games/UE_5.7/Engine/Binaries/Win64/UnrealEditor-Cmd.exe' 'C:/Projects/MyProject/MyProject.uproject' -unattended -nop4 -nosplash -NullRHI '-FragmentsIfcProofDir=C:/Projects/MyProject/Plugins/FragmentsUnreal/Intermediate/IfcProof' '-ExecCmds=Automation RunTests FragmentsUnreal.Importer.IfcProof' '-TestExit=Automation Test Queue Empty' '-ReportExportPath=C:/Projects/MyProject/Plugins/FragmentsUnreal/Intermediate/IfcProof/UnrealReport'
```

The opt-in `FragmentsUnreal.Importer.IfcProof` tests discover `.frag` files only
when `-FragmentsIfcProofDir` is supplied. An explicitly supplied empty directory
fails. They verify manifest version declarations, the strict independent 3.6.1
FlatBuffers schema, semantic acceptance by the plugin, import/element lookup and
native shell mesh authoring. The known wall also checks its ID, category, GUID,
geometry samples and property value. The tests do not launch Node or access the
network. The independent verifier checks the pinned schema without requiring the
optional file identifier, matching the plugin reader and upstream exporter.

This headless proof does not cover viewport appearance, full actor streaming,
material fidelity, selection interactions, reimport or editor responsiveness.
The JSON manifest is provenance, not a signed attestation or an input security boundary.

### Measurements

`elapsedMs` covers hashing, importer loading, conversion and output hash generation
inside the converter, excluding process startup, final writes and native verification.
`peakRssBytes` is the OS-reported peak resident memory of that converter process,
including runtime and WASM. It is not a JavaScript-heap estimate or an Unreal memory
measurement. Read callbacks avoid a whole-file JavaScript input copy; they do not
remove WASM parser limits. Record hardware/runtime and use larger files before
setting product size or memory guarantees.

### Initial proof results — 2026-11-29

Windows Win64, Intel Core Ultra 9 285HX, Node 24.15.0, Unreal 5.7.4 Development
Editor with NullRHI. These are single-run development measurements, not limits or
performance guarantees. All three source models use IFC4.

| Input | Input bytes | Output bytes | Elapsed ms | Peak process RSS MiB | Native shells |
| --- | ---: | ---: | ---: | ---: | ---: |
| Original synthetic wall, compressed | 2,169 | 1,477 | 546 | 361.5 | 1 |
| Original synthetic wall, raw | 2,169 | 3,568 | 527 | 362.0 | 1 |
| Upstream `just_wall.ifc`, compressed | 7,771 | 3,156 | 574 | 368.3 | 1 |
| Upstream `school_str.ifc`, compressed | 8,686,927 | 695,542 | 1,511 | 421.7 | 297 |

The external inputs came from the existing `engine_fragments/resources/ifc`
checkout. The school input SHA-256 is
`c310c8aea0b3c485896976bee66f4af9e7e00f16f729677d03113f7a03ef8334`.
Detailed hashes and measurements are in the generated manifests under
`Intermediate/IfcProof`. Unreal imported 13,357 data items and 1,529 geometry
instances from the school file. All four conversions passed the strict 3.6.1
schema check, plugin acceptance and native shell mesh authoring. The synthetic
wall's GUID and property set also passed the existing importer APIs.

The editor target built successfully. The `FragmentsUnreal.Importer` automation
run completed 13 tests with zero failures (12 clean successes and one success with
warnings). The school test logged two libtess2 zero-vertex profile warnings, for
profiles with 3 and 11 points. Each shell still produced a mesh, but this does not
prove every face survived. Inspect the affected profiles and rendered appearance
before release. The report is `Intermediate/IfcProof/UnrealReportFinal/index.json`.

The headless conversion/import proof is complete for these IFC4 inputs. Large
models, IFC2x3/IFC4.3, visual fidelity and distribution remain unverified.

## Remaining decisions

- Phase 2: runtime version, redistribution layout and dependency notices. The
  converter uses MIT Fragments, MIT Three.js and MPL-2.0 web-ifc; retain their
  respective licenses and required distribution material.
- Phase 3: process IPC, timeout and cancellation policy; avoid blocking file parsing
  in the current editor path; represent a job before a model GUID exists.
- Phase 4: derived-file persistence and cooking, model identity across conversions,
  missing source recovery and overrides when IFC element IDs change.
- Phase 5: representative IFC2x3/IFC4/IFC4.3 coverage, units and global coordinates,
  large files, unexpected/empty geometry, corrupt input and visual validation.

Complete files are published using same-directory hard links with no replacement.
Phase 1 therefore requires a filesystem supporting hard links (normally NTFS on
Win64); abrupt termination can leave temporary files or a file without a manifest.
Phase 3/4 must add managed job cleanup and treat outputs without a verified manifest
as incomplete. No cache reuse or cancellation protocol is implemented yet.

# IFC import delivery plan

Windows Editor IFC imports now default to the [native C++ converter](native/README.md),
using pinned web-ifc 0.0.77 and strict Fragments 3.6.1 output verification.
Progress, cancellation, derived files and model handles use the existing queue.
Source developers build `Tools/IfcConverter/Build-NativeBundle.ps1` once; plugin
releases include `Binaries/ThirdParty/IfcConverter/Native/Win64/FragmentsIfcConverter.exe`.
End users need no Node installation, downloads or PowerShell scripts.

For development testing, `r.Fragments.Editor.NativeIfcExecutable` can point at an
approved executable folder. Optional legacy comparison uses
`r.Fragments.Editor.IfcUseLegacyConverter 1` and the separately built Node bundle
described below. There is no automatic fallback. Native grid/alignment conversion
is currently rejected explicitly. Remaining fidelity comparisons are documented
in [native/RESULTS.md](native/RESULTS.md); release visual acceptance remains pending.

The intended workflow is: select an IFC in Unreal, convert locally to a supported
Fragments file, and feed the result into the existing import pipeline. The current
implementation provides a conversion proof, a standalone Win64 distribution and
direct IFC selection with queued conversion/loading in Unreal Editor.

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

## Phase 2: standalone Win64 bundle

Build from PowerShell in the plugin root. This uses the verified Node archive's
own npm, so the build script does not require Node or npm on PATH:

```powershell
.\Tools\IfcConverter\Build-Bundle.ps1
.\Tools\IfcConverter\Test-Bundle.ps1
```

The first build downloads Node and corresponding web-ifc source from the URLs
and SHA-256 pins in `bundle-lock.json`, then runs `npm ci --ignore-scripts` against
the committed package lock. Subsequent builds can use `-Offline` with the populated
download/npm caches under `Intermediate/IfcConverterBundle`. Existing output
directories are never replaced; use a new `-OutputDirectory` to rebuild elsewhere,
or move the prior generated bundle before rebuilding the default location.

The generated directory is intentionally ignored by Git:

```text
Binaries/ThirdParty/IfcConverter/Win64/
  node.exe
  Convert.cmd
  bundle-manifest.json
  THIRD_PARTY_NOTICES.txt
  app/
    launch.mjs, convert.mjs, verify-bundle.mjs
    package.json, package-lock.json, bundle-lock.json
    node_modules/
  Licenses/
  Sources/web-ifc-0.0.77-source.tar.gz
```

To convert without any installed Node/npm or internet connection, run:

```powershell
.\Binaries\ThirdParty\IfcConverter\Win64\Convert.cmd --input C:/Models/building.ifc --output C:/Models/building.frag
```

The launcher finds its own runtime and app relative to its location and clears
host `NODE_OPTIONS` and `NODE_PATH`. The phase 3 native service launches
`node.exe app/launch.mjs` using absolute paths and a clean Node environment.
The entry point verifies the full file inventory before conversion, including
the pinned executable, WASM, dependencies, licenses and source archive. Missing,
unexpected or modified files fail before the importer is loaded. Hashes detect
packaging mistakes/drift; this is not a signed or tamper-resistant distribution.
The bundled manifest is not an independent trust anchor.

The runtime is pinned to **Node 24.15.0 for Windows x64**, matching the proof's
tested version. Deliberate upgrades must update the download and executable hashes
and rerun these checks. The Node LICENSE includes notices for Node's dependencies;
all eight npm dependency licenses are retained. The Fragments npm tarball omits
its license, so its upstream MIT text is supplied from the plugin's already pinned
3.6.1 schema baseline. The full, unmodified web-ifc source archive corresponds to
the `gitHead` published in npm metadata for 0.0.77 and is included locally, with
source URLs and license terms in `THIRD_PARTY_NOTICES.txt`.

The initial bundle occupies approximately **324 MiB unpacked**, including about
146 MiB for the full compressed upstream source archive. It retains the complete
npm packages; no import pruning or minification is applied in this phase. This
size is converter distribution overhead, separate from converted model sizes.

### Release packaging gate

Use the wrapper below from the plugin root to prepare/check the bundle, stage a
clean plugin source tree, run Unreal's `BuildPlugin`, and test the packaged result:

```powershell
.\Tools\IfcConverter\Package-Plugin.ps1 -EngineDirectory 'C:/Program Files/Epic Games/UE_5.7' -OutputDirectory 'C:/Releases/FragmentsUnreal-UE57'
```

`-OutputDirectory` must not already exist: Unreal's packager otherwise clears it.
Choose a short output path; the wrapper rejects paths that would exceed Unreal's
260-character build-action limit after its nested host-project directories are added.
The default builds the Win64 editor and game targets. `-EditorOnly` is available
for an editor-only package check; it is not a full prebuilt release. The generated
source/host workspaces remain under `Intermediate/IfcConverterBundle` for diagnosis.
The wrapper avoids copying developer caches or recursively copying an output
directory nested inside the original checkout.

`Config/FilterPlugin.ini` explicitly retains the complete converter subtree in
plugin packages, including JS, WASM and license/source material. This is plugin
distribution packaging; staging a converter into a packaged game is separate scope.
Calling `BuildPlugin` directly still requires preparing the bundle first and
running `Test-Bundle.ps1 -BundleDirectory <packaged-plugin>/Binaries/ThirdParty/IfcConverter/Win64`
afterward. The wrapper makes these checks mandatory for its own release path.

The distribution test copies the bundle to a fresh Unicode/space-containing
location, runs from another working directory with an empty PATH and blocked
network APIs, converts the known wall in raw and compressed form, and checks the
version and properties. It also exercises `Convert.cmd` with a host preload
setting and rejects missing WASM, changed converter code and missing source
material. Cleanup is restricted to the unique workspace created by that test.

### Phase 2 validation — 2026-11-29

- A fresh bundle build succeeded using `-Offline` and the populated caches.
- Both the source bundle and the actual Unreal-packaged bundle passed all nine
  distribution checks above. Each contains 1,869 inventoried files, totalling
  339,554,297 bytes before the inventory JSON itself.
- Unreal 5.7.4 `BuildPlugin -TargetPlatforms=Win64` succeeded for Development Editor,
  Development game and Shipping game. The verified package is locally available
  at `Intermediate/P2Final`; the summary is
  `Intermediate/IfcConverterBundle/phase2-results.json`.
- Clean game builds exposed existing missing includes for queues, world/mesh/material
  types, package types, convex volumes and file helpers. Those includes were added
  explicitly; rendering/import logic was not changed. Existing Chaos and Slate
  deprecation warnings remain.

Phase 2 is complete for this Win64/UE 5.7.4 build. Other Unreal versions and
representative-model viewport behavior still require their phase 5 checks.

## Phase 3: direct editor import

In Windows Editor, open **Window → Fragments Viewer**, click **Import Models...**
and select `.ifc`, `.frag`, or a mixed batch. Source checkouts need the phase 2
bundle preparation and a Development Editor build first. Restart the editor after
building updated modules.

- Each selection immediately receives a job ID and a cancellable list row.
- Jobs run one at a time through conversion, background file reading/verification,
  and the existing paced geometry pipeline. A failed file does not stop the batch.
- IFC conversion launches the bundled Node executable directly, without a shell
  or browser, in a hidden process. A private child environment removes host Node
  preload/module settings; the editor's environment is unchanged. Standard handles
  are isolated and a Windows job object owns the converter and its descendants.
- Progress moves from queued, to preparing/converting IFC, to reading/verifying,
  to loading geometry. The row's cancel button and **Cancel imports** stop pending
  and active operations. Map changes and editor shutdown also cancel the queue.
- Cancelling kills the converter, discards unfinished reads and removes only the
  operation's own generated directory. A disk read already in flight finishes
  privately; the next job waits for it to drain. Worker results never call UObjects
  or populate a different world after cancellation. Shutdown waits for worker code
  to finish before unloading the module.
- Conversion must emit protocol-v1 JSONL completion and exit successfully. Native
  loading checks the producer manifest and strict 3.6.1 wire schema too. Conversion
  timeout is configurable with `r.Fragments.Editor.IfcTimeoutSeconds` (default 600).
- The editor pumps importer work independently of viewport realtime/world timers.
  Frame guards prevent duplicate work when normal world timers run as well. Game
  world ticking and packaged-game IFC support are unchanged.

Successful conversions remain under `Saved/Fragments/IfcImports/<job-id>/` in the
project, together with their conversion manifests. The cache entry retains the
original IFC path, while the model actor continues to reference its derived `.frag`.
Reopening a level loads that generated file. **Reload converted model** reloads
the derived file; it does not reconvert the original IFC. Import a changed IFC
again to create a new conversion.

This phase does not provide content-addressed cache reuse, portable/cooked model
assets, automatic regeneration after deleting Saved, or IFC revision/override
reconciliation. Those are phase 4. Reading, decompression and pre-validation run
off the game thread; UObject construction and hierarchy/sample grouping still use
the existing game-thread loader and can cause a brief hitch for large models.

The end-to-end test is
`FragmentsUnreal.Editor.IfcImport.EndToEndAndCancellation`. It uses the original IFC4
wall fixture to verify conversion, actual native geometry loading, element GUID
and property queries, duplicate selection, queued/active cancellation, failure
continuation and new-map cleanup. It creates disposable unsaved maps and restores
the imported-model cache afterward; run it in a dedicated test editor process.
The tiny IFC fixture is included in plugin packages for this test. This is not a
visual-fidelity test for representative buildings or a packaged-game conversion test.

### Phase 3 validation — 2026-11-29

On Windows with Unreal 5.7.4, the complete `FragmentsUnreal` automation suite
passed all 174 tests (155 clean successes, 19 successes with warnings, zero
failures). The final queue-drain adjustment also passed the dedicated IFC
end-to-end test. Reports are under `Intermediate/IfcEditorPhase3/ReportVerified`
and `Intermediate/IfcEditorPhase3/FinalQueueReport`. The IFC test ran with invalid
host Node preload settings to exercise the private converter environment.

The actual editor panel and mixed IFC/Fragments file picker were checked manually.
The final clean Win64 plugin package built Development Editor, Development game
and Shipping game successfully. Both its source and packaged converter passed
all nine distribution checks. The package is under `Intermediate/P3Ready` and
contains the editor test's IFC fixture. Existing Chaos/Slate deprecation warnings
remain; IFC conversion is still editor-only.
Representative-building appearance, large-model responsiveness, other engine
versions and non-Windows platforms remain outside this validation.

## Phase 1 tools

To run the source CLI and its tests directly, install a supported Node.js runtime
(22 or newer). This prerequisite applies to source-tool development; end users can
use the self-contained bundle above. From this directory:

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
models, IFC2x3/IFC4.3 and visual fidelity remain unverified. Distribution is tested
separately by the phase 2 bundle and packaging checks above.

## Remaining decisions

- Release upkeep: periodically review the pinned runtime/dependencies and rerun
  bundle, packaging and representative-model checks before changing their versions.
- Phase 4: derived-file persistence and cooking, model identity across conversions,
  missing source recovery and overrides when IFC element IDs change.
- Phase 5: representative IFC2x3/IFC4/IFC4.3 coverage, units and global coordinates,
  large files, unexpected/empty geometry, corrupt input and visual validation.

Complete files are published using same-directory hard links with no replacement.
Phase 1 therefore requires a filesystem supporting hard links (normally NTFS on
Win64); abrupt termination can leave temporary files or a file without a manifest.
The phase 3 editor queue provides managed cleanup and rejects incomplete outputs.
Standalone CLI users remain responsible for interrupted-job cleanup. Reusable
conversion caching is planned for phase 4.

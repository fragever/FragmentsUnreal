# Changelog

## [Unreleased]

- Direct IFC import in Windows Editor through **Import Models...**, using the
  bundled That Open Fragments 3.6.1 converter and local web-ifc/WASM.
- A shared IFC/Fragments editor queue with background conversion and file
  reading, progress, individual/batch cancellation, timeout and map-change cleanup.
- Importer work continues with non-realtime editor viewports. New unsaved maps
  also clear stale editor model registrations.
- Reproducible Win64 converter packaging with a pinned Node runtime, file
  inventory, dependency licenses and corresponding web-ifc source material.
- Generated IFC conversions currently remain under `Saved/Fragments/IfcImports`.
  Cache reuse, portable/cooked assets and IFC revision reconciliation are planned
  separately. IFC conversion inside packaged applications is not included.

## [1.0.0] - 2026-10-23

Initial open-source release.

- Fragment 2.0 `.frag` import for OpenBIM/IFC workflows.
- Unreal Engine 5.4 and later runtime and editor modules.
- Asynchronous loading, chunked processing, shell-first streaming, HISM
  registration, cell merging, proxy tiers, and metadata queries.
- Continuous, view-driven LOD: each model moves between its LOD2 proxy, LOD1
  merged cells and LOD0 instances by screen-space error, with no click needed.
- Blueprint-facing lifecycle, selection, visibility, and diagnostics, including
  `ResetViewerSession`, `AbortAllProcessing`, `SetModelUserVisible` /
  `IsModelUserVisible`, `AFragment::GetWorldBoundsByLocalId` and
  `AFragment::TryPromoteModelFromHit`.
- Editor: imported models stream through the same LOD path as runtime, driven by
  the editor viewport cameras (`r.Fragments.EditorStreaming`); a model shows LOD0
  while its materials are being edited; undo/redo for material and placement
  edits; non-modal import progress with failure notifications; material
  drag-and-drop and live placement fields in the Fragments panel.

### Packaging

- Builds without a shared precompiled header, so Blueprint-only projects can
  package a game with the plugin and `RunUAT BuildPlugin` succeeds on UE 5.4 to
  5.8. Every header includes or forward-declares what it uses, and the
  FlatBuffers schema is included through `Index/FragmentsSchema.h`, which keeps
  its global type names (`Transform`, `Material`, ...) from breaking engine
  headers parsed after it.
- Every Blueprint-exposed function and property has a `Category`, which
  `BuildPlugin` and Fab require.
- `Config/FilterPlugin.ini` ships `ThirdParty/` (FlatBuffers headers, libtess2),
  `LICENSE` and `NOTICE` with packaged builds.

### Removed

The click-driven activation API from the pre-release `main` branch is gone;
continuous LOD replaces it. To force a model to full detail at any distance, use
`PromoteAllCellsForModel`.

- `SetActiveModel`, `DeactivateActiveModel`, `GetActiveModelGuid`, `OnActiveModelChanged`
- `SetModelActive`, `IsModelActive`, `OnModelActiveStateChanged`, `OnModelActivationReady`
- `TryActivateProxyFromHit`, `TryActivateProxyFromHitAdditive`, `TryDeactivateActiveModel`
- Apache License 2.0 for original project code and documentation.

// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { Model } from '../node_modules/@thatopen/fragments/dist/Schema/model.mjs';
import { ByteBuffer } from '../node_modules/flatbuffers/js/flatbuffers.js';
import { Matrix4, Vector3 } from '../node_modules/three/build/three.module.js';

const xyz = p => new Vector3(p.x(), p.y(), p.z());
const round = n => Math.round(n * 1e5) / 1e5;
const key = p => p.toArray().map(round).join(',');
const sorted = a => a.sort((x, y) => JSON.stringify(x).localeCompare(JSON.stringify(y)));
function transform(t) {
  const x = xyz(t.xDirection()), y = xyz(t.yDirection());
  return new Matrix4().makeBasis(x, y, x.clone().cross(y)).setPosition(xyz(t.position()));
}
function entries(a) { return sorted(Array.from({ length: a.dataLength() }, (_, i) => JSON.parse(a.data(i)))); }

// For the convex, hole-free wall only. General shell triangulation is outside this proof.
export function snapshot(path) {
  const m = Model.getRootAsModel(new ByteBuffer(readFileSync(path)));
  const items = Array.from({ length: m.localIdsLength() }, (_, i) => ({
    id: m.localIds(i), category: m.categories(i), attributes: entries(m.attributes(i)), guid: null,
  }));
  for (let i = 0; i < m.guidsLength(); i++) items.find(item => item.id === m.guidsItems(i)).guid = m.guids(i);
  const relations = [];
  for (let i = 0; i < m.relationsLength(); i++) {
    for (const [name, ...targets] of entries(m.relations(i))) {
      // Upstream emits a default Dimensions -> 0 for SI units, not an actual entity.
      if (name === 'Dimensions' && targets.length === 1 && targets[0] === 0) continue;
      relations.push([m.relationsItems(i), name, targets.sort((a, b) => a - b)]);
    }
  }
  const nodes = [], edges = [];
  function tree(s, inherited, parent = null) {
    const category = s.category() || inherited, id = s.localId();
    if (id !== null) { nodes.push([id, category]); if (parent !== null) edges.push([parent, id]); parent = id; }
    for (let i = 0; i < s.childrenLength(); i++) tree(s.children(i), category, parent);
  }
  tree(m.spatialStructure(), null);
  const meshes = m.meshes(), inverseCoordinates = transform(meshes.coordinates()).invert();
  const wallGeometry = [], materials = [];
  for (let s = 0; s < meshes.samplesLength(); s++) {
    const sample = meshes.samples(s), rep = meshes.representations(sample.representation());
    assert.equal(rep.representationClass(), 1, 'Only shell geometry supported by this comparison');
    const sh = meshes.shells(rep.id());
    assert.equal(sh.holesLength(), 0, 'Wall comparison does not support holes');
    assert.equal(sh.bigProfilesLength(), 0, 'Wall comparison does not support big shells');
    const matrix = inverseCoordinates.clone().multiply(transform(meshes.globalTransforms(meshes.meshesItems(sample.item()))))
      .multiply(transform(meshes.localTransforms(sample.localTransform())));
    const points = Array.from({ length: sh.pointsLength() }, (_, i) => xyz(sh.points(i)).applyMatrix4(matrix));
    const lo = new Vector3(Infinity, Infinity, Infinity), hi = lo.clone().negate();
    const patches = new Map(), vertexSet = new Set();
    let area = 0, volume = 0, triangleCount = 0;
    for (let i = 0; i < sh.profilesLength(); i++) {
      const indices = Array.from(sh.profiles(i).indicesArray());
      assert.ok(indices.length >= 3);
      for (let j = 1; j < indices.length - 1; j++) {
        const [a, b, c] = [indices[0], indices[j], indices[j + 1]].map(k => {
          assert.ok(k < points.length, 'Shell index in bounds'); return points[k];
        });
        const normal = b.clone().sub(a).cross(c.clone().sub(a));
        const triangleArea = normal.length() / 2;
        assert.ok(triangleArea > 1e-12, 'No degenerate triangles'); normal.normalize();
        const patchKey = `${key(normal)}:${round(normal.dot(a))}`;
        const patch = patches.get(patchKey) || { area: 0, moment: new Vector3() };
        patch.area += triangleArea;
        patch.moment.add(a.clone().add(b).add(c).multiplyScalar(triangleArea / 3));
        patches.set(patchKey, patch);
        area += triangleArea; volume += a.dot(b.clone().cross(c)) / 6; triangleCount++;
        for (const p of [a, b, c]) { lo.min(p); hi.max(p); vertexSet.add(key(p)); }
      }
    }
    wallGeometry.push({ localId: m.localIds(sample.item()), bbox: [lo.toArray(), hi.toArray()],
      vertices: [...vertexSet].sort(), area, signedVolume: volume,
      patches: sorted([...patches].map(([plane, p]) => [plane, p.area, p.moment.divideScalar(p.area).toArray()])),
      profileCount: sh.profilesLength(), triangleCount, pointCount: points.length });
    const material = meshes.materials(sample.material());
    materials.push([material.r(), material.g(), material.b(), material.a(), material.renderedFaces()]);
  }
  return { items: sorted(items), relations: sorted(relations), spatial: { nodes: sorted(nodes), edges: sorted(edges) },
    wallGeometry, materials, fileBytes: readFileSync(path).length, producer: JSON.parse(m.metadata()) };
}
function near(a, b, path) {
  if (typeof a === 'number' && typeof b === 'number') {
    assert.ok(Math.abs(a - b) <= 1e-5 * Math.max(1, Math.abs(a), Math.abs(b)), `${path}: ${a} != ${b}`);
  } else if (Array.isArray(a)) {
    assert.equal(a.length, b.length, path);
    a.forEach((v, i) => near(v, b[i], `${path}[${i}]`));
  } else assert.deepEqual(a, b, path);
}
export function compare(native, reference) {
  for (const name of ['items', 'relations', 'spatial', 'materials']) assert.deepEqual(native[name], reference[name], name);
  assert.equal(native.wallGeometry.length, reference.wallGeometry.length);
  native.wallGeometry.forEach((g, i) => {
    const r = reference.wallGeometry[i];
    for (const name of ['localId', 'bbox', 'vertices', 'area', 'signedVolume', 'patches']) near(g[name], r[name], `geometry.${name}`);
  });
  return { semanticMatch: true, tolerance: 1e-5,
    native: { bytes: native.fileBytes, geometry: native.wallGeometry, producer: native.producer },
    reference: { bytes: reference.fileBytes, geometry: reference.wallGeometry, producer: reference.producer } };
}

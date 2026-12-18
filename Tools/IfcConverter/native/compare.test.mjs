// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, rmSync, readFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import { spawnSync } from 'node:child_process';
import { snapshot, compare } from './compare.mjs';

const here = dirname(fileURLToPath(import.meta.url));
test('reference oracle and comparator detect geometry, property, identity and relation changes', t => {
  const parent = mkdtempSync(join(tmpdir(), 'native-ifc-comparison-'));
  t.after(() => rmSync(parent, { recursive: true, force: true }));
  const output = join(parent, 'proof');
  const r = spawnSync(process.execPath, [join(here, 'run-proof.mjs'), '--reference-only', '--output-dir', output],
    { timeout: 120000, encoding: 'utf8', windowsHide: true });
  assert.ifError(r.error); assert.equal(r.status, 0, r.stdout + r.stderr);
  const report = JSON.parse(readFileSync(join(output, 'comparison-summary.json')));
  assert.equal(report.nativeExecuted, false); assert.equal(report.cases.length, 2);
  assert.deepEqual(report.failures, []);
  const original = snapshot(join(output, 'proof-wall-reference.frag'));
  const altered = snapshot(join(output, 'altered-reference.frag'));
  assert.equal(compare(original, original).semanticMatch, true);
  const wall = original.items.find(i => i.category === 'IFCWALL');
  assert.equal(wall.id, 40); assert.equal(wall.guid, '0000000000000000000040');
  const prop = original.items.find(i => i.category === 'IFCPROPERTYSINGLEVALUE');
  assert.ok(prop.attributes.some(a => a[0] === 'NominalValue' && a[1] === 'Preserved IFC property'));
  assert.ok(original.relations.some(r => r[0] === 40 && r[1] === 'IsDefinedBy' && r[2].includes(51)));
  assert.ok(original.relations.some(r => r[0] === 51 && r[1] === 'HasProperties' && r[2].includes(50)));
  assert.throws(() => compare(original, altered));
  for (const mutate of [
    s => { s.items.find(i => i.id === 40).guid = 'wrong'; },
    s => { s.items.find(i => i.id === 50).attributes.find(a => a[0] === 'NominalValue')[1] = 'lost'; },
    s => { s.relations.pop(); },
    s => { s.spatial.edges.pop(); },
    s => { s.materials[0][0] = 0; },
    s => { s.wallGeometry[0].area += 1; },
    s => { s.wallGeometry[0].signedVolume *= -1; },
    s => { s.wallGeometry[0].bbox[1][0] += 1; },
    s => { s.wallGeometry[0].patches[0][1] += 1; },
  ]) {
    const changed = structuredClone(original); mutate(changed);
    assert.throws(() => compare(changed, original));
  }
});

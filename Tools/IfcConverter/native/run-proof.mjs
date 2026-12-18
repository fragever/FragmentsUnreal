// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { spawnSync } from 'node:child_process';
import { readFileSync, writeFileSync, mkdirSync, existsSync } from 'node:fs';
import { resolve, dirname, join } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { parseArgs } from 'node:util';
import { performance } from 'node:perf_hooks';
import { snapshot, compare } from './compare.mjs';

const here = dirname(fileURLToPath(import.meta.url)), root = resolve(here, '../../..');
const { values } = parseArgs({ options: { 'output-dir': { type: 'string' }, executable: { type: 'string' }, 'reference-only': { type: 'boolean', default: false } } });
assert.ok(values['output-dir'], 'Pass --output-dir with a new directory');
const directory = resolve(values['output-dir']);
assert.ok(!existsSync(directory), 'Output directory must not already exist');
mkdirSync(directory, { recursive: true });
const executable = resolve(values.executable || join(root, 'Intermediate/NativeIfcProof/build-vs2022/Release/native-ifc-proof.exe'));
const hash = data => createHash('sha256').update(data).digest('hex');
const json = (path, data) => writeFileSync(path, JSON.stringify(data, null, 2) + '\n');
const summary = { targetSchema: '3.6.1', webIfcVersion: '0.0.77', nativeExecuted: false, cases: [], failures: [] };
const fixture = readFileSync(join(here, '../test/fixtures/wall.ifc'), 'utf8');
const changed = fixture.replace('4000.,200.', '6000.,300.').replace('3000.', '2500.')
  .replace('Proof wall', 'Altered wall').replace('Preserved IFC property', 'Changed property: stěna')
  .replace('0000000000000000000040', '0000000000000000000099');
// Renumber every STEP entity/reference, exercising source-derived identity and relations.
const renumbered = changed.replace(/#(\d+)/g, (_, id) => `#${Number(id) + 100}`);
function run(command, args, log) {
  const start = performance.now();
  const r = spawnSync(command, args, { cwd: root, encoding: 'utf8', timeout: 120000, windowsHide: true,
    env: { ...process.env, NODE_OPTIONS: '', NODE_PATH: '' } });
  json(join(directory, `${log}.log.json`), { status: r.status, error: r.error?.message, signal: r.signal, stdout: r.stdout, stderr: r.stderr });
  assert.ifError(r.error); assert.equal(r.status, 0, `${log}: ${r.stderr}`);
  return performance.now() - start;
}
try {
  for (const [name, source, dimensions] of [['wall', fixture, [0.2, 3, 4]], ['altered', renumbered, [0.3, 2.5, 6]]]) {
    const stem = name === 'wall' ? 'proof-wall' : name;
    const input = join(directory, `${name} stěna.ifc`), reference = join(directory, `${stem}-reference.frag`);
    writeFileSync(input, source);
    const referenceMs = run(process.execPath, ['--import', pathToFileURL(join(here, '../test/offline.mjs')).href, join(here, '../convert.mjs'), '--input', input, '--output', reference, '--raw'], `${name}-reference`);
    const ref = snapshot(reference);
    assert.equal(ref.wallGeometry.length, 1);
    const box = ref.wallGeometry[0].bbox;
    const measured = box[1].map((n, i) => n - box[0][i]).sort((a, b) => a - b);
    dimensions.forEach((n, i) => assert.ok(Math.abs(measured[i] - n) < 1e-5));
    const expectedArea = 2 * (dimensions[0]*dimensions[1] + dimensions[0]*dimensions[2] + dimensions[1]*dimensions[2]);
    const expectedVolume = dimensions.reduce((a,b) => a*b);
    assert.ok(Math.abs(ref.wallGeometry[0].area - expectedArea) < 1e-5);
    assert.ok(Math.abs(Math.abs(ref.wallGeometry[0].signedVolume) - expectedVolume) < 1e-5);
    const record = { name, inputSha256: hash(readFileSync(input)), referenceMs, reference: ref,
      analyticOracle: { dimensions, area: expectedArea, volume: expectedVolume } };
    summary.cases.push(record);
    if (values['reference-only']) continue;
    const native = join(directory, `${stem}-native.frag`);
    record.nativeMs = run(executable, [input, native], `${name}-native`);
    summary.nativeExecuted = true;
    for (const path of [native, reference]) run(executable, ['--verify', path], `${name}-${path === native ? 'native' : 'reference'}-verify`);
    record.comparison = compare(snapshot(native), ref);
    json(`${native}.conversion.json`, { manifestVersion: 1, nativeProof: true, generator: 'FragmentsUnreal/native-ifc-experimental',
      targetSchema: '3.6.1', dependencies: { 'web-ifc': '0.0.77' }, input: { sha256: record.inputSha256 },
      output: { sha256: hash(readFileSync(native)) }, validation: 'strict-schema-and-semantic-comparison-passed' });
  }
  if (!values['reference-only']) {
    const negative = join(directory, 'negative'); mkdirSync(negative);
    const bad = join(negative, 'invalid.ifc'); writeFileSync(bad, 'not an IFC');
    const unsupported = join(negative, 'unsupported.ifc'); writeFileSync(unsupported, fixture.replace('IFCWALL(', 'IFCGRID('));
    for (const input of [bad, unsupported, join(negative, 'missing.ifc')]) {
      const output = `${input}.frag`;
      const r = spawnSync(executable, [input, output], { timeout: 30000, encoding: 'utf8', windowsHide: true });
      assert.ifError(r.error); assert.equal(r.status, 1, `${input}: ${r.stderr}`); assert.ok(!existsSync(output));
    }
    const existing = join(negative, 'protected.frag'); writeFileSync(existing, 'keep');
    const r = spawnSync(executable, [join(directory, 'wall stěna.ifc'), existing], { timeout: 30000, windowsHide: true });
    assert.ifError(r.error); assert.equal(r.status, 1); assert.equal(readFileSync(existing, 'utf8'), 'keep');
    summary.negativeChecks = ['invalid-input', 'unsupported-class', 'missing-input', 'no-overwrite'];
    summary.passed = true;
  } else summary.status = 'reference-only; native conversion and comparison not run';
} catch (error) {
  summary.failures.push(error.stack); process.exitCode = 1;
} finally {
  json(join(directory, 'comparison-summary.json'), summary);
  console.log(JSON.stringify({ passed: summary.passed || false, nativeExecuted: summary.nativeExecuted, cases: summary.cases.length, failures: summary.failures, directory }));
}

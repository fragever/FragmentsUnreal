// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
import test from 'node:test';
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { mkdirSync, mkdtempSync, readFileSync, writeFileSync, existsSync, readdirSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { createHash } from 'node:crypto';
import { inflateSync } from 'node:zlib';

const cli = fileURLToPath(new URL('../convert.mjs', import.meta.url));
const offline = new URL('./offline.mjs', import.meta.url).href;
const fixture = fileURLToPath(new URL('./fixtures/wall.ifc', import.meta.url));
const hash = (data) => createHash('sha256').update(data).digest('hex');
function run(args, cwd, entry = cli) {
  const result = spawnSync(process.execPath, ['--import', offline, entry, ...args], { cwd, encoding: 'utf8', timeout: 120000 });
  assert.ifError(result.error);
  const events = result.stdout.trim().split('\n').filter(Boolean).map((line) => JSON.parse(line));
  return { ...result, events };
}
function workspace(t) {
  const directory = mkdtempSync(join(tmpdir(), 'fragments-ifc-proof-'));
  t.after(() => rmSync(directory, { recursive: true, force: true }));
  return directory;
}

test('real IFC conversion works offline from another cwd with Unicode paths in both encodings', (t) => {
  const cwd = workspace(t);
  const input = join(cwd, 'stěna modèle.ifc');
  writeFileSync(input, readFileSync(fixture));
  for (const raw of [false, true]) {
    const output = join(cwd, `stěna ${raw ? 'raw' : 'compressed'}.frag`);
    const result = run(['--input', input, '--output', output, ...(raw ? ['--raw'] : [])], cwd);
    assert.equal(result.status, 0, result.stderr + result.stdout);
    assert.equal(result.events[0].type, 'started');
    assert.ok(result.events.some((event) => event.type === 'progress'));
    assert.equal(result.events.at(-1).type, 'completed');
    const bytes = readFileSync(output);
    const manifest = JSON.parse(readFileSync(`${output}.conversion.json`, 'utf8'));
    assert.equal(manifest.dependencies['@thatopen/fragments'], '3.6.1');
    assert.equal(manifest.dependencies['web-ifc'], '0.0.77');
    assert.equal(manifest.targetSchema, '3.6.1');
    assert.equal(manifest.input.sha256, hash(readFileSync(input)));
    assert.equal(manifest.output.sha256, hash(bytes));
    assert.equal(manifest.settings.raw, raw);
    assert.ok(manifest.peakRssBytes > 0);
    assert.ok(manifest.elapsedMs > 0);
    assert.equal(manifest.validation, 'pending-native-verification');
    const unpacked = raw ? bytes : inflateSync(bytes);
    // Sanity only: the independent C++ verifier and Unreal proof are authoritative.
    assert.ok(unpacked.includes(Buffer.from('IFCWALL')));
    assert.ok(unpacked.includes(Buffer.from('Proof wall')));
    assert.ok(unpacked.includes(Buffer.from('Preserved IFC property')));
    assert.ok(!readdirSync(cwd).some((name) => name.endsWith('.tmp') || name.endsWith('.tmp.json')));
    const second = run(['--input', input, '--output', output], cwd);
    assert.equal(second.status, 1);
    assert.equal(second.events.at(-1).type, 'failed');
    assert.equal(hash(readFileSync(output)), manifest.output.sha256);
  }
});

test('bad arguments, missing files and invalid IFC fail without publishing output', (t) => {
  const cwd = workspace(t);
  const input = join(cwd, 'invalid.ifc');
  const output = join(cwd, 'invalid.frag');
  writeFileSync(input, 'This is not an IFC file.');
  for (const args of [[], ['--unknown'], ['--input', input, '--output', output],
    ['--input', join(cwd, 'missing.ifc'), '--output', output]]) {
    const result = run(args, cwd);
    assert.equal(result.status, 1);
    assert.equal(result.events.at(-1).type, 'failed');
    assert.ok(!existsSync(output));
    assert.ok(!existsSync(`${output}.conversion.json`));
  }
});

test('installed exporter version drift is rejected before conversion', (t) => {
  const cwd = workspace(t);
  const isolatedCli = join(cwd, 'convert.mjs');
  writeFileSync(isolatedCli, readFileSync(cli));
  // Isolated package stubs exercise resolution and the version gate without
  // modifying the real installation or importing an unapproved exporter.
  for (const [name, version] of Object.entries({ '@thatopen/fragments': '3.6.2', 'web-ifc': '0.0.77', three: '0.182.0' })) {
    const directory = join(cwd, 'node_modules', name);
    mkdirSync(directory, { recursive: true });
    writeFileSync(join(directory, 'package.json'), JSON.stringify({ name, version, main: 'index.cjs' }));
    writeFileSync(join(directory, 'index.cjs'), 'throw new Error("Version gate must run before import");');
  }
  const output = join(cwd, 'drift.frag');
  const result = run(['--input', fixture, '--output', output], cwd, isolatedCli);
  assert.equal(result.status, 1);
  assert.match(result.events.at(-1).message, /@thatopen\/fragments must be 3\.6\.1, found 3\.6\.2/);
  assert.ok(!existsSync(output));
  assert.ok(!existsSync(`${output}.conversion.json`));
});

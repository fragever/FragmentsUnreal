// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { cpSync, mkdirSync, mkdtempSync, readFileSync, renameSync, rmSync, writeFileSync } from 'node:fs';
import { dirname, join, relative, resolve, isAbsolute } from 'node:path';
import { fileURLToPath } from 'node:url';
import { parseArgs } from 'node:util';
import { inflateSync } from 'node:zlib';

const tool = dirname(fileURLToPath(import.meta.url));
const { values } = parseArgs({ options: { bundle: { type: 'string' } } });
if (!values.bundle) throw new Error('--bundle is required');
const source = resolve(values.bundle);
const workRoot = resolve(tool, '../../Intermediate/IfcConverterBundle/tests');
mkdirSync(workRoot, { recursive: true });
const work = mkdtempSync(join(workRoot, 'distribution-'));
const relocated = join(work, 'Relocated plugin stěna', 'Win64');
cpSync(source, relocated, { recursive: true });
const node = join(relocated, 'node.exe');
const app = join(relocated, 'app');
const offline = new URL('./test/offline.mjs', import.meta.url).href;
const cwd = join(work, 'arbitrary working directory');
mkdirSync(cwd);
const env = { ...process.env, PATH: '', NODE_OPTIONS: '', NODE_PATH: '' };
function run(entry, args = [], blocked = true) {
  const result = spawnSync(node, [...(blocked ? ['--import', offline] : []), entry, ...args],
    { cwd, env, encoding: 'utf8', timeout: 120000, maxBuffer: 4 * 1024 * 1024 });
  assert.ifError(result.error);
  return result;
}
try {
  const verification = run(join(app, 'verify-bundle.mjs'), [relocated]);
  assert.equal(verification.status, 0, verification.stderr);
  const input = join(cwd, 'test modèle.ifc');
  writeFileSync(input, readFileSync(join(tool, 'test/fixtures/wall.ifc')));
  for (const raw of [false, true]) {
    const output = join(cwd, raw ? 'raw.frag' : 'compressed.frag');
    const result = run(join(app, 'launch.mjs'), ['--input', input, '--output', output, ...(raw ? ['--raw'] : [])]);
    assert.equal(result.status, 0, result.stderr + result.stdout);
    const events = result.stdout.trim().split('\n').map(JSON.parse);
    assert.equal(events.at(-1).type, 'completed');
    const manifest = JSON.parse(readFileSync(`${output}.conversion.json`, 'utf8'));
    assert.equal(manifest.nodeVersion, '24.15.0');
    assert.equal(manifest.dependencies['@thatopen/fragments'], '3.6.1');
    const bytes = readFileSync(output);
    const decoded = raw ? bytes : inflateSync(bytes);
    assert.ok(decoded.includes(Buffer.from('Proof wall')));
    assert.ok(decoded.includes(Buffer.from('Preserved IFC property')));
  }
  // The public convenience entry point must resolve its own runtime even with no
  // Node on PATH and a hostile host NODE_OPTIONS preload.
  const cmd = join(process.env.SystemRoot, 'System32/cmd.exe');
  const launcher = spawnSync(cmd, ['/d', '/s', '/c', `""${join(relocated, 'Convert.cmd')}" --help"`], {
    cwd, env: { ...env, NODE_OPTIONS: '--require=host-preload-must-not-run.cjs' },
    windowsVerbatimArguments: true, encoding: 'utf8', timeout: 120000,
  });
  assert.ifError(launcher.error);
  assert.equal(launcher.status, 0, launcher.stderr + launcher.stdout);
  assert.match(launcher.stdout, /Usage:/);

  const wasm = join(app, 'node_modules/web-ifc/web-ifc-node.wasm');
  renameSync(wasm, `${wasm}.missing`);
  const missing = run(join(app, 'launch.mjs'), ['--help']);
  assert.equal(missing.status, 1);
  assert.equal(JSON.parse(missing.stdout.trim()).type, 'failed');
  renameSync(`${wasm}.missing`, wasm);
  const converter = join(app, 'convert.mjs');
  const saved = readFileSync(converter);
  writeFileSync(converter, Buffer.concat([saved, Buffer.from('\n// accidental drift\n')]));
  const altered = run(join(app, 'launch.mjs'), ['--help']);
  assert.equal(altered.status, 1);
  assert.match(JSON.parse(altered.stdout.trim()).message, /integrity check failed/);
  writeFileSync(converter, saved);
  const missingSource = join(relocated, 'Sources/web-ifc-0.0.77-source.tar.gz');
  renameSync(missingSource, `${missingSource}.missing`);
  assert.equal(run(join(app, 'verify-bundle.mjs'), [relocated]).status, 1);
  renameSync(`${missingSource}.missing`, missingSource);
  const manifest = JSON.parse(readFileSync(join(relocated, 'bundle-manifest.json'), 'utf8'));
  const summary = { type: 'distribution-tests-passed', files: Object.keys(manifest.files).length,
    uncompressedBytes: Object.values(manifest.files).reduce((total, file) => total + file.bytes, 0),
    checks: ['relocation', 'no-system-node', 'blocked-network', 'raw-and-zlib', 'unicode-paths',
      'launcher-environment', 'missing-wasm', 'modified-converter', 'missing-source-archive'] };
  process.stdout.write(`${JSON.stringify(summary)}\n`);
} finally {
  // Remove only the unique test workspace created above, after checking containment.
  const inside = relative(workRoot, resolve(work));
  if (!inside || inside.startsWith('..') || isAbsolute(inside)) throw new Error('Refusing cleanup outside test workspace');
  rmSync(work, { recursive: true, force: true });
}

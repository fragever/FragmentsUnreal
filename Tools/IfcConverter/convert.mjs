// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
import { createHash, randomUUID } from 'node:crypto';
import { createRequire } from 'node:module';
import { dirname, resolve, join, parse, sep } from 'node:path';
import { fileURLToPath } from 'node:url';
import { closeSync, existsSync, openSync, readFileSync, readSync, statSync,
  writeFileSync, linkSync, unlinkSync } from 'node:fs';
import { parseArgs } from 'node:util';
import { performance } from 'node:perf_hooks';

const require = createRequire(import.meta.url);
const toolRoot = dirname(fileURLToPath(import.meta.url));
const pins = Object.freeze({ '@thatopen/fragments': '3.6.1', 'web-ifc': '0.0.77', three: '0.182.0' });
const emit = (event) => process.stdout.write(`${JSON.stringify({ protocolVersion: 1, ...event })}\n`);
const sha256 = (bytes) => createHash('sha256').update(bytes).digest('hex');

// Resolve the package actually loaded, rather than trusting our package.json declaration.
function installedPackage(name) {
  let directory = dirname(require.resolve(name));
  while (directory !== parse(directory).root) {
    const candidate = join(directory, 'package.json');
    if (existsSync(candidate)) {
      const metadata = JSON.parse(readFileSync(candidate, 'utf8'));
      if (metadata.name === name) return { directory, version: metadata.version };
    }
    directory = dirname(directory);
  }
  throw new Error(`Cannot locate installed package metadata for ${name}`);
}

function hashFile(path) {
  const hash = createHash('sha256');
  const fd = openSync(path, 'r');
  try {
    const chunk = Buffer.allocUnsafe(1024 * 1024);
    let length;
    while ((length = readSync(fd, chunk, 0, chunk.length, null)) > 0) hash.update(chunk.subarray(0, length));
    return hash.digest('hex');
  } finally { closeSync(fd); }
}

async function main() {
  const { values } = parseArgs({ options: {
    input: { type: 'string' }, output: { type: 'string' },
    raw: { type: 'boolean', default: false }, help: { type: 'boolean', default: false },
  } });
  if (values.help) {
    process.stdout.write('Usage: node convert.mjs --input model.ifc --output model.frag [--raw]\n');
    return;
  }
  if (!values.input || !values.output) throw new Error('--input and --output are required');
  const input = resolve(values.input);
  const output = resolve(values.output);
  const manifestPath = `${output}.conversion.json`;
  if (input.toLowerCase() === output.toLowerCase()) throw new Error('Input and output must differ');
  if (!input.toLowerCase().endsWith('.ifc')) throw new Error('Input must be an .ifc STEP file');
  if (!output.toLowerCase().endsWith('.frag')) throw new Error('Output must have the .frag extension');
  if (existsSync(output) || existsSync(manifestPath)) throw new Error('Output or manifest already exists; choose a new output path');
  if (!statSync(input).isFile()) throw new Error('Input must be a regular file');
  if (!statSync(dirname(output)).isDirectory()) throw new Error('Output directory must exist');

  const installed = Object.fromEntries(Object.keys(pins).map((name) => [name, installedPackage(name)]));
  for (const [name, expected] of Object.entries(pins)) {
    if (installed[name].version !== expected) throw new Error(`Version mismatch: ${name} must be ${expected}, found ${installed[name].version}`);
  }
  const wasmPath = join(installed['web-ifc'].directory, 'web-ifc-node.wasm');
  const wasmHash = hashFile(wasmPath); // Missing WASM fails before conversion.
  const fd = openSync(input, 'r');
  const start = performance.now();
  const temporary = `${output}.${randomUUID()}.tmp`;
  const manifestTemporary = `${temporary}.json`;
  let publishedOutput = false;
  let publishedManifest = false;
  try {
    const header = Buffer.alloc(4096);
    const headerLength = readSync(fd, header, 0, header.length, 0);
    if (!/^\s*ISO-10303-21;/i.test(header.subarray(0, headerLength).toString('utf8').replace(/^\uFEFF/, ''))) {
      throw new Error('Input is not an IFC STEP file (missing ISO-10303-21 header)');
    }
    const inputHash = hashFile(input);
    emit({ type: 'started', input, output, dependencies: pins });
    // Keep upstream diagnostics off stdout, which is reserved for JSONL events.
    console.log = console.info = console.debug = (...args) => console.error(...args);
    const { IfcImporter } = await import('@thatopen/fragments');
    const importer = new IfcImporter();
    importer.wasm = { path: installed['web-ifc'].directory + sep, absolute: true };
    const bytes = await importer.process({
      id: randomUUID(), raw: values.raw, readFromCallback: true,
      readCallback: (offset, size) => {
        const buffer = Buffer.allocUnsafe(size);
        const bytesRead = readSync(fd, buffer, 0, size, offset);
        return buffer.subarray(0, bytesRead);
      },
      progressCallback: (fraction, data) => emit({ type: 'progress', fraction, ...data }),
    });
    if (!(bytes instanceof Uint8Array) || bytes.length === 0) throw new Error('Converter produced no data');
    if (inputHash !== hashFile(input)) throw new Error('Input changed during conversion; output discarded');
    const manifest = {
      manifestVersion: 1, converterVersion: JSON.parse(readFileSync(join(toolRoot, 'package.json'), 'utf8')).version,
      targetSchema: '3.6.1', dependencies: pins, nodeVersion: process.versions.node,
      wasm: { file: 'web-ifc-node.wasm', sha256: wasmHash },
      profile: 'thatopen-3.6.1-defaults-v1', settings: { raw: values.raw, readFromCallback: true },
      input: { path: input, bytes: statSync(input).size, sha256: inputHash },
      output: { path: output, bytes: bytes.length, sha256: sha256(bytes) },
      elapsedMs: Math.round(performance.now() - start),
      peakRssBytes: process.resourceUsage().maxRSS * 1024,
      validation: 'pending-native-verification',
      createdUtc: new Date().toISOString(),
    };
    writeFileSync(temporary, bytes, { flag: 'wx' });
    writeFileSync(manifestTemporary, `${JSON.stringify(manifest, null, 2)}\n`, { flag: 'wx' });
    // Hard links publish complete files and fail if a destination appeared meanwhile.
    // Both temporary files are adjacent to their destinations on the same filesystem.
    linkSync(temporary, output);
    publishedOutput = true;
    linkSync(manifestTemporary, manifestPath);
    publishedManifest = true;
    emit({ type: 'completed', output, manifest: manifestPath,
      elapsedMs: manifest.elapsedMs, peakRssBytes: manifest.peakRssBytes, bytes: bytes.length,
      validation: manifest.validation });
  } catch (error) {
    if (publishedOutput && !publishedManifest) unlinkSync(output);
    throw error;
  } finally {
    closeSync(fd);
    for (const path of [temporary, manifestTemporary]) if (existsSync(path)) unlinkSync(path);
  }
}

main().catch((error) => {
  emit({ type: 'failed', message: error.message });
  process.exitCode = 1;
});

// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
import { createHash } from 'node:crypto';
import { closeSync, lstatSync, openSync, readSync, readFileSync, readdirSync } from 'node:fs';
import { resolve, join, relative, isAbsolute } from 'node:path';
import { fileURLToPath } from 'node:url';

export function hashFile(path) {
  const hash = createHash('sha256');
  const fd = openSync(path, 'r');
  try {
    const buffer = Buffer.allocUnsafe(1024 * 1024);
    let size;
    while ((size = readSync(fd, buffer, 0, buffer.length, null)) > 0) hash.update(buffer.subarray(0, size));
    return hash.digest('hex');
  } finally { closeSync(fd); }
}

export function listFiles(root, prefix = '') {
  const files = [];
  for (const entry of readdirSync(join(root, prefix), { withFileTypes: true })) {
    const path = prefix ? `${prefix}/${entry.name}` : entry.name;
    if (entry.isSymbolicLink()) throw new Error(`Bundle must not contain symlinks: ${path}`);
    if (entry.isDirectory()) files.push(...listFiles(root, path));
    else if (entry.isFile()) files.push(path);
    else throw new Error(`Unsupported bundle entry: ${path}`);
  }
  return files.sort();
}

export function verifyBundle(directory) {
  const root = resolve(directory);
  const lock = JSON.parse(readFileSync(join(root, 'app/bundle-lock.json'), 'utf8'));
  if (process.platform !== lock.platform || process.arch !== lock.architecture) throw new Error('IFC converter bundle requires Windows x64');
  if (process.versions.node !== lock.node.version) throw new Error(`Bundled converter requires Node ${lock.node.version}, found ${process.versions.node}`);
  const manifest = JSON.parse(readFileSync(join(root, 'bundle-manifest.json'), 'utf8'));
  if (manifest.bundleVersion !== lock.bundleVersion || manifest.targetSchema !== lock.targetSchema ||
    manifest.nodeVersion !== lock.node.version) throw new Error('Bundle manifest version mismatch');
  const files = manifest.files;
  if (!files || typeof files !== 'object' || Array.isArray(files)) throw new Error('Missing bundle file inventory');
  const required = ['node.exe', 'Convert.cmd', 'app/convert.mjs', 'app/launch.mjs', 'app/verify-bundle.mjs',
    'app/package.json', 'app/package-lock.json', 'app/bundle-lock.json', 'THIRD_PARTY_NOTICES.txt',
    'Licenses/Node-LICENSE.txt', 'Licenses/thatopen-fragments-3.6.1-LICENSE.txt',
    'Sources/' + lock.webIfcSource.archive, 'app/node_modules/web-ifc/web-ifc-node.wasm'];
  for (const path of required) if (!Object.hasOwn(files, path)) throw new Error(`Bundle inventory missing ${path}`);
  // A relocated or truncated package must have exactly the inventoried files.
  const actual = listFiles(root).filter((path) => path !== 'bundle-manifest.json');
  const expected = Object.keys(files).sort();
  if (JSON.stringify(actual) !== JSON.stringify(expected)) throw new Error('Bundle files differ from inventory (missing or unexpected files)');
  for (const path of expected) {
    const absolute = resolve(root, path);
    const inside = relative(root, absolute);
    if (inside.startsWith('..') || isAbsolute(inside)) throw new Error(`Invalid bundle path: ${path}`);
    const info = lstatSync(absolute);
    if (!info.isFile() || info.size !== files[path].bytes || hashFile(absolute) !== files[path].sha256) {
      throw new Error(`Bundle integrity check failed: ${path}`);
    }
  }
  if (files['node.exe'].sha256 !== lock.node.exeSha256 ||
    files['Sources/' + lock.webIfcSource.archive].sha256 !== lock.webIfcSource.sha256) throw new Error('Pinned runtime or source hash mismatch');
  const packages = JSON.parse(readFileSync(join(root, 'app/package-lock.json'), 'utf8')).packages;
  for (const [path, record] of Object.entries(packages)) {
    if (!path) continue;
    const installed = JSON.parse(readFileSync(join(root, 'app', path, 'package.json'), 'utf8'));
    if (installed.version !== record.version) throw new Error(`Locked dependency mismatch: ${path}`);
  }
  return manifest;
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  try {
    const manifest = verifyBundle(process.argv[2] ?? fileURLToPath(new URL('../', import.meta.url)));
    process.stdout.write(`${JSON.stringify({ type: 'bundle-verified', targetSchema: manifest.targetSchema,
      nodeVersion: manifest.nodeVersion, files: Object.keys(manifest.files).length })}\n`);
  } catch (error) { process.stderr.write(`${error.message}\n`); process.exitCode = 1; }
}

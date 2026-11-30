// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
import { copyFileSync, mkdirSync, readFileSync, readdirSync, statSync, writeFileSync } from 'node:fs';
import { resolve, join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import { hashFile, listFiles, verifyBundle } from './verify-bundle.mjs';

const root = resolve(process.argv[2]);
const sourceRoot = dirname(fileURLToPath(import.meta.url));
const lock = JSON.parse(readFileSync(join(sourceRoot, 'bundle-lock.json'), 'utf8'));
const npmLock = JSON.parse(readFileSync(join(root, 'app/package-lock.json'), 'utf8'));
const lines = [
  'FragmentsUnreal IFC converter — third-party notices', '',
  `Node.js ${lock.node.version}: OpenJS Foundation and Node.js contributors.`,
  'The full Node LICENSE, including bundled dependency notices, is in Licenses/Node-LICENSE.txt.',
  'https://nodejs.org/ and https://github.com/nodejs/node', '',
  'The following npm packages are redistributed unmodified. Their original license',
  'files are retained in app/node_modules and copied to Licenses where supplied.',
  'Package URLs and integrity records are in app/package-lock.json.', '',
];
const inventory = [];
for (const [path, record] of Object.entries(npmLock.packages)) {
  if (!path) continue;
  const installedRoot = join(root, 'app', path);
  const metadata = JSON.parse(readFileSync(join(installedRoot, 'package.json'), 'utf8'));
  if (metadata.version !== record.version) throw new Error(`Wrong version installed: ${path}`);
  const licenses = readdirSync(installedRoot).filter((name) => /^(licen[sc]e|copying|notice)(\.|$)/i.test(name) && statSync(join(installedRoot, name)).isFile());
  if (metadata.name === '@thatopen/fragments') {
    // The published tarball omits its license. Retain the upstream MIT text
    // already pinned with this plugin's 3.6.1 schema baseline.
    copyFileSync(join(sourceRoot, 'licenses/thatopen-fragments-3.6.1-LICENSE.txt'),
      join(root, 'Licenses/thatopen-fragments-3.6.1-LICENSE.txt'));
  } else if (!licenses.length) throw new Error(`Missing license for ${metadata.name}`);
  for (const name of licenses) {
    const directory = join(root, 'Licenses', metadata.name.replaceAll('/', '__'));
    mkdirSync(directory, { recursive: true });
    copyFileSync(join(installedRoot, name), join(directory, name));
  }
  lines.push(`${metadata.name} ${metadata.version} — ${record.license ?? metadata.license}`);
  inventory.push({ name: metadata.name, version: metadata.version, license: record.license ?? metadata.license,
    resolved: record.resolved, integrity: record.integrity });
}
lines.push('', 'web-ifc source availability (MPL-2.0):',
  `The unmodified corresponding source archive is included at Sources/${lock.webIfcSource.archive}.`,
  `Upstream revision: ${lock.webIfcSource.revision}`, lock.webIfcSource.url,
  'The archive includes the upstream source, build scripts and license notices.', '',
  'The Fragments MIT license text is copied from the plugin\'s pinned schema baseline:',
  'Source/FragmentsUnreal/Public/Index/Schemas/README.md and LICENSE.md.',
  'https://github.com/jairo-picott/engine_fragment/tree/643d24e17d0842765744fe8f66b459a2ba734dbc', '',
  'Original converter code: Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant.',
  'Apache License 2.0; see Licenses/FragmentsUnreal-LICENSE.txt.', '');
writeFileSync(join(root, 'THIRD_PARTY_NOTICES.txt'), lines.join('\n'));
const files = Object.fromEntries(listFiles(root).filter((path) => path !== 'bundle-manifest.json').map((path) =>
  [path, { bytes: statSync(join(root, path)).size, sha256: hashFile(join(root, path)) }]));
const manifest = { bundleVersion: lock.bundleVersion, targetSchema: lock.targetSchema,
  nodeVersion: lock.node.version, platform: lock.platform, architecture: lock.architecture,
  converterVersion: npmLock.version, dependencies: inventory,
  sources: { node: lock.node, webIfc: lock.webIfcSource }, files };
writeFileSync(join(root, 'bundle-manifest.json'), `${JSON.stringify(manifest, null, 2)}\n`);
verifyBundle(root);
process.stdout.write(`${JSON.stringify({ type: 'bundle-assembled', files: Object.keys(files).length,
  bytes: Object.values(files).reduce((total, file) => total + file.bytes, 0) })}\n`);

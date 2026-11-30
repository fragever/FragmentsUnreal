// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
import { spawnSync } from 'node:child_process';
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve, basename } from 'node:path';
import { fileURLToPath } from 'node:url';
import { parseArgs } from 'node:util';

const root = dirname(fileURLToPath(import.meta.url));
const { values } = parseArgs({ options: {
  'output-dir': { type: 'string' }, input: { type: 'string', multiple: true, default: [] },
} });
if (!values['output-dir']) throw new Error('Usage: node proof.mjs --output-dir DIRECTORY [--input model.ifc ...]');
const directory = resolve(values['output-dir']);
mkdirSync(directory, { recursive: true });
const jobs = [
  { input: join(root, 'test/fixtures/wall.ifc'), name: 'proof-wall-compressed', raw: false },
  { input: join(root, 'test/fixtures/wall.ifc'), name: 'proof-wall-raw', raw: true },
  ...values.input.map((input, index) => ({ input: resolve(input), name: `${index}-${basename(input, '.ifc')}`, raw: false })),
];
const results = [];
for (const job of jobs) {
  const output = join(directory, `${job.name}.frag`);
  const result = spawnSync(process.execPath, [join(root, 'convert.mjs'), '--input', job.input,
    '--output', output, ...(job.raw ? ['--raw'] : [])], { encoding: 'utf8', timeout: 600000 });
  writeFileSync(`${output}.events.jsonl`, result.stdout ?? '');
  writeFileSync(`${output}.stderr.log`, result.stderr ?? '');
  if (result.error || result.status !== 0) {
    process.stderr.write(result.stderr ?? '');
    process.stderr.write(result.stdout ?? '');
    throw result.error ?? new Error(`Conversion failed for ${job.input}, exit ${result.status}`);
  }
  const manifest = JSON.parse(readFileSync(`${output}.conversion.json`, 'utf8'));
  const summary = { name: job.name, inputBytes: manifest.input.bytes, outputBytes: manifest.output.bytes,
    elapsedMs: manifest.elapsedMs, peakRssMiB: +(manifest.peakRssBytes / 1024 / 1024).toFixed(1) };
  results.push(summary);
  process.stdout.write(`${JSON.stringify(summary)}\n`);
}
writeFileSync(join(directory, 'conversion-summary.json'), `${JSON.stringify(results, null, 2)}\n`);

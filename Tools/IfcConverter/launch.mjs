// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
import { fileURLToPath } from 'node:url';
import { verifyBundle } from './verify-bundle.mjs';

try {
  verifyBundle(fileURLToPath(new URL('../', import.meta.url)));
  await import('./convert.mjs');
} catch (error) {
  process.stdout.write(`${JSON.stringify({ protocolVersion: 1, type: 'failed', message: error.message })}\n`);
  process.exitCode = 1;
}

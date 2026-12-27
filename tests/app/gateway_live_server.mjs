// SPDX-License-Identifier: MIT
// Starts the oriel-gateway test rig for tests/app/tst_gateway_live.cpp: a fresh local D1, the gateway's fake origin and
// `wrangler dev` (workerd) on 127.0.0.1:18788. Prints READY when the gateway answers; stops everything on SIGTERM.
// Usage: node gateway_live_server.mjs <path to the oriel-gateway checkout>
import { spawn, execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';

const root = path.resolve(process.argv[2] || '');
const wr = path.join(root, 'node_modules/.bin/wrangler');
if (!fs.existsSync(wr)) { console.error('no wrangler in ' + root); process.exit(2); }
const state = fs.mkdtempSync(path.join(os.tmpdir(), 'oriel-gw-live-'));
const vars = { ORIGIN_URL: 'http://127.0.0.1:9871', ADMIN_TOKEN: 'test-admin-token', SESSION_SECRET: 'test-session-secret-0123456789abcdef0123',
  CF_ACCESS_CLIENT_ID: 'test-id.access', CF_ACCESS_CLIENT_SECRET: 'test-secret', CODE_TTL_SEC: '120', START_RATE_LIMIT: '200', MAX_PENDING: '50',
  SESSION_TTL_SEC: '60', WS_REVALIDATE_MS: '1500', DEVICE_RATE_LIMIT: '600' };
execFileSync(wr, ['d1', 'migrations', 'apply', 'DB', '--local', '--persist-to', state], { cwd: root, stdio: 'ignore' });
const kids = [];
kids.push(spawn('node', [path.join(root, 'test/fake-origin.mjs')], { stdio: 'ignore', detached: true, env: process.env }));
kids.push(spawn(wr, ['dev', '--port', '18788', '--inspector-port', '19331', '--persist-to', state, '--ip', '127.0.0.1',
  ...Object.entries(vars).flatMap(([k, v]) => ['--var', `${k}:${v}`])], { cwd: root, stdio: 'ignore', detached: true }));
const cleanup = () => { for (const k of kids) { try { process.kill(-k.pid); } catch {} } fs.rmSync(state, { recursive: true, force: true }); };
process.on('exit', cleanup);
process.on('SIGTERM', () => process.exit(0));
process.on('SIGINT', () => process.exit(0));
for (let i = 0; i < 120; i++) {
  try { await fetch('http://127.0.0.1:18788/'); break; } catch { await new Promise((r) => setTimeout(r, 500)); }
}
await new Promise((r) => setTimeout(r, 1000));
console.log('STATE ' + state);   // the local D1 directory: the test makes claim codes and expires requests in it (local only)
console.log('READY');
setInterval(() => {}, 1 << 30);

// Fail conversion tests if a dependency attempts to fetch a remote runtime asset.
import http from 'node:http';
import https from 'node:https';
import net from 'node:net';
import { syncBuiltinESMExports } from 'node:module';
const blocked = () => { throw new Error('Network access is disabled in IFC converter tests'); };
globalThis.fetch = blocked;
http.request = http.get = https.request = https.get = blocked;
net.connect = net.createConnection = blocked;
syncBuiltinESMExports();

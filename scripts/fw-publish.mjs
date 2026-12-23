// Publishes the built bin-sensor firmware for over-the-air updates.
//   cd firmware/bin-sensor && pio run -e esp32dev && cd ../.. && node scripts/fw-publish.mjs
// Uploads .pio/build/esp32dev/firmware.bin and latest.json (version = FW_VERSION in platformio.ini)
// to the PRIVATE storage bucket "firmware". The image contains the WiFi passwords and device key
// from secrets.h, so it must never go into the public repo. Each bin installs it at its next report.
import { readFileSync, statSync } from 'node:fs';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
for (const line of readFileSync(join(root, '.env'), 'utf8').split('\n')) {
  const m = line.match(/^([A-Z0-9_]+)=(.*)$/);
  if (m && !process.env[m[1]]) process.env[m[1]] = m[2];
}
const { SUPABASE_URL: url, SUPABASE_SERVICE_ROLE_KEY: key } = process.env;
if (!url || !key) throw new Error('SUPABASE_URL / SUPABASE_SERVICE_ROLE_KEY missing in .env');

const fwDir = join(root, 'firmware', 'bin-sensor');
const ini = readFileSync(join(fwDir, 'platformio.ini'), 'utf8');
const version = Number(ini.match(/-DFW_VERSION=(\d+)/)?.[1]);
if (!version) throw new Error('FW_VERSION not found in platformio.ini');
const binPath = join(fwDir, '.pio', 'build', 'esp32dev', 'firmware.bin');
const bin = readFileSync(binPath);
if (statSync(binPath).mtimeMs < statSync(join(fwDir, 'platformio.ini')).mtimeMs) {
  throw new Error('firmware.bin is older than platformio.ini: run `pio run -e esp32dev` first');
}
if (bin[0] !== 0xe9) throw new Error('firmware.bin does not look like an ESP32 app image');

async function put(path, body, type) {
  const res = await fetch(`${url}/storage/v1/object/firmware/${path}`, {
    method: 'POST',
    headers: { Authorization: `Bearer ${key}`, apikey: key, 'Content-Type': type, 'x-upsert': 'true' },
    body,
  });
  if (!res.ok) throw new Error(`Upload ${path} failed (${res.status}): ${await res.text()}`);
}

// Image first, then the manifest, so a bin never sees a new version number with the old image.
await put('bin-sensor/latest.bin', bin, 'application/octet-stream');
await put('bin-sensor/latest.json', JSON.stringify({ version, size: bin.length, published_at: new Date().toISOString() }), 'application/json');
console.log(`Published firmware v${version} (${bin.length} bytes). Bins update at their next report (API caches the version for 1 min).`);

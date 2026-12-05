import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import crypto from 'node:crypto';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const dist = path.join(root, 'web', 'dist');
const outPath = path.join(root, 'components', 'webui', 'web_assets.c');

const TYPES = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.png': 'image/png',
  '.ico': 'image/x-icon',
  '.json': 'application/json',
  '.webmanifest': 'application/manifest+json',
  '.wasm': 'application/wasm',
  '.woff2': 'font/woff2',
};

const files = [];
function walk(d) {
  for (const e of fs.readdirSync(d, { withFileTypes: true })) {
    const p = path.join(d, e.name);
    if (e.isDirectory()) walk(p);
    else {
      const ext = path.extname(e.name).toLowerCase();
      if (ext !== '.map' && TYPES[ext]) {
        files.push(['/' + path.relative(dist, p).replace(/\\/g, '/'), TYPES[ext], p]);
      }
    }
  }
}
walk(dist);
files.sort((a, b) => a[0].localeCompare(b[0]));

const out = ['// Generated from web/dist: do not edit.', '#include "webui.h"', ''];
const table = [];
let total = 0;

files.forEach(([url, ctype, src], i) => {
  const raw = fs.readFileSync(src);
  const gz = zlib.gzipSync(raw, { level: 9 });
  total += gz.length;
  const etag = crypto.createHash('sha1').update(raw).digest('hex').slice(0, 16);
  out.push(`static const uint8_t A${i}[] = {  // ${url}, ${raw.length} bytes, ${gz.length} gzipped`);
  for (let j = 0; j < gz.length; j += 24) {
    out.push('    ' + Array.from(gz.subarray(j, j + 24)).join(',') + ',');
  }
  out.push('};');
  table.push(`    {"${url}", "${ctype}", "\\"${etag}\\"", A${i}, sizeof(A${i})},`);
});

out.push('', 'const webui_asset_t WEBUI_ASSETS[] = {', ...table, '    {0},', '};', '');
fs.writeFileSync(outPath, out.join('\n'));
console.log(`Packed ${files.length} files, ${Math.round(total / 1024)} KB gzipped -> components/webui/web_assets.c`);

#!/usr/bin/env node
/**
 * TankView 2.0 — Zero-Dependency Lightweight Web Monitor Packer
 *
 * Inlines web/styles.css and web/app.js into web/index.html, minifies whitespace/comments,
 * verifies zero external CDNs/fonts/simulation controls, compresses at gzip level 9 into
 * data/www/index.html.gz, and enforces the strict < 20 KiB gzipped budget.
 *
 * Uses ONLY Node.js built-in modules (no npm dependencies required).
 */

import { createHash } from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import zlib from 'node:zlib';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const ROOT_DIR = path.resolve(__dirname, '..');
const WEB_DIR = path.join(ROOT_DIR, 'web');
const STAGE_DIR = path.join(ROOT_DIR, 'data', 'www');

const WEBUI_PARTITION_BYTES = 192 * 1024;
const TARGET_GZIP_BUDGET_BYTES = 20 * 1024;

const FORBIDDEN_PATTERNS = [
  { name: 'External CDN/Font URL', regex: /https?:\/\/(fonts\.googleapis|fonts\.gstatic|cdn\.|unpkg\.com|jsdelivr\.net|cdnjs\.cloudflare)/i },
  { name: 'App Store URL', regex: /https?:\/\/(apps\.apple\.com|play\.google\.com)/i },
  { name: 'Simulation/Mock marker', regex: /__TANKVIEW_DEV_MOCK|mockBackend|VITE_MOCK_MODE/i },
  { name: 'Web mutation/auth endpoint', regex: /\/api\/v1\/(auth|pump|config|calibration|users|firmware)/i },
];

function minifyCss(css) {
  return css
    .replace(/\/\*[\s\S]*?\*\//g, '')
    .replace(/\s+/g, ' ')
    .replace(/\s*([{}:;,>~])\s*/g, '$1')
    .replace(/;}/g, '}')
    .trim();
}

function minifyJs(js) {
  return js
    .replace(/(^|\s)\/\/.*$/gm, '')
    .replace(/\/\*[\s\S]*?\*\//g, '')
    .replace(/^\s+/gm, '')
    .replace(/\n+/g, '\n')
    .trim();
}

function minifyHtml(html) {
  return html
    .replace(/<!--[\s\S]*?-->/g, '')
    .replace(/>\s+</g, '><')
    .trim();
}

const rawHtml = fs.readFileSync(path.join(WEB_DIR, 'index.html'), 'utf8');
const rawCss = fs.readFileSync(path.join(WEB_DIR, 'styles.css'), 'utf8');
const rawJs = fs.readFileSync(path.join(WEB_DIR, 'app.js'), 'utf8');

const minCss = minifyCss(rawCss).replace(/<\/style/gi, '<\\/style');
const minJs = minifyJs(rawJs).replace(/<\/script/gi, '<\\/script');

let combined = rawHtml
  .replace(/<link\s+rel="stylesheet"\s+href="styles\.css"\s*\/?>/i, `<style>${minCss}</style>`)
  .replace(/<script\s+src="app\.js"\s*><\/script>/i, `<script>${minJs}</script>`);
combined = minifyHtml(combined);

for (const rule of FORBIDDEN_PATTERNS) {
  if (rule.regex.test(combined)) {
    console.error(`[TankView Monitor Pack] FAIL: ${rule.name} detected in output bundle.`);
    process.exit(1);
  }
}

const rawBuf = Buffer.from(combined, 'utf8');
const gzBuf = zlib.gzipSync(rawBuf, { level: 9 });
const sha256 = createHash('sha256').update(rawBuf).digest('hex');

fs.rmSync(STAGE_DIR, { recursive: true, force: true });
fs.mkdirSync(STAGE_DIR, { recursive: true });

const stagedIndex = path.join(STAGE_DIR, 'index.html.gz');
fs.writeFileSync(stagedIndex, gzBuf);

const manifest = {
  product: 'TankView',
  interface: 'lightweight-readonly-monitor',
  builtAtUtc: new Date().toISOString(),
  partitionName: 'webui',
  partitionRawBytes: WEBUI_PARTITION_BYTES,
  targetBudgetBytes: TARGET_GZIP_BUDGET_BYTES,
  totalUncompressedBytes: rawBuf.length,
  totalStagedBytes: gzBuf.length,
  assets: [
    {
      routePath: '/index.html',
      stagedFile: '/www/index.html.gz',
      gzipped: true,
      rawBytes: rawBuf.length,
      stagedBytes: gzBuf.length,
      sha256,
    },
  ],
};

const manifestJson = JSON.stringify(manifest, null, 2);
fs.writeFileSync(path.join(STAGE_DIR, 'asset-manifest.json'), manifestJson, 'utf8');

const totalStaged = gzBuf.length + Buffer.byteLength(manifestJson, 'utf8');
console.log('[TankView Monitor Pack] Summary');
console.log('------------------------------------------------------------');
console.log(`  /www/index.html.gz     raw=${(rawBuf.length / 1024).toFixed(2)} KiB  gz=${(gzBuf.length / 1024).toFixed(2)} KiB`);
console.log(`  /www/asset-manifest.json     ${(Buffer.byteLength(manifestJson, 'utf8') / 1024).toFixed(2)} KiB`);
console.log(`  Total Staged         : ${totalStaged} B (${(totalStaged / 1024).toFixed(2)} KiB)`);
console.log(`  webui Partition      : ${WEBUI_PARTITION_BYTES} B (${((totalStaged / WEBUI_PARTITION_BYTES) * 100).toFixed(2)}% used)`);
console.log(`  Target Budget        : ${TARGET_GZIP_BUDGET_BYTES} B (20.00 KiB)`);

if (gzBuf.length > TARGET_GZIP_BUDGET_BYTES) {
  console.error(`[TankView Monitor Pack] FAIL: index.html.gz (${gzBuf.length} B) exceeds 20 KiB target!`);
  process.exit(1);
}
console.log('[TankView Monitor Pack] PASS: Zero dependencies, strictly read-only, well under 20 KiB.');

#!/usr/bin/env node
/**
 * TankView 2.0 — Reproducible Embedded Web Dashboard Build & LittleFS Staging Pipeline (Phase 11)
 *
 * 1. Runs strict TypeScript check & production Vite build (VITE_MOCK_MODE=false).
 * 2. Audits built assets for ZERO external CDN/font URLs and ZERO mock-auth leakage.
 * 3. Gzips compressible assets (.html, .js, .css, .svg, .json) at level 9.
 * 4. Stages ONLY into data/www/ (mapped to the isolated 448 KiB `webui` LittleFS partition;
 *    NEVER touches `datafs`, NVS, historical logs, learned models, or credentials).
 * 5. Generates data/www/asset-manifest.json and enforces the 320 KiB staged byte budget.
 * 6. NEVER auto-formats LittleFS or uploads to physical hardware.
 */

import { execSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import zlib from 'node:zlib';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const ROOT_DIR = path.resolve(__dirname, '..');
const DASHBOARD_DIR = path.join(ROOT_DIR, 'dashboard');
const DIST_DIR = path.join(DASHBOARD_DIR, 'dist');
const STAGE_DIR = path.join(ROOT_DIR, 'data', 'www');

// Approved webui partition in partitions/tankview_4mb.csv (DEC-P15-01 Option A) is 0x30000 = 192 KiB (196,608 B).
// Reserve 25% for LittleFS metadata/wear leveling & headroom.
const WEBUI_PARTITION_BYTES = 192 * 1024;
const STAGED_BUDGET_BYTES = 144 * 1024;
const PROVISIONAL_P11_TARGET_BYTES = 128 * 1024;

const COMPRESSIBLE_EXTS = new Set(['.html', '.js', '.mjs', '.css', '.svg', '.json']);
const FORBIDDEN_PATTERNS = [
  { name: 'External CDN/Font URL', regex: /https?:\/\/(fonts\.googleapis|fonts\.gstatic|cdn\.|unpkg\.com|jsdelivr\.net|cdnjs\.cloudflare)/i },
  { name: 'Mock dev secret marker', regex: /__TANKVIEW_DEV_MOCK_ENGINE_DO_NOT_SHIP__|__TANKVIEW_MOCK_ONLY_MARKER__|TankView!Admin2026|MOCK99/ },
];

function walkFiles(dir, base = dir) {
  const entries = fs.readdirSync(dir, { withFileTypes: true });
  const results = [];
  for (const entry of entries) {
    const full = path.join(dir, entry.name);
    if (entry.isDirectory()) {
      results.push(...walkFiles(full, base));
    } else if (entry.isFile()) {
      results.push({ full, rel: path.relative(base, full).replace(/\\/g, '/') });
    }
  }
  return results;
}

function sha256Hex(buf) {
  return createHash('sha256').update(buf).digest('hex');
}

function formatKiB(bytes) {
  return `${(bytes / 1024).toFixed(2)} KiB`;
}

const prodLite = !process.argv.includes('--full');
console.log(`[TankView Build] Step 1/5: Typechecking & building production dashboard (${prodLite ? 'PROD_LITE' : 'FULL'})...`);
execSync('npx tsc --noEmit && npx vite build', {
  cwd: DASHBOARD_DIR,
  stdio: 'inherit',
  env: { ...process.env, VITE_MOCK_MODE: 'false', VITE_PROD_LITE: prodLite ? 'true' : 'false', NODE_ENV: 'production' },
});

if (!fs.existsSync(DIST_DIR)) {
  console.error('[TankView Build] FAIL: dashboard/dist was not created.');
  process.exit(1);
}

console.log('[TankView Build] Step 2/5: Auditing production assets for offline & mock-exclusion guarantees...');
const distFiles = walkFiles(DIST_DIR);
for (const file of distFiles) {
  if (/mock|devtoolbar/i.test(file.rel)) {
    console.error(`[TankView Build] FAIL: Forbidden dev/mock asset emitted in production build: ${file.rel}`);
    process.exit(1);
  }
  const ext = path.extname(file.rel).toLowerCase();
  if (!COMPRESSIBLE_EXTS.has(ext)) continue;
  const text = fs.readFileSync(file.full, 'utf8');
  for (const rule of FORBIDDEN_PATTERNS) {
    if (rule.regex.test(text)) {
      console.error(`[TankView Build] FAIL: ${rule.name} detected in ${file.rel}`);
      process.exit(1);
    }
  }
}

console.log('[TankView Build] Step 3/5: Cleaning data/www/ and staging compressed assets...');
fs.rmSync(STAGE_DIR, { recursive: true, force: true });
fs.mkdirSync(STAGE_DIR, { recursive: true });

let totalUncompressed = 0;
let totalStaged = 0;
const manifestAssets = [];

for (const file of distFiles) {
  const raw = fs.readFileSync(file.full);
  totalUncompressed += raw.length;
  const ext = path.extname(file.rel).toLowerCase();
  const shouldCompress = COMPRESSIBLE_EXTS.has(ext);
  let outBuf = raw;
  let stagedRel = file.rel;
  let gzipped = false;

  if (shouldCompress) {
    const gz = zlib.gzipSync(raw, { level: 9 });
    // Only ship .gz when compression actually shrinks the file (or for HTML/JS/CSS)
    if (gz.length < raw.length || ext === '.html' || ext === '.js' || ext === '.css') {
      outBuf = gz;
      stagedRel = `${file.rel}.gz`;
      gzipped = true;
    }
  }

  const stagedFsPath = `/www/${stagedRel}`;
  if (stagedFsPath.length > 31) {
    console.error(
      `[TankView Build] FAIL: Staged path "${stagedFsPath}" (${stagedFsPath.length} chars) exceeds 31-char ESP32 SPIFFS filename limit.`,
    );
    process.exit(1);
  }

  const destPath = path.join(STAGE_DIR, stagedRel);
  fs.mkdirSync(path.dirname(destPath), { recursive: true });
  fs.writeFileSync(destPath, outBuf);
  totalStaged += outBuf.length;

  manifestAssets.push({
    routePath: `/${file.rel}`,
    stagedFile: `/www/${stagedRel}`,
    gzipped,
    rawBytes: raw.length,
    stagedBytes: outBuf.length,
    sha256: sha256Hex(raw),
  });
}

console.log('[TankView Build] Step 4/5: Writing asset-manifest.json...');
const manifest = {
  product: 'TankView 2.0',
  phase: prodLite ? 'Phase 18 (Prod Lite)' : 'Phase 18 (Full)',
  builtAtUtc: new Date().toISOString(),
  partitionName: 'webui',
  partitionRawBytes: WEBUI_PARTITION_BYTES,
  stagedBudgetBytes: STAGED_BUDGET_BYTES,
  totalUncompressedBytes: totalUncompressed,
  totalStagedBytes: totalStaged,
  assets: manifestAssets,
};
const manifestJson = JSON.stringify(manifest, null, 2);
const manifestPath = path.join(STAGE_DIR, 'asset-manifest.json');
fs.writeFileSync(manifestPath, manifestJson);
const manifestBytes = Buffer.byteLength(manifestJson, 'utf8');
const grandTotalStaged = totalStaged + manifestBytes;

console.log('\n[TankView Build] Step 5/5: Budget Verification Summary');
console.log('---------------------------------------------------------------------');
for (const a of manifestAssets) {
  console.log(
    `  ${a.stagedFile.padEnd(40)} raw=${formatKiB(a.rawBytes).padStart(9)}  staged=${formatKiB(a.stagedBytes).padStart(9)}`
  );
}
console.log(`  ${'/www/asset-manifest.json'.padEnd(40)} raw=${formatKiB(manifestBytes).padStart(9)}  staged=${formatKiB(manifestBytes).padStart(9)}`);
console.log('---------------------------------------------------------------------');
console.log(`  Total Uncompressed : ${totalUncompressed} B (${formatKiB(totalUncompressed)})`);
console.log(`  Total Staged (gz)  : ${grandTotalStaged} B (${formatKiB(grandTotalStaged)})`);
console.log(`  webui Partition    : ${WEBUI_PARTITION_BYTES} B (${formatKiB(WEBUI_PARTITION_BYTES)}) — ${((grandTotalStaged / WEBUI_PARTITION_BYTES) * 100).toFixed(1)}% used`);
console.log(`  Hard Budget Limit  : ${STAGED_BUDGET_BYTES} B (${formatKiB(STAGED_BUDGET_BYTES)})`);

if (grandTotalStaged > STAGED_BUDGET_BYTES) {
  console.error(`[TankView Build] FAIL: Staged size (${grandTotalStaged} B) exceeds hard budget (${STAGED_BUDGET_BYTES} B)!`);
  process.exit(1);
}
if (grandTotalStaged > PROVISIONAL_P11_TARGET_BYTES) {
  console.warn(`[TankView Build] WARN: Staged size exceeds provisional Phase 11 target (${formatKiB(PROVISIONAL_P11_TARGET_BYTES)}).`);
} else {
  console.log(`[TankView Build] PASS: Within both hard webui budget and provisional Phase 11 target (<= ${formatKiB(PROVISIONAL_P11_TARGET_BYTES)}).`);
}

#!/usr/bin/env node
/**
 * TankView 2.0 — Reproducible ESP32 Resource Budget Calculator (Phase 14 Sections 30-34)
 *
 * Reads actual compiled ELF/BIN sizes, partitions/tankview_4mb.csv, and data/www/asset-manifest.json
 * to emit measured Flash/DRAM/LittleFS utilization, historical retention estimates (Float/Reed/HX710B),
 * and conservative Phase 15-20 projections (explicitly separating measured vs estimated values).
 */

import fs from 'node:fs';
import path from 'node:path';
import { execSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(__dirname, '..');

const PHYSICAL_FLASH_BYTES = 4 * 1024 * 1024; // 4,194,304 B (physically confirmed)
const USABLE_DRAM_BYTES = 320 * 1024;         // 327,680 B
const PSRAM_BYTES = 0;                        // 0 B (physically confirmed)

function parsePartitions(csvPath) {
  const lines = fs.readFileSync(csvPath, 'utf8').split(/\r?\n/);
  const parts = [];
  for (const raw of lines) {
    const line = raw.trim();
    if (!line || line.startsWith('#')) continue;
    const [name, type, subType, offsetStr, sizeStr] = line.split(',').map((s) => s.trim());
    const offset = Number.parseInt(offsetStr, 16);
    const size = Number.parseInt(sizeStr, 16);
    parts.push({ name, type, subType, offset, size });
  }
  return parts;
}

function getElfSections(elfPath) {
  const homeDir = process.env.HOME || process.env.USERPROFILE || '';
  const exe = process.platform === 'win32' ? '.exe' : '';
  const tool = path.join(
    homeDir,
    `.platformio/packages/toolchain-xtensa-esp32/bin/xtensa-esp32-elf-size${exe}`,
  );
  if (!fs.existsSync(tool) || !fs.existsSync(elfPath)) return null;
  const out = execSync(`"${tool}" -A "${elfPath}"`, { encoding: 'utf8' });
  const sections = {};
  for (const line of out.split(/\r?\n/)) {
    const m = line.match(/^(\.[a-zA-Z0-9_.]+)\s+(\d+)/);
    if (m) sections[m[1]] = Number.parseInt(m[2], 10);
  }
  return sections;
}

const partitions = parsePartitions(path.join(ROOT, 'partitions/tankview_4mb.csv'));
const app0 = partitions.find((p) => p.name === 'app0');
const webui = partitions.find((p) => p.name === 'webui');
const datafs = partitions.find((p) => p.name === 'datafs');

const binPath = path.join(ROOT, '.pio/build/esp32dev/firmware.bin');
const elfPath = path.join(ROOT, '.pio/build/esp32dev/firmware.elf');
const manifestPath = path.join(ROOT, 'data/www/asset-manifest.json');

const binSize = fs.existsSync(binPath) ? fs.statSync(binPath).size : 0;
const sections = getElfSections(elfPath);
const staticDram = sections ? (sections['.dram0.data'] || 0) + (sections['.dram0.bss'] || 0) : 0;

let webuiStagedBytes = 0;
if (fs.existsSync(manifestPath)) {
  const m = JSON.parse(fs.readFileSync(manifestPath, 'utf8'));
  webuiStagedBytes = m.totalStagedBytes || 0;
}

// Application FreeRTOS stacks (measured compile-time config in app_config.h: 5x4 KiB + 6 KiB Network + 6 KiB httpd = 32 KiB)
const appTaskStacksBytes = 5 * 4096 + 6144 + 6144; // 32,768 B (32.0 KiB)
const frameworkStacksEstBytes = 28 * 1024;  // Wi-Fi/lwIP/timer/sys_evt/idle (estimated)

// Historical datafs retention calculation (512 KiB datafs; 64 KiB meta reserve; 75% max cap = 384 KiB)
const datafsHistoryBudgetBytes = Math.floor(datafs.size * 0.75) - 65536; // 327,680 B usable for history logs
const recordFrameAvgBytes = 140; // Binary frame + header + CRC32
const retention = {
  floatSwitchDays: Math.floor(datafsHistoryBudgetBytes / (recordFrameAvgBytes * 24)),      // ~24 events/day
  resistiveReedDays: Math.floor(datafsHistoryBudgetBytes / (recordFrameAvgBytes * 144)),   // ~144 records/day
  pressureHx710Days: Math.floor(datafsHistoryBudgetBytes / (recordFrameAvgBytes * 288)),   // ~288 records/day (5 min)
};

// Phase 15 & 16 (MEASURED) + Phase 17-20 resource projections (unverified engineering estimates!)
const futureProjections = [
  { phase: 'Phase 15 (NimBLE 1.4.3 BLE + GATT)', flashKiB: '+259.56 KiB [MEASURED]', peakDramKiB: '+19.90 KiB static DRAM [MEASURED] (+40-65 KiB runtime est.)', status: 'IMPLEMENTED — fits approved 1,664 KiB app0 (compacted in Phase 16 by -5.53 KiB static DRAM)' },
  { phase: 'Phase 16 (Predictive Maintenance & Diagnostics)', flashKiB: '+18.56 KiB [MEASURED]', peakDramKiB: '+2.66 KiB module (-2.86 KiB net static DRAM with BLE buffer compaction) [MEASURED]', status: 'IMPLEMENTED — fits approved 1,664 KiB app0 (93.02%, 116.19 KiB free; 0 B PSRAM)' },
  { phase: 'Phase 17 (Security Hardening + Signed Dual-Slot OTA)', flashKiB: '+32.9 KiB ELF / +34.6 KiB bin (esp32dev_prod +31.1 KiB ELF) [MEASURED]', peakDramKiB: '+2.64 KiB static DRAM [MEASURED] (+2 KiB streaming chunk reuse)', status: 'IMPLEMENTED — fits dual 1,664 KiB app0/app1 OTA slots (95.43% prod, 76.03 KiB free; 0.43% above 95% soft warning)' },
  { phase: 'Phase 18 (Hardware Validation)', flashKiB: '0–10 KiB', peakDramKiB: '0–2 KiB', status: 'ESTIMATED — temporary bench instrumentation' },
  { phase: 'Phase 19 (Firebase REST Client)', flashKiB: '45–85 KiB', peakDramKiB: '28–48 KiB (outbound TLS)', status: 'ESTIMATED — tight with BLE on 4 MiB / 0 B PSRAM; compile-time profile or mutually exclusive runtime mode recommended' },
];

const report = {
  generatedAt: new Date().toISOString(),
  confirmedHardware: {
    physicalFlashBytes: PHYSICAL_FLASH_BYTES,
    usableStaticDramBytes: USABLE_DRAM_BYTES,
    psramBytes: PSRAM_BYTES,
  },
  measured: {
    app0PartitionBytes: app0.size,
    firmwareBinBytes: binSize,
    app0UtilizationPct: +((binSize / app0.size) * 100).toFixed(2),
    app0RemainingBytes: app0.size - binSize,
    staticDramBytes: staticDram,
    staticDramPct: +((staticDram / USABLE_DRAM_BYTES) * 100).toFixed(2),
    webuiPartitionBytes: webui.size,
    webuiStagedBytes,
    webuiUtilizationPct: +((webuiStagedBytes / webui.size) * 100).toFixed(2),
    datafsPartitionBytes: datafs.size,
    datafsHistoryUsableBytes: datafsHistoryBudgetBytes,
    appTaskStacksBytes,
  },
  estimates: {
    frameworkStacksEstBytes,
    estimatedBootFreeDramBeforeWifiBytes: USABLE_DRAM_BYTES - staticDram - appTaskStacksBytes - frameworkStacksEstBytes,
    historicalRetentionDays: retention,
    futureProjections,
  },
};

console.log(JSON.stringify(report, null, 2));

// Automated budget guardrails (Section 34 + DEC-P15-01 Option A)
if (binSize > app0.size * 0.95) {
  console.error(`[BUDGET FAIL] firmware.bin (${binSize} B) exceeds 95% of app0 (${app0.size} B)!`);
  process.exit(1);
}
if (webuiStagedBytes > 144 * 1024) {
  console.error(`[BUDGET FAIL] webui staged assets (${webuiStagedBytes} B) exceed 144 KiB hard cap!`);
  process.exit(1);
}

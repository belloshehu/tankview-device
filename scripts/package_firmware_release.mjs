#!/usr/bin/env node
/**
 * TankView 2.0 — Reproducible Firmware Release Packaging & ECDSA P-256 Signing Tool (Phase 17)
 *
 * Uses built-in Node.js `node:crypto` (zero external dependencies) with NIST P-256 (prime256v1)
 * + SHA-256 matching ESP32 built-in mbedTLS (`mbedtls_pk_verify` / `mbedtls_ecdsa_verify`).
 *
 * Strictly separates:
 *   - Factory installation packages (`releases/<tag>/factory/`): bootloader, partitions, otadata,
 *     firmware.bin, webui.bin, explicit esptool.py offsets, SHA256SUMS.txt
 *   - Signed OTA update packages (`releases/<tag>/ota/`): firmware.bin, canonical signed
 *     release-manifest.json, build-metadata.json, SHA256SUMS.txt, RELEASE_NOTES.md, recovery guide
 *
 * NEVER packages private signing keys or production credentials.
 */

import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import { execSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
const ROOT = path.resolve(__dirname, '..');

function parseArgs(argv) {
  const opts = {};
  for (let i = 2; i < argv.length; i += 1) {
    const a = argv[i];
    if (a.startsWith('--')) {
      const key = a.slice(2);
      const next = argv[i + 1];
      if (next && !next.startsWith('--')) {
        opts[key] = next;
        i += 1;
      } else {
        opts[key] = true;
      }
    }
  }
  return opts;
}

function sha256File(filePath) {
  const hash = crypto.createHash('sha256');
  hash.update(fs.readFileSync(filePath));
  return hash.digest('hex');
}

function parseVersionHeader() {
  const src = fs.readFileSync(path.join(ROOT, 'include', 'version.h'), 'utf8');
  const getStr = (name, def = '') => {
    const m = src.match(new RegExp(`${name}\\s*=\\s*"([^"]+)"`));
    return m ? m[1] : def;
  };
  const getNum = (name, def = 0) => {
    const m = src.match(new RegExp(`${name}\\s*=\\s*(\\d+)`));
    return m ? Number(m[1]) : def;
  };
  return {
    productId: getStr('FW_PRODUCT_ID', 'tankview-2.0'),
    productName: getStr('FW_PRODUCT_NAME', 'TankView 2.0'),
    version: getStr('FW_VERSION_STRING', '2.0.0-p17'),
    hwRevCompat: getStr('FW_HW_REV_COMPAT', 'V2'),
    securityVersion: getNum('FW_SECURITY_VERSION', 1),
    minBootloaderVersion: getNum('FW_MIN_BOOTLOADER_VERSION', 1),
    configSchemaVersion: getNum('FW_CONFIG_SCHEMA_VERSION', 2),
    storageSchemaVersion: getNum('FW_STORAGE_SCHEMA_VERSION', 1),
  };
}

function parseApp0Capacity() {
  const csv = fs.readFileSync(path.join(ROOT, 'partitions', 'tankview_4mb.csv'), 'utf8');
  for (const line of csv.split(/\r?\n/)) {
    const trimmed = line.trim();
    if (!trimmed || trimmed.startsWith('#')) continue;
    const cols = trimmed.split(',').map((s) => s.trim());
    if (cols[0] === 'app0' && cols[4]) {
      return Number(cols[4]);
    }
  }
  return 1703936;
}

function getGitShortSha() {
  try {
    return execSync('git rev-parse --short=8 HEAD', { cwd: ROOT, stdio: ['ignore', 'pipe', 'ignore'] })
      .toString('utf8')
      .trim()
      .toLowerCase();
  } catch {
    return 'nogit';
  }
}

/**
 * Canonical signing payload matching `FirmwareSignatureVerifier::buildCanonicalSigningString` in C++.
 * Any alteration of product, hardware rev, version, build ID, size, SHA-256, schema versions,
 * channel, or securityVersion invalidates the ECDSA P-256 signature.
 */
export function buildCanonicalManifestPayload(m) {
  return [
    'TV2-MANIFEST-V1',
    m.productId,
    m.hardwareCompat,
    m.firmwareVersion,
    m.buildId,
    String(m.imageSizeBytes),
    m.imageSha256.toLowerCase(),
    String(m.minBootloaderVersion),
    String(m.configSchemaVersion),
    String(m.storageSchemaVersion),
    m.releaseChannel,
    String(m.minSecurityVersion),
  ].join('|');
}

export function signManifest(manifest, privateKeyPem) {
  const canonical = buildCanonicalManifestPayload(manifest);
  const signer = crypto.createSign('SHA256');
  signer.update(canonical, 'utf8');
  signer.end();
  return signer.sign(privateKeyPem).toString('base64');
}

export function verifyManifestSignature(manifest, publicKeyPem) {
  if (!manifest.signatureBase64) return false;
  const canonical = buildCanonicalManifestPayload(manifest);
  const verifier = crypto.createVerify('SHA256');
  verifier.update(canonical, 'utf8');
  verifier.end();
  return verifier.verify(publicKeyPem, Buffer.from(manifest.signatureBase64, 'base64'));
}

function generateDevKeypair(outDir, headerPath) {
  fs.mkdirSync(outDir, { recursive: true });
  const { publicKey, privateKey } = crypto.generateKeyPairSync('ec', {
    namedCurve: 'prime256v1',
    publicKeyEncoding: { type: 'spki', format: 'pem' },
    privateKeyEncoding: { type: 'pkcs8', format: 'pem' },
  });
  const privPath = path.join(outDir, 'dev_ota_signing_key.priv.pem');
  const pubPath = path.join(outDir, 'dev_ota_signing_key.pub.pem');
  fs.writeFileSync(privPath, privateKey, { mode: 0o600 });
  fs.writeFileSync(pubPath, publicKey);

  const fp = crypto.createHash('sha256').update(publicKey).digest('hex');
  const pemLines = publicKey
    .trim()
    .split(/\r?\n/)
    .map((line) => `    "${line}\\n"`)
    .join('\n');

  const header = [
    '#ifndef TANKVIEW_OTA_KEYS_DEV_H',
    '#define TANKVIEW_OTA_KEYS_DEV_H',
    '',
    '// TankView 2.0 — Development/Staging ECDSA P-256 (secp256r1) Public Verification Key',
    '// PUBLIC KEY ONLY — private signing key stays strictly outside source control (.keys/).',
    '// Production builds (-DTANKVIEW_PROD_BUILD=1) NEVER trust this development key.',
    'namespace tankview {',
    'namespace ota {',
    '',
    'constexpr const char* kDevOtaVerifyKeyId = "tv2-dev-ecdsa-p256-v1";',
    `constexpr const char* kDevOtaVerifyKeyFp = "${fp}";`,
    'constexpr const char kDevOtaVerifyPublicKeyPem[] =',
    `${pemLines};`,
    '',
    '}  // namespace ota',
    '}  // namespace tankview',
    '',
    '#endif  // TANKVIEW_OTA_KEYS_DEV_H',
    '',
  ].join('\n');

  fs.writeFileSync(headerPath, header, 'utf8');
  console.log(`[Release] Generated dev ECDSA P-256 keypair (private key gitignored): ${privPath}`);
  console.log(`[Release] Wrote public verification header: ${headerPath}`);
  console.log(`[Release] Public key SHA-256 fingerprint: ${fp}`);
}

function packageRelease(opts) {
  const envName = typeof opts.env === 'string' ? opts.env : 'esp32dev_prod';
  const channel =
    typeof opts.channel === 'string'
      ? opts.channel
      : envName.includes('prod')
        ? 'prod'
        : envName.includes('staging')
          ? 'staging'
          : 'dev';
  const keyPath = typeof opts.key === 'string' ? path.resolve(opts.key) : '';
  if (!keyPath || !fs.existsSync(keyPath)) {
    throw new Error('Missing --key <private-key.pem> path (keep signing keys outside Git).');
  }
  const privateKeyPem = fs.readFileSync(keyPath, 'utf8');
  if (!privateKeyPem.includes('PRIVATE KEY')) {
    throw new Error('Provided --key file is not a valid PEM private key.');
  }

  const buildDir = path.join(ROOT, '.pio', 'build', envName);
  const fwBinPath = path.join(buildDir, 'firmware.bin');
  if (!fs.existsSync(fwBinPath)) {
    throw new Error(`Firmware binary not found: ${fwBinPath}. Run 'pio run -e ${envName}' first.`);
  }

  const app0Cap = parseApp0Capacity();
  const fwStat = fs.statSync(fwBinPath);
  if (fwStat.size === 0 || fwStat.size > app0Cap) {
    throw new Error(`Firmware size ${fwStat.size} B exceeds app0 capacity ${app0Cap} B.`);
  }

  const ver = parseVersionHeader();
  const gitCommit = getGitShortSha();
  const buildId =
    typeof opts['build-id'] === 'string'
      ? opts['build-id']
      : process.env.TANKVIEW_BUILD_ID || new Date().toISOString().replace(/[-:TZ.]/g, '').slice(0, 12);
  const keyId = typeof opts['key-id'] === 'string' ? opts['key-id'] : `tv2-${channel}-ecdsa-p256-v1`;

  const outRoot =
    typeof opts.out === 'string'
      ? path.resolve(opts.out)
      : path.join(ROOT, 'releases', `tankview-${ver.version}-${channel}-${buildId}`);
  const factoryDir = path.join(outRoot, 'factory');
  const otaDir = path.join(outRoot, 'ota');
  fs.mkdirSync(factoryDir, { recursive: true });
  fs.mkdirSync(otaDir, { recursive: true });

  // 1. Stage OTA package (signed firmware + canonical release manifest)
  const otaBinPath = path.join(otaDir, 'firmware.bin');
  fs.copyFileSync(fwBinPath, otaBinPath);
  const fwSha256 = sha256File(otaBinPath);

  const webManifestPath = path.join(ROOT, 'data', 'www', 'asset-manifest.json');
  const webManifestSha256 = fs.existsSync(webManifestPath) ? sha256File(webManifestPath) : '';

  const manifest = {
    manifestVersion: 1,
    productId: ver.productId,
    hardwareCompat: ver.hwRevCompat,
    firmwareVersion: ver.version,
    buildId,
    gitCommit,
    imageSizeBytes: fwStat.size,
    imageSha256: fwSha256,
    signatureAlgorithm: 'ECDSA-P256-SHA256',
    signingKeyId: keyId,
    signatureBase64: '',
    minBootloaderVersion: ver.minBootloaderVersion,
    configSchemaVersion: ver.configSchemaVersion,
    storageSchemaVersion: ver.storageSchemaVersion,
    releaseChannel: channel,
    releaseNotesId: `RN-${ver.version}-${channel}`,
    minSecurityVersion: ver.securityVersion,
    webuiAssetManifestSha256: webManifestSha256,
  };
  manifest.signatureBase64 = signManifest(manifest, privateKeyPem);

  const manifestOutPath = path.join(otaDir, 'release-manifest.json');
  fs.writeFileSync(manifestOutPath, JSON.stringify(manifest, null, 2) + '\n', 'utf8');

  const buildMeta = {
    productName: ver.productName,
    environment: envName,
    firmwareVersion: ver.version,
    buildId,
    gitCommit,
    releaseChannel: channel,
    hardwareCompat: ver.hwRevCompat,
    app0CapacityBytes: app0Cap,
    firmwareSizeBytes: fwStat.size,
    app0UtilizationPct: Number(((fwStat.size / app0Cap) * 100).toFixed(2)),
    createdUtc: new Date().toISOString(),
  };
  fs.writeFileSync(path.join(otaDir, 'build-metadata.json'), JSON.stringify(buildMeta, null, 2) + '\n', 'utf8');

  const otaSums = [
    `${fwSha256}  firmware.bin`,
    `${sha256File(manifestOutPath)}  release-manifest.json`,
    `${sha256File(path.join(otaDir, 'build-metadata.json'))}  build-metadata.json`,
  ];
  fs.writeFileSync(path.join(otaDir, 'SHA256SUMS.txt'), otaSums.join('\n') + '\n', 'utf8');

  fs.writeFileSync(
    path.join(otaDir, 'RELEASE_NOTES.md'),
    `# TankView 2.0 Release ${ver.version} (${channel})\n\n` +
      `- Build ID: \`${buildId}\` (\`${gitCommit}\`)\n` +
      `- Hardware Compatibility: \`${ver.hwRevCompat}\` (ESP32 4 MiB Flash, 0 B PSRAM)\n` +
      `- Security Version: \`${ver.securityVersion}\`\n` +
      `- Image Size: \`${fwStat.size} B\` (${buildMeta.app0UtilizationPct}% of \`app0\`)\n`,
    'utf8',
  );

  // 2. Stage Factory installation package (distinct from OTA; includes explicit flash offsets)
  const factoryArtifacts = [
    { src: path.join(buildDir, 'bootloader.bin'), dst: 'bootloader.bin', offset: '0x1000' },
    { src: path.join(buildDir, 'partitions.bin'), dst: 'partitions.bin', offset: '0x8000' },
    { src: fwBinPath, dst: 'firmware.bin', offset: '0x20000' },
    { src: path.join(buildDir, 'webui.bin'), dst: 'webui.bin', offset: '0x360000' },
  ];
  const factorySums = [];
  const presentFactory = [];
  for (const item of factoryArtifacts) {
    if (fs.existsSync(item.src)) {
      const dstPath = path.join(factoryDir, item.dst);
      fs.copyFileSync(item.src, dstPath);
      factorySums.push(`${sha256File(dstPath)}  ${item.dst}`);
      presentFactory.push(item);
    }
  }
  fs.writeFileSync(path.join(factoryDir, 'SHA256SUMS.txt'), factorySums.join('\n') + '\n', 'utf8');
  fs.writeFileSync(
    path.join(factoryDir, 'INSTALL_AND_RECOVERY.md'),
    `# TankView 2.0 Factory Flash & USB Recovery Instructions\n\n` +
      `Use \`esptool.py\` with explicit \`partitions/tankview_4mb.csv\` offsets (never default PlatformIO 0x10000 offset):\n\n` +
      '```bash\n' +
      'esptool.py --chip esp32 --port <PORT> --baud 230400 write_flash -z --flash_mode dio --flash_freq 40m --flash_size 4MB \\\n' +
      presentFactory.map((f) => `  ${f.offset} ${f.dst}`).join(' \\\n') +
      '\n```\n\n' +
      `- Preserves NVS (\`0x9000\`), \`datafs\` (\`0x390000\`), and calibrations when omitting erase.\n` +
      `- Verify SHA-256 checksums against \`SHA256SUMS.txt\` before flashing.\n`,
    'utf8',
  );

  console.log(`[Release] Packaged factory & OTA artifacts in: ${outRoot}`);
  return outRoot;
}

function verifyReleaseDir(releaseDir, pubKeyPath) {
  const absDir = path.resolve(releaseDir);
  const otaDir = fs.existsSync(path.join(absDir, 'ota')) ? path.join(absDir, 'ota') : absDir;
  const manifestPath = path.join(otaDir, 'release-manifest.json');
  const binPath = path.join(otaDir, 'firmware.bin');

  if (!fs.existsSync(manifestPath) || !fs.existsSync(binPath)) {
    throw new Error(`Missing release-manifest.json or firmware.bin in ${otaDir}`);
  }
  const pubPem = fs.readFileSync(path.resolve(pubKeyPath), 'utf8');
  const manifest = JSON.parse(fs.readFileSync(manifestPath, 'utf8'));

  // Secret leak check inside release output
  for (const f of fs.readdirSync(otaDir)) {
    const full = path.join(otaDir, f);
    if (f.endsWith('.json') || f.endsWith('.md') || f.endsWith('.txt')) {
      const txt = fs.readFileSync(full, 'utf8');
      if (/BEGIN [A-Z ]*PRIVATE KEY/.test(txt)) {
        throw new Error(`SECURITY VIOLATION: private key detected in release artifact ${f}`);
      }
    }
  }

  const stat = fs.statSync(binPath);
  const app0Cap = parseApp0Capacity();
  if (stat.size !== manifest.imageSizeBytes) {
    throw new Error(`Size mismatch: binary=${stat.size} manifest=${manifest.imageSizeBytes}`);
  }
  if (stat.size > app0Cap) {
    throw new Error(`Oversized binary: ${stat.size} > app0 ${app0Cap}`);
  }
  const actualSha = sha256File(binPath);
  if (actualSha !== manifest.imageSha256.toLowerCase()) {
    throw new Error(`SHA-256 mismatch: actual=${actualSha} manifest=${manifest.imageSha256}`);
  }
  if (!verifyManifestSignature(manifest, pubPem)) {
    throw new Error('ECDSA P-256 signature verification FAILED.');
  }

  console.log(`[Release] VERIFY PASS: ${manifest.firmwareVersion} (${manifest.releaseChannel}) size=${stat.size} B sha256=${actualSha.slice(0, 16)}...`);
  return true;
}

const isMain = process.argv[1] && path.resolve(process.argv[1]) === __filename;
if (isMain) {
  try {
    const opts = parseArgs(process.argv);
    if (opts['generate-dev-keypair']) {
      generateDevKeypair(path.join(ROOT, '.keys'), path.join(ROOT, 'include', 'ota_keys_dev.h'));
    } else if (opts.package) {
      packageRelease(opts);
    } else if (opts.verify) {
      if (typeof opts.pubkey !== 'string') {
        throw new Error('Missing --pubkey <public-key.pem> for --verify.');
      }
      verifyReleaseDir(opts.verify === true ? '.' : opts.verify, opts.pubkey);
    } else {
      console.log('Usage:');
      console.log('  node scripts/package_firmware_release.mjs --generate-dev-keypair');
      console.log('  node scripts/package_firmware_release.mjs --package --env esp32dev_prod --key <priv.pem>');
      console.log('  node scripts/package_firmware_release.mjs --verify <release-dir> --pubkey <pub.pem>');
    }
  } catch (err) {
    console.error(`[Release] ERROR: ${err instanceof Error ? err.message : String(err)}`);
    process.exit(1);
  }
}

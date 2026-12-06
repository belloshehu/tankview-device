#!/usr/bin/env node
/**
 * Automated Node.js test for TankView 2.0 ECDSA P-256 Firmware Release Signing & Verification.
 * Runs in an isolated temporary directory — never modifies source keys or flashes hardware.
 */

import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import {
  buildCanonicalManifestPayload,
  signManifest,
  verifyManifestSignature,
} from './package_firmware_release.mjs';

const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), 'tv2-release-test-'));

try {
  // 1. Generate two independent ECDSA P-256 keypairs (trusted vs attacker)
  const trusted = crypto.generateKeyPairSync('ec', {
    namedCurve: 'prime256v1',
    publicKeyEncoding: { type: 'spki', format: 'pem' },
    privateKeyEncoding: { type: 'pkcs8', format: 'pem' },
  });
  const attacker = crypto.generateKeyPairSync('ec', {
    namedCurve: 'prime256v1',
    publicKeyEncoding: { type: 'spki', format: 'pem' },
    privateKeyEncoding: { type: 'pkcs8', format: 'pem' },
  });

  const dummyBin = crypto.randomBytes(8192);
  const sha256 = crypto.createHash('sha256').update(dummyBin).digest('hex');

  const manifest = {
    manifestVersion: 1,
    productId: 'tankview-2.0',
    hardwareCompat: 'V2',
    firmwareVersion: '2.0.1-p17',
    buildId: '202612051200',
    imageSizeBytes: dummyBin.length,
    imageSha256: sha256,
    minBootloaderVersion: 1,
    configSchemaVersion: 2,
    storageSchemaVersion: 1,
    releaseChannel: 'prod',
    minSecurityVersion: 2,
    signatureBase64: '',
  };

  manifest.signatureBase64 = signManifest(manifest, trusted.privateKey);
  assert.ok(manifest.signatureBase64.length > 40, 'ECDSA DER base64 signature generated');
  assert.ok(buildCanonicalManifestPayload(manifest).startsWith('TV2-MANIFEST-V1|'), 'Canonical format valid');

  // 2. Trusted public key passes
  assert.equal(verifyManifestSignature(manifest, trusted.publicKey), true, 'Valid ECDSA P-256 signature must pass');

  // 3. Wrong public key fails
  assert.equal(verifyManifestSignature(manifest, attacker.publicKey), false, 'Wrong public key must fail');

  // 4. Tampered security version (downgrade attempt) fails signature verification
  const downgraded = { ...manifest, minSecurityVersion: 1 };
  assert.equal(verifyManifestSignature(downgraded, trusted.publicKey), false, 'Downgraded manifest must fail');

  // 5. Tampered image digest fails signature verification
  const tampered = { ...manifest, imageSha256: '0'.repeat(64) };
  assert.equal(verifyManifestSignature(tampered, trusted.publicKey), false, 'Tampered digest must fail');

  // 6. Tampered channel (dev masquerading as prod) fails signature verification
  const badChannel = { ...manifest, releaseChannel: 'dev' };
  assert.equal(verifyManifestSignature(badChannel, trusted.publicKey), false, 'Channel tampering must fail');

  console.log('[ReleaseTest] PASS: 6/6 ECDSA P-256 signing & tamper/downgrade rejection assertions passed.');
} finally {
  fs.rmSync(tmpDir, { recursive: true, force: true });
}

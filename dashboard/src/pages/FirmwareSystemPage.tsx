import type { JSX } from 'preact';
import { useCallback, useEffect, useRef, useState } from 'preact/hooks';
import {
  Cpu,
  HardDrive,
  Lock,
  RefreshCw,
  RotateCcw,
  ShieldAlert,
  ShieldCheck,
  Upload,
} from 'lucide-preact';
import {
  Alert,
  Button,
  Card,
  ConfirmationDialog,
  Input,
  LoadingSpinner,
  MetricCard,
  PageHeader,
  Select,
  StatusIndicator,
} from '../components/ui';
import { isApiClientError } from '../services/apiClient';
import {
  beginFirmwareUpdate,
  cancelFirmwareUpdate,
  executeFactoryReset,
  fetchFirmwareStatus,
  fetchSecurityStatus,
  rebootIntoNewFirmware,
  triggerFirmwareRollback,
  uploadFirmwareBinary,
} from '../services/firmwareService';
import { hasPermission } from '../stores/authStore';
import { pushToast } from '../stores/toastStore';
import type {
  FactoryResetScope,
  FirmwareManifestPayload,
  FirmwareStatusData,
  SecurityPostureData,
} from '../types/firmware';

const RESET_SCOPES: { value: FactoryResetScope; label: string }[] = [
  { value: 'NETWORK_ONLY', label: 'Network Config Only (Wi-Fi / Hostname)' },
  { value: 'CONFIG_ONLY', label: 'Sensor & Pump Config (Float Default)' },
  { value: 'HISTORICAL_DATA', label: 'Historical Logs & Learned Models' },
  { value: 'AUTH_RECOVERY', label: 'Local Auth Credentials (Phys Auth)' },
  { value: 'OWNERSHIP_RESET', label: 'Ownership Decommission (Phys Auth)' },
  { value: 'FULL_FACTORY_RESET', label: 'Full Factory Reset (Phys Auth)' },
];

export function FirmwareSystemPage(): JSX.Element {
  const [fw, setFw] = useState<FirmwareStatusData | null>(null);
  const [sec, setSec] = useState<SecurityPostureData | null>(null);
  const [loading, setLoading] = useState(true);
  const [error, setError] = useState<string | null>(null);

  const [manifestJson, setManifestJson] = useState('');
  const [binFile, setBinFile] = useState<File | null>(null);
  const [otaChallenge, setOtaChallenge] = useState('');
  const [uploading, setUploading] = useState(false);
  const [uploadPct, setUploadPct] = useState(0);
  const abortRef = useRef<AbortController | null>(null);

  const [resetScope, setResetScope] = useState<FactoryResetScope>('NETWORK_ONLY');
  const [resetChallenge, setResetChallenge] = useState('');
  const [confirmResetOpen, setConfirmResetOpen] = useState(false);
  const [confirmRollbackOpen, setConfirmRollbackOpen] = useState(false);
  const [busyAction, setBusyAction] = useState(false);

  const canUpdate = hasPermission('SECURITY_CONFIGURE') || hasPermission('FIRMWARE_UPDATE');

  const refresh = useCallback(async () => {
    setLoading(true);
    setError(null);
    try {
      const [fwData, secData] = await Promise.all([fetchFirmwareStatus(), fetchSecurityStatus()]);
      setFw(fwData);
      setSec(secData);
    } catch (err) {
      setError(isApiClientError(err) ? err.appError.userMessage : 'Unable to load firmware status.');
    } finally {
      setLoading(false);
    }
  }, []);

  useEffect(() => {
    void refresh();
  }, [refresh]);

  const handleStartOta = async () => {
    if (!manifestJson.trim() || !binFile) {
      pushToast('Select both release-manifest.json and firmware.bin.', 'warning');
      return;
    }
    let parsed: FirmwareManifestPayload;
    try {
      parsed = JSON.parse(manifestJson) as FirmwareManifestPayload;
    } catch {
      pushToast('Invalid release-manifest.json format.', 'danger');
      return;
    }
    if (parsed.imageSizeBytes !== binFile.size) {
      pushToast(`Size mismatch: file is ${binFile.size} B, manifest expects ${parsed.imageSizeBytes} B.`, 'danger');
      return;
    }
    setUploading(true);
    setUploadPct(0);
    const ac = new AbortController();
    abortRef.current = ac;
    try {
      await beginFirmwareUpdate(parsed, otaChallenge.trim());
      const res = await uploadFirmwareBinary(binFile, {
        signal: ac.signal,
        onProgress: (_loaded, _total, pct) => setUploadPct(pct),
      });
      pushToast(`Verified: ${res.detail}. Ready to reboot.`, 'success');
      setOtaChallenge('');
      await refresh();
    } catch (err) {
      pushToast(isApiClientError(err) ? err.appError.userMessage : 'Firmware update failed.', 'danger');
      await refresh();
    } finally {
      setUploading(false);
      abortRef.current = null;
    }
  };

  const handleCancelOta = async () => {
    abortRef.current?.abort();
    setBusyAction(true);
    try {
      await cancelFirmwareUpdate();
      pushToast('Firmware update cancelled before commit.', 'info');
      await refresh();
    } catch (err) {
      pushToast(isApiClientError(err) ? err.appError.userMessage : 'Cancel failed.', 'danger');
    } finally {
      setBusyAction(false);
    }
  };

  const handleReboot = async () => {
    setBusyAction(true);
    try {
      await rebootIntoNewFirmware();
      pushToast('Controller rebooting into verified firmware slot...', 'success');
    } catch (err) {
      pushToast(isApiClientError(err) ? err.appError.userMessage : 'Reboot failed.', 'danger');
    } finally {
      setBusyAction(false);
    }
  };

  const handleRollback = async () => {
    setConfirmRollbackOpen(false);
    setBusyAction(true);
    try {
      await triggerFirmwareRollback();
      pushToast('Rollback initiated to previous validated slot.', 'warning');
      await refresh();
    } catch (err) {
      pushToast(isApiClientError(err) ? err.appError.userMessage : 'Rollback rejected.', 'danger');
    } finally {
      setBusyAction(false);
    }
  };

  const handleFactoryReset = async () => {
    setConfirmResetOpen(false);
    setBusyAction(true);
    try {
      const res = await executeFactoryReset(resetScope, resetChallenge.trim());
      pushToast(`Reset OK: ${res.detail}`, 'success');
      setResetChallenge('');
      await refresh();
    } catch (err) {
      pushToast(isApiClientError(err) ? err.appError.userMessage : 'Reset rejected.', 'danger');
    } finally {
      setBusyAction(false);
    }
  };

  const slotKiB = fw?.slotCapacityBytes ? Math.round(fw.slotCapacityBytes / 1024) : 1664;

  return (
    <div class="space-y-5">
      <PageHeader
        title="Firmware & Security"
        description={fw ? `${fw.firmwareVersion} (${fw.releaseChannel}) · ${fw.hardwareRevision}` : undefined}
        badge={
          fw ? (
            <StatusIndicator
              tone={fw.recoveryActive ? 'danger' : fw.state === 'READY_TO_REBOOT' ? 'warning' : 'success'}
              label={fw.recoveryActive ? 'Recovery' : fw.state}
            />
          ) : undefined
        }
        actions={
          <Button variant="secondary" size="sm" loading={loading} onClick={() => void refresh()}>
            <RefreshCw size={14} aria-hidden="true" />
            Refresh
          </Button>
        }
      />

      {error && (
        <Alert variant="danger" title="Status unavailable">
          {error}
        </Alert>
      )}

      {loading && !fw ? (
        <LoadingSpinner label="Loading firmware & security status..." />
      ) : (
        <>
          <div class="grid grid-cols-2 lg:grid-cols-4 gap-3">
            <MetricCard
              label="Firmware"
              value={fw?.firmwareVersion ?? '—'}
              detail={fw ? `${fw.releaseChannel} · ${fw.gitCommit}` : undefined}
              icon={<Cpu size={14} aria-hidden="true" />}
            />
            <MetricCard
              label="Active Slot"
              value={fw?.runningSlot ?? '—'}
              detail={`Target ${fw?.targetSlot ?? '—'} (${slotKiB} KiB)`}
              icon={<HardDrive size={14} aria-hidden="true" />}
            />
            <MetricCard
              label="Signed OTA"
              value={fw?.dualSlotSupported ? (fw.signingKeyConfigured ? 'Ready' : 'No Key') : 'Off'}
              detail={fw?.rollbackSupported ? 'Dual-slot rollback' : 'No rollback'}
              icon={<ShieldCheck size={14} aria-hidden="true" />}
            />
            <MetricCard
              label="Min Sec Ver"
              value={fw ? `v${fw.minSecurityVersionFloor ?? fw.securityVersion}` : '—'}
              detail={fw?.pendingBootVerify ? 'Pending boot confirm' : 'Boot confirmed'}
              icon={<Lock size={14} aria-hidden="true" />}
            />
          </div>

          {fw?.recoveryActive && (
            <Alert variant="danger" title="Restricted Recovery Mode Active">
              Pump hard-inhibited OFF. Reason: {fw.recoveryReason ?? 'UNKNOWN'}. Use physical authorization or USB recovery.
            </Alert>
          )}

          {/* Signed Local OTA Update */}
          <Card
            title="Signed Local OTA Update"
            subtitle="Requires Administrator role + physical GLCD challenge. Pump stays locked OFF during flash."
            headerRight={<Upload size={16} style={{ color: 'var(--tv-primary)' }} aria-hidden="true" />}
          >
            <div class="space-y-3">
              <div class="grid grid-cols-1 md:grid-cols-2 gap-3">
                <div class="space-y-1">
                  <label class="text-xs font-medium" for="ota-manifest-input">
                    Release Manifest JSON (`release-manifest.json`)
                  </label>
                  <textarea
                    id="ota-manifest-input"
                    rows={4}
                    class="w-full rounded-md border p-2 text-xs font-mono"
                    style={{
                      backgroundColor: 'var(--tv-surface-subtle)',
                      borderColor: 'var(--tv-border)',
                      color: 'var(--tv-text)',
                    }}
                    placeholder='{"manifestVersion":1,"productId":"tankview-2.0",...}'
                    value={manifestJson}
                    onInput={(e) => setManifestJson((e.currentTarget as HTMLTextAreaElement).value)}
                  />
                </div>
                <div class="space-y-3">
                  <div class="space-y-1">
                    <label class="text-xs font-medium" for="ota-bin-input">
                      Signed Firmware Binary (`firmware.bin`, max {slotKiB} KiB)
                    </label>
                    <input
                      id="ota-bin-input"
                      type="file"
                      accept=".bin,application/octet-stream"
                      class="block w-full text-xs"
                      onChange={(e) => {
                        const f = (e.currentTarget as HTMLInputElement).files?.[0] ?? null;
                        setBinFile(f);
                      }}
                    />
                  </div>
                  <Input
                    label="GLCD Physical Challenge (Security → Auth OTA upd)"
                    value={otaChallenge}
                    onInput={setOtaChallenge}
                    placeholder="6-char GLCD code"
                    maxLength={8}
                  />
                </div>
              </div>

              {(uploading || (fw && fw.state === 'DOWNLOADING')) && (
                <div class="space-y-1">
                  <div class="flex justify-between text-xs">
                    <span>Transfer Progress</span>
                    <span class="font-mono">{uploading ? uploadPct : (fw?.progressPercent ?? 0)}%</span>
                  </div>
                  <progress class="tv-progress" max={100} value={uploading ? uploadPct : (fw?.progressPercent ?? 0)} />
                </div>
              )}

              <div class="flex flex-wrap gap-2">
                <Button
                  size="sm"
                  disabled={!canUpdate || uploading}
                  loading={uploading}
                  onClick={() => void handleStartOta()}
                >
                  <Upload size={14} aria-hidden="true" />
                  Verify & Upload Firmware
                </Button>
                {(uploading || fw?.cancellable) && (
                  <Button variant="secondary" size="sm" loading={busyAction} onClick={() => void handleCancelOta()}>
                    Cancel Before Commit
                  </Button>
                )}
                {fw?.state === 'READY_TO_REBOOT' && (
                  <Button variant="primary" size="sm" loading={busyAction} onClick={() => void handleReboot()}>
                    Reboot Into New Slot
                  </Button>
                )}
                {fw?.rollbackSupported && (
                  <Button
                    variant="danger"
                    size="sm"
                    disabled={!canUpdate || uploading}
                    onClick={() => setConfirmRollbackOpen(true)}
                  >
                    <RotateCcw size={14} aria-hidden="true" />
                    Rollback Slot
                  </Button>
                )}
              </div>

              {fw?.lastResultMessage && (
                <p class="text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>
                  Last result: <span class="font-mono">{fw.lastResultMessage}</span>
                </p>
              )}
            </div>
          </Card>

          {/* Honest Hardware & Software Security Posture */}
          <Card
            title="Security Capability Status"
            subtitle="Honest runtime status — never claims disabled hardware eFuse features."
            headerRight={<ShieldAlert size={16} style={{ color: 'var(--tv-info)' }} aria-hidden="true" />}
          >
            <div class="grid grid-cols-1 sm:grid-cols-2 lg:grid-cols-3 gap-2.5 text-xs">
              <div class="p-2.5 rounded-md border flex items-center justify-between" style={{ borderColor: 'var(--tv-border)' }}>
                <span>HTTPS / TLS</span>
                <StatusIndicator tone={sec?.tlsActive ? 'success' : 'warning'} label={sec?.tlsActive ? 'Active' : 'Unprovisioned'} />
              </div>
              <div class="p-2.5 rounded-md border flex items-center justify-between" style={{ borderColor: 'var(--tv-border)' }}>
                <span>ECDSA P-256 OTA</span>
                <StatusIndicator tone={sec?.signedOtaVerificationEnabled ? 'success' : 'warning'} label={sec?.signedOtaVerificationEnabled ? 'Enabled' : 'Disabled'} />
              </div>
              <div class="p-2.5 rounded-md border flex items-center justify-between" style={{ borderColor: 'var(--tv-border)' }}>
                <span>SW Anti-Downgrade</span>
                <StatusIndicator tone={sec?.softwareDowngradeProtectionEnabled ? 'success' : 'warning'} label={sec?.softwareDowngradeProtectionEnabled ? 'Enabled' : 'Disabled'} />
              </div>
              <div class="p-2.5 rounded-md border flex items-center justify-between" style={{ borderColor: 'var(--tv-border)' }}>
                <span>HW Secure Boot V2</span>
                <StatusIndicator tone={sec?.secureBootEnabled ? 'success' : 'neutral'} label={sec?.secureBootEnabled ? 'Enabled' : 'Disabled (Dev)'} />
              </div>
              <div class="p-2.5 rounded-md border flex items-center justify-between" style={{ borderColor: 'var(--tv-border)' }}>
                <span>HW Flash Encryption</span>
                <StatusIndicator tone={sec?.flashEncryptionEnabled ? 'success' : 'neutral'} label={sec?.flashEncryptionEnabled ? 'Enabled' : 'Disabled (Dev)'} />
              </div>
              <div class="p-2.5 rounded-md border flex items-center justify-between" style={{ borderColor: 'var(--tv-border)' }}>
                <span>HW NVS Encryption</span>
                <StatusIndicator tone={sec?.nvsEncryptionEnabled ? 'success' : 'neutral'} label={sec?.nvsEncryptionEnabled ? 'Enabled' : 'Disabled (Dev)'} />
              </div>
            </div>
            {sec?.certFingerprintSha256 && (
              <p class="mt-2 text-[11px] font-mono break-all" style={{ color: 'var(--tv-text-muted)' }}>
                TLS Cert SHA-256: {sec.certFingerprintSha256}
              </p>
            )}
          </Card>

          {/* Granular Factory Reset */}
          <Card
            title="Scoped Factory Reset"
            subtitle="Preserves immutable manufacturing identity and active safety lockouts. Restores float switch default on config/full reset."
          >
            <div class="grid grid-cols-1 md:grid-cols-3 gap-3 items-end">
              <Select
                label="Reset Scope"
                value={resetScope}
                options={RESET_SCOPES}
                onChange={(v: string) => setResetScope(v as FactoryResetScope)}
              />
              <Input
                label="GLCD Physical Challenge (for sensitive scopes)"
                value={resetChallenge}
                onInput={setResetChallenge}
                placeholder="6-char GLCD code"
                maxLength={8}
              />
              <Button
                variant="danger"
                size="sm"
                disabled={!canUpdate || busyAction}
                onClick={() => setConfirmResetOpen(true)}
              >
                Execute Scoped Reset
              </Button>
            </div>
          </Card>
        </>
      )}

      <ConfirmationDialog
        open={confirmRollbackOpen}
        title="Confirm Firmware Rollback"
        message="This will mark the running OTA image invalid and reboot into the previous validated slot. The pump remains OFF."
        confirmLabel="Rollback & Reboot"
        onCancel={() => setConfirmRollbackOpen(false)}
        onConfirm={() => void handleRollback()}
      />

      <ConfirmationDialog
        open={confirmResetOpen}
        title="Confirm Scoped Reset"
        message={`Proceed with ${resetScope}? Immutable manufacturing identity and active critical safety lockouts will be preserved.`}
        confirmLabel="Confirm Reset"
        onCancel={() => setConfirmResetOpen(false)}
        onConfirm={() => void handleFactoryReset()}
      />
    </div>
  );
}

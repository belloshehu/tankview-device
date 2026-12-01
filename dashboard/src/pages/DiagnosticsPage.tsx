import type { JSX } from 'preact';
import { useCallback, useEffect, useState } from 'preact/hooks';
import { Cpu, HardDrive, RefreshCw, ShieldCheck } from 'lucide-preact';
import {
  Alert,
  Button,
  Card,
  ConfirmationDialog,
  DataTable,
  LoadingSpinner,
  MetricCard,
  PageHeader,
  Select,
  StatusIndicator,
  type DataTableColumn,
} from '../components/ui';
import {
  fetchSystemProfile,
  fetchSystemResources,
  updateSystemProfile,
} from '../services/settingsService';
import { isApiClientError } from '../services/apiClient';
import { hasPermission } from '../stores/authStore';
import { storageStatus, systemHealth, systemTasks } from '../stores/telemetryStore';
import { pushToast } from '../stores/toastStore';
import { formatBytes, formatDurationSec } from '../utils/format';
import type {
  OperatingProfile,
  SystemProfileData,
  SystemResourcesData,
  SystemTaskInfo,
} from '../types/telemetry';

function pressureTone(p: string): 'success' | 'info' | 'warning' | 'danger' {
  if (p === 'NORMAL') return 'success';
  if (p === 'ELEVATED') return 'info';
  if (p === 'HIGH') return 'warning';
  return 'danger';
}

export function DiagnosticsPage(): JSX.Element {
  const canSwitchProfile = hasPermission('SECURITY_CONFIGURE');
  const health = systemHealth.value;
  const tasks = systemTasks.value;
  const storage = storageStatus.value;

  const [res, setRes] = useState<SystemResourcesData | null>(null);
  const [prof, setProf] = useState<SystemProfileData | null>(null);
  const [selectedProfile, setSelectedProfile] = useState<OperatingProfile>('LOCAL_WEB');
  const [confirmProfile, setConfirmProfile] = useState(false);
  const [loading, setLoading] = useState(true);
  const [saving, setSaving] = useState(false);
  const [error, setError] = useState<string | null>(null);

  const load = useCallback(async () => {
    setLoading(true);
    setError(null);
    try {
      const [r, p] = await Promise.all([fetchSystemResources(), fetchSystemProfile()]);
      setRes(r);
      setProf(p);
      setSelectedProfile(p.activeProfile);
    } catch (err) {
      setError(isApiClientError(err) ? err.appError.userMessage : 'Unable to load resource diagnostics.');
    } finally {
      setLoading(false);
    }
  }, []);

  useEffect(() => {
    void load();
  }, [load]);

  const handleProfileSave = async (): Promise<void> => {
    setSaving(true);
    try {
      const updated = await updateSystemProfile(selectedProfile);
      setConfirmProfile(false);
      pushToast('Operating Profile Updated', 'success', updated.message);
      await load();
    } catch (err) {
      pushToast(
        'Profile Change Rejected',
        'danger',
        isApiClientError(err) ? err.appError.userMessage : 'Could not change operating profile.',
      );
      setConfirmProfile(false);
    } finally {
      setSaving(false);
    }
  };

  const taskCols: readonly DataTableColumn<SystemTaskInfo>[] = [
    { key: 'name', header: 'Task', render: (t) => <span class="font-mono text-xs font-semibold">{t.name}</span> },
    { key: 'core', header: 'Core', render: (t) => `Core ${t.coreAffinity}` },
    { key: 'prio', header: 'Priority', align: 'right', render: (t) => String(t.priority) },
    { key: 'stack', header: 'Stack Alloc', align: 'right', render: (t) => formatBytes(t.stackBytes) },
    { key: 'hwm', header: 'Min Free Stack', align: 'right', render: (t) => formatBytes(t.stackHighWaterFreeBytes) },
    { key: 'exec', header: 'Last Exec', align: 'right', render: (t) => `${t.lastExecDurationUs} us` },
    { key: 'miss', header: 'Missed', align: 'right', render: (t) => String(t.missedDeadlines) },
  ];

  const appPct =
    res && res.hardware.appPartitionBytes > 0
      ? ((res.hardware.sketchSizeBytes / res.hardware.appPartitionBytes) * 100).toFixed(1)
      : '—';

  return (
    <div class="space-y-6">
      <PageHeader
        title="System & Resource Diagnostics"
        description="ESP32 hardware constraints (4 MiB Flash, 0 B PSRAM), internal heap health, FreeRTOS task stacks, and operating profile control."
        actions={
          <Button variant="secondary" size="sm" onClick={() => void load()}>
            <RefreshCw size={15} />
            Refresh
          </Button>
        }
      />

      {error && <Alert variant="danger" title="Diagnostics Error">{error}</Alert>}

      {loading && !res ? (
        <LoadingSpinner label="Loading controller resource telemetry..." />
      ) : (
        <>
          <div class="grid grid-cols-1 sm:grid-cols-2 xl:grid-cols-4 gap-4">
            <MetricCard
              label="Resource Pressure"
              value={res?.resourcePressure ?? 'UNKNOWN'}
              detail={`Readiness: ${res?.systemReadiness ?? 'UNKNOWN'}`}
              badge={<StatusIndicator tone={pressureTone(res?.resourcePressure ?? 'NORMAL')} label={res?.resourcePressure ?? 'UNKNOWN'} />}
            />
            <MetricCard
              label="Internal Free Heap"
              value={res ? formatBytes(res.heap.freeInternalHeapBytes) : '—'}
              detail={res ? `Min: ${formatBytes(res.heap.minFreeHeapBytes)} · PSRAM: 0 B` : undefined}
            />
            <MetricCard
              label="Largest Contiguous Block"
              value={res ? formatBytes(res.heap.largestFreeBlockBytes) : '—'}
              detail={res ? `Fragmentation: ${res.heap.fragmentationPct}% · Alloc fails: ${res.admission.allocationFailures}` : undefined}
            />
            <MetricCard
              label="App0 Partition Usage"
              value={`${appPct}%`}
              detail={
                res
                  ? `${formatBytes(res.hardware.sketchSizeBytes)} / ${formatBytes(res.hardware.appPartitionBytes)}`
                  : undefined
              }
            />
          </div>

          <div class="grid grid-cols-1 lg:grid-cols-2 gap-4">
            <Card
              title="Confirmed ESP32 Hardware & Memory Constraints"
              subtitle="4 MiB Flash, 0 B PSRAM — critical safety control remains isolated on Core 1."
              headerRight={<Cpu size={18} style={{ color: 'var(--tv-primary)' }} />}
            >
              <dl class="space-y-2 text-sm">
                <div class="flex justify-between"><dt style={{ color: 'var(--tv-text-muted)' }}>Chip Model / Rev</dt><dd class="font-mono text-xs">{res?.hardware.chipModel ?? 'ESP32'} (rev {res?.hardware.chipRevision ?? 0})</dd></div>
                <div class="flex justify-between"><dt style={{ color: 'var(--tv-text-muted)' }}>CPU Cores / Freq</dt><dd class="font-medium">{res?.hardware.chipCores ?? 2} cores @ {res?.hardware.cpuFreqMhz ?? 240} MHz</dd></div>
                <div class="flex justify-between"><dt style={{ color: 'var(--tv-text-muted)' }}>Physical Flash</dt><dd class="font-medium">{res ? formatBytes(res.hardware.physicalFlashBytes) : '4 MiB'}</dd></div>
                <div class="flex justify-between"><dt style={{ color: 'var(--tv-text-muted)' }}>PSRAM Available</dt><dd class="font-medium">{res ? `${formatBytes(res.hardware.psramSizeBytes)} (No PSRAM)` : '0 B'}</dd></div>
                <div class="flex justify-between"><dt style={{ color: 'var(--tv-text-muted)' }}>Uptime / Loop Max</dt><dd class="font-mono text-xs">{health ? `${formatDurationSec(health.uptimeSec)} · max ${health.maxLoopDurationUs} us` : '—'}</dd></div>
                <div class="flex justify-between"><dt style={{ color: 'var(--tv-text-muted)' }}>Watchdog / Core 1 Control</dt><dd><StatusIndicator tone="success" label={res?.criticalControlProtected ? 'Protected (Core 1)' : 'Check'} /></dd></div>
              </dl>
            </Card>

            <Card
              title="Runtime Operating Profile & Admission Control"
              subtitle="STANDALONE, LOCAL_WEB, and MOBILE (BLE) profiles are active; CONNECTED (Firebase) and FULL remain future profiles."
              headerRight={<ShieldCheck size={18} style={{ color: 'var(--tv-success)' }} />}
            >
              <div class="space-y-4">
                <div class="flex flex-wrap items-end gap-3">
                  <div class="flex-1 min-w-[200px]">
                    <Select
                      label="Operating Profile"
                      value={selectedProfile}
                      disabled={!canSwitchProfile}
                      onChange={(v) => setSelectedProfile(v as OperatingProfile)}
                      options={[
                        { value: 'STANDALONE', label: 'STANDALONE (Offline Local Control Only)' },
                        { value: 'LOCAL_WEB', label: 'LOCAL_WEB (Wi-Fi + Web Dashboard + API)' },
                        { value: 'MOBILE', label: 'MOBILE (Offline Bluetooth Low Energy)' },
                        { value: 'CONNECTED', label: 'CONNECTED — Future Phase 19 (Unavailable)', disabled: true },
                        { value: 'FULL', label: 'FULL — Resource-Gated Future (Unavailable)', disabled: true },
                      ]}
                    />
                  </div>
                  {canSwitchProfile && (
                    <Button
                      variant="primary"
                      size="sm"
                      disabled={!prof || selectedProfile === prof.activeProfile}
                      onClick={() => setConfirmProfile(true)}
                    >
                      Apply Profile
                    </Button>
                  )}
                </div>

                {res && (
                  <dl class="grid grid-cols-2 gap-2 text-xs pt-2 border-t" style={{ borderColor: 'var(--tv-border)' }}>
                    <div><dt style={{ color: 'var(--tv-text-muted)' }}>WS Admission</dt><dd class="font-semibold">{res.admission.allowNewWsClients ? 'Allowed' : 'Restricted'}</dd></div>
                    <div><dt style={{ color: 'var(--tv-text-muted)' }}>Export Admission</dt><dd class="font-semibold">{res.admission.allowHistoricalExport ? 'Allowed' : 'Deferred'}</dd></div>
                    <div><dt style={{ color: 'var(--tv-text-muted)' }}>Background Training</dt><dd class="font-semibold">{res.admission.allowBackgroundTraining ? 'Allowed' : 'Deferred'}</dd></div>
                    <div><dt style={{ color: 'var(--tv-text-muted)' }}>Effective History Limit</dt><dd class="font-semibold">{res.admission.effectiveHistoryPageLimit} rows/page</dd></div>
                    <div><dt style={{ color: 'var(--tv-text-muted)' }}>Telemetry Interval Mult</dt><dd class="font-semibold">{res.admission.telemetryIntervalMultiplier}x</dd></div>
                    <div><dt style={{ color: 'var(--tv-text-muted)' }}>Restriction Events</dt><dd class="font-semibold">{res.admission.restrictionEvents}</dd></div>
                  </dl>
                )}
              </div>
            </Card>
          </div>

          {res?.ble && (
            <Card
              title="Bluetooth Low Energy (NimBLE) Status"
              subtitle="Pairing passkeys are displayed exclusively on the physical GLCD during an authorized window — never exposed over HTTP."
            >
              <div class="grid grid-cols-2 sm:grid-cols-4 gap-4 text-sm">
                <div><div class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>BLE State</div><div class="font-semibold">{res.ble.state}</div></div>
                <div><div class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>Advertising Name</div><div class="font-mono text-xs">{res.ble.advertisingName || '—'}</div></div>
                <div><div class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>Connected Clients</div><div class="font-semibold">{res.ble.connectedClients} / 1 (MTU {res.ble.negotiatedMtu})</div></div>
                <div><div class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>Bonds / Pairing</div><div class="font-semibold">{res.ble.bondCount}/{res.ble.maxBonds} · {res.ble.pairingWindowOpen ? `Open (${res.ble.pairingRemainingSec}s)` : 'Closed (GLCD Required)'}</div></div>
                <div><div class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>BLE Available / Enabled</div><div class="font-semibold">{res.ble.available ? 'Yes' : 'No'} / {res.ble.enabled ? 'On' : 'Off'}</div></div>
                <div><div class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>Advertising</div><div class="font-semibold">{res.ble.advertising ? 'Active' : 'Idle'}</div></div>
                <div><div class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>Resource Restriction</div><div class="font-semibold">{res.ble.resourceRestricted ? 'Restricted' : 'Normal'}</div></div>
              </div>
            </Card>
          )}

          <Card
            title="FreeRTOS Dual-Core Task Inventory"
            subtitle="CPU utilization % is intentionally omitted (not fabricated) because FreeRTOS runtime stats are disabled."
          >
            <DataTable
              caption="FreeRTOS application tasks"
              columns={taskCols}
              rows={tasks?.tasks ?? []}
              rowKey={(t) => t.name}
              emptyTitle="No task telemetry received yet"
            />
          </Card>

          {storage && (
            <Card title="LittleFS Storage Snapshot" headerRight={<HardDrive size={18} style={{ color: 'var(--tv-info)' }} />}>
              <div class="grid grid-cols-2 sm:grid-cols-4 gap-4 text-sm">
                <div><div class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>datafs Used / Total</div><div class="font-semibold">{formatBytes(storage.fsUsedBytes)} / {formatBytes(storage.fsTotalBytes)}</div></div>
                <div><div class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>datafs Free</div><div class="font-semibold">{formatBytes(storage.fsFreeBytes)}</div></div>
                <div><div class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>Stored Records</div><div class="font-semibold">{storage.totalHistoricalRecords}</div></div>
                <div><div class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>Queue / Dropped</div><div class="font-semibold">{storage.pendingQueueDepth} / {storage.droppedNonCritical}</div></div>
              </div>
            </Card>
          )}
        </>
      )}

      <ConfirmationDialog
        open={confirmProfile}
        title={`Switch Operating Profile to ${selectedProfile}?`}
        message="Changing to STANDALONE disables Wi-Fi/web dashboard access until re-enabled locally on the GLCD. Safety interlocks remain active and the pump will NOT start automatically."
        confirmLabel="Confirm Profile Change"
        loading={saving}
        onCancel={() => setConfirmProfile(false)}
        onConfirm={() => void handleProfileSave()}
      />
    </div>
  );
}

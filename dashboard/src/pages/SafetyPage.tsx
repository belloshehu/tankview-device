import type { JSX } from 'preact';
import { useCallback, useEffect, useState } from 'preact/hooks';
import { AlertTriangle, Power, RefreshCw, RotateCcw, ShieldAlert, ShieldCheck } from 'lucide-preact';
import {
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
import { activeFaults, safetyCapabilities, safetyStatus } from '../stores/telemetryStore';
import { requestFaultAcknowledge, requestFaultReset } from '../services/commandService';
import { fetchFaultHistoryPage } from '../services/analyticsService';
import { isApiClientError } from '../services/apiClient';
import { hasPermission } from '../stores/authStore';
import { pushToast } from '../stores/toastStore';
import type { FaultHistoryItem, FaultSummaryItem, HistoryPageResponse } from '../types/telemetry';

function severityTone(sev: string): 'danger' | 'warning' | 'info' | 'neutral' {
  if (sev === 'CRITICAL' || sev === 'EMERGENCY') return 'danger';
  if (sev === 'WARNING' || sev === 'HIGH') return 'warning';
  if (sev === 'INFO') return 'info';
  return 'neutral';
}

export function SafetyPage(): JSX.Element {
  const safety = safetyStatus.value;
  const caps = safetyCapabilities.value;
  const faults = activeFaults.value;

  const [historyPage, setHistoryPage] = useState<HistoryPageResponse<FaultHistoryItem> | null>(null);
  const [historyCursor, setHistoryCursor] = useState(0);
  const [severityFilter, setSeverityFilter] = useState('ALL');
  const [categoryFilter, setCategoryFilter] = useState('ALL');
  const [loadingHist, setLoadingHist] = useState(true);
  const [confirmReset, setConfirmReset] = useState(false);
  const [busyAction, setBusyAction] = useState(false);

  const canAck = hasPermission('FAULT_ACKNOWLEDGE');
  const canReset = hasPermission('FAULT_RESET_REQUEST');

  const loadHistory = useCallback(async (cursor: number) => {
    setLoadingHist(true);
    try {
      const page = await fetchFaultHistoryPage({ limit: 15, cursor });
      setHistoryPage(page);
    } catch {
      // handled gracefully
    } finally {
      setLoadingHist(false);
    }
  }, []);

  useEffect(() => {
    void loadHistory(historyCursor);
  }, [loadHistory, historyCursor]);

  const handleAckAll = async (): Promise<void> => {
    setBusyAction(true);
    try {
      await requestFaultAcknowledge();
      pushToast(
        'Faults Acknowledged',
        'info',
        'Acknowledging a fault records operator awareness only — it never clears an active unsafe condition.',
      );
    } catch (err) {
      pushToast(
        'Acknowledge Failed',
        'danger',
        isApiClientError(err) ? err.appError.userMessage : 'Could not acknowledge faults.',
      );
    } finally {
      setBusyAction(false);
    }
  };

  const handleResetLockout = async (): Promise<void> => {
    setBusyAction(true);
    try {
      await requestFaultReset();
      setConfirmReset(false);
      pushToast(
        'Reset Requested',
        'success',
        'SafetyManager evaluated recovery eligibility. Pump remains OFF (no automatic restart).',
      );
      await loadHistory(historyCursor);
    } catch (err) {
      pushToast(
        'Reset Denied by SafetyManager',
        'danger',
        isApiClientError(err) ? err.appError.userMessage : 'Lockout reset rejected.',
      );
    } finally {
      setBusyAction(false);
    }
  };

  const filteredHistory = (historyPage?.items ?? []).filter((f) => {
    if (severityFilter !== 'ALL' && f.severity !== severityFilter) return false;
    if (categoryFilter !== 'ALL' && f.category !== categoryFilter) return false;
    return true;
  });

  const activeColumns: readonly DataTableColumn<FaultSummaryItem>[] = [
    { key: 'id', header: 'ID', render: (f) => `#${f.faultId}` },
    { key: 'code', header: 'Fault Code', render: (f) => <span class="font-mono text-xs font-semibold">{f.code}</span> },
    { key: 'sev', header: 'Severity', render: (f) => <StatusIndicator tone={severityTone(f.severity)} label={f.severity} /> },
    { key: 'conf', header: 'Confidence', render: (f) => <StatusIndicator tone={f.confidence === 'CONFIRMED' ? 'danger' : 'warning'} label={f.confidence} /> },
    { key: 'status', header: 'State', render: (f) => `${f.latched ? 'Latched' : 'Active'} · ${f.acknowledged ? 'Ack' : 'Unack'}` },
    { key: 'action', header: 'Corrective Action', render: (f) => <span class="text-xs">{f.correctiveAction}</span> },
  ];

  const histColumns: readonly DataTableColumn<FaultHistoryItem>[] = [
    { key: 'id', header: 'Fault', render: (f) => <span class="font-mono text-xs font-semibold">#{f.faultId} {f.code}</span> },
    { key: 'cat', header: 'Category', render: (f) => f.category },
    { key: 'sev', header: 'Severity', render: (f) => <StatusIndicator tone={severityTone(f.severity)} label={f.severity} /> },
    { key: 'conf', header: 'Confidence', render: (f) => <StatusIndicator tone={f.confidence === 'CONFIRMED' ? 'danger' : 'warning'} label={f.confidence} /> },
    { key: 'occ', header: 'Count', align: 'right', render: (f) => String(f.occurrenceCount) },
    {
      key: 'time',
      header: 'Recorded',
      render: (f) =>
        f.timestamp ? new Date(f.timestamp * 1000).toLocaleString() : `Unsynced · Boot #${f.bootId} · Seq #${f.sequence}`,
    },
  ];

  return (
    <div class="space-y-4">
      <PageHeader
        title="Safety & Faults"
        actions={
          <div class="flex flex-wrap items-center gap-2">
            <Button variant="secondary" size="sm" onClick={() => void loadHistory(historyCursor)}>
              <RefreshCw size={14} />
              Refresh
            </Button>
            {canAck && faults.length > 0 && (
              <Button variant="secondary" size="sm" loading={busyAction} onClick={() => void handleAckAll()}>
                Ack Active
              </Button>
            )}
            {canReset && (safety?.lockoutActive || faults.length > 0) && (
              <Button variant="danger" size="sm" disabled={!safety?.recoveryEligible} onClick={() => setConfirmReset(true)}>
                <ShieldAlert size={14} />
                Reset Lockout
              </Button>
            )}
          </div>
        }
      />

      <div class="grid grid-cols-2 xl:grid-cols-4 gap-2.5">
        <MetricCard
          label="State"
          icon={<ShieldCheck size={14} />}
          value={safety?.safetyState ?? 'UNKNOWN'}
          detail={safety?.lockoutActive ? 'Lockout' : 'Active'}
          badge={<StatusIndicator tone={safety?.safetyState === 'NORMAL' ? 'success' : 'danger'} label={safety?.safetyState ?? 'UNKNOWN'} />}
        />
        <MetricCard
          label="Start Auth"
          icon={<Power size={14} />}
          value={safety?.startAuthorized ? 'OK' : 'Blocked'}
          detail={safety?.rejectionReason && safety.rejectionReason !== 'NONE' ? safety.rejectionReason : 'OK'}
        />
        <MetricCard
          label="Faults"
          icon={<AlertTriangle size={14} />}
          value={String(faults.length)}
          detail={`Max: ${safety?.highestFaultSeverity ?? 'NONE'}`}
        />
        <MetricCard
          label="Recovery"
          icon={<RotateCcw size={14} />}
          value={safety?.recoveryEligible ? 'Eligible' : 'Blocked'}
          detail={safety?.requiredCorrectiveAction !== 'NONE' ? safety?.requiredCorrectiveAction : 'None'}
        />
      </div>

      <Card title="Active Faults">
        <DataTable
          caption="Active safety faults"
          columns={activeColumns}
          rows={faults}
          rowKey={(f) => f.faultId}
          emptyTitle="No active faults"
        />
      </Card>

      <Card
        title="Historical Fault Register"
        headerRight={
          <div class="flex items-center gap-2">
            <Button variant="secondary" size="sm" disabled={historyCursor === 0} onClick={() => setHistoryCursor(Math.max(0, historyCursor - 15))}>
              Newer
            </Button>
            <Button variant="secondary" size="sm" disabled={!historyPage?.hasMore} onClick={() => setHistoryCursor(historyPage?.nextCursor ?? historyCursor + 15)}>
              Older
            </Button>
          </div>
        }
      >
        <div class="grid grid-cols-1 sm:grid-cols-2 gap-3 mb-3">
          <Select
            label="Severity"
            value={severityFilter}
            onChange={setSeverityFilter}
            options={[
              { value: 'ALL', label: 'All' },
              { value: 'CRITICAL', label: 'Critical' },
              { value: 'WARNING', label: 'Warning' },
              { value: 'INFO', label: 'Info' },
            ]}
          />
          <Select
            label="Category"
            value={categoryFilter}
            onChange={setCategoryFilter}
            options={[
              { value: 'ALL', label: 'All' },
              { value: 'PUMP', label: 'Pump' },
              { value: 'SENSOR', label: 'Sensor' },
              { value: 'HYDRAULIC', label: 'Hydraulic' },
              { value: 'SAFETY', label: 'Safety' },
            ]}
          />
        </div>
        {loadingHist && !historyPage ? (
          <LoadingSpinner label="Loading fault history..." />
        ) : (
          <DataTable
            caption="Historical fault records"
            columns={histColumns}
            rows={filteredHistory}
            rowKey={(f) => f.recordId}
            emptyTitle="No fault records"
          />
        )}
      </Card>

      {caps && (
        <Card title="Safety HW">
          <div class="grid grid-cols-2 lg:grid-cols-3 gap-2 text-xs">
            <div class="flex items-center justify-between p-2 rounded-lg border" style={{ borderColor: 'var(--tv-border)' }}>
              <span>Overflow HW</span>
              <StatusIndicator tone={caps.independentOverflowHwAvailable ? 'success' : 'neutral'} label={caps.independentOverflowHwAvailable ? 'Yes' : 'No'} />
            </div>
            <div class="flex items-center justify-between p-2 rounded-lg border" style={{ borderColor: 'var(--tv-border)' }}>
              <span>Dry-Run HW</span>
              <StatusIndicator tone={caps.dryRunHwAvailable ? 'success' : 'neutral'} label={caps.dryRunHwAvailable ? 'Yes' : 'No'} />
            </div>
            <div class="flex items-center justify-between p-2 rounded-lg border" style={{ borderColor: 'var(--tv-border)' }}>
              <span>Contactor FB</span>
              <StatusIndicator tone={caps.contactorFeedbackAvailable ? 'success' : 'neutral'} label={caps.contactorFeedbackAvailable ? 'Yes' : 'No'} />
            </div>
            <div class="flex items-center justify-between p-2 rounded-lg border" style={{ borderColor: 'var(--tv-border)' }}>
              <span>Elec. (V/A)</span>
              <StatusIndicator tone={caps.electricalSensingAvailable ? 'success' : 'neutral'} label={caps.electricalSensingAvailable ? 'Yes' : 'No'} />
            </div>
            <div class="flex items-center justify-between p-2 rounded-lg border" style={{ borderColor: 'var(--tv-border)' }}>
              <span>Bypass</span>
              <StatusIndicator tone="danger" label="Never" />
            </div>
            <div class="flex items-center justify-between p-2 rounded-lg border" style={{ borderColor: 'var(--tv-border)' }}>
              <span>Phys. Relay</span>
              <StatusIndicator tone={caps.physicalRelayActivationPermitted ? 'warning' : 'info'} label={caps.physicalRelayActivationPermitted ? 'OK' : 'Locked OFF'} />
            </div>
          </div>
        </Card>
      )}

      <ConfirmationDialog
        open={confirmReset}
        title="Request Fault Lockout Reset?"
        message="Confirm that the underlying physical fault condition has been inspected and resolved. SafetyManager will re-verify all safety invariants and keep the pump OFF after reset."
        confirmLabel="Confirm Reset Request"
        danger
        loading={busyAction}
        onCancel={() => setConfirmReset(false)}
        onConfirm={() => void handleResetLockout()}
      />
    </div>
  );
}

import type { JSX } from 'preact';
import { useCallback, useEffect, useState } from 'preact/hooks';
import { Activity, AlertTriangle, CheckCircle2, ClipboardCheck, Cpu, RefreshCw, ShieldAlert, Wrench } from 'lucide-preact';
import {
  Alert,
  Button,
  Card,
  DataTable,
  LoadingSpinner,
  MetricCard,
  PageHeader,
  Select,
  StatusIndicator,
  type DataTableColumn,
} from '../components/ui';
import {
  acknowledgeDiagnosticFinding,
  createMaintenanceRecord,
  fetchDepletionDiagnostics,
  fetchDiagnosticCapabilities,
  fetchDiagnosticFindings,
  fetchDiagnosticStatus,
  fetchMaintenanceRecords,
  fetchMaintenanceSchedules,
  fetchPumpPerformanceDiagnostics,
  fetchSabiDudeSummary,
  fetchSensorPerformanceDiagnostics,
} from '../services/settingsService';
import { isApiClientError } from '../services/apiClient';
import { hasPermission } from '../stores/authStore';
import { pushToast } from '../stores/toastStore';
import type {
  DepletionDiagData,
  DiagnosticCapabilitiesData,
  DiagnosticCapabilityState,
  DiagnosticFindingData,
  DiagnosticStatusData,
  HealthIndicator,
  MaintenanceCategory,
  MaintenanceRecordData,
  MaintenanceScheduleData,
  PumpPerformanceDiagData,
  SabiDudeSummaryData,
  SensorPerformanceDiagData,
} from '../types/telemetry';

const MAINTENANCE_CATEGORY_OPTIONS: readonly { value: MaintenanceCategory; label: string }[] = [
  { value: 'PUMP_INSPECTION', label: 'Pump Check' },
  { value: 'PUMP_SERVICING', label: 'Pump Service' },
  { value: 'PIPE_INSPECTION', label: 'Pipes / NRV' },
  { value: 'SENSOR_INSPECTION', label: 'Sensor Check' },
  { value: 'CALIBRATION_REVIEW', label: 'Cal. Review' },
  { value: 'TANK_CLEANING', label: 'Tank Clean' },
  { value: 'ELECTRICAL_INSPECTION', label: 'Electrical' },
  { value: 'CONTROLLER_INSPECTION', label: 'Controller' },
];

function healthTone(h: HealthIndicator): 'success' | 'info' | 'warning' | 'danger' {
  if (h === 'HEALTHY') return 'success';
  if (h === 'MONITORING' || h === 'UNKNOWN') return 'info';
  if (h === 'ATTENTION_REQUIRED') return 'warning';
  return 'danger';
}

function capTone(c: DiagnosticCapabilityState): 'success' | 'info' | 'warning' | 'neutral' {
  if (c === 'SUPPORTED') return 'success';
  if (c === 'PARTIALLY_SUPPORTED') return 'info';
  if (c === 'INSUFFICIENT_DATA' || c === 'CALIBRATION_REQUIRED') return 'warning';
  return 'neutral';
}

function formatLabel(raw: string): string {
  return raw.replace(/_/g, ' ');
}

function BaselineCompareBar({
  label,
  baseline,
  recent,
  unit,
  deviationPct,
}: {
  label: string;
  baseline: number;
  recent: number;
  unit: string;
  deviationPct: number;
}): JSX.Element {
  const maxVal = Math.max(baseline, recent, 1);
  const baseW = Math.min(100, (baseline / maxVal) * 100);
  const recW = Math.min(100, (recent / maxVal) * 100);
  const elevated = Math.abs(deviationPct) >= 15;

  return (
    <div class="space-y-1.5">
      <div class="flex items-center justify-between text-xs">
        <span class="font-medium">{label}</span>
        <span class="font-mono" style={{ color: elevated ? 'var(--tv-warning)' : 'var(--tv-text-muted)' }}>
          {deviationPct >= 0 ? '+' : ''}
          {deviationPct.toFixed(1)}%
        </span>
      </div>
      <svg viewBox="0 0 240 24" class="w-full h-6" role="img" aria-label={`${label} baseline comparison`}>
        <rect x="0" y="2" width="240" height="8" rx="3" fill="var(--tv-border)" opacity="0.45" />
        <rect x="0" y="2" width={(baseW * 2.4).toFixed(1)} height="8" rx="3" fill="var(--tv-info)" />
        <rect x="0" y="13" width="240" height="8" rx="3" fill="var(--tv-border)" opacity="0.45" />
        <rect
          x="0"
          y="13"
          width={(recW * 2.4).toFixed(1)}
          height="8"
          rx="3"
          fill={elevated ? 'var(--tv-warning)' : 'var(--tv-success)'}
        />
      </svg>
      <div class="flex justify-between text-[11px] font-mono" style={{ color: 'var(--tv-text-muted)' }}>
        <span>Base: {baseline.toFixed(1)} {unit}</span>
        <span>Now: {recent.toFixed(1)} {unit}</span>
      </div>
    </div>
  );
}

export function MaintenancePage(): JSX.Element {
  const canMutate = hasPermission('FAULT_ACKNOWLEDGE');

  const [status, setStatus] = useState<DiagnosticStatusData | null>(null);
  const [caps, setCaps] = useState<DiagnosticCapabilitiesData | null>(null);
  const [findings, setFindings] = useState<DiagnosticFindingData[]>([]);
  const [pumpPerf, setPumpPerf] = useState<PumpPerformanceDiagData | null>(null);
  const [sensorPerf, setSensorPerf] = useState<SensorPerformanceDiagData | null>(null);
  const [depletion, setDepletion] = useState<DepletionDiagData | null>(null);
  const [schedules, setSchedules] = useState<MaintenanceScheduleData[]>([]);
  const [records, setRecords] = useState<MaintenanceRecordData[]>([]);
  const [sabidude, setSabidude] = useState<SabiDudeSummaryData | null>(null);

  const [loading, setLoading] = useState(true);
  const [error, setError] = useState<string | null>(null);
  const [ackBusyId, setAckBusyId] = useState<number | null>(null);

  const [newCategory, setNewCategory] = useState<MaintenanceCategory>('PUMP_INSPECTION');
  const [newNotes, setNewNotes] = useState('');
  const [newFindingId, setNewFindingId] = useState('0');
  const [savingRecord, setSavingRecord] = useState(false);

  const load = useCallback(async () => {
    setLoading(true);
    setError(null);
    try {
      const [st, cp, fd, pp, sp, dp, sc, rc, sb] = await Promise.all([
        fetchDiagnosticStatus(),
        fetchDiagnosticCapabilities(),
        fetchDiagnosticFindings(),
        fetchPumpPerformanceDiagnostics(),
        fetchSensorPerformanceDiagnostics(),
        fetchDepletionDiagnostics(),
        fetchMaintenanceSchedules(),
        fetchMaintenanceRecords(),
        fetchSabiDudeSummary(),
      ]);
      setStatus(st);
      setCaps(cp);
      setFindings(fd.findings);
      setPumpPerf(pp);
      setSensorPerf(sp);
      setDepletion(dp);
      setSchedules(sc.schedules);
      setRecords(rc.records);
      setSabidude(sb);
    } catch (err) {
      setError(isApiClientError(err) ? err.appError.userMessage : 'Unable to load predictive maintenance diagnostics.');
    } finally {
      setLoading(false);
    }
  }, []);

  useEffect(() => {
    void load();
  }, [load]);

  const handleAcknowledge = async (findingId: number): Promise<void> => {
    setAckBusyId(findingId);
    try {
      await acknowledgeDiagnosticFinding(findingId);
      pushToast(
        'Finding Acknowledged',
        'info',
        'Acknowledgement recorded. Underlying abnormal behaviour continues to be monitored until resolved.',
      );
      await load();
    } catch (err) {
      pushToast(
        'Acknowledgement Failed',
        'danger',
        isApiClientError(err) ? err.appError.userMessage : 'Could not acknowledge diagnostic finding.',
      );
    } finally {
      setAckBusyId(null);
    }
  };

  const handleLogMaintenance = async (e: Event): Promise<void> => {
    e.preventDefault();
    setSavingRecord(true);
    try {
      const relId = Number.parseInt(newFindingId, 10) || 0;
      const created = await createMaintenanceRecord({
        category: newCategory,
        notes: newNotes.trim(),
        relatedFindingId: relId,
      });
      pushToast(
        'Maintenance Logged',
        'success',
        `Record #${created.recordId} saved. Post-maintenance verification awaits 3 eligible pump cycles (safety lockouts unaffected).`,
      );
      setNewNotes('');
      setNewFindingId('0');
      await load();
    } catch (err) {
      pushToast(
        'Save Failed',
        'danger',
        isApiClientError(err) ? err.appError.userMessage : 'Could not log maintenance record.',
      );
    } finally {
      setSavingRecord(false);
    }
  };

  const scheduleCols: readonly DataTableColumn<MaintenanceScheduleData>[] = [
    { key: 'cat', header: 'Category', render: (s) => <span class="font-medium text-xs">{formatLabel(s.category)}</span> },
    { key: 'hrs', header: 'Hrs', align: 'right', render: (s) => (s.intervalRuntimeHours > 0 ? `${s.intervalRuntimeHours}h` : '—') },
    { key: 'starts', header: 'Starts', align: 'right', render: (s) => (s.intervalStartCount > 0 ? String(s.intervalStartCount) : '—') },
    { key: 'days', header: 'Days', align: 'right', render: (s) => (s.intervalCalendarDays > 0 ? `${s.intervalCalendarDays}d` : '—') },
    {
      key: 'state',
      header: 'Status',
      render: (s) => (
        <StatusIndicator
          tone={s.overdue ? 'danger' : s.due ? 'warning' : 'success'}
          label={s.overdue ? 'OVERDUE' : s.due ? 'DUE' : 'OK'}
        />
      ),
    },
  ];

  const recordCols: readonly DataTableColumn<MaintenanceRecordData>[] = [
    { key: 'id', header: '#', render: (r) => <span class="font-mono text-xs">#{r.recordId}</span> },
    { key: 'cat', header: 'Category', render: (r) => <span class="text-xs font-medium">{formatLabel(r.category)}</span> },
    { key: 'tech', header: 'By', render: (r) => <span class="font-mono text-xs">{r.technicianId || 'local'}</span> },
    { key: 'notes', header: 'Notes', render: (r) => <span class="text-xs">{r.notes || '—'}</span> },
    {
      key: 'ver',
      header: 'Verify',
      render: (r) => (
        <StatusIndicator
          tone={r.improvementVerified ? 'success' : r.verificationPending ? 'warning' : 'neutral'}
          label={r.improvementVerified ? 'VERIFIED' : r.verificationPending ? 'VERIFYING (3 CYCLES)' : 'DONE'}
        />
      ),
    },
  ];

  const capabilityRows: readonly { label: string; state: DiagnosticCapabilityState }[] = caps
    ? [
        { label: 'Pump Fill-Time Trend', state: caps.pumpPerformanceMonitoring },
        { label: 'Pump-Off Depletion', state: caps.abnormalDepletionAnalysis },
        { label: 'Short-Cycle Detect', state: caps.excessiveCyclingDetection },
        { label: 'Sensor Degradation', state: caps.sensorDegradationDiagnostics },
        { label: 'Dual-Sensor Check', state: caps.secondarySensorCrossCheck },
        { label: 'Time-of-Day Pattern', state: caps.timeOfDayPatternAnalysis },
        { label: 'Prediction Drift', state: caps.predictionResidualAnalysis },
        { label: 'Motor Current Monitoring', state: caps.motorCurrentMonitoring },
        { label: 'Supply Voltage', state: caps.supplyVoltageMonitoring },
        { label: 'Elec. Power', state: caps.electricalPowerMonitoring },
        { label: 'Flow Meter Verification', state: caps.flowMeterVerification },
        { label: 'Temp / Vibration', state: caps.vibrationMonitoring },
        { label: 'Dry-Run HW', state: caps.independentDryRunHardware },
        { label: 'Source Tank Level', state: caps.sourceWaterSensing },
      ]
    : [];

  return (
    <div class="space-y-4">
      <PageHeader
        title="Predictive Maintenance & Diagnostics"
        actions={
          <Button variant="secondary" size="sm" onClick={() => void load()}>
            <RefreshCw size={14} />
            Refresh
          </Button>
        }
      />

      {error && <Alert variant="danger" title="Error">{error}</Alert>}

      {loading && !status ? (
        <LoadingSpinner label="Loading diagnostics..." />
      ) : (
        status && (
          <>
            {status.pumpBaselineReadiness === 'LEARNING' ||
            status.pumpBaselineReadiness === 'UNTRAINED' ||
            status.pumpBaselineReadiness === 'COLLECTING_DATA' ? (
              <Alert variant="info" title="Learning Baselines">
                {status.eligibleSessionsCount} cycles collected. Findings held until baseline is ready.
              </Alert>
            ) : null}

            {status.resourceDeferred && (
              <Alert variant="warning" title="Deferred (RAM)">
                Paused under memory pressure to protect Core 1 safety.
              </Alert>
            )}

            <div class="grid grid-cols-2 xl:grid-cols-4 gap-2.5">
              <MetricCard
                label="Health"
                icon={<Activity size={14} />}
                value={formatLabel(status.overallHealth)}
                detail={`Conf: ${formatLabel(status.overallConfidence)}`}
                badge={<StatusIndicator tone={healthTone(status.overallHealth)} label={formatLabel(status.overallHealth)} />}
              />
              <MetricCard
                label="Pump"
                icon={<Wrench size={14} />}
                value={formatLabel(status.pumpHealth)}
                detail={`Base: ${formatLabel(status.pumpBaselineReadiness)} (${status.eligibleSessionsCount})`}
                badge={<StatusIndicator tone={healthTone(status.pumpHealth)} label={formatLabel(status.pumpHealth)} />}
              />
              <MetricCard
                label="Sensor / Sys"
                icon={<Cpu size={14} />}
                value={`${formatLabel(status.sensorHealth)} / ${formatLabel(status.waterSystemHealth)}`}
                detail={`Ctrl: ${formatLabel(status.controllerHealth)}`}
              />
              <MetricCard
                label="Findings"
                icon={<AlertTriangle size={14} />}
                value={`${status.activeFindingCount} act · ${status.dueScheduleCount} due`}
                detail={status.postMaintenanceVerifying ? 'Verifying' : 'RUL: N/A'}
                badge={
                  <StatusIndicator
                    tone={status.overdueScheduleCount > 0 ? 'danger' : status.activeFindingCount > 0 ? 'warning' : 'success'}
                    label={status.overdueScheduleCount > 0 ? 'OVERDUE' : status.activeFindingCount > 0 ? 'ADVISORY' : 'CLEAR'}
                  />
                }
              />
            </div>

            {/* Baseline vs Recent Trends */}
            <div class="grid grid-cols-1 lg:grid-cols-2 gap-3.5">
              <Card
                title="Pump Baseline"
                headerRight={<Wrench size={15} style={{ color: 'var(--tv-primary)' }} />}
              >
                {pumpPerf ? (
                  <div class="space-y-3">
                    <div class="flex flex-wrap gap-1.5 text-xs">
                      <StatusIndicator tone={healthTone(pumpPerf.health)} label={formatLabel(pumpPerf.health)} />
                      <StatusIndicator tone="neutral" label={`Dur: ${formatLabel(pumpPerf.fillDurationTrend)}`} />
                      <StatusIndicator tone="neutral" label={`Rate: ${formatLabel(pumpPerf.netFillRateTrend)}`} />
                      <StatusIndicator tone="neutral" label={`Cyc: ${formatLabel(pumpPerf.cyclingTrend)}`} />
                    </div>
                    <BaselineCompareBar
                      label="Fill Dur."
                      baseline={pumpPerf.baselineFillDurationSec}
                      recent={pumpPerf.recentFillDurationSec}
                      unit="s"
                      deviationPct={pumpPerf.fillDurationDeviationPct}
                    />
                    <BaselineCompareBar
                      label="Net Rate"
                      baseline={pumpPerf.baselineNetFillRateLpm}
                      recent={pumpPerf.recentNetFillRateLpm}
                      unit="L/m"
                      deviationPct={pumpPerf.netFillRateDeviationPct}
                    />
                  </div>
                ) : (
                  <p class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>No baseline yet.</p>
                )}
              </Card>

              <Card title="Sensor & Depletion">
                <div class="space-y-3">
                  {depletion && (
                    <div class="space-y-2">
                      <div class="flex flex-wrap gap-1.5 text-xs">
                        <StatusIndicator tone={healthTone(depletion.health)} label={formatLabel(depletion.health)} />
                        <StatusIndicator tone="neutral" label={`Base: ${formatLabel(depletion.baselineReadiness)}`} />
                        <StatusIndicator tone="neutral" label={formatLabel(depletion.depletionTrend)} />
                      </div>
                      <BaselineCompareBar
                        label="Depletion (Pump Off)"
                        baseline={depletion.baselineDepletionLph}
                        recent={depletion.recentDepletionLph}
                        unit="L/h"
                        deviationPct={
                          depletion.baselineDepletionLph > 0.05
                            ? ((depletion.recentDepletionLph - depletion.baselineDepletionLph) / depletion.baselineDepletionLph) * 100
                            : 0
                        }
                      />
                    </div>
                  )}
                  {sensorPerf && (
                    <div
                      class="p-2.5 rounded-lg border text-xs grid grid-cols-2 sm:grid-cols-4 gap-2"
                      style={{ borderColor: 'var(--tv-border)' }}
                    >
                      <div>
                        <span class="block text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>Base Noise</span>
                        <span class="font-mono font-semibold">{sensorPerf.baselineSensorNoise.toFixed(3)}</span>
                      </div>
                      <div>
                        <span class="block text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>Now Noise</span>
                        <span class="font-mono font-semibold">{sensorPerf.recentSensorNoise.toFixed(3)}</span>
                      </div>
                      <div>
                        <span class="block text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>MAE</span>
                        <span class="font-mono font-semibold">{sensorPerf.predictionMaeSec.toFixed(1)}s</span>
                      </div>
                      <div>
                        <span class="block text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>Auto-Cal</span>
                        <span class="font-semibold">Off</span>
                      </div>
                    </div>
                  )}
                </div>
              </Card>
            </div>

            {/* Diagnostic Findings List */}
            <Card title="Findings">
              {findings.length === 0 ? (
                <div class="flex items-center gap-2 text-xs py-1.5" style={{ color: 'var(--tv-text-muted)' }}>
                  <CheckCircle2 size={15} />
                  <span>No active findings.</span>
                </div>
              ) : (
                <div class="space-y-2.5">
                  {findings.map((f) => (
                    <div
                      key={f.findingId}
                      class="p-3 rounded-lg border space-y-1.5"
                      style={{ borderColor: 'var(--tv-border)' }}
                    >
                      <div class="flex flex-wrap items-center justify-between gap-2">
                        <div class="flex flex-wrap items-center gap-1.5">
                          <span class="font-mono text-xs font-semibold">#{f.findingId} · {f.code}</span>
                          <StatusIndicator
                            tone={f.severity === 'URGENT' ? 'danger' : f.severity === 'WARNING' ? 'warning' : 'info'}
                            label={formatLabel(f.severity)}
                          />
                          <StatusIndicator tone="neutral" label={formatLabel(f.confidence)} />
                          <StatusIndicator tone={f.status === 'ACKNOWLEDGED' ? 'info' : 'warning'} label={formatLabel(f.status)} />
                        </div>
                        {canMutate && f.status !== 'ACKNOWLEDGED' && f.status !== 'RESOLVED' && (
                          <Button
                            size="sm"
                            variant="secondary"
                            disabled={ackBusyId === f.findingId}
                            onClick={() => void handleAcknowledge(f.findingId)}
                          >
                            {ackBusyId === f.findingId ? 'Saving...' : 'Acknowledge'}
                          </Button>
                        )}
                      </div>
                      <div class="grid grid-cols-1 md:grid-cols-3 gap-2 text-xs">
                        <div>
                          <span class="font-semibold">Obs: </span>
                          <span class="font-mono">
                            {f.baselineValue.toFixed(1)} &rarr; {f.currentValue.toFixed(1)} ({f.deviationPct >= 0 ? '+' : ''}{f.deviationPct.toFixed(1)}%, n={f.observationCount})
                          </span>
                        </div>
                        <div>
                          <span class="font-semibold">Cause: </span>
                          <span>{f.suspectedCauses}</span>
                        </div>
                        <div>
                          <span class="font-semibold">Action: </span>
                          <span>{f.recommendedAction}</span>
                        </div>
                      </div>
                      {f.requiredVerification && (
                        <div class="text-[11px] flex items-center gap-1" style={{ color: 'var(--tv-text-muted)' }}>
                          <ShieldAlert size={12} />
                          <span>Check: {f.requiredVerification}</span>
                        </div>
                      )}
                    </div>
                  ))}
                </div>
              )}
            </Card>

            {/* Schedules & Service Logging */}
            <div class="grid grid-cols-1 lg:grid-cols-2 gap-3.5">
              <Card title="Schedules">
                <DataTable
                  caption="Maintenance schedules"
                  columns={scheduleCols}
                  rows={schedules}
                  rowKey={(s) => s.category}
                  emptyTitle="No schedules"
                />
              </Card>

              <Card title="Log Service">
                {canMutate ? (
                  <form class="space-y-2.5" onSubmit={(e) => void handleLogMaintenance(e)}>
                    <Select
                      label="Category"
                      value={newCategory}
                      onChange={(val) => setNewCategory(val as MaintenanceCategory)}
                      options={MAINTENANCE_CATEGORY_OPTIONS.map((o) => ({ value: o.value, label: o.label }))}
                    />
                    <div class="space-y-1">
                      <label class="block text-xs font-medium" for="maint-notes">Service Notes</label>
                      <input
                        id="maint-notes"
                        type="text"
                        maxLength={47}
                        value={newNotes}
                        onInput={(e) => setNewNotes((e.target as HTMLInputElement).value)}
                        placeholder="e.g. Cleaned strainer"
                        class="w-full rounded-md border px-3 py-1.5 text-xs"
                        style={{
                          backgroundColor: 'var(--tv-bg)',
                          borderColor: 'var(--tv-border)',
                          color: 'var(--tv-text)',
                        }}
                      />
                    </div>
                    <div class="space-y-1">
                      <label class="block text-xs font-medium" for="maint-finding">Finding ID (opt.)</label>
                      <input
                        id="maint-finding"
                        type="number"
                        min="0"
                        value={newFindingId}
                        onInput={(e) => setNewFindingId((e.target as HTMLInputElement).value)}
                        class="w-full rounded-md border px-3 py-1.5 text-xs font-mono"
                        style={{
                          backgroundColor: 'var(--tv-bg)',
                          borderColor: 'var(--tv-border)',
                          color: 'var(--tv-text)',
                        }}
                      />
                    </div>
                    <Button type="submit" size="sm" disabled={savingRecord}>
                      <ClipboardCheck size={14} />
                      {savingRecord ? 'Saving...' : 'Record Maintenance'}
                    </Button>
                  </form>
                ) : (
                  <p class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>
                    Sign in to log service records.
                  </p>
                )}
              </Card>
            </div>

            <Card title="Service History">
              <DataTable
                caption="Service history"
                columns={recordCols}
                rows={records}
                rowKey={(r) => String(r.recordId)}
                emptyTitle="No service records"
              />
            </Card>

            {/* Collapsible Hardware Capabilities & SabiDude Schema */}
            <div class="grid grid-cols-1 lg:grid-cols-2 gap-3.5">
              <details
                class="rounded-xl border"
                style={{ backgroundColor: 'var(--tv-surface)', borderColor: 'var(--tv-border)' }}
              >
                <summary class="cursor-pointer select-none px-3.5 py-2.5 text-xs font-semibold uppercase tracking-wide">
                  HW Capabilities ({capabilityRows.length})
                </summary>
                <div class="px-3.5 pb-3 pt-1 border-t grid grid-cols-1 sm:grid-cols-2 gap-x-4 gap-y-1 text-xs" style={{ borderColor: 'var(--tv-border)' }}>
                  {capabilityRows.map((row) => (
                    <div
                      key={row.label}
                      class="flex items-center justify-between gap-2 py-1 border-b last:border-b-0"
                      style={{ borderColor: 'var(--tv-border)' }}
                    >
                      <span class="truncate">{row.label}</span>
                      <StatusIndicator tone={capTone(row.state)} label={formatLabel(row.state)} />
                    </div>
                  ))}
                </div>
              </details>

              <details
                class="rounded-xl border"
                style={{ backgroundColor: 'var(--tv-surface)', borderColor: 'var(--tv-border)' }}
              >
                <summary class="cursor-pointer select-none px-3.5 py-2.5 text-xs font-semibold uppercase tracking-wide">
                  Diag Schema
                </summary>
                {sabidude && (
                  <div class="px-3.5 pb-3 pt-2 border-t space-y-2 text-xs" style={{ borderColor: 'var(--tv-border)' }}>
                    <div class="flex flex-wrap gap-1.5">
                      <StatusIndicator tone="info" label={sabidude.schemaVersion} />
                      <StatusIndicator tone="neutral" label="On-Device LLM: No" />
                      <StatusIndicator
                        tone={sabidude.activeSafetyFaults > 0 ? 'danger' : 'success'}
                        label={`Faults: ${sabidude.activeSafetyFaults}`}
                      />
                    </div>
                    <div class="p-2 rounded-lg border font-mono text-[11px]" style={{ borderColor: 'var(--tv-border)' }}>
                      health={sabidude.overallHealth} · conf={sabidude.confidence} · findings={sabidude.activeFindings.length}
                    </div>
                  </div>
                )}
              </details>
            </div>
          </>
        )
      )}
    </div>
  );
}

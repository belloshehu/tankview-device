import type { JSX } from 'preact';
import { useCallback, useEffect, useState } from 'preact/hooks';
import { CheckCircle2, ClipboardCheck, Info, RefreshCw, ShieldAlert, Wrench } from 'lucide-preact';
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
  { value: 'PUMP_INSPECTION', label: 'Pump & Hydraulic Inspection' },
  { value: 'PUMP_SERVICING', label: 'Pump Servicing & Overhaul' },
  { value: 'PIPE_INSPECTION', label: 'Plumbing, Pipe & Non-Return Valve Check' },
  { value: 'SENSOR_INSPECTION', label: 'Float / Reed / Pressure Sensor Inspection' },
  { value: 'CALIBRATION_REVIEW', label: 'Authorized Sensor Calibration Review' },
  { value: 'TANK_CLEANING', label: 'Tank Cleaning & Sediment Flush' },
  { value: 'ELECTRICAL_INSPECTION', label: 'Electrical Supply & Contactor Inspection' },
  { value: 'CONTROLLER_INSPECTION', label: 'Controller & Safety System Verification' },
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
          {deviationPct.toFixed(1)}% vs baseline
        </span>
      </div>
      <svg viewBox="0 0 240 30" class="w-full h-7" role="img" aria-label={`${label} baseline comparison`}>
        <rect x="0" y="2" width="240" height="10" rx="3" fill="var(--tv-border)" opacity="0.45" />
        <rect x="0" y="2" width={(baseW * 2.4).toFixed(1)} height="10" rx="3" fill="var(--tv-info)" />
        <rect x="0" y="16" width="240" height="10" rx="3" fill="var(--tv-border)" opacity="0.45" />
        <rect
          x="0"
          y="16"
          width={(recW * 2.4).toFixed(1)}
          height="10"
          rx="3"
          fill={elevated ? 'var(--tv-warning)' : 'var(--tv-success)'}
        />
      </svg>
      <div class="flex justify-between text-[11px] font-mono" style={{ color: 'var(--tv-text-muted)' }}>
        <span>Baseline: {baseline.toFixed(1)} {unit}</span>
        <span>Recent: {recent.toFixed(1)} {unit}</span>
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
    { key: 'cat', header: 'Inspection Category', render: (s) => <span class="font-medium text-xs">{formatLabel(s.category)}</span> },
    { key: 'hrs', header: 'Interval (Hrs)', align: 'right', render: (s) => (s.intervalRuntimeHours > 0 ? `${s.intervalRuntimeHours} h` : '—') },
    { key: 'starts', header: 'Interval (Starts)', align: 'right', render: (s) => (s.intervalStartCount > 0 ? String(s.intervalStartCount) : '—') },
    { key: 'days', header: 'Calendar Days', align: 'right', render: (s) => (s.intervalCalendarDays > 0 ? `${s.intervalCalendarDays} d` : '—') },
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
    { key: 'id', header: 'ID', render: (r) => <span class="font-mono text-xs">#{r.recordId}</span> },
    { key: 'cat', header: 'Category', render: (r) => <span class="text-xs font-medium">{formatLabel(r.category)}</span> },
    { key: 'tech', header: 'Logged By', render: (r) => <span class="font-mono text-xs">{r.technicianId || 'local'}</span> },
    { key: 'notes', header: 'Notes', render: (r) => <span class="text-xs">{r.notes || '—'}</span> },
    {
      key: 'ver',
      header: 'Post-Service Verification',
      render: (r) => (
        <StatusIndicator
          tone={r.improvementVerified ? 'success' : r.verificationPending ? 'warning' : 'neutral'}
          label={r.improvementVerified ? 'IMPROVEMENT VERIFIED' : r.verificationPending ? 'VERIFYING (3 CYCLES)' : 'COMPLETED'}
        />
      ),
    },
  ];

  const capabilityRows: readonly { label: string; state: DiagnosticCapabilityState }[] = caps
    ? [
        { label: 'Pump Performance & Fill-Time Trending', state: caps.pumpPerformanceMonitoring },
        { label: 'Observed Pump-Off Net Depletion Analysis', state: caps.abnormalDepletionAnalysis },
        { label: 'Excessive Cycling Detection', state: caps.excessiveCyclingDetection },
        { label: 'Sensor Degradation Diagnostics', state: caps.sensorDegradationDiagnostics },
        { label: 'Secondary Sensor Cross-Check', state: caps.secondarySensorCrossCheck },
        { label: 'Time-of-Day Pattern Analysis (requires synced clock)', state: caps.timeOfDayPatternAnalysis },
        { label: 'Prediction Residual & Drift Analysis', state: caps.predictionResidualAnalysis },
        { label: 'Motor Current Monitoring (no CT/current sensor installed)', state: caps.motorCurrentMonitoring },
        { label: 'Supply Voltage Monitoring (no voltage transducer installed)', state: caps.supplyVoltageMonitoring },
        { label: 'Electrical Power Monitoring', state: caps.electricalPowerMonitoring },
        { label: 'Flow Meter Verification (no flow sensor installed)', state: caps.flowMeterVerification },
        { label: 'Motor Temperature & Vibration Monitoring', state: caps.vibrationMonitoring },
        { label: 'Contactor Auxiliary / Independent Dry-Run Hardware', state: caps.independentDryRunHardware },
        { label: 'Source Water / Borehole Level Sensing', state: caps.sourceWaterSensing },
      ]
    : [];

  return (
    <div class="space-y-6">
      <PageHeader
        title="Predictive Maintenance & Diagnostics"
        description="Advisory statistical diagnostics, adaptive fault-protected baselines, sensor health, and maintenance verification. SafetyManager remains sole authority for pump shutdown and lockouts."
        actions={
          <Button variant="secondary" size="sm" onClick={() => void load()}>
            <RefreshCw size={15} />
            Refresh
          </Button>
        }
      />

      {error && <Alert variant="danger" title="Diagnostics Unavailable">{error}</Alert>}

      {loading && !status ? (
        <LoadingSpinner label="Loading predictive maintenance diagnostics..." />
      ) : (
        status && (
          <>
            {status.pumpBaselineReadiness === 'LEARNING' ||
            status.pumpBaselineReadiness === 'UNTRAINED' ||
            status.pumpBaselineReadiness === 'COLLECTING_DATA' ? (
              <Alert variant="info" title="Learning Operating Baselines">
                Insufficient comparable pump cycles ({status.eligibleSessionsCount} eligible) to establish a reliable baseline yet.
                Abnormal-performance findings remain withheld until baseline readiness is established.
              </Alert>
            ) : null}

            {status.resourceDeferred && (
              <Alert variant="warning" title="Diagnostics Deferred Under Memory Pressure">
                Non-critical diagnostic analytics are temporarily deferred by ResourceManager to protect real-time Core 1 pump safety.
              </Alert>
            )}

            <div class="grid grid-cols-1 sm:grid-cols-2 xl:grid-cols-4 gap-4">
              <MetricCard
                label="Overall Health"
                value={formatLabel(status.overallHealth)}
                detail={`Confidence: ${formatLabel(status.overallConfidence)} · ${status.shortStatus}`}
                badge={<StatusIndicator tone={healthTone(status.overallHealth)} label={formatLabel(status.overallHealth)} />}
              />
              <MetricCard
                label="Pump Performance"
                value={formatLabel(status.pumpHealth)}
                detail={`Baseline: ${formatLabel(status.pumpBaselineReadiness)} (${status.eligibleSessionsCount} eligible)`}
                badge={<StatusIndicator tone={healthTone(status.pumpHealth)} label={formatLabel(status.pumpHealth)} />}
              />
              <MetricCard
                label="Sensor & Water System"
                value={`${formatLabel(status.sensorHealth)} / ${formatLabel(status.waterSystemHealth)}`}
                detail={`Controller: ${formatLabel(status.controllerHealth)}`}
                badge={<StatusIndicator tone={healthTone(status.sensorHealth)} label={formatLabel(status.sensorHealth)} />}
              />
              <MetricCard
                label="Findings & Service"
                value={`${status.activeFindingCount} active · ${status.dueScheduleCount} due`}
                detail={status.postMaintenanceVerifying ? 'Post-service verification active' : 'RUL estimates: Not supported'}
                badge={
                  <StatusIndicator
                    tone={status.overdueScheduleCount > 0 ? 'danger' : status.activeFindingCount > 0 ? 'warning' : 'success'}
                    label={status.overdueScheduleCount > 0 ? 'OVERDUE' : status.activeFindingCount > 0 ? 'ADVISORY' : 'CLEAR'}
                  />
                }
              />
            </div>

            {/* Baseline vs Recent Hydraulic & Depletion Trends */}
            <div class="grid grid-cols-1 lg:grid-cols-2 gap-4">
              <Card
                title="Pump Performance & Fill-Time Baseline"
                subtitle="Observed tank net accumulation (not flow-meter verified); excludes interrupted/faulted cycles"
                headerRight={<Wrench size={18} style={{ color: 'var(--tv-primary)' }} />}
              >
                {pumpPerf ? (
                  <div class="space-y-4">
                    <div class="flex flex-wrap gap-2 text-xs">
                      <StatusIndicator tone={healthTone(pumpPerf.health)} label={`Pump: ${formatLabel(pumpPerf.health)}`} />
                      <StatusIndicator tone="neutral" label={`Duration: ${formatLabel(pumpPerf.fillDurationTrend)}`} />
                      <StatusIndicator tone="neutral" label={`Net Rate: ${formatLabel(pumpPerf.netFillRateTrend)}`} />
                      <StatusIndicator tone="neutral" label={`Cycling: ${formatLabel(pumpPerf.cyclingTrend)}`} />
                    </div>
                    <BaselineCompareBar
                      label="Comparable Filling Duration"
                      baseline={pumpPerf.baselineFillDurationSec}
                      recent={pumpPerf.recentFillDurationSec}
                      unit="s"
                      deviationPct={pumpPerf.fillDurationDeviationPct}
                    />
                    <BaselineCompareBar
                      label="Observed Net Accumulation Rate"
                      baseline={pumpPerf.baselineNetFillRateLpm}
                      recent={pumpPerf.recentNetFillRateLpm}
                      unit="L/min"
                      deviationPct={pumpPerf.netFillRateDeviationPct}
                    />
                    <p class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>
                      Note: True mechanical/electrical pump efficiency is not supported without electrical power and flow instrumentation.
                    </p>
                  </div>
                ) : (
                  <p class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>No pump baseline data yet.</p>
                )}
              </Card>

              <Card
                title="Sensor Health & Pump-Off Depletion"
                subtitle="Observed pump-off tank depletion (cannot distinguish legitimate demand from plumbing leak without flow sensor)"
              >
                <div class="space-y-4">
                  {depletion && (
                    <div class="space-y-2">
                      <div class="flex flex-wrap gap-2 text-xs">
                        <StatusIndicator tone={healthTone(depletion.health)} label={`Water System: ${formatLabel(depletion.health)}`} />
                        <StatusIndicator tone="neutral" label={`Baseline: ${formatLabel(depletion.baselineReadiness)}`} />
                        <StatusIndicator tone="neutral" label={`Trend: ${formatLabel(depletion.depletionTrend)}`} />
                      </div>
                      <BaselineCompareBar
                        label="Observed Pump-Off Net Depletion"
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
                      class="p-3 rounded-lg border text-xs grid grid-cols-2 gap-2"
                      style={{ borderColor: 'var(--tv-border)' }}
                    >
                      <div>
                        <span style={{ color: 'var(--tv-text-muted)' }}>Baseline Noise:</span>{' '}
                        <span class="font-mono font-semibold">{sensorPerf.baselineSensorNoise.toFixed(3)}</span>
                      </div>
                      <div>
                        <span style={{ color: 'var(--tv-text-muted)' }}>Recent Noise:</span>{' '}
                        <span class="font-mono font-semibold">{sensorPerf.recentSensorNoise.toFixed(3)}</span>
                      </div>
                      <div>
                        <span style={{ color: 'var(--tv-text-muted)' }}>Prediction MAE:</span>{' '}
                        <span class="font-mono font-semibold">{sensorPerf.predictionMaeSec.toFixed(1)} s</span>
                      </div>
                      <div>
                        <span style={{ color: 'var(--tv-text-muted)' }}>Auto-Recalibration:</span>{' '}
                        <span class="font-semibold">Disabled (Manual Verification)</span>
                      </div>
                    </div>
                  )}
                </div>
              </Card>
            </div>

            {/* Diagnostic Findings List */}
            <Card
              title="Diagnostic Findings & Evidence"
              subtitle="Advisory observations requiring physical inspection — acknowledging a finding never clears a SafetyManager lockout"
            >
              {findings.length === 0 ? (
                <div class="flex items-center gap-2 text-sm py-3" style={{ color: 'var(--tv-text-muted)' }}>
                  <CheckCircle2 size={18} />
                  <span>No active abnormal diagnostic findings.</span>
                </div>
              ) : (
                <div class="space-y-3">
                  {findings.map((f) => (
                    <div
                      key={f.findingId}
                      class="p-3.5 rounded-lg border space-y-2"
                      style={{ borderColor: 'var(--tv-border)' }}
                    >
                      <div class="flex flex-wrap items-center justify-between gap-2">
                        <div class="flex flex-wrap items-center gap-2">
                          <span class="font-mono text-xs font-semibold">#{f.findingId} · {f.code}</span>
                          <StatusIndicator
                            tone={f.severity === 'URGENT' ? 'danger' : f.severity === 'WARNING' ? 'warning' : 'info'}
                            label={formatLabel(f.severity)}
                          />
                          <StatusIndicator tone="neutral" label={formatLabel(f.classification)} />
                          <StatusIndicator tone="neutral" label={`Confidence: ${formatLabel(f.confidence)}`} />
                          <StatusIndicator tone={f.status === 'ACKNOWLEDGED' ? 'info' : 'warning'} label={formatLabel(f.status)} />
                        </div>
                        {canMutate && f.status !== 'ACKNOWLEDGED' && f.status !== 'RESOLVED' && (
                          <Button
                            size="sm"
                            variant="secondary"
                            disabled={ackBusyId === f.findingId}
                            onClick={() => void handleAcknowledge(f.findingId)}
                          >
                            {ackBusyId === f.findingId ? 'Acknowledging...' : 'Acknowledge'}
                          </Button>
                        )}
                      </div>
                      <div class="grid grid-cols-1 md:grid-cols-3 gap-2 text-xs">
                        <div>
                          <span class="font-semibold">Observed Evidence: </span>
                          <span class="font-mono">
                            baseline {f.baselineValue.toFixed(1)} -&gt; current {f.currentValue.toFixed(1)} ({f.deviationPct >= 0 ? '+' : ''}{f.deviationPct.toFixed(1)}%, n={f.observationCount})
                          </span>
                        </div>
                        <div>
                          <span class="font-semibold">Suspected Causes: </span>
                          <span>{f.suspectedCauses}</span>
                        </div>
                        <div>
                          <span class="font-semibold">Recommended Action: </span>
                          <span>{f.recommendedAction}</span>
                        </div>
                      </div>
                      <div class="text-xs flex items-center gap-1.5" style={{ color: 'var(--tv-text-muted)' }}>
                        <ShieldAlert size={13} />
                        <span>Required Verification: {f.requiredVerification}</span>
                      </div>
                    </div>
                  ))}
                </div>
              )}
            </Card>

            {/* Maintenance Schedules & Service Logging */}
            <div class="grid grid-cols-1 lg:grid-cols-2 gap-4">
              <Card title="Preventive Maintenance Schedules" subtitle="Operating-hour, pump-start, and synced-calendar triggers">
                <DataTable
                  caption="Preventive maintenance schedules"
                  columns={scheduleCols}
                  rows={schedules}
                  rowKey={(s) => s.category}
                  emptyTitle="No maintenance schedules configured"
                />
              </Card>

              <Card title="Log Completed Maintenance" subtitle="Starts 3-cycle post-maintenance verification without clearing safety lockouts">
                {canMutate ? (
                  <form class="space-y-3" onSubmit={(e) => void handleLogMaintenance(e)}>
                    <Select
                      label="Maintenance Category"
                      value={newCategory}
                      onChange={(val) => setNewCategory(val as MaintenanceCategory)}
                      options={MAINTENANCE_CATEGORY_OPTIONS.map((o) => ({ value: o.value, label: o.label }))}
                    />
                    <div class="space-y-1">
                      <label class="block text-xs font-medium" for="maint-notes">Service Notes (max 47 chars)</label>
                      <input
                        id="maint-notes"
                        type="text"
                        maxLength={47}
                        value={newNotes}
                        onInput={(e) => setNewNotes((e.target as HTMLInputElement).value)}
                        placeholder="e.g. Replaced foot valve and checked strainer"
                        class="w-full rounded-md border px-3 py-2 text-sm"
                        style={{
                          backgroundColor: 'var(--tv-bg)',
                          borderColor: 'var(--tv-border)',
                          color: 'var(--tv-text)',
                        }}
                      />
                    </div>
                    <div class="space-y-1">
                      <label class="block text-xs font-medium" for="maint-finding">Related Finding ID (optional)</label>
                      <input
                        id="maint-finding"
                        type="number"
                        min="0"
                        value={newFindingId}
                        onInput={(e) => setNewFindingId((e.target as HTMLInputElement).value)}
                        class="w-full rounded-md border px-3 py-2 text-sm font-mono"
                        style={{
                          backgroundColor: 'var(--tv-bg)',
                          borderColor: 'var(--tv-border)',
                          color: 'var(--tv-text)',
                        }}
                      />
                    </div>
                    <Button type="submit" disabled={savingRecord}>
                      <ClipboardCheck size={15} />
                      {savingRecord ? 'Saving...' : 'Record Maintenance'}
                    </Button>
                  </form>
                ) : (
                  <p class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>
                    Operator, Service Technician, or Administrator privileges are required to log maintenance records.
                  </p>
                )}
              </Card>
            </div>

            <Card title="Maintenance History & Post-Service Verification" subtitle="Bounded ring buffer persisted locally in NVS/KV storage">
              <DataTable
                caption="Maintenance history records"
                columns={recordCols}
                rows={records}
                rowKey={(r) => String(r.recordId)}
                emptyTitle="No maintenance records logged yet"
              />
            </Card>

            {/* Hardware Capability Disclosure & SabiDude Structured Payload */}
            <div class="grid grid-cols-1 lg:grid-cols-2 gap-4">
              <Card
                title="Diagnostic Capability Matrix & Hardware Limitations"
                subtitle="Honest disclosure of supported vs uninstalled hardware sensing on the fabricated TankView PCB"
              >
                <div class="space-y-1.5 text-xs">
                  {capabilityRows.map((row) => (
                    <div
                      key={row.label}
                      class="flex items-center justify-between gap-2 py-1 border-b last:border-b-0"
                      style={{ borderColor: 'var(--tv-border)' }}
                    >
                      <span>{row.label}</span>
                      <StatusIndicator tone={capTone(row.state)} label={formatLabel(row.state)} />
                    </div>
                  ))}
                </div>
              </Card>

              <Card
                title="Offline SabiDude Diagnostic Summary"
                subtitle="Structured JSON schema for future TankView Mobile / SabiDude assistant integration (zero on-device LLM)"
              >
                {sabidude ? (
                  <div class="space-y-2 text-xs">
                    <div class="flex flex-wrap gap-2">
                      <StatusIndicator tone="info" label={`Schema: ${sabidude.schemaVersion}`} />
                      <StatusIndicator tone="success" label="Offline Autonomous" />
                      <StatusIndicator tone="neutral" label="On-Device LLM: No" />
                      <StatusIndicator
                        tone={sabidude.activeSafetyFaults > 0 ? 'danger' : 'success'}
                        label={`Active Safety Faults: ${sabidude.activeSafetyFaults}`}
                      />
                    </div>
                    <div class="p-3 rounded-lg border font-mono text-[11px] overflow-x-auto" style={{ borderColor: 'var(--tv-border)' }}>
                      <div>overallHealth: {sabidude.overallHealth}</div>
                      <div>shortStatus: {sabidude.shortStatus}</div>
                      <div>confidence: {sabidude.confidence}</div>
                      <div>activeFindings: {sabidude.activeFindings.length}</div>
                    </div>
                    <p class="flex items-start gap-1.5" style={{ color: 'var(--tv-text-muted)' }}>
                      <Info size={14} class="shrink-0 mt-0.5" />
                      <span>
                        All diagnostic inference runs locally on ESP32 without internet or cloud AI. External assistants consume this compact summary only for explanation.
                      </span>
                    </p>
                  </div>
                ) : null}
              </Card>
            </div>
          </>
        )
      )}
    </div>
  );
}

import type { JSX } from 'preact';
import { useCallback, useEffect, useState } from 'preact/hooks';
import { Download, RefreshCw } from 'lucide-preact';
import {
  Alert,
  Button,
  Card,
  DataTable,
  Dialog,
  LoadingSpinner,
  MetricCard,
  PageHeader,
  Select,
  StatusIndicator,
  Tabs,
  type DataTableColumn,
  type TabItem,
} from '../components/ui';
import {
  DepletionPatternChart,
  FillingDurationChart,
  HistoricalLevelChart,
} from '../components/charts/AnalyticsCharts';
import {
  exportHistoryCollection,
  fetchAnalyticsSummary,
  fetchConsumptionObservationsPage,
  fetchFloatTransitionsPage,
  fetchPumpSessionsPage,
  fetchWaterLevelsPage,
  triggerLocalDownload,
  type HistoryCollection,
} from '../services/analyticsService';
import { isApiClientError } from '../services/apiClient';
import { sensorStatus, systemTime } from '../stores/telemetryStore';
import { pushToast } from '../stores/toastStore';
import type {
  AnalyticsSummaryData,
  ConsumptionObservationHistoryItem,
  FloatTransitionHistoryItem,
  HistoryPageResponse,
  PumpSessionHistoryItem,
  WaterLevelHistoryItem,
} from '../types/telemetry';
import { navigate } from '../app/router';

function formatDuration(sec: number | null | undefined): string {
  if (sec === null || sec === undefined) return 'Unavailable';
  const h = Math.floor(sec / 3600);
  const m = Math.floor((sec % 3600) / 60);
  const s = sec % 60;
  if (h > 0) return `${h}h ${m}m`;
  if (m > 0) return `${m}m ${s}s`;
  return `${s}s`;
}

function formatRecordTime(ts: number | null, seq: number, bootId: number): string {
  if (ts !== null && ts > 0) {
    return new Date(ts * 1000).toLocaleString();
  }
  return `Unsynced · Boot #${bootId} · Seq #${seq}`;
}

export function AnalyticsPage(): JSX.Element {
  const [activeTab, setActiveTab] = useState<string>('levels');
  const [windowKey, setWindowKey] = useState<string>('recent');
  const [loading, setLoading] = useState(true);
  const [error, setError] = useState<string | null>(null);

  const [summary, setSummary] = useState<AnalyticsSummaryData | null>(null);
  const [sessionsPage, setSessionsPage] = useState<HistoryPageResponse<PumpSessionHistoryItem> | null>(null);
  const [levelsPage, setLevelsPage] = useState<HistoryPageResponse<WaterLevelHistoryItem> | null>(null);
  const [floatsPage, setFloatsPage] = useState<HistoryPageResponse<FloatTransitionHistoryItem> | null>(null);
  const [obsPage, setObsPage] = useState<HistoryPageResponse<ConsumptionObservationHistoryItem> | null>(null);

  const [sessionCursor, setSessionCursor] = useState(0);
  const [selectedSession, setSelectedSession] = useState<PumpSessionHistoryItem | null>(null);

  const [exportCollection, setExportCollection] = useState<HistoryCollection>('sessions');
  const [exportFormat, setExportFormat] = useState<'csv' | 'json'>('csv');
  const [exportLimit, setExportLimit] = useState<number>(20);
  const [exportCursor, setExportCursor] = useState<number>(0);
  const [exporting, setExporting] = useState(false);
  const [exportPreview, setExportPreview] = useState<string | null>(null);

  const primarySensor = sensorStatus.value?.primarySensor ?? 'FLOAT_SWITCH';
  const isFloatOnly = primarySensor === 'FLOAT_SWITCH';
  const wallClockSynced = systemTime.value?.timeValidity === 'VALID_SYNCED';

  const loadAnalytics = useCallback(async (win: string, sCursor: number) => {
    setLoading(true);
    setError(null);
    try {
      const [sum, sess, lvls, flts, obs] = await Promise.all([
        fetchAnalyticsSummary(win),
        fetchPumpSessionsPage({ limit: 10, cursor: sCursor }),
        fetchWaterLevelsPage({ limit: 20, cursor: 0 }),
        fetchFloatTransitionsPage({ limit: 20, cursor: 0 }),
        fetchConsumptionObservationsPage({ limit: 15, cursor: 0 }),
      ]);
      setSummary(sum);
      setSessionsPage(sess);
      setLevelsPage(lvls);
      setFloatsPage(flts);
      setObsPage(obs);
    } catch (err) {
      setError(isApiClientError(err) ? err.appError.userMessage : 'Unable to load historical analytics.');
    } finally {
      setLoading(false);
    }
  }, []);

  useEffect(() => {
    void loadAnalytics(windowKey, sessionCursor);
  }, [loadAnalytics, windowKey, sessionCursor]);

  const handleExport = async (): Promise<void> => {
    setExporting(true);
    try {
      const payload = await exportHistoryCollection(exportCollection, exportFormat, exportLimit, exportCursor);
      setExportPreview(payload.slice(0, 1200));
      const ext = exportFormat === 'csv' ? 'csv' : 'json';
      const mime = exportFormat === 'csv' ? 'text/csv;charset=utf-8' : 'application/json;charset=utf-8';
      triggerLocalDownload(`tankview-${exportCollection}-c${exportCursor}.${ext}`, payload, mime);
      pushToast(
        'Export generated',
        'success',
        `Downloaded bounded ${exportFormat.toUpperCase()} export (${exportCollection}, max ${exportLimit} rows).`,
      );
    } catch (err) {
      pushToast(
        'Export failed',
        'danger',
        isApiClientError(err) ? err.appError.userMessage : 'Export request failed.',
      );
    } finally {
      setExporting(false);
    }
  };

  const tabs: TabItem[] = [
    { id: 'levels', label: isFloatOnly ? 'Float Transitions' : 'Water Level History' },
    { id: 'sessions', label: 'Pumping History', badge: summary?.totalSessionsStored },
    { id: 'depletion', label: 'Depletion & Filling' },
    { id: 'energy', label: 'Energy & Cost' },
    { id: 'export', label: 'Export Data' },
  ];

  const sessionColumns: readonly DataTableColumn<PumpSessionHistoryItem>[] = [
    { key: 'id', header: 'Session', render: (r) => <span class="font-semibold">#{r.sessionId}</span> },
    { key: 'time', header: 'Recorded', render: (r) => <span class="text-xs">{formatRecordTime(r.timestamp, r.sequence, r.bootId)}</span> },
    { key: 'dur', header: 'Duration', align: 'right', render: (r) => formatDuration(r.durationSec) },
    {
      key: 'outcome',
      header: 'Outcome',
      render: (r) => (
        <StatusIndicator
          tone={r.interrupted ? 'warning' : r.normalCompletion ? 'success' : 'danger'}
          label={r.interrupted ? 'Interrupted' : r.normalCompletion ? 'Completed' : 'Abnormal'}
        />
      ),
    },
    {
      key: 'levels',
      header: 'Start -> End',
      render: (r) =>
        r.startLevelPct !== null && r.startLevelPct !== undefined && r.endLevelPct !== null && r.endLevelPct !== undefined
          ? `${r.startLevelPct.toFixed(1)}% -> ${r.endLevelPct.toFixed(1)}%`
          : r.primarySensor === 'FLOAT_SWITCH'
            ? 'Binary Float'
            : 'Unavailable',
    },
    { key: 'quality', header: 'Quality', render: (r) => <span class="text-xs">{r.dataQuality}</span> },
  ];

  const levelColumns: readonly DataTableColumn<WaterLevelHistoryItem>[] = [
    { key: 'seq', header: 'Seq', render: (r) => `#${r.sequence}` },
    { key: 'time', header: 'Recorded', render: (r) => <span class="text-xs">{formatRecordTime(r.timestamp, r.sequence, r.bootId)}</span> },
    { key: 'pct', header: 'Level', align: 'right', render: (r) => (r.waterLevelPct !== null ? `${r.waterLevelPct.toFixed(1)}%` : 'Unavailable') },
    { key: 'vol', header: 'Volume', align: 'right', render: (r) => (r.waterVolumeLiters !== null ? `${r.waterVolumeLiters.toFixed(0)} L` : 'Unavailable') },
    { key: 'quality', header: 'Quality', render: (r) => r.dataQuality },
  ];

  const floatColumns: readonly DataTableColumn<FloatTransitionHistoryItem>[] = [
    { key: 'seq', header: 'Seq', render: (r) => `#${r.sequence}` },
    { key: 'time', header: 'Recorded', render: (r) => <span class="text-xs">{formatRecordTime(r.timestamp, r.sequence, r.bootId)}</span> },
    {
      key: 'trans',
      header: 'Transition',
      render: (r) => (
        <span>
          {r.previousState ? 'Threshold Reached' : 'Below Threshold'} -&gt;{' '}
          <strong>{r.newState ? 'Threshold Reached' : 'Below Threshold'}</strong>
        </span>
      ),
    },
    {
      key: 'pump',
      header: 'Commanded Pump',
      render: (r) => <StatusIndicator tone={r.commandedPumpOn ? 'info' : 'neutral'} label={r.commandedPumpOn ? 'ON' : 'OFF'} />,
    },
  ];

  const obsColumns: readonly DataTableColumn<ConsumptionObservationHistoryItem>[] = [
    { key: 'seq', header: 'Seq', render: (r) => `#${r.sequence}` },
    { key: 'time', header: 'Recorded', render: (r) => <span class="text-xs">{formatRecordTime(r.timestamp, r.sequence, r.bootId)}</span> },
    { key: 'dur', header: 'Pump-OFF Window', align: 'right', render: (r) => formatDuration(r.observationDurationSec) },
    {
      key: 'vol',
      header: 'Observed Net Depletion',
      align: 'right',
      render: (r) =>
        r.floatIntervalOnly || r.observedNetVolumeReductionLiters === null
          ? 'Float interval only'
          : `${r.observedNetVolumeReductionLiters.toFixed(1)} L`,
    },
    { key: 'quality', header: 'Quality', render: (r) => r.dataQuality },
  ];

  return (
    <div class="space-y-6">
      <PageHeader
        title="Historical Analytics"
        description="Bounded on-device history, filling duration trends, observed net depletion, and estimated pump energy."
        actions={
          <div class="flex flex-wrap items-end gap-2">
            <Select
              label="Range"
              value={windowKey}
              onChange={(v) => {
                setWindowKey(v);
                setSessionCursor(0);
              }}
              options={
                wallClockSynced
                  ? [
                      { value: 'recent', label: 'Recent Bounded Window (<=50)' },
                      { value: 'daily', label: 'Daily Window (Synced Clock)' },
                      { value: 'weekly', label: 'Weekly Window (Synced Clock)' },
                      { value: 'monthly', label: 'Monthly Window (Synced Clock)' },
                    ]
                  : [
                      { value: 'recent', label: 'Sequence / Boot Window (Clock Unsynced)' },
                    ]
              }
            />
            <Button variant="secondary" size="sm" onClick={() => void loadAnalytics(windowKey, sessionCursor)}>
              <RefreshCw size={15} />
              Refresh
            </Button>
          </div>
        }
      />

      {(!wallClockSynced || summary?.hasUnsyncedRecords) && (
        <Alert variant="warning" title="Wall-Clock Synchronization Notice">
          {!wallClockSynced
            ? 'Controller wall-clock time is unsynchronized. Records are ordered deterministically by boot ID and sequence number; calendar grouping is disabled to avoid fabricated timestamps.'
            : 'Some historical records in this window were captured before wall-clock synchronization and display their boot ID and sequence number honestly.'}
        </Alert>
      )}

      {error && <Alert variant="danger" title="Analytics Query Error">{error}</Alert>}

      {loading && !summary ? (
        <LoadingSpinner label="Loading bounded historical analytics from controller..." />
      ) : (
        <>
          {/* Overview KPI Cards */}
          <div class="grid grid-cols-1 sm:grid-cols-2 xl:grid-cols-4 gap-4">
            <MetricCard
              label="Pumping Sessions (Scanned)"
              value={summary ? `${summary.completedSessions} / ${summary.sessionsScanned}` : '—'}
              detail={
                summary
                  ? `${summary.interruptedSessions} interrupted · ${summary.abnormalSessions} abnormal`
                  : undefined
              }
              badge={<StatusIndicator tone="info" label="Bounded" />}
            />
            <MetricCard
              label="Median Filling Duration"
              value={formatDuration(summary?.medianFillingDurationSec)}
              detail={
                summary?.minFillingDurationSec !== null && summary?.maxFillingDurationSec !== null
                  ? `Min ${formatDuration(summary?.minFillingDurationSec)} · Max ${formatDuration(summary?.maxFillingDurationSec)}`
                  : 'No completed filling sessions yet'
              }
            />
            <MetricCard
              label="Total Commanded Runtime"
              value={formatDuration(summary?.totalCommandedRuntimeSec)}
              detail={
                summary?.runtimePhysicallyVerified
                  ? 'Physically verified contactor feedback'
                  : 'Commanded relay runtime (no contactor sensor)'
              }
              badge={
                <StatusIndicator
                  tone={summary?.runtimePhysicallyVerified ? 'success' : 'neutral'}
                  label={summary?.runtimePhysicallyVerified ? 'Verified' : 'Commanded'}
                />
              }
            />
            <MetricCard
              label="Observed Net Depletion"
              value={
                summary?.volumetricDepletionAvailable && summary.observedNetDepletionLiters !== null
                  ? `${summary.observedNetDepletionLiters.toFixed(1)} L`
                  : 'Unavailable'
              }
              detail={
                summary?.volumetricDepletionAvailable
                  ? `Across ${summary.volumetricObservationCount} pump-OFF intervals`
                  : 'Requires calibrated volume sensor'
              }
            />
          </div>

          <Tabs
            idPrefix="analytics"
            label="Historical analytics sections"
            tabs={tabs}
            activeTab={activeTab}
            onChange={setActiveTab}
          />

          {activeTab === 'levels' && (
            <div id="analytics-panel-levels" role="tabpanel" aria-labelledby="analytics-tab-levels" class="space-y-4">
              <Card
                title={isFloatOnly ? 'Float Switch Transition History' : 'Water Level Historical Trend'}
                subtitle={
                  isFloatOnly
                    ? 'Binary threshold transitions stored by StorageManager (no fabricated percentage curve).'
                    : 'Bounded recent water-level observations with wall-clock validity indicators.'
                }
              >
                {!isFloatOnly && (
                  <div class="mb-4">
                    <HistoricalLevelChart items={levelsPage?.items ?? []} isFloatOnly={false} />
                  </div>
                )}
                {isFloatOnly ? (
                  <DataTable
                    caption="Float switch transition history"
                    columns={floatColumns}
                    rows={floatsPage?.items ?? []}
                    rowKey={(r) => r.recordId}
                    emptyTitle="No float transitions stored yet"
                  />
                ) : (
                  <DataTable
                    caption="Water level history"
                    columns={levelColumns}
                    rows={levelsPage?.items ?? []}
                    rowKey={(r) => r.recordId}
                    emptyTitle="No water level records stored yet"
                  />
                )}
              </Card>
            </div>
          )}

          {activeTab === 'sessions' && (
            <div id="analytics-panel-sessions" role="tabpanel" aria-labelledby="analytics-tab-sessions" class="space-y-4">
              <Card
                title="Filling Duration Distribution"
                subtitle="Click any bar or table row to inspect complete pumping session diagnostics."
              >
                <FillingDurationChart
                  sessions={sessionsPage?.items ?? []}
                  medianSec={summary?.medianFillingDurationSec ?? null}
                  onSelectSession={(s) => setSelectedSession(s)}
                />
              </Card>

              <Card
                title="Pumping Session History"
                subtitle={`Showing ${sessionsPage?.returned ?? 0} of ${sessionsPage?.totalRecords ?? 0} stored sessions (cursor ${sessionCursor}).`}
                headerRight={
                  <div class="flex items-center gap-2">
                    <Button
                      variant="secondary"
                      size="sm"
                      disabled={sessionCursor === 0}
                      onClick={() => setSessionCursor(Math.max(0, sessionCursor - 10))}
                    >
                      Newer
                    </Button>
                    <Button
                      variant="secondary"
                      size="sm"
                      disabled={!sessionsPage?.hasMore}
                      onClick={() => setSessionCursor(sessionsPage?.nextCursor ?? sessionCursor + 10)}
                    >
                      Older
                    </Button>
                  </div>
                }
              >
                <DataTable
                  caption="Pumping session history"
                  columns={sessionColumns}
                  rows={sessionsPage?.items ?? []}
                  rowKey={(r) => r.recordId}
                  onRowClick={(r) => setSelectedSession(r)}
                  emptyTitle="No pumping sessions stored"
                />
              </Card>
            </div>
          )}

          {activeTab === 'depletion' && (
            <div id="analytics-panel-depletion" role="tabpanel" aria-labelledby="analytics-tab-depletion" class="space-y-4">
              <Card
                title="Observed Net Tank Depletion (Pump-OFF Intervals)"
                subtitle="Represents observed net level reduction during pump-OFF windows — not metered tap flow."
              >
                <DepletionPatternChart
                  observations={obsPage?.items ?? []}
                  volumetricAvailable={summary?.volumetricDepletionAvailable ?? false}
                />
              </Card>
              <Card title="Consumption Observations">
                <DataTable
                  caption="Observed net water depletion intervals"
                  columns={obsColumns}
                  rows={obsPage?.items ?? []}
                  rowKey={(r) => r.recordId}
                  emptyTitle="No depletion observations recorded yet"
                />
              </Card>
            </div>
          )}

          {activeTab === 'energy' && (
            <div id="analytics-panel-energy" role="tabpanel" aria-labelledby="analytics-tab-energy" class="space-y-4">
              <Alert variant="info" title="Estimated Energy & Cost — Not Metered Electrical Sensing">
                Current hardware has no AC voltage, current, or power-factor sensor installed. Energy (kWh) and cost
                are strictly calculated estimates from pump runtime and user-configured motor power &amp; tariff.
              </Alert>

              {summary && !summary.energy.energyAvailable ? (
                <Card
                  title="Pump Power Rating Not Configured"
                  subtitle={summary.energy.unavailableReason || 'Configure rated electrical input kW (or mechanical HP with explicit efficiency) to enable energy estimation.'}
                >
                  <Button variant="primary" size="sm" onClick={() => navigate('/settings/energy')}>
                    Configure Pump Power &amp; Tariff
                  </Button>
                </Card>
              ) : (
                <div class="grid grid-cols-1 md:grid-cols-3 gap-4">
                  <MetricCard
                    label="Estimated Energy Used"
                    value={
                      summary?.energy.estimatedEnergyKwh !== null && summary?.energy.estimatedEnergyKwh !== undefined
                        ? `${summary.energy.estimatedEnergyKwh.toFixed(3)} kWh`
                        : 'Unavailable'
                    }
                    detail={`Power basis: ${summary?.energy.powerBasis ?? 'UNCONFIGURED'} (${summary?.energy.effectivePowerKw ?? '—'} kW)`}
                    badge={<StatusIndicator tone="warning" label="Estimated" />}
                  />
                  <MetricCard
                    label={`Estimated Electricity Cost (${summary?.energy.currencyCode ?? 'NGN'})`}
                    value={
                      summary?.energy.costAvailable && summary.energy.estimatedCost !== null
                        ? `${summary.energy.currencyCode} ${summary.energy.estimatedCost.toFixed(2)}`
                        : 'Tariff Not Set'
                    }
                    detail={
                      summary?.energy.costAvailable
                        ? 'Based on user-configured tariff per kWh'
                        : 'No hardcoded tariff — enter your local tariff in Energy Settings'
                    }
                    badge={<StatusIndicator tone={summary?.energy.costAvailable ? 'info' : 'neutral'} label={summary?.energy.costAvailable ? 'Estimated' : 'Unconfigured'} />}
                  />
                  <MetricCard
                    label="Runtime Basis"
                    value={summary?.energy.runtimeBasis === 'verified_runtime' ? 'Verified' : 'Commanded'}
                    detail={`Total runtime: ${formatDuration(summary?.totalCommandedRuntimeSec)}`}
                    badge={
                      <Button variant="secondary" size="sm" onClick={() => navigate('/settings/energy')}>
                        Edit Energy
                      </Button>
                    }
                  />
                </div>
              )}
            </div>
          )}

          {activeTab === 'export' && (
            <div id="analytics-panel-export" role="tabpanel" aria-labelledby="analytics-tab-export" class="space-y-4">
              <Card
                title="Bounded Historical Data Export"
                subtitle="Exports at most 20 records per request to protect ESP32 Core 0 heap and Core 1 pump safety timing. CSV cells neutralize spreadsheet formula injection."
              >
                <div class="grid grid-cols-1 sm:grid-cols-2 lg:grid-cols-4 gap-4 mb-4">
                  <Select
                    label="Collection"
                    value={exportCollection}
                    onChange={(v) => setExportCollection(v as HistoryCollection)}
                    options={[
                      { value: 'sessions', label: 'Pumping Sessions' },
                      { value: 'levels', label: 'Water Level History' },
                      { value: 'float-transitions', label: 'Float Switch Transitions' },
                      { value: 'observations', label: 'Depletion Observations' },
                      { value: 'faults', label: 'Historical Fault Records' },
                    ]}
                  />
                  <Select
                    label="Format"
                    value={exportFormat}
                    onChange={(v) => setExportFormat(v as 'csv' | 'json')}
                    options={[
                      { value: 'csv', label: 'CSV (Formula-Safe)' },
                      { value: 'json', label: 'JSON (Structured)' },
                    ]}
                  />
                  <Select
                    label="Bounded Page Size"
                    value={String(exportLimit)}
                    onChange={(v) => setExportLimit(Number.parseInt(v, 10))}
                    options={[
                      { value: '5', label: '5 records' },
                      { value: '10', label: '10 records' },
                      { value: '20', label: '20 records (max)' },
                    ]}
                  />
                  <Select
                    label="Cursor Offset"
                    value={String(exportCursor)}
                    onChange={(v) => setExportCursor(Number.parseInt(v, 10))}
                    options={[
                      { value: '0', label: 'Page 1 (cursor 0)' },
                      { value: '20', label: 'Page 2 (cursor 20)' },
                      { value: '40', label: 'Page 3 (cursor 40)' },
                    ]}
                  />
                </div>
                <div class="flex flex-wrap items-center justify-between gap-3">
                  <span class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>
                    Sanitized export: excludes all Wi-Fi credentials, password hashes, session tokens, and private keys.
                  </span>
                  <Button variant="primary" size="sm" loading={exporting} onClick={() => void handleExport()}>
                    <Download size={15} />
                    Download {exportFormat.toUpperCase()} Page
                  </Button>
                </div>
                {exportPreview && (
                  <pre
                    class="mt-4 p-3 rounded-lg text-xs overflow-x-auto border"
                    style={{
                      backgroundColor: 'var(--tv-surface-subtle)',
                      borderColor: 'var(--tv-border)',
                      color: 'var(--tv-text)',
                    }}
                  >
                    {exportPreview}
                  </pre>
                )}
              </Card>
            </div>
          )}
        </>
      )}

      {/* Pump Session Detail Modal */}
      <Dialog
        open={selectedSession !== null}
        title={selectedSession ? `Pump Session #${selectedSession.sessionId}` : 'Pump Session Details'}
        onClose={() => setSelectedSession(null)}
      >
        {selectedSession && (
          <dl class="grid grid-cols-2 gap-x-4 gap-y-2.5 text-sm">
            <div>
              <dt class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>Recorded</dt>
              <dd class="font-medium">{formatRecordTime(selectedSession.timestamp, selectedSession.sequence, selectedSession.bootId)}</dd>
            </div>
            <div>
              <dt class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>Duration</dt>
              <dd class="font-medium">{formatDuration(selectedSession.durationSec)}</dd>
            </div>
            <div>
              <dt class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>Outcome</dt>
              <dd class="font-medium">{selectedSession.interrupted ? 'Interrupted' : selectedSession.normalCompletion ? 'Normal Completion' : 'Abnormal'}</dd>
            </div>
            <div>
              <dt class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>Operating Mode</dt>
              <dd class="font-medium">{selectedSession.operatingMode ?? 'Unknown'}</dd>
            </div>
            <div>
              <dt class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>Primary Sensor</dt>
              <dd class="font-medium">{selectedSession.primarySensor}</dd>
            </div>
            <div>
              <dt class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>Physical Verification</dt>
              <dd class="font-medium">{selectedSession.physicalOperationVerified ? 'Verified' : 'Commanded Only'}</dd>
            </div>
            <div>
              <dt class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>Start / End Level</dt>
              <dd class="font-medium">
                {selectedSession.startLevelPct !== null && selectedSession.startLevelPct !== undefined
                  ? `${selectedSession.startLevelPct.toFixed(1)}% -> ${selectedSession.endLevelPct?.toFixed(1) ?? '—'}%`
                  : 'Unavailable (Binary/Uncalibrated)'}
              </dd>
            </div>
            <div>
              <dt class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>Learning Eligibility</dt>
              <dd class="font-medium">
                Timing: {selectedSession.timingLearningEligible ? 'Yes' : 'No'} · Volume: {selectedSession.volumetricLearningEligible ? 'Yes' : 'No'}
              </dd>
            </div>
            <div>
              <dt class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>Revisions</dt>
              <dd class="font-medium">Config #{selectedSession.configurationRevision} · Cal #{selectedSession.calibrationRevision}</dd>
            </div>
            <div>
              <dt class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>Data Quality / Safety Events</dt>
              <dd class="font-medium">{selectedSession.dataQuality} · {selectedSession.safetyEventCount ?? 0} events</dd>
            </div>
          </dl>
        )}
      </Dialog>
    </div>
  );
}

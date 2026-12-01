import type { JSX } from 'preact';
import { useCallback, useEffect, useState } from 'preact/hooks';
import { RefreshCw, RotateCcw } from 'lucide-preact';
import {
  Alert,
  Button,
  Card,
  ConfirmationDialog,
  LoadingSpinner,
  MetricCard,
  PageHeader,
  StatusIndicator,
} from '../components/ui';
import {
  fetchPredictionDiagnostics,
  fetchPredictionModels,
  fetchPredictionSummary,
  resetPredictionModels,
} from '../services/analyticsService';
import { isApiClientError } from '../services/apiClient';
import { hasPermission } from '../stores/authStore';
import { pushToast } from '../stores/toastStore';
import type {
  PredictionDiagnosticsData,
  PredictionModelsData,
  PredictionSummaryData,
} from '../types/telemetry';

function modelTone(state: string): 'success' | 'info' | 'warning' | 'danger' | 'neutral' {
  if (state === 'READY') return 'success';
  if (state === 'LEARNING' || state === 'COLLECTING_DATA') return 'info';
  if (state === 'DEGRADED' || state === 'STALE') return 'warning';
  if (state === 'INVALIDATED') return 'danger';
  return 'neutral';
}

function fmtSec(sec: number | null | undefined): string {
  if (sec === null || sec === undefined) return 'Unavailable';
  const m = Math.floor(sec / 60);
  const s = Math.round(sec % 60);
  return m > 0 ? `${m}m ${s}s` : `${s}s`;
}

export function PredictionsDiagnosticsPage(): JSX.Element {
  const [loading, setLoading] = useState(true);
  const [error, setError] = useState<string | null>(null);
  const [summary, setSummary] = useState<PredictionSummaryData | null>(null);
  const [models, setModels] = useState<PredictionModelsData | null>(null);
  const [diagnostics, setDiagnostics] = useState<PredictionDiagnosticsData | null>(null);
  const [confirmReset, setConfirmReset] = useState(false);
  const [resetting, setResetting] = useState(false);

  const canReset = hasPermission('PREDICTION_RESET');

  const loadAll = useCallback(async () => {
    setLoading(true);
    setError(null);
    try {
      const [s, m, d] = await Promise.all([
        fetchPredictionSummary(),
        fetchPredictionModels(),
        fetchPredictionDiagnostics(),
      ]);
      setSummary(s);
      setModels(m);
      setDiagnostics(d);
    } catch (err) {
      setError(isApiClientError(err) ? err.appError.userMessage : 'Unable to load predictive diagnostics.');
    } finally {
      setLoading(false);
    }
  }, []);

  useEffect(() => {
    void loadAll();
  }, [loadAll]);

  const handleReset = async (): Promise<void> => {
    setResetting(true);
    try {
      await resetPredictionModels();
      setConfirmReset(false);
      pushToast(
        'Learned Models Reset',
        'success',
        'Predictive models were cleared safely. Historical logs and safety lockouts remain intact.',
      );
      await loadAll();
    } catch (err) {
      pushToast(
        'Reset Failed',
        'danger',
        isApiClientError(err) ? err.appError.userMessage : 'Could not reset learned models.',
      );
    } finally {
      setResetting(false);
    }
  };

  return (
    <div class="space-y-6">
      <PageHeader
        title="Predictive Intelligence Diagnostics"
        description="Explainable statistical model readiness, evaluation accuracy (MAE), drift indicators, and learning controls."
        actions={
          <div class="flex items-center gap-2">
            <Button variant="secondary" size="sm" onClick={() => void loadAll()}>
              <RefreshCw size={15} />
              Refresh
            </Button>
            {canReset && (
              <Button variant="danger" size="sm" onClick={() => setConfirmReset(true)}>
                <RotateCcw size={15} />
                Reset Learned Models
              </Button>
            )}
          </div>
        }
      />

      <Alert variant="info" title="Advisory Only — Physical Predictive Pumping Disabled">
        Predictive intelligence provides explainable filling and refill estimates only. Physical predictive pumping
        remains disabled (<code>physicalPredictivePumpingEnabled = false</code>), and prediction never overrides
        independent safety interlocks.
      </Alert>

      {error && <Alert variant="danger" title="Diagnostics Error">{error}</Alert>}

      {loading && !summary ? (
        <LoadingSpinner label="Loading predictive model diagnostics..." />
      ) : (
        <>
          <div class="grid grid-cols-1 sm:grid-cols-2 xl:grid-cols-4 gap-4">
            <MetricCard
              label="Overall Model State"
              value={summary?.overallState ?? 'UNKNOWN'}
              detail={`Revision #${summary?.modelRevision ?? 0} · Age ${fmtSec(models?.modelAgeSec)}`}
              badge={<StatusIndicator tone={modelTone(summary?.overallState ?? 'UNKNOWN')} label={summary?.overallState ?? 'UNKNOWN'} />}
            />
            <MetricCard
              label="Learning Progress"
              value={
                summary ? `${summary.learningSampleCount} / ${summary.minRequiredSamples}` : '—'
              }
              detail="Validated completed sessions required for readiness"
            />
            <MetricCard
              label="Duration MAE"
              value={
                diagnostics?.durationMaeSec !== null && diagnostics?.durationMaeSec !== undefined
                  ? `${diagnostics.durationMaeSec.toFixed(1)} s`
                  : 'Insufficient Data'
              }
              detail={
                diagnostics?.durationNormalizedMaePct !== null && diagnostics?.durationNormalizedMaePct !== undefined
                  ? `Normalized MAE: ${diagnostics.durationNormalizedMaePct.toFixed(1)}%`
                  : 'Requires evaluated sessions'
              }
            />
            <MetricCard
              label="Confidence Score"
              value={summary ? `${summary.confidenceScorePct.toFixed(0)}%` : '—'}
              detail={`Level: ${summary?.confidenceLevel ?? 'UNAVAILABLE'}`}
              badge={
                <StatusIndicator
                  tone={summary?.confidenceLevel === 'HIGH' ? 'success' : summary?.confidenceLevel === 'MODERATE' ? 'info' : 'warning'}
                  label={summary?.confidenceLevel ?? 'UNAVAILABLE'}
                />
              }
            />
          </div>

          <div class="grid grid-cols-1 lg:grid-cols-2 gap-4">
            <Card title="Subsystem Model Readiness" subtitle="Each predictive estimator adapts to the installed sensor capability.">
              <dl class="space-y-3 text-sm">
                <div class="flex items-center justify-between gap-2">
                  <dt style={{ color: 'var(--tv-text-muted)' }}>Filling Duration Estimator</dt>
                  <dd><StatusIndicator tone={modelTone(models?.durationModelState ?? 'UNKNOWN')} label={models?.durationModelState ?? 'UNKNOWN'} /></dd>
                </div>
                <div class="flex items-center justify-between gap-2">
                  <dt style={{ color: 'var(--tv-text-muted)' }}>Net Fill Rate Estimator</dt>
                  <dd><StatusIndicator tone={modelTone(models?.rateModelState ?? 'UNKNOWN')} label={models?.rateModelState ?? 'UNKNOWN'} /></dd>
                </div>
                <div class="flex items-center justify-between gap-2">
                  <dt style={{ color: 'var(--tv-text-muted)' }}>Float Cycle Estimator</dt>
                  <dd><StatusIndicator tone={modelTone(models?.floatModelState ?? 'UNKNOWN')} label={models?.floatModelState ?? 'UNKNOWN'} /></dd>
                </div>
                <div class="flex items-center justify-between gap-2">
                  <dt style={{ color: 'var(--tv-text-muted)' }}>Consumption / Depletion Estimator</dt>
                  <dd><StatusIndicator tone={modelTone(models?.consumptionModelState ?? 'UNKNOWN')} label={models?.consumptionModelState ?? 'UNKNOWN'} /></dd>
                </div>
              </dl>
            </Card>

            <Card title="Drift, Anomalies & Core 0 Compute Timing" subtitle="Runs asynchronously on Core 0 without blocking Core 1 pump safety.">
              <dl class="space-y-3 text-sm">
                <div class="flex items-center justify-between gap-2">
                  <dt style={{ color: 'var(--tv-text-muted)' }}>Model Drift Detected</dt>
                  <dd>
                    <StatusIndicator
                      tone={diagnostics?.modelDriftDetected ? 'warning' : 'success'}
                      label={diagnostics?.modelDriftDetected ? 'Drift Flagged' : 'Stable'}
                    />
                  </dd>
                </div>
                <div class="flex items-center justify-between gap-2">
                  <dt style={{ color: 'var(--tv-text-muted)' }}>Increasing Filling Duration</dt>
                  <dd>
                    <StatusIndicator
                      tone={diagnostics?.increasingFillingDuration ? 'warning' : 'neutral'}
                      label={diagnostics?.increasingFillingDuration ? 'Detected' : 'Normal'}
                    />
                  </dd>
                </div>
                <div class="flex items-center justify-between gap-2">
                  <dt style={{ color: 'var(--tv-text-muted)' }}>Declining Net Fill Rate</dt>
                  <dd>
                    <StatusIndicator
                      tone={diagnostics?.decliningNetFillRate ? 'warning' : 'neutral'}
                      label={diagnostics?.decliningNetFillRate ? 'Detected' : 'Normal'}
                    />
                  </dd>
                </div>
                <div class="flex items-center justify-between gap-2">
                  <dt style={{ color: 'var(--tv-text-muted)' }}>Last Compute / Training Time</dt>
                  <dd class="font-mono text-xs">
                    {diagnostics?.lastComputeDurationUs ?? 0} us / {diagnostics?.lastTrainingDurationUs ?? 0} us
                  </dd>
                </div>
              </dl>
            </Card>
          </div>
        </>
      )}

      <ConfirmationDialog
        open={confirmReset}
        title="Reset Learned Predictive Models?"
        message="This clears all learned statistical baselines so the controller restarts learning from new validated sessions. Historical logs, sensor calibrations, and active safety lockouts will NOT be deleted or bypassed."
        confirmLabel="Reset Learned Models"
        danger
        loading={resetting}
        onCancel={() => setConfirmReset(false)}
        onConfirm={() => void handleReset()}
      />
    </div>
  );
}

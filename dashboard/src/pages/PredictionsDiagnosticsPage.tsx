import type { JSX } from 'preact';
import { useCallback, useEffect, useState } from 'preact/hooks';
import { Gauge, Layers, RefreshCw, RotateCcw, Sparkles, Target } from 'lucide-preact';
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
    <div class="space-y-4">
      <PageHeader
        title="Predictive Intelligence Diagnostics"
        actions={
          <div class="flex items-center gap-2">
            <Button variant="secondary" size="sm" onClick={() => void loadAll()}>
              <RefreshCw size={14} />
              Refresh
            </Button>
            {canReset && (
              <Button variant="danger" size="sm" onClick={() => setConfirmReset(true)}>
                <RotateCcw size={14} />
                Reset Learned Models
              </Button>
            )}
          </div>
        }
      />

      <Alert variant="info" title="Advisory Only — Physical Predictive Pumping Disabled">
        Estimates never override safety interlocks.
      </Alert>

      {error && <Alert variant="danger" title="Error">{error}</Alert>}

      {loading && !summary ? (
        <LoadingSpinner label="Loading models..." />
      ) : (
        <>
          <div class="grid grid-cols-2 xl:grid-cols-4 gap-2.5">
            <MetricCard
              label="State"
              icon={<Sparkles size={14} />}
              value={summary?.overallState ?? 'UNKNOWN'}
              detail={`r${summary?.modelRevision ?? 0} · ${fmtSec(models?.modelAgeSec)}`}
              badge={<StatusIndicator tone={modelTone(summary?.overallState ?? 'UNKNOWN')} label={summary?.overallState ?? 'UNKNOWN'} />}
            />
            <MetricCard
              label="Samples"
              icon={<Layers size={14} />}
              value={
                summary ? `${summary.learningSampleCount} / ${summary.minRequiredSamples}` : '—'
              }
              detail="Valid cycles"
            />
            <MetricCard
              label="Duration MAE"
              icon={<Target size={14} />}
              value={
                diagnostics?.durationMaeSec !== null && diagnostics?.durationMaeSec !== undefined
                  ? `${diagnostics.durationMaeSec.toFixed(1)}s`
                  : 'N/A'
              }
              detail={
                diagnostics?.durationNormalizedMaePct !== null && diagnostics?.durationNormalizedMaePct !== undefined
                  ? `Norm: ${diagnostics.durationNormalizedMaePct.toFixed(1)}%`
                  : 'Needs cycles'
              }
            />
            <MetricCard
              label="Confidence"
              icon={<Gauge size={14} />}
              value={summary ? `${summary.confidenceScorePct.toFixed(0)}%` : '—'}
              badge={
                <StatusIndicator
                  tone={summary?.confidenceLevel === 'HIGH' ? 'success' : summary?.confidenceLevel === 'MODERATE' ? 'info' : 'warning'}
                  label={summary?.confidenceLevel ?? 'UNAVAILABLE'}
                />
              }
            />
          </div>

          <div class="grid grid-cols-1 lg:grid-cols-2 gap-3.5">
            <Card title="Models">
              <dl class="space-y-2.5 text-xs">
                <div class="flex items-center justify-between gap-2">
                  <dt style={{ color: 'var(--tv-text-muted)' }}>Fill Duration</dt>
                  <dd><StatusIndicator tone={modelTone(models?.durationModelState ?? 'UNKNOWN')} label={models?.durationModelState ?? 'UNKNOWN'} /></dd>
                </div>
                <div class="flex items-center justify-between gap-2">
                  <dt style={{ color: 'var(--tv-text-muted)' }}>Net Fill Rate</dt>
                  <dd><StatusIndicator tone={modelTone(models?.rateModelState ?? 'UNKNOWN')} label={models?.rateModelState ?? 'UNKNOWN'} /></dd>
                </div>
                <div class="flex items-center justify-between gap-2">
                  <dt style={{ color: 'var(--tv-text-muted)' }}>Float Cycle</dt>
                  <dd><StatusIndicator tone={modelTone(models?.floatModelState ?? 'UNKNOWN')} label={models?.floatModelState ?? 'UNKNOWN'} /></dd>
                </div>
                <div class="flex items-center justify-between gap-2">
                  <dt style={{ color: 'var(--tv-text-muted)' }}>Depletion</dt>
                  <dd><StatusIndicator tone={modelTone(models?.consumptionModelState ?? 'UNKNOWN')} label={models?.consumptionModelState ?? 'UNKNOWN'} /></dd>
                </div>
              </dl>
            </Card>

            <Card title="Drift & Timing">
              <dl class="space-y-2.5 text-xs">
                <div class="flex items-center justify-between gap-2">
                  <dt style={{ color: 'var(--tv-text-muted)' }}>Model Drift</dt>
                  <dd>
                    <StatusIndicator
                      tone={diagnostics?.modelDriftDetected ? 'warning' : 'success'}
                      label={diagnostics?.modelDriftDetected ? 'Flagged' : 'Stable'}
                    />
                  </dd>
                </div>
                <div class="flex items-center justify-between gap-2">
                  <dt style={{ color: 'var(--tv-text-muted)' }}>Fill Dur. Up</dt>
                  <dd>
                    <StatusIndicator
                      tone={diagnostics?.increasingFillingDuration ? 'warning' : 'neutral'}
                      label={diagnostics?.increasingFillingDuration ? 'Yes' : 'Normal'}
                    />
                  </dd>
                </div>
                <div class="flex items-center justify-between gap-2">
                  <dt style={{ color: 'var(--tv-text-muted)' }}>Fill Rate Down</dt>
                  <dd>
                    <StatusIndicator
                      tone={diagnostics?.decliningNetFillRate ? 'warning' : 'neutral'}
                      label={diagnostics?.decliningNetFillRate ? 'Yes' : 'Normal'}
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

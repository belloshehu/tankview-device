import type { JSX } from 'preact';
import type {
  PredictionModelState,
  PredictionSummaryData,
  SystemTimeData,
} from '../../types/telemetry';
import { timeFormat } from '../../stores/preferencesStore';
import { formatClientTimeMs, formatDurationSec, formatNumber } from '../../utils/format';
import { Card, SourceIndicator, StatusIndicator } from '../ui';

function modelTone(state: PredictionModelState): 'success' | 'info' | 'warning' | 'danger' | 'neutral' {
  switch (state) {
    case 'READY':
      return 'success';
    case 'LEARNING':
    case 'COLLECTING_DATA':
      return 'info';
    case 'DEGRADED':
    case 'STALE':
      return 'warning';
    case 'INVALIDATED':
      return 'danger';
    default:
      return 'neutral';
  }
}

function explainModel(pred: PredictionSummaryData): string {
  if (pred.activeRecommendation) return pred.activeRecommendation;
  switch (pred.overallState) {
    case 'UNTRAINED':
    case 'COLLECTING_DATA':
    case 'LEARNING':
      return `Learning normal filling behaviour (${pred.learningSampleCount} of ${pred.minRequiredSamples} validated samples collected).`;
    case 'READY':
      return pred.expectedFillingDurationSec !== null
        ? `Expected filling duration: approximately ${formatDurationSec(pred.expectedFillingDurationSec)}.`
        : 'Prediction model ready for advisory estimates.';
    case 'DEGRADED':
      return 'Sensor degraded or limited samples; displaying advisory estimate with wider uncertainty.';
    case 'STALE':
      return 'Model estimate is stale and requires fresh validated fill cycles.';
    case 'INVALIDATED':
      return 'Model invalidated after configuration or sensor change; re-learning required.';
    case 'DISABLED':
      return 'Predictive estimation is currently disabled.';
    default:
      return 'Prediction unavailable because insufficient valid data exists.';
  }
}

export function PredictionConfidence({
  prediction,
}: {
  prediction: PredictionSummaryData | null;
}): JSX.Element {
  if (!prediction) {
    return <StatusIndicator label="Confidence: Unavailable" tone="neutral" />;
  }
  const tone =
    prediction.confidenceLevel === 'HIGH'
      ? 'success'
      : prediction.confidenceLevel === 'MODERATE'
        ? 'info'
        : prediction.confidenceLevel === 'LOW' || prediction.confidenceLevel === 'VERY_LOW'
          ? 'warning'
          : 'neutral';

  return (
    <StatusIndicator
      label={`${prediction.confidenceLevel} (${Math.round(prediction.confidenceScorePct)}%)`}
      tone={tone}
      title="Statistical confidence reported by PredictionEngine — advisory only"
    />
  );
}

export function TimeToFullCard({
  prediction,
  systemTime,
}: {
  prediction: PredictionSummaryData | null;
  systemTime: SystemTimeData | null;
}): JSX.Element {
  const etaSec = prediction?.estimatedTimeToFullSec ?? null;
  const hasSyncedClock =
    systemTime?.timeValidity === 'VALID_SYNCED' &&
    systemTime.wallClockEpochSec !== null &&
    systemTime.wallClockEpochSec > 0;
  const projectedClock =
    etaSec !== null && hasSyncedClock
      ? formatClientTimeMs((systemTime.wallClockEpochSec! + etaSec) * 1000, timeFormat.value)
      : null;

  return (
    <div
      class="rounded-xl border p-3.5 space-y-1.5 text-xs"
      style={{ borderColor: 'var(--tv-border)', backgroundColor: 'var(--tv-surface-subtle)' }}
    >
      <div class="flex items-center justify-between gap-2">
        <span class="font-semibold" style={{ color: 'var(--tv-text)' }}>
          Estimated Time to Full
        </span>
        <SourceIndicator source={etaSec !== null ? 'ESTIMATED' : 'UNKNOWN'} />
      </div>
      <div class="text-lg font-bold" style={{ color: 'var(--tv-text)' }}>
        {etaSec !== null ? formatDurationSec(etaSec) : 'Unavailable'}
      </div>
      {prediction?.estimatedTimeToFullLowerSec && prediction?.estimatedTimeToFullUpperSec && (
        <div style={{ color: 'var(--tv-text-secondary)' }}>
          Range: {formatDurationSec(prediction.estimatedTimeToFullLowerSec)} –{' '}
          {formatDurationSec(prediction.estimatedTimeToFullUpperSec)}
        </div>
      )}
      {projectedClock && (
        <div style={{ color: 'var(--tv-text-secondary)' }}>
          Approx. completion: <strong>{projectedClock}</strong> (advisory, not guaranteed)
        </div>
      )}
      {prediction && (
        <div class="text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>
          Estimate age: {formatDurationSec(prediction.estimateAgeSec)}
        </div>
      )}
    </div>
  );
}

export function NextRefillCard({
  prediction,
  systemTime,
}: {
  prediction: PredictionSummaryData | null;
  systemTime: SystemTimeData | null;
}): JSX.Element {
  const refillSec = prediction?.estimatedTimeToRefillSec ?? null;
  const hasLowerUpper =
    prediction?.estimatedTimeToRefillLowerSec !== null &&
    prediction?.estimatedTimeToRefillLowerSec !== undefined &&
    prediction?.estimatedTimeToRefillUpperSec !== null &&
    prediction?.estimatedTimeToRefillUpperSec !== undefined;
  const hasSyncedClock =
    systemTime?.timeValidity === 'VALID_SYNCED' &&
    systemTime.wallClockEpochSec !== null &&
    systemTime.wallClockEpochSec > 0;

  return (
    <div
      class="rounded-xl border p-3.5 space-y-1.5 text-xs"
      style={{ borderColor: 'var(--tv-border)', backgroundColor: 'var(--tv-surface-subtle)' }}
    >
      <div class="flex items-center justify-between gap-2">
        <span class="font-semibold" style={{ color: 'var(--tv-text)' }}>
          Estimated Next Refill
        </span>
        <SourceIndicator source={refillSec !== null ? 'ESTIMATED' : 'UNKNOWN'} />
      </div>
      <div class="text-lg font-bold" style={{ color: 'var(--tv-text)' }}>
        {hasLowerUpper
          ? `${formatDurationSec(prediction!.estimatedTimeToRefillLowerSec)} – ${formatDurationSec(prediction!.estimatedTimeToRefillUpperSec)}`
          : refillSec !== null
            ? formatDurationSec(refillSec)
            : 'Unavailable'}
      </div>
      <div style={{ color: 'var(--tv-text-secondary)' }}>
        {refillSec === null
          ? 'Insufficient validated depletion cycles.'
          : hasSyncedClock && !hasLowerUpper
            ? `Approx. ${formatClientTimeMs((systemTime.wallClockEpochSec! + refillSec) * 1000, timeFormat.value)}`
            : 'Duration-based interval (advisory)'}
      </div>
    </div>
  );
}

export function PredictiveSummaryCard({
  prediction,
  systemTime,
}: {
  prediction: PredictionSummaryData | null;
  systemTime: SystemTimeData | null;
}): JSX.Element {
  const samplePct =
    prediction && prediction.minRequiredSamples > 0
      ? Math.min(100, Math.round((prediction.learningSampleCount / prediction.minRequiredSamples) * 100))
      : 0;

  return (
    <Card
      title="Predictive Intelligence Summary"
      subtitle="Explainable statistical estimates — strictly advisory; physical predictive pumping is disabled"
      headerRight={
        <div class="flex flex-wrap items-center gap-1.5">
          {prediction && (
            <StatusIndicator label={prediction.overallState} tone={modelTone(prediction.overallState)} />
          )}
          <PredictionConfidence prediction={prediction} />
        </div>
      }
    >
      {!prediction ? (
        <p class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>
          PredictionEngine telemetry unavailable.
        </p>
      ) : (
        <div class="space-y-4">
          <p class="text-xs sm:text-sm" style={{ color: 'var(--tv-text-secondary)' }}>
            {explainModel(prediction)}
          </p>

          {(prediction.overallState === 'LEARNING' || prediction.overallState === 'COLLECTING_DATA') && (
            <div class="space-y-1 text-xs">
              <div class="flex justify-between">
                <label for="tv-learning-progress">Learning Sample Progress</label>
                <span>
                  {prediction.learningSampleCount} / {prediction.minRequiredSamples} cycles
                </span>
              </div>
              <progress
                id="tv-learning-progress"
                class="tv-progress"
                value={samplePct}
                max={100}
                style={{ '--tv-progress-fill': 'var(--tv-estimated)' } as JSX.CSSProperties}
              />
            </div>
          )}

          <div class="grid grid-cols-1 sm:grid-cols-2 gap-3">
            <TimeToFullCard prediction={prediction} systemTime={systemTime} />
            <NextRefillCard prediction={prediction} systemTime={systemTime} />
          </div>

          <dl class="grid grid-cols-2 sm:grid-cols-4 gap-3 pt-2 border-t text-xs" style={{ borderColor: 'var(--tv-border)' }}>
            <div>
              <dt style={{ color: 'var(--tv-text-muted)' }}>Expected Fill Duration</dt>
              <dd class="font-semibold mt-0.5">{formatDurationSec(prediction.expectedFillingDurationSec)}</dd>
            </div>
            <div>
              <dt style={{ color: 'var(--tv-text-muted)' }}>Est. Net Fill Rate</dt>
              <dd class="font-semibold mt-0.5">
                {prediction.estimatedNetFillRateLpm !== null
                  ? `${formatNumber(prediction.estimatedNetFillRateLpm, 1)} L/min`
                  : 'Unavailable'}
              </dd>
            </div>
            <div>
              <dt style={{ color: 'var(--tv-text-muted)' }}>Samples / Revision</dt>
              <dd class="font-semibold mt-0.5">
                {prediction.learningSampleCount} (rev {prediction.modelRevision})
              </dd>
            </div>
            <div>
              <dt style={{ color: 'var(--tv-text-muted)' }}>Model Age</dt>
              <dd class="font-semibold mt-0.5">{formatDurationSec(prediction.modelAgeSec ?? prediction.estimateAgeSec)}</dd>
            </div>
          </dl>
        </div>
      )}
    </Card>
  );
}

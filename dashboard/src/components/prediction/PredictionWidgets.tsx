import type { JSX } from 'preact';
import { CalendarClock, Clock } from 'lucide-preact';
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
      return `Learning (${pred.learningSampleCount}/${pred.minRequiredSamples} samples).`;
    case 'READY':
      return pred.expectedFillingDurationSec !== null
        ? `Est. fill: ~${formatDurationSec(pred.expectedFillingDurationSec)}.`
        : 'Model ready (advisory).';
    case 'DEGRADED':
      return 'Limited data; wider uncertainty.';
    case 'STALE':
      return 'Stale — needs new fill cycles.';
    case 'INVALIDATED':
      return 'Re-learning after config change.';
    case 'DISABLED':
      return 'Predictions disabled.';
    default:
      return 'Insufficient data.';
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
      class="rounded-xl border p-2.5 space-y-1 text-xs"
      style={{ borderColor: 'var(--tv-border)', backgroundColor: 'var(--tv-surface-subtle)' }}
    >
      <div class="flex items-center justify-between gap-2">
        <span class="inline-flex items-center gap-1 text-[11px] font-medium" style={{ color: 'var(--tv-text-muted)' }}>
          <Clock size={12} aria-hidden="true" />
          Time to Full
        </span>
        <SourceIndicator source={etaSec !== null ? 'ESTIMATED' : 'UNKNOWN'} />
      </div>
      <div class="text-sm font-semibold" style={{ color: 'var(--tv-text)' }}>
        {etaSec !== null ? formatDurationSec(etaSec) : 'Unavailable'}
      </div>
      {prediction?.estimatedTimeToFullLowerSec && prediction?.estimatedTimeToFullUpperSec && (
        <div style={{ color: 'var(--tv-text-secondary)' }}>
          {formatDurationSec(prediction.estimatedTimeToFullLowerSec)} –{' '}
          {formatDurationSec(prediction.estimatedTimeToFullUpperSec)}
        </div>
      )}
      {projectedClock && (
        <div style={{ color: 'var(--tv-text-secondary)' }}>
          ~<strong>{projectedClock}</strong>
        </div>
      )}
      {prediction && (
        <div class="text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>
          Age: {formatDurationSec(prediction.estimateAgeSec)}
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
      class="rounded-xl border p-2.5 space-y-1 text-xs"
      style={{ borderColor: 'var(--tv-border)', backgroundColor: 'var(--tv-surface-subtle)' }}
    >
      <div class="flex items-center justify-between gap-2">
        <span class="inline-flex items-center gap-1 text-[11px] font-medium" style={{ color: 'var(--tv-text-muted)' }}>
          <CalendarClock size={12} aria-hidden="true" />
          Next Refill
        </span>
        <SourceIndicator source={refillSec !== null ? 'ESTIMATED' : 'UNKNOWN'} />
      </div>
      <div class="text-sm font-semibold" style={{ color: 'var(--tv-text)' }}>
        {hasLowerUpper
          ? `${formatDurationSec(prediction!.estimatedTimeToRefillLowerSec)} – ${formatDurationSec(prediction!.estimatedTimeToRefillUpperSec)}`
          : refillSec !== null
            ? formatDurationSec(refillSec)
            : 'Unavailable'}
      </div>
      <div style={{ color: 'var(--tv-text-secondary)' }}>
        {refillSec === null
          ? 'Need more cycles.'
          : hasSyncedClock && !hasLowerUpper
            ? `~${formatClientTimeMs((systemTime.wallClockEpochSec! + refillSec) * 1000, timeFormat.value)}`
            : 'Advisory'}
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
      title="Predictions"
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
          Unavailable.
        </p>
      ) : (
        <div class="space-y-4">
          <p class="text-xs" style={{ color: 'var(--tv-text-secondary)' }}>
            {explainModel(prediction)}
          </p>

          {(prediction.overallState === 'LEARNING' || prediction.overallState === 'COLLECTING_DATA') && (
            <div class="space-y-1 text-xs">
              <div class="flex justify-between">
                <label for="tv-learning-progress">Learning</label>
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
              <dt style={{ color: 'var(--tv-text-muted)' }}>Est. Fill</dt>
              <dd class="font-semibold mt-0.5">{formatDurationSec(prediction.expectedFillingDurationSec)}</dd>
            </div>
            <div>
              <dt style={{ color: 'var(--tv-text-muted)' }}>Fill Rate</dt>
              <dd class="font-semibold mt-0.5">
                {prediction.estimatedNetFillRateLpm !== null
                  ? `${formatNumber(prediction.estimatedNetFillRateLpm, 1)} L/min`
                  : '—'}
              </dd>
            </div>
            <div>
              <dt style={{ color: 'var(--tv-text-muted)' }}>Samples</dt>
              <dd class="font-semibold mt-0.5">
                {prediction.learningSampleCount} (r{prediction.modelRevision})
              </dd>
            </div>
            <div>
              <dt style={{ color: 'var(--tv-text-muted)' }}>Age</dt>
              <dd class="font-semibold mt-0.5">{formatDurationSec(prediction.modelAgeSec ?? prediction.estimateAgeSec)}</dd>
            </div>
          </dl>
        </div>
      )}
    </Card>
  );
}

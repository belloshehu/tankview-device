import type { JSX } from 'preact';
import type {
  CalibrationPreviewPoint,
  ConsumptionObservationHistoryItem,
  PumpSessionHistoryItem,
  WaterLevelHistoryItem,
} from '../../types/telemetry';
import { EmptyState } from '../ui';

function fmtDur(sec: number): string {
  const m = Math.floor(sec / 60);
  const s = sec % 60;
  return m > 0 ? `${m}m ${s}s` : `${s}s`;
}

export function HistoricalLevelChart({
  items,
  isFloatOnly,
}: {
  items: readonly WaterLevelHistoryItem[];
  isFloatOnly: boolean;
}): JSX.Element {
  if (isFloatOnly) {
    return (
      <EmptyState
        title="Continuous water-level curve unavailable for Float Switch"
        description="Float switches measure discrete threshold transitions only. TankView never invents continuous percentage or liter curves for float-only installations — view the Float Switch Transitions table below."
      />
    );
  }
  const ordered = [...items].filter((i) => i.waterLevelPct !== null).reverse();
  if (ordered.length < 2) {
    return (
      <EmptyState
        title="Not enough water-level samples to plot"
        description="At least 2 valid historical water-level records are required to render a trend chart."
      />
    );
  }

  const w = 520;
  const h = 170;
  const padL = 36;
  const padR = 12;
  const padT = 14;
  const padB = 26;
  const innerW = w - padL - padR;
  const innerH = h - padT - padB;

  const toX = (idx: number): number =>
    padL + (ordered.length > 1 ? (idx / (ordered.length - 1)) * innerW : 0);
  const toY = (pct: number): number => padT + innerH - (Math.max(0, Math.min(100, pct)) / 100) * innerH;

  const linePts = ordered.map((pt, i) => `${toX(i).toFixed(1)},${toY(pt.waterLevelPct!).toFixed(1)}`).join(' ');
  const areaPts = `${toX(0).toFixed(1)},${(padT + innerH).toFixed(1)} ${linePts} ${toX(ordered.length - 1).toFixed(1)},${(padT + innerH).toFixed(1)}`;

  return (
    <div class="w-full overflow-x-auto">
      <svg
        viewBox={`0 0 ${w} ${h}`}
        class="w-full max-w-full h-auto"
        role="img"
        aria-label={`Historical water level chart across ${ordered.length} records`}
      >
        {[0, 25, 50, 75, 100].map((tick) => {
          const y = toY(tick);
          return (
            <g key={tick}>
              <line x1={padL} y1={y} x2={w - padR} y2={y} stroke="var(--tv-border)" stroke-dasharray="3 3" />
              <text x={padL - 6} y={y + 3} text-anchor="end" font-size="9" fill="var(--tv-text-muted)">
                {tick}%
              </text>
            </g>
          );
        })}
        <polygon points={areaPts} fill="var(--tv-primary)" fill-opacity="0.14" />
        <polyline fill="none" stroke="var(--tv-primary)" stroke-width="2.2" points={linePts} />
        {ordered.map((pt, i) => (
          <circle
            key={pt.recordId}
            cx={toX(i)}
            cy={toY(pt.waterLevelPct!)}
            r="3"
            fill={pt.timeValidity === 'VALID_SYNCED' ? 'var(--tv-primary)' : 'var(--tv-warning)'}
          >
            <title>
              Seq #{pt.sequence}: {pt.waterLevelPct?.toFixed(1)}% ({pt.timeValidity})
            </title>
          </circle>
        ))}
        <text x={padL} y={h - 6} font-size="9" fill="var(--tv-text-muted)">
          Seq #{ordered[0]!.sequence}
        </text>
        <text x={w - padR} y={h - 6} text-anchor="end" font-size="9" fill="var(--tv-text-muted)">
          Seq #{ordered[ordered.length - 1]!.sequence}
        </text>
      </svg>
    </div>
  );
}

export function FillingDurationChart({
  sessions,
  medianSec,
  onSelectSession,
}: {
  sessions: readonly PumpSessionHistoryItem[];
  medianSec: number | null;
  onSelectSession?: (session: PumpSessionHistoryItem) => void;
}): JSX.Element {
  const ordered = [...sessions].reverse();
  if (ordered.length === 0) {
    return (
      <EmptyState
        title="No pumping sessions recorded"
        description="Completed and interrupted pumping sessions will appear here once stored by the controller."
      />
    );
  }

  const w = 520;
  const h = 170;
  const padL = 44;
  const padR = 12;
  const padT = 16;
  const padB = 28;
  const innerW = w - padL - padR;
  const innerH = h - padT - padB;

  const maxDur = Math.max(60, ...ordered.map((s) => s.durationSec), medianSec ?? 0);
  const slotW = innerW / ordered.length;
  const barW = Math.max(10, Math.min(34, slotW * 0.62));

  const toY = (sec: number): number => padT + innerH - (sec / maxDur) * innerH;

  return (
    <div class="w-full overflow-x-auto">
      <svg
        viewBox={`0 0 ${w} ${h}`}
        class="w-full max-w-full h-auto"
        role="img"
        aria-label={`Filling duration bar chart for ${ordered.length} pumping sessions`}
      >
        {[0, 0.5, 1].map((frac) => {
          const val = Math.round(maxDur * frac);
          const y = toY(val);
          return (
            <g key={frac}>
              <line x1={padL} y1={y} x2={w - padR} y2={y} stroke="var(--tv-border)" stroke-dasharray="3 3" />
              <text x={padL - 6} y={y + 3} text-anchor="end" font-size="9" fill="var(--tv-text-muted)">
                {fmtDur(val)}
              </text>
            </g>
          );
        })}

        {medianSec !== null && medianSec > 0 && (
          <g>
            <line
              x1={padL}
              y1={toY(medianSec)}
              x2={w - padR}
              y2={toY(medianSec)}
              stroke="var(--tv-info)"
              stroke-width="1.5"
              stroke-dasharray="5 3"
            />
            <text
              x={w - padR}
              y={Math.max(padT + 9, toY(medianSec) - 4)}
              text-anchor="end"
              font-size="9"
              fill="var(--tv-info)"
            >
              Median {fmtDur(medianSec)}
            </text>
          </g>
        )}

        {ordered.map((s, idx) => {
          const x = padL + idx * slotW + (slotW - barW) / 2;
          const y = toY(s.durationSec);
          const barH = Math.max(2, padT + innerH - y);
          const isAbnormal = medianSec !== null && medianSec > 0 && s.durationSec > medianSec * 2;
          const fill = s.interrupted
            ? 'var(--tv-warning)'
            : isAbnormal
              ? 'var(--tv-danger)'
              : 'var(--tv-primary)';
          return (
            <g
              key={s.recordId}
              onClick={onSelectSession ? () => onSelectSession(s) : undefined}
              style={{ cursor: onSelectSession ? 'pointer' : 'default' }}
            >
              <rect x={x} y={y} width={barW} height={barH} rx="3" fill={fill}>
                <title>
                  Session #{s.sessionId}: {fmtDur(s.durationSec)} ({s.normalCompletion ? 'Completed' : 'Interrupted'})
                </title>
              </rect>
              <text
                x={x + barW / 2}
                y={h - 8}
                text-anchor="middle"
                font-size="9"
                fill="var(--tv-text-muted)"
              >
                #{s.sessionId}
              </text>
            </g>
          );
        })}
      </svg>
    </div>
  );
}

export function DepletionPatternChart({
  observations,
  volumetricAvailable,
}: {
  observations: readonly ConsumptionObservationHistoryItem[];
  volumetricAvailable: boolean;
}): JSX.Element {
  const volObs = [...observations]
    .filter((o) => !o.floatIntervalOnly && o.observedNetVolumeReductionLiters !== null)
    .reverse();

  if (!volumetricAvailable || volObs.length === 0) {
    return (
      <EmptyState
        title="Volumetric depletion observations unavailable"
        description="Net liter depletion requires a calibrated continuous or multi-step level sensor with configured tank geometry during pump-OFF intervals. TankView never fabricates consumption liters."
      />
    );
  }

  const w = 520;
  const h = 155;
  const padL = 46;
  const padR = 12;
  const padT = 14;
  const padB = 26;
  const innerW = w - padL - padR;
  const innerH = h - padT - padB;

  const maxL = Math.max(50, ...volObs.map((o) => o.observedNetVolumeReductionLiters ?? 0));
  const slotW = innerW / volObs.length;
  const barW = Math.max(14, Math.min(38, slotW * 0.55));
  const toY = (liters: number): number => padT + innerH - (liters / maxL) * innerH;

  return (
    <div class="w-full overflow-x-auto">
      <svg
        viewBox={`0 0 ${w} ${h}`}
        class="w-full max-w-full h-auto"
        role="img"
        aria-label={`Observed net water depletion chart across ${volObs.length} pump-OFF intervals`}
      >
        {[0, 0.5, 1].map((f) => {
          const val = Math.round(maxL * f);
          const y = toY(val);
          return (
            <g key={f}>
              <line x1={padL} y1={y} x2={w - padR} y2={y} stroke="var(--tv-border)" stroke-dasharray="3 3" />
              <text x={padL - 6} y={y + 3} text-anchor="end" font-size="9" fill="var(--tv-text-muted)">
                {val} L
              </text>
            </g>
          );
        })}
        {volObs.map((o, i) => {
          const val = o.observedNetVolumeReductionLiters ?? 0;
          const x = padL + i * slotW + (slotW - barW) / 2;
          const y = toY(val);
          return (
            <g key={o.recordId}>
              <rect x={x} y={y} width={barW} height={Math.max(2, padT + innerH - y)} rx="3" fill="var(--tv-info)">
                <title>
                  Obs #{o.sequence}: {val.toFixed(1)} L over {fmtDur(o.observationDurationSec)}
                </title>
              </rect>
              <text x={x + barW / 2} y={h - 8} text-anchor="middle" font-size="9" fill="var(--tv-text-muted)">
                Seq #{o.sequence}
              </text>
            </g>
          );
        })}
      </svg>
    </div>
  );
}

export function CalibrationPreviewChart({
  points,
  unitLabel,
}: {
  points: readonly CalibrationPreviewPoint[];
  unitLabel: string;
}): JSX.Element {
  if (points.length < 2) {
    return (
      <p class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>
        Capture at least 2 distinct ascending reference points to preview the firmware calibration curve.
      </p>
    );
  }
  const w = 420;
  const h = 140;
  const padL = 48;
  const padR = 16;
  const padT = 14;
  const padB = 26;
  const innerW = w - padL - padR;
  const innerH = h - padT - padB;

  const minRaw = Math.min(...points.map((p) => p.rawValue));
  const maxRaw = Math.max(...points.map((p) => p.rawValue));
  const minRef = Math.min(...points.map((p) => p.referenceValue));
  const maxRef = Math.max(...points.map((p) => p.referenceValue));
  const rawSpan = Math.max(1, maxRaw - minRaw);
  const refSpan = Math.max(0.01, maxRef - minRef);

  const toX = (raw: number): number => padL + ((raw - minRaw) / rawSpan) * innerW;
  const toY = (ref: number): number => padT + innerH - ((ref - minRef) / refSpan) * innerH;
  const poly = points.map((p) => `${toX(p.rawValue).toFixed(1)},${toY(p.referenceValue).toFixed(1)}`).join(' ');

  return (
    <svg
      viewBox={`0 0 ${w} ${h}`}
      class="w-full max-w-full h-auto"
      role="img"
      aria-label={`Calibration preview curve with ${points.length} reference points`}
    >
      <line x1={padL} y1={padT} x2={padL} y2={padT + innerH} stroke="var(--tv-border)" />
      <line x1={padL} y1={padT + innerH} x2={w - padR} y2={padT + innerH} stroke="var(--tv-border)" />
      <polyline fill="none" stroke="var(--tv-success)" stroke-width="2.2" points={poly} />
      {points.map((p) => (
        <circle key={p.index} cx={toX(p.rawValue)} cy={toY(p.referenceValue)} r="4" fill="var(--tv-primary)">
          <title>
            Raw {p.rawValue} -&gt; {p.referenceValue} {unitLabel}
          </title>
        </circle>
      ))}
      <text x={padL - 6} y={padT + 4} text-anchor="end" font-size="9" fill="var(--tv-text-muted)">
        {maxRef.toFixed(1)} {unitLabel}
      </text>
      <text x={padL - 6} y={padT + innerH + 3} text-anchor="end" font-size="9" fill="var(--tv-text-muted)">
        {minRef.toFixed(1)} {unitLabel}
      </text>
      <text x={padL} y={h - 6} font-size="9" fill="var(--tv-text-muted)">
        Raw {Math.round(minRaw)}
      </text>
      <text x={w - padR} y={h - 6} text-anchor="end" font-size="9" fill="var(--tv-text-muted)">
        Raw {Math.round(maxRaw)}
      </text>
    </svg>
  );
}

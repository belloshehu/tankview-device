import type { JSX } from 'preact';
import type {
  ChartEventMarker,
  FloatTransitionPoint,
  LiveLevelPoint,
} from '../../stores/chartStore';
import { MAX_LIVE_CHART_SAMPLES } from '../../stores/chartStore';
import { timeFormat } from '../../stores/preferencesStore';
import { formatClientTimeMs, formatNumber } from '../../utils/format';
import { Card, EmptyState, StatusIndicator } from '../ui';

export function LiveWaterLevelChart({
  samples,
  events,
  isReed = false,
}: {
  samples: readonly LiveLevelPoint[];
  events: readonly ChartEventMarker[];
  isReed?: boolean;
}): JSX.Element {
  const validPoints = samples.filter((s) => s.levelPct !== null);
  const w = 520;
  const h = 175;
  const padL = 38;
  const padR = 14;
  const padT = 14;
  const padB = 26;
  const plotW = w - padL - padR;
  const plotH = h - padT - padB;

  const minT = samples[0]?.timeMs ?? 0;
  const maxT = samples[samples.length - 1]?.timeMs ?? minT + 1;
  const spanT = Math.max(1000, maxT - minT);

  const xFor = (timeMs: number, idx: number) =>
    samples.length <= 1 ? padL + plotW / 2 : padL + ((timeMs - minT) / spanT) * plotW + (idx === 0 ? 0 : 0);
  const yFor = (pct: number) => padT + plotH * (1 - Math.max(0, Math.min(100, pct)) / 100);

  // Split into contiguous segments broken whenever gapBefore is true or source changes or value is null.
  // Never interpolates across missing data or incompatible revisions!
  interface Segment {
    source: LiveLevelPoint['source'];
    discrete: boolean;
    pts: Array<{ x: number; y: number; minY: number | null; maxY: number | null }>;
  }
  const segments: Segment[] = [];
  let cur: Segment | null = null;

  samples.forEach((s, idx) => {
    if (s.levelPct === null) {
      cur = null;
      return;
    }
    const needNew =
      !cur || s.gapBefore || cur.source !== s.source || cur.discrete !== (s.discrete || isReed);
    if (needNew) {
      cur = { source: s.source, discrete: s.discrete || isReed, pts: [] };
      segments.push(cur);
    }
    cur!.pts.push({
      x: xFor(s.timeMs, idx),
      y: yFor(s.levelPct),
      minY: s.minPct !== null ? yFor(s.minPct) : null,
      maxY: s.maxPct !== null ? yFor(s.maxPct) : null,
    });
  });

  const buildPath = (seg: Segment): string => {
    if (seg.pts.length === 0) return '';
    let d = `M ${seg.pts[0]!.x.toFixed(1)} ${seg.pts[0]!.y.toFixed(1)}`;
    for (let i = 1; i < seg.pts.length; i++) {
      const prev = seg.pts[i - 1]!;
      const p = seg.pts[i]!;
      if (seg.discrete) {
        d += ` H ${p.x.toFixed(1)} V ${p.y.toFixed(1)}`;
      } else {
        d += ` L ${p.x.toFixed(1)} ${p.y.toFixed(1)}`;
      }
      void prev;
    }
    return d;
  };

  const buildBandPolygon = (seg: Segment): string | null => {
    const withBounds = seg.pts.filter((p) => p.minY !== null && p.maxY !== null);
    if (withBounds.length < 2) return null;
    const upper = withBounds.map((p) => `${p.x.toFixed(1)},${p.maxY!.toFixed(1)}`).join(' ');
    const lower = [...withBounds]
      .reverse()
      .map((p) => `${p.x.toFixed(1)},${p.minY!.toFixed(1)}`)
      .join(' ');
    return `${upper} ${lower}`;
  };

  const latest = validPoints[validPoints.length - 1];

  return (
    <Card
      title="Live Water-Level Trend"
      subtitle={`Bounded buffer (${samples.length}/${MAX_LIVE_CHART_SAMPLES} samples) · Gaps never interpolated`}
      headerRight={
        <div class="flex items-center gap-2 text-[11px]">
          <span class="inline-flex items-center gap-1" style={{ color: 'var(--tv-primary)' }}>
            <span class="inline-block w-3 h-0.5" style={{ backgroundColor: 'var(--tv-primary)' }} />
            Measured
          </span>
          <span class="inline-flex items-center gap-1" style={{ color: 'var(--tv-estimated-text)' }}>
            <span class="inline-block w-3 border-t border-dashed" style={{ borderColor: 'var(--tv-estimated)' }} />
            Estimated
          </span>
        </div>
      }
    >
      {validPoints.length === 0 ? (
        <EmptyState
          title="Awaiting live water-level samples"
          description="Recent calibrated sensor or advisory readings will appear here as telemetry frames arrive."
        />
      ) : (
        <div class="space-y-2">
          <svg
            viewBox={`0 0 ${w} ${h}`}
            class="w-full h-44 select-none"
            role="img"
            aria-label={`Live water level trend with ${validPoints.length} samples. Latest value: ${latest ? `${formatNumber(latest.levelPct, 1)}% (${latest.source})` : 'unavailable'}.`}
          >
            {/* Horizontal grid lines */}
            {[0, 25, 50, 75, 100].map((pct) => {
              const y = yFor(pct);
              return (
                <g key={pct}>
                  <line
                    x1={padL}
                    y1={y}
                    x2={w - padR}
                    y2={y}
                    stroke="var(--tv-border)"
                    stroke-width="1"
                    stroke-dasharray={pct === 0 || pct === 100 ? undefined : '2 3'}
                  />
                  <text
                    x={padL - 6}
                    y={y + 3}
                    text-anchor="end"
                    fill="var(--tv-text-muted)"
                    font-size="9.5"
                  >
                    {pct}%
                  </text>
                </g>
              );
            })}

            {/* Uncertainty bands and data lines */}
            {segments.map((seg, idx) => {
              const isEst = seg.source === 'ESTIMATED';
              const stroke = isEst ? 'var(--tv-estimated)' : 'var(--tv-primary)';
              const poly = buildBandPolygon(seg);
              return (
                <g key={idx}>
                  {poly && (
                    <polygon
                      points={poly}
                      fill={stroke}
                      fill-opacity="0.14"
                    />
                  )}
                  <path
                    d={buildPath(seg)}
                    fill="none"
                    stroke={stroke}
                    stroke-width="2.2"
                    stroke-dasharray={isEst ? '5 4' : undefined}
                    stroke-linejoin="round"
                  />
                  {seg.pts.length === 1 && (
                    <circle cx={seg.pts[0]!.x} cy={seg.pts[0]!.y} r="3.5" fill={stroke} />
                  )}
                </g>
              );
            })}

            {/* Event Markers */}
            {events.map((ev) => {
              if (ev.timeMs < minT || ev.timeMs > maxT) return null;
              const x = xFor(ev.timeMs, 0);
              const color =
                ev.kind === 'FAULT'
                  ? 'var(--tv-danger)'
                  : ev.kind === 'PUMP_START'
                    ? 'var(--tv-success)'
                    : 'var(--tv-warning)';
              return (
                <g key={ev.id}>
                  <line
                    x1={x}
                    y1={padT}
                    x2={x}
                    y2={padT + plotH}
                    stroke={color}
                    stroke-width="1.2"
                    stroke-dasharray="3 2"
                  />
                  <circle cx={x} cy={padT + 4} r="3" fill={color} />
                </g>
              );
            })}

            {/* Start / End Time Axis Labels */}
            <text x={padL} y={h - 6} fill="var(--tv-text-muted)" font-size="9.5">
              {samples[0] ? formatClientTimeMs(samples[0].timeMs, timeFormat.value) : ''}
            </text>
            <text x={w - padR} y={h - 6} text-anchor="end" fill="var(--tv-text-muted)" font-size="9.5">
              {samples[samples.length - 1]
                ? formatClientTimeMs(samples[samples.length - 1]!.timeMs, timeFormat.value)
                : ''}
            </text>
          </svg>
        </div>
      )}
    </Card>
  );
}

export function FloatTransitionTimeline({
  transitions,
}: {
  transitions: readonly FloatTransitionPoint[];
}): JSX.Element {
  return (
    <Card
      title="Float Switch Transition Timeline"
      subtitle="Recorded binary switch transitions — continuous water-level curves are never fabricated for float-only installations"
      headerRight={<StatusIndicator label={`${transitions.length} events`} tone="neutral" />}
    >
      {transitions.length === 0 ? (
        <EmptyState
          title="No float transitions recorded yet"
          description="Float switch high/low transitions will appear here chronologically as they occur."
        />
      ) : (
        <ol class="space-y-2 text-xs">
          {[...transitions].reverse().slice(0, 10).map((t) => (
            <li
              key={t.id}
              class="flex flex-wrap items-center justify-between gap-2 rounded-lg border px-3 py-2"
              style={{ borderColor: 'var(--tv-border)', backgroundColor: 'var(--tv-surface-subtle)' }}
            >
              <div class="flex items-center gap-2">
                <StatusIndicator
                  label={t.newReached ? 'Threshold Reached (High)' : 'Below Threshold'}
                  tone={t.newReached ? 'success' : 'warning'}
                />
                <span style={{ color: 'var(--tv-text-secondary)' }}>
                  Pump relay: <strong>{t.commandedPumpOn ? 'ON' : 'OFF'}</strong>
                </span>
              </div>
              <span class="font-mono text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>
                {formatClientTimeMs(t.timeMs, timeFormat.value)}
              </span>
            </li>
          ))}
        </ol>
      )}
    </Card>
  );
}

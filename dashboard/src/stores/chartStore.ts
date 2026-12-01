import { signal } from '@preact/signals';
import type { SensorType } from '../types/api';
import type {
  FloatTransitionHistoryItem,
  MeasurementSource,
  WaterLevelHistoryItem,
} from '../types/telemetry';

// Provisional bounded buffer capacity per live chart (Section 21: 120–300 samples)
export const MAX_LIVE_CHART_SAMPLES = 180;
const GAP_THRESHOLD_MS = 60_000;

export interface LiveLevelPoint {
  id: string;
  sequence: number;
  timeMs: number;
  levelPct: number | null;
  minPct: number | null;
  maxPct: number | null;
  source: MeasurementSource;
  discrete: boolean;
  gapBefore: boolean;
}

export interface FloatTransitionPoint {
  id: string;
  sequence: number;
  timeMs: number;
  previousReached: boolean;
  newReached: boolean;
  commandedPumpOn: boolean;
}

export type ChartEventKind = 'PUMP_START' | 'PUMP_STOP' | 'FAULT' | 'SENSOR_CHANGE';

export interface ChartEventMarker {
  id: string;
  timeMs: number;
  kind: ChartEventKind;
  label: string;
}

export const liveLevelSamples = signal<LiveLevelPoint[]>([]);
export const floatTransitions = signal<FloatTransitionPoint[]>([]);
export const chartEvents = signal<ChartEventMarker[]>([]);

export const chartContextBootId = signal<string | null>(null);
export const chartContextConfigRev = signal<number>(0);
export const chartContextCalRev = signal<number>(0);
export const chartContextSensorType = signal<SensorType | null>(null);

export function resetChartBuffers(): void {
  liveLevelSamples.value = [];
  floatTransitions.value = [];
  chartEvents.value = [];
}

/**
 * Ensures incompatible measurements (different bootId, configRevision,
 * calibrationRevision, or primary sensor type) are never merged into one line.
 */
export function ensureChartCompatibility(ctx: {
  bootId?: string | null;
  configRevision?: number;
  calibrationRevision?: number;
  sensorType?: SensorType | null;
}): boolean {
  let resetNeeded = false;
  if (ctx.bootId && chartContextBootId.value !== null && chartContextBootId.value !== ctx.bootId) {
    resetNeeded = true;
  }
  if (
    ctx.configRevision !== undefined &&
    ctx.configRevision > 0 &&
    chartContextConfigRev.value > 0 &&
    chartContextConfigRev.value !== ctx.configRevision
  ) {
    resetNeeded = true;
  }
  if (
    ctx.calibrationRevision !== undefined &&
    ctx.calibrationRevision > 0 &&
    chartContextCalRev.value > 0 &&
    chartContextCalRev.value !== ctx.calibrationRevision
  ) {
    resetNeeded = true;
  }
  if (
    ctx.sensorType &&
    chartContextSensorType.value !== null &&
    chartContextSensorType.value !== ctx.sensorType
  ) {
    resetNeeded = true;
  }

  if (resetNeeded) {
    resetChartBuffers();
  }

  if (ctx.bootId) chartContextBootId.value = ctx.bootId;
  if (ctx.configRevision && ctx.configRevision > 0) chartContextConfigRev.value = ctx.configRevision;
  if (ctx.calibrationRevision && ctx.calibrationRevision > 0) chartContextCalRev.value = ctx.calibrationRevision;
  if (ctx.sensorType) chartContextSensorType.value = ctx.sensorType;

  return resetNeeded;
}

export function seedLevelHistory(items: readonly WaterLevelHistoryItem[]): void {
  if (items.length === 0) return;
  // History API returns newest-first; sort chronologically ascending
  const ordered = [...items].sort((a, b) => a.monotonicMs - b.monotonicMs);
  const next: LiveLevelPoint[] = [];
  let prevMs: number | null = null;
  let prevCfgRev: number | null = null;
  let prevCalRev: number | null = null;

  for (const item of ordered) {
    const tMs = item.timestamp ? item.timestamp * 1000 : item.monotonicMs;
    const revJump =
      (prevCfgRev !== null && prevCfgRev !== item.configurationRevision) ||
      (prevCalRev !== null && prevCalRev !== item.calibrationRevision);
    const timeGap = prevMs !== null && tMs - prevMs > GAP_THRESHOLD_MS;

    next.push({
      id: `hist-${item.recordId}`,
      sequence: item.sequence,
      timeMs: tMs,
      levelPct: item.waterLevelPct,
      minPct: null,
      maxPct: null,
      source: item.dataQuality === 'SIMULATED' ? 'SIMULATED' : 'MEASURED',
      discrete: item.sensorType === 'RESISTIVE_REED',
      gapBefore: revJump || timeGap,
    });
    prevMs = tMs;
    prevCfgRev = item.configurationRevision;
    prevCalRev = item.calibrationRevision;
  }

  liveLevelSamples.value = next.slice(-MAX_LIVE_CHART_SAMPLES);
}

export function seedFloatTransitionHistory(items: readonly FloatTransitionHistoryItem[]): void {
  if (items.length === 0) return;
  const ordered = [...items].sort((a, b) => a.monotonicMs - b.monotonicMs);
  floatTransitions.value = ordered
    .map((item) => ({
      id: `ft-${item.recordId}`,
      sequence: item.sequence,
      timeMs: item.timestamp ? item.timestamp * 1000 : item.monotonicMs,
      previousReached: item.previousState,
      newReached: item.newState,
      commandedPumpOn: item.commandedPumpOn,
    }))
    .slice(-MAX_LIVE_CHART_SAMPLES);
}

export function appendLiveLevelSample(point: Omit<LiveLevelPoint, 'gapBefore'>, forceGap = false): boolean {
  const existing = liveLevelSamples.value;
  const last = existing[existing.length - 1];

  // Duplicate or out-of-order rejection
  if (last) {
    if (point.id === last.id || (point.sequence > 0 && point.sequence <= last.sequence)) {
      return false;
    }
    if (point.timeMs < last.timeMs) {
      return false;
    }
  }

  const gapBefore = forceGap || (last !== undefined && point.timeMs - last.timeMs > GAP_THRESHOLD_MS);
  liveLevelSamples.value = [...existing, { ...point, gapBefore }].slice(-MAX_LIVE_CHART_SAMPLES);
  return true;
}

export function appendFloatTransition(point: FloatTransitionPoint): boolean {
  const existing = floatTransitions.value;
  const last = existing[existing.length - 1];
  if (last && (point.id === last.id || (point.sequence > 0 && point.sequence <= last.sequence))) {
    return false;
  }
  floatTransitions.value = [...existing, point].slice(-MAX_LIVE_CHART_SAMPLES);
  return true;
}

export function recordChartEvent(kind: ChartEventKind, label: string, timeMs = Date.now()): void {
  const id = `evt-${kind}-${timeMs}-${chartEvents.value.length}`;
  chartEvents.value = [...chartEvents.value, { id, timeMs, kind, label }].slice(-40);
}

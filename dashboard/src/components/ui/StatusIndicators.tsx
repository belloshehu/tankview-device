import type { JSX } from 'preact';
import {
  Activity,
  AlertOctagon,
  AlertTriangle,
  CheckCircle2,
  Cpu,
  Gauge,
  HelpCircle,
  Radio,
  RefreshCw,
  ShieldAlert,
  Sparkles,
  Wifi,
  WifiOff,
} from 'lucide-preact';
import type {
  ConnectionStatus,
  MeasurementSource,
  PumpStatusData,
  SensorStatusData,
} from '../../types/telemetry';
import { formatAgeMs, formatNumber, formatSensorType } from '../../utils/format';

export type StatusTone = 'neutral' | 'success' | 'warning' | 'danger' | 'info' | 'estimated';

const TONE_STYLES: Record<StatusTone, { bg: string; fg: string }> = {
  neutral: { bg: 'var(--tv-surface-subtle)', fg: 'var(--tv-text-secondary)' },
  success: { bg: 'var(--tv-success-soft)', fg: 'var(--tv-success-text)' },
  warning: { bg: 'var(--tv-warning-soft)', fg: 'var(--tv-warning-text)' },
  danger: { bg: 'var(--tv-danger-soft)', fg: 'var(--tv-danger-text)' },
  info: { bg: 'var(--tv-info-soft)', fg: 'var(--tv-info-text)' },
  estimated: { bg: 'var(--tv-estimated-soft)', fg: 'var(--tv-estimated-text)' },
};

export interface StatusIndicatorProps {
  label: string;
  tone?: StatusTone;
  title?: string;
}

export function StatusIndicator({
  label,
  tone = 'neutral',
  title,
}: StatusIndicatorProps): JSX.Element {
  const style = TONE_STYLES[tone] ?? TONE_STYLES.neutral;
  const Icon =
    tone === 'success'
      ? CheckCircle2
      : tone === 'warning'
        ? AlertTriangle
        : tone === 'danger'
          ? AlertOctagon
          : tone === 'estimated'
            ? Sparkles
            : Activity;

  return (
    <span
      title={title}
      class="inline-flex items-center gap-1.5 rounded-full px-2.5 py-0.5 text-xs font-semibold whitespace-nowrap"
      style={{ backgroundColor: style.bg, color: style.fg }}
    >
      <Icon size={13} aria-hidden="true" class="shrink-0" />
      <span>{label}</span>
    </span>
  );
}

export interface SourceIndicatorProps {
  source: MeasurementSource;
  ageMs?: number | null;
}

export function SourceIndicator({ source, ageMs }: SourceIndicatorProps): JSX.Element {
  const meta: Record<
    MeasurementSource,
    { label: string; tone: StatusTone; tooltip: string; Icon: typeof Gauge }
  > = {
    MEASURED: {
      label: 'Measured',
      tone: 'success',
      tooltip: 'Direct reading from the active physical water-level sensor.',
      Icon: Gauge,
    },
    ESTIMATED: {
      label: 'Estimated',
      tone: 'estimated',
      tooltip: 'Advisory estimate from PredictionEngine. Never overrides safety interlocks.',
      Icon: Sparkles,
    },
    SIMULATED: {
      label: 'Simulated',
      tone: 'info',
      tooltip: 'Simulated bench/mock telemetry. Not from physical pump hardware.',
      Icon: Cpu,
    },
    UNKNOWN: {
      label: 'Unknown',
      tone: 'warning',
      tooltip: 'Measurement source is unavailable or unverified.',
      Icon: HelpCircle,
    },
  };

  const cfg = meta[source] ?? meta.UNKNOWN;
  const style = TONE_STYLES[cfg.tone] ?? TONE_STYLES.neutral;
  const Icon = cfg.Icon;
  const ageSuffix = ageMs !== undefined && ageMs !== null ? ` · ${formatAgeMs(ageMs)}` : '';

  return (
    <span
      title={cfg.tooltip}
      class="inline-flex items-center gap-1 rounded-md px-2 py-0.5 text-[11px] font-semibold"
      style={{ backgroundColor: style.bg, color: style.fg }}
    >
      <Icon size={12} aria-hidden="true" />
      <span>{cfg.label}{ageSuffix}</span>
    </span>
  );
}

export interface MeasurementValueProps {
  value: number | null | undefined;
  unit?: string;
  decimals?: number;
  uncertainty?: number | null;
  fallbackLabel?: string;
}

/**
 * Displays numeric measurements honestly: NEVER substitutes 0 for null/unknown values.
 */
export function MeasurementValue({
  value,
  unit = '',
  decimals = 1,
  uncertainty,
  fallbackLabel = 'Unavailable',
}: MeasurementValueProps): JSX.Element {
  if (value === null || value === undefined || !Number.isFinite(value)) {
    return (
      <span class="font-medium" style={{ color: 'var(--tv-text-muted)' }}>
        {fallbackLabel}
      </span>
    );
  }
  const formatted = formatNumber(value, decimals);
  const unc =
    uncertainty !== null && uncertainty !== undefined && Number.isFinite(uncertainty)
      ? ` ±${formatNumber(uncertainty, 1)}${unit}`
      : '';
  return (
    <span>
      {formatted}
      {unit ? <span class="text-base font-medium ml-0.5">{unit}</span> : null}
      {unc && (
        <span class="text-xs font-normal ml-1" style={{ color: 'var(--tv-text-muted)' }}>
          ({unc.trim()})
        </span>
      )}
    </span>
  );
}

export interface SensorStatusProps {
  sensor: SensorStatusData | null;
}

export function SensorStatus({ sensor }: SensorStatusProps): JSX.Element {
  if (!sensor) {
    return <StatusIndicator label="Sensor Unknown" tone="neutral" />;
  }
  const tone: StatusTone =
    sensor.sensorHealth === 'HEALTHY'
      ? 'success'
      : sensor.sensorHealth === 'DEGRADED' ||
          sensor.sensorHealth === 'SUSPECT' ||
          sensor.sensorHealth === 'STALE' ||
          sensor.sensorHealth === 'CALIBRATION_REQUIRED'
        ? 'warning'
        : sensor.sensorHealth === 'FAULTY' || sensor.sensorHealth === 'UNAVAILABLE'
          ? 'danger'
          : 'neutral';

  return (
    <div class="flex flex-wrap items-center gap-2">
      <StatusIndicator
        label={`${formatSensorType(sensor.primarySensor)} · ${sensor.sensorHealth}`}
        tone={tone}
      />
      <SourceIndicator source={sensor.sourceClassification} ageMs={sensor.measurementAgeMs} />
    </div>
  );
}

export interface PumpStatusProps {
  pump: PumpStatusData | null;
}

/**
 * Explicitly distinguishes Commanded Relay State vs Verified Physical Pump State.
 */
export function PumpStatus({ pump }: PumpStatusProps): JSX.Element {
  if (!pump) {
    return <StatusIndicator label="Pump Unknown" tone="neutral" />;
  }
  const tone: StatusTone =
    pump.pumpState === 'FAULT_LOCKOUT'
      ? 'danger'
      : pump.pumpState === 'RUNNING'
        ? 'info'
        : pump.pumpState === 'COOLDOWN' || pump.pumpState === 'START_PENDING'
          ? 'warning'
          : 'neutral';

  return (
    <div class="flex flex-col gap-1.5">
      <div class="flex flex-wrap items-center gap-2">
        <StatusIndicator label={`FSM: ${pump.pumpState}`} tone={tone} />
        <StatusIndicator label={`Mode: ${pump.operatingMode}`} tone="neutral" />
      </div>
      <div class="flex flex-wrap gap-x-4 gap-y-1 text-xs" style={{ color: 'var(--tv-text-secondary)' }}>
        <span>
          Commanded Relay: <strong>{pump.commandedRelayState}</strong>
        </span>
        <span>
          Verified Physical: <strong>{pump.verifiedPhysicalPumpState}</strong>
        </span>
        {!pump.physicalActivationPermitted && (
          <span style={{ color: 'var(--tv-warning-text)' }}>
            Physical relay locked OFF (bench safety)
          </span>
        )}
      </div>
    </div>
  );
}

export interface ConnectionIndicatorProps {
  status: ConnectionStatus;
  ageMs?: number | null;
  retryInSec?: number | null;
}

export function ConnectionIndicator({
  status,
  ageMs,
  retryInSec,
}: ConnectionIndicatorProps): JSX.Element {
  const map: Record<
    ConnectionStatus,
    { label: string; tone: StatusTone; Icon: typeof Wifi }
  > = {
    CONNECTED: { label: 'Live', tone: 'success', Icon: Wifi },
    CONNECTING: { label: 'Connecting', tone: 'info', Icon: RefreshCw },
    RECONNECTING: {
      label: retryInSec ? `Reconnecting (${retryInSec}s)` : 'Reconnecting',
      tone: 'warning',
      Icon: RefreshCw,
    },
    DISCONNECTED: { label: 'Disconnected', tone: 'danger', Icon: WifiOff },
    STALE_DATA: {
      label: ageMs ? `Stale (${formatAgeMs(ageMs)})` : 'Stale data',
      tone: 'warning',
      Icon: Radio,
    },
    SESSION_EXPIRED: { label: 'Session Expired', tone: 'danger', Icon: ShieldAlert },
    TRANSPORT_RESTRICTED: { label: 'TLS Required', tone: 'danger', Icon: ShieldAlert },
  };

  const cfg = map[status] ?? map.DISCONNECTED;
  const style = TONE_STYLES[cfg.tone] ?? TONE_STYLES.neutral;
  const Icon = cfg.Icon;

  return (
    <span
      role="status"
      aria-label={`Controller connection status: ${cfg.label}`}
      class="inline-flex items-center gap-1.5 rounded-full px-2.5 py-1 text-xs font-semibold whitespace-nowrap"
      style={{ backgroundColor: style.bg, color: style.fg }}
    >
      <Icon
        size={13}
        aria-hidden="true"
        class={status === 'CONNECTING' || status === 'RECONNECTING' ? 'animate-spin' : ''}
      />
      <span>{cfg.label}</span>
    </span>
  );
}

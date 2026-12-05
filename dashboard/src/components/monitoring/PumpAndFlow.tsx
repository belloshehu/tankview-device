import type { JSX } from 'preact';
import { useEffect, useState } from 'preact/hooks';
import {
  AlertCircle,
  ArrowDownRight,
  ArrowUpRight,
  CheckCircle2,
  Clock,
  Database,
  Droplets,
  Gauge,
  Hourglass,
  Percent,
  Ruler,
  Shield,
  Timer,
} from 'lucide-preact';
import type {
  ConnectionStatus,
  DeviceConfigResponse,
  PredictionSummaryData,
  PumpStatusData,
  SafetyStatusData,
  SensorStatusData,
} from '../../types/telemetry';
import { formatAgeMs, formatDurationSec, formatNumber } from '../../utils/format';
import { Card, MeasurementValue, SourceIndicator, StatusIndicator } from '../ui';

export interface PumpVisualizationProps {
  pump: PumpStatusData | null;
  connectionStatus: ConnectionStatus;
  animationsEnabled: boolean;
}

export function PumpVisualization({
  pump,
  connectionStatus,
  animationsEnabled,
}: PumpVisualizationProps): JSX.Element {
  const disconnected = connectionStatus === 'DISCONNECTED' || connectionStatus === 'SESSION_EXPIRED';
  const state = pump?.pumpState ?? 'OFF';
  const isRunning = !disconnected && state === 'RUNNING';
  const isStarting = !disconnected && state === 'START_PENDING';
  const isLockout = state === 'FAULT_LOCKOUT';
  const isCooldown = state === 'COOLDOWN';

  const ringColor = disconnected
    ? 'var(--tv-text-muted)'
    : isLockout
      ? 'var(--tv-danger)'
      : isRunning
        ? 'var(--tv-primary)'
        : isStarting || isCooldown
          ? 'var(--tv-warning)'
          : 'var(--tv-border-strong)';

  const verifiedText = !pump
    ? 'Unknown'
    : pump.verifiedPhysicalPumpState === 'RUNNING'
      ? 'Verified Running'
      : pump.verifiedPhysicalPumpState === 'OFF'
        ? 'Verified Off'
        : 'Physical State Unverified';

  const impellerClass =
    animationsEnabled && isRunning
      ? 'tv-impeller-active'
      : animationsEnabled && isStarting
        ? 'tv-impeller-starting'
        : '';

  return (
    <div class={`flex items-center gap-3.5 ${animationsEnabled ? '' : 'tv-anim-paused'}`}>
      <svg
        viewBox="0 0 84 84"
        class="w-16 h-16 shrink-0 select-none"
        role="img"
        aria-label={`Pump status: ${disconnected ? 'Disconnected' : state}. Commanded relay: ${pump?.commandedRelayState ?? 'OFF'}. ${verifiedText}.`}
      >
        <circle
          cx="42"
          cy="42"
          r="34"
          fill="var(--tv-surface-subtle)"
          stroke={ringColor}
          stroke-width="4"
        />
        <g class={impellerClass}>
          <circle cx="42" cy="42" r="7" fill={ringColor} />
          <path
            d="M42 18 C48 24, 48 32, 42 35 C36 32, 36 24, 42 18 Z"
            fill={ringColor}
            opacity="0.85"
          />
          <path
            d="M66 42 C60 48, 52 48, 49 42 C52 36, 60 36, 66 42 Z"
            fill={ringColor}
            opacity="0.85"
          />
          <path
            d="M42 66 C36 60, 36 52, 42 49 C48 52, 48 60, 42 66 Z"
            fill={ringColor}
            opacity="0.85"
          />
          <path
            d="M18 42 C24 36, 32 36, 35 42 C32 48, 24 48, 18 42 Z"
            fill={ringColor}
            opacity="0.85"
          />
        </g>
      </svg>

      <div class="min-w-0 space-y-1 text-xs">
        <div class="flex flex-wrap items-center gap-1.5">
          <StatusIndicator
            label={disconnected ? 'Disconnected' : state}
            tone={
              disconnected
                ? 'danger'
                : isLockout
                  ? 'danger'
                  : isRunning
                    ? 'info'
                    : isCooldown || isStarting
                      ? 'warning'
                      : 'neutral'
            }
          />
          {pump && <StatusIndicator label={pump.operatingMode} tone="neutral" />}
        </div>
        <div style={{ color: 'var(--tv-text-secondary)' }}>
          Relay: <strong>{pump?.commandedRelayState ?? 'OFF'}</strong> · Physical:{' '}
          <strong>{verifiedText}</strong>
        </div>
        {pump && !pump.physicalActivationPermitted && (
          <div class="text-[11px]" style={{ color: 'var(--tv-warning-text)' }}>
            Physical relay locked OFF
          </div>
        )}
      </div>
    </div>
  );
}

export interface WaterFlowPipeProps {
  pump: PumpStatusData | null;
  connectionStatus: ConnectionStatus;
  faultActive: boolean;
  animationsEnabled: boolean;
}

export function WaterFlowPipe({
  pump,
  connectionStatus,
  faultActive,
  animationsEnabled,
}: WaterFlowPipeProps): JSX.Element {
  const disconnected = connectionStatus === 'DISCONNECTED' || connectionStatus === 'SESSION_EXPIRED';
  const commandedRunning = !disconnected && pump?.pumpState === 'RUNNING' && pump?.commandedRelayState === 'ON';
  const verifiedFlow = Boolean(pump?.flowFeedbackAvailable && pump?.verifiedFlowLpm !== null && pump?.verifiedFlowLpm !== undefined && pump.verifiedFlowLpm > 0);
  const flowAnimating = animationsEnabled && (commandedRunning || verifiedFlow) && !faultActive;

  const pipeLabel = disconnected
    ? 'Flow state unknown (disconnected)'
    : faultActive
      ? 'Inlet stopped (fault active)'
      : verifiedFlow
        ? `Verified inlet flow: ${formatNumber(pump?.verifiedFlowLpm, 1)} L/min`
        : commandedRunning
          ? 'Commanded filling (physical flow unverified)'
          : 'Inlet pipe inactive';

  const strokeColor = faultActive
    ? 'var(--tv-danger)'
    : verifiedFlow
      ? 'var(--tv-success)'
      : commandedRunning
        ? 'var(--tv-primary)'
        : 'var(--tv-border-strong)';

  return (
    <div class={`space-y-1.5 ${animationsEnabled ? '' : 'tv-anim-paused'}`}>
      <div class="flex items-center justify-between text-xs">
        <span class="font-medium" style={{ color: 'var(--tv-text)' }}>
          Inlet Pipe
        </span>
        <span class="text-[11px]" style={{ color: 'var(--tv-text-secondary)' }}>
          {pipeLabel}
        </span>
      </div>
      <svg
        viewBox="0 0 240 24"
        class="w-full h-6 overflow-hidden rounded-full"
        role="img"
        aria-label={pipeLabel}
      >
        <rect
          x="2"
          y="6"
          width="236"
          height="12"
          rx="6"
          fill="var(--tv-surface-subtle)"
          stroke={strokeColor}
          stroke-width="2"
        />
        {(commandedRunning || verifiedFlow) && !faultActive && (
          <g class={flowAnimating ? 'tv-flow-dots-active' : ''}>
            {Array.from({ length: 12 }, (_, i) => (
              <circle
                key={i}
                cx={i * 24 - 12}
                cy="12"
                r="3"
                fill={verifiedFlow ? 'var(--tv-success)' : 'var(--tv-primary)'}
                opacity={verifiedFlow ? '0.95' : '0.65'}
              />
            ))}
          </g>
        )}
      </svg>
    </div>
  );
}

export function WaterMetrics({
  sensor,
  config,
  prediction,
}: {
  sensor: SensorStatusData | null;
  config: DeviceConfigResponse | null;
  prediction: PredictionSummaryData | null;
}): JSX.Element {
  const isFloat = sensor?.primarySensor === 'FLOAT_SWITCH';
  const capacityL = config?.tank?.capacityLiters ?? null;
  const volL = !isFloat && sensor?.measurementValid ? sensor.waterVolumeLiters : null;
  const remainingL = capacityL !== null && volL !== null ? Math.max(0, capacityL - volL) : null;
  const depthM = !isFloat && sensor?.measurementValid ? sensor.waterDepthMeters : null;
  const depthCm = depthM !== null ? depthM * 100 : null;

  return (
    <Card
      title="Water Metrics"
      headerRight={sensor ? <SourceIndicator source={sensor.sourceClassification} ageMs={sensor.measurementAgeMs} /> : undefined}
    >
      <dl class="grid grid-cols-2 sm:grid-cols-4 gap-2 text-xs">
        <div class="rounded-lg border p-2" style={{ borderColor: 'var(--tv-border)' }}>
          <dt class="flex items-center justify-between gap-1 text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>
            <span>Volume</span>
            <Droplets size={13} aria-hidden="true" />
          </dt>
          <dd class="text-xs font-semibold mt-0.5">
            {isFloat ? 'N/A (Float)' : <MeasurementValue value={volL} unit=" L" decimals={0} />}
          </dd>
        </div>
        <div class="rounded-lg border p-2" style={{ borderColor: 'var(--tv-border)' }}>
          <dt class="flex items-center justify-between gap-1 text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>
            <span>Remaining</span>
            <Gauge size={13} aria-hidden="true" />
          </dt>
          <dd class="text-xs font-semibold mt-0.5">
            {isFloat ? 'N/A (Float)' : <MeasurementValue value={remainingL} unit=" L" decimals={0} />}
          </dd>
        </div>
        <div class="rounded-lg border p-2" style={{ borderColor: 'var(--tv-border)' }}>
          <dt class="flex items-center justify-between gap-1 text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>
            <span>Capacity</span>
            <Database size={13} aria-hidden="true" />
          </dt>
          <dd class="text-xs font-semibold mt-0.5">
            <MeasurementValue value={capacityL} unit=" L" decimals={0} />
          </dd>
        </div>
        <div class="rounded-lg border p-2" style={{ borderColor: 'var(--tv-border)' }}>
          <dt class="flex items-center justify-between gap-1 text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>
            <span>Depth</span>
            <Ruler size={13} aria-hidden="true" />
          </dt>
          <dd class="text-xs font-semibold mt-0.5">
            {isFloat ? (
              'N/A'
            ) : depthM !== null ? (
              <>
                {formatNumber(depthM, 2)} m{' '}
                <span class="text-[11px] font-normal" style={{ color: 'var(--tv-text-muted)' }}>
                  ({formatNumber(depthCm, 0)} cm)
                </span>
              </>
            ) : (
              'Unavailable'
            )}
          </dd>
        </div>
        <div class="rounded-lg border p-2" style={{ borderColor: 'var(--tv-border)' }}>
          <dt class="flex items-center justify-between gap-1 text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>
            <span>Fill Rate</span>
            <ArrowUpRight size={13} aria-hidden="true" />
          </dt>
          <dd class="text-xs font-semibold mt-0.5">
            <MeasurementValue value={prediction?.estimatedNetFillRateLpm} unit=" L/m" decimals={1} />
          </dd>
        </div>
        <div class="rounded-lg border p-2" style={{ borderColor: 'var(--tv-border)' }}>
          <dt class="flex items-center justify-between gap-1 text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>
            <span>Depletion</span>
            <ArrowDownRight size={13} aria-hidden="true" />
          </dt>
          <dd class="text-xs font-semibold mt-0.5">
            <MeasurementValue value={prediction?.estimatedNetDepletionLph} unit=" L/h" decimals={1} />
          </dd>
        </div>
        <div class="rounded-lg border p-2" style={{ borderColor: 'var(--tv-border)' }}>
          <dt class="flex items-center justify-between gap-1 text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>
            <span>Level</span>
            <Percent size={13} aria-hidden="true" />
          </dt>
          <dd class="text-xs font-semibold mt-0.5">
            {isFloat ? (
              'Discrete'
            ) : (
              <>
                <MeasurementValue value={sensor?.waterDepthPct ?? sensor?.waterLevelPct} unit="%" />
                {sensor?.waterVolumePct !== null &&
                sensor?.waterVolumePct !== undefined &&
                sensor?.waterDepthPct !== null &&
                sensor?.waterDepthPct !== undefined &&
                Math.abs(sensor.waterVolumePct - sensor.waterDepthPct) >= 0.5 ? (
                  <span class="block text-[10px] font-normal" style={{ color: 'var(--tv-text-muted)' }}>
                    Vol: {formatNumber(sensor.waterVolumePct, 1)}%
                  </span>
                ) : null}
              </>
            )}
          </dd>
        </div>
        <div class="rounded-lg border p-2" style={{ borderColor: 'var(--tv-border)' }}>
          <dt class="flex items-center justify-between gap-1 text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>
            <span>Age</span>
            <Clock size={13} aria-hidden="true" />
          </dt>
          <dd class="text-xs font-semibold mt-0.5">{formatAgeMs(sensor?.measurementAgeMs)}</dd>
        </div>
      </dl>
    </Card>
  );
}

export function PumpRuntimeCard({
  pump,
  safety,
  animationsEnabled,
}: {
  pump: PumpStatusData | null;
  safety: SafetyStatusData | null;
  animationsEnabled: boolean;
}): JSX.Element {
  // Local 1s display interpolation reconciled whenever authoritative backend duration changes.
  // Never enforces limits in the browser — ESP32 SafetyManager enforces all runtime caps.
  const [displaySec, setDisplaySec] = useState<number>(pump?.currentSessionDurationSec ?? 0);

  useEffect(() => {
    setDisplaySec(pump?.currentSessionDurationSec ?? 0);
  }, [pump?.currentSessionDurationSec, pump?.pumpState]);

  useEffect(() => {
    if (!animationsEnabled || pump?.pumpState !== 'RUNNING') return;
    const id = setInterval(() => {
      setDisplaySec((prev) => prev + 1);
    }, 1000);
    return () => clearInterval(id);
  }, [animationsEnabled, pump?.pumpState]);

  return (
    <Card title="Pump Runtime">
      <dl class="grid grid-cols-2 sm:grid-cols-3 gap-2.5 text-xs">
        <div>
          <dt class="inline-flex items-center gap-1 text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>
            <Timer size={12} aria-hidden="true" /> Session
          </dt>
          <dd class="text-xs font-semibold mt-0.5">
            {pump ? formatDurationSec(displaySec) : 'Unavailable'}
          </dd>
        </div>
        <div>
          <dt class="inline-flex items-center gap-1 text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>
            <Hourglass size={12} aria-hidden="true" /> Remaining
          </dt>
          <dd class="text-xs font-semibold mt-0.5">
            {pump ? formatDurationSec(pump.remainingPermittedRuntimeSec) : 'Unavailable'}
          </dd>
        </div>
        <div>
          <dt class="inline-flex items-center gap-1 text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>
            <Shield size={12} aria-hidden="true" /> Max Cap
          </dt>
          <dd class="text-xs font-semibold mt-0.5">
            {safety ? formatDurationSec(safety.maxPermittedRuntimeSec) : 'Unavailable'}
          </dd>
        </div>
        <div>
          <dt class="inline-flex items-center gap-1 text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>
            <Clock size={12} aria-hidden="true" /> Cooldown
          </dt>
          <dd class="text-xs font-semibold mt-0.5">
            {pump ? formatDurationSec(pump.cooldownRemainingSec) : 'Unavailable'}
          </dd>
        </div>
        <div>
          <dt class="inline-flex items-center gap-1 text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>
            <CheckCircle2 size={12} aria-hidden="true" /> Auth
          </dt>
          <dd class="text-xs font-semibold mt-0.5">
            {pump ? (pump.startAuthorized ? 'OK' : 'Restricted') : 'Unavailable'}
          </dd>
        </div>
        <div>
          <dt class="inline-flex items-center gap-1 text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>
            <AlertCircle size={12} aria-hidden="true" /> Last Stop
          </dt>
          <dd class="text-xs font-semibold mt-0.5 truncate" title={pump?.lastSafetyRejection || pump?.lastStopReason || 'None'}>
            {pump?.lastSafetyRejection && pump.lastSafetyRejection !== 'NONE'
              ? pump.lastSafetyRejection
              : pump?.lastStopReason ?? 'None'}
          </dd>
        </div>
      </dl>
    </Card>
  );
}

export function FillingProgress({
  sensor,
  pump,
  config,
  prediction,
}: {
  sensor: SensorStatusData | null;
  pump: PumpStatusData | null;
  config: DeviceConfigResponse | null;
  prediction: PredictionSummaryData | null;
}): JSX.Element {
  const isFloat = sensor?.primarySensor === 'FLOAT_SWITCH';
  const targetPct = config?.pump?.autoStopThresholdPct ?? 90;
  const currentPct = !isFloat && sensor?.measurementValid ? sensor.waterLevelPct : null;
  const startPct = pump?.sessionStartLevelPct ?? null;

  // For float switches, show strictly duration-based progress when expected duration is known
  const expectedFillSec = prediction?.expectedFillingDurationSec ?? null;
  const durationProgressPct =
    isFloat &&
    pump?.pumpState === 'RUNNING' &&
    expectedFillSec !== null &&
    expectedFillSec > 0
      ? Math.min(100, Math.round((pump.currentSessionDurationSec / expectedFillSec) * 100))
      : null;

  const measuredProgressPct =
    currentPct !== null && targetPct > 0
      ? Math.max(0, Math.min(100, Math.round((currentPct / targetPct) * 100)))
      : null;

  const progressVal = isFloat ? durationProgressPct : measuredProgressPct;

  return (
    <Card
      title="Filling Progress"
      headerRight={
        <StatusIndicator
          label={isFloat ? 'Est. Duration' : currentPct !== null ? 'Measured' : 'Unavailable'}
          tone={isFloat ? 'estimated' : currentPct !== null ? 'success' : 'neutral'}
        />
      }
    >
      <div class="space-y-3 text-xs">
        {progressVal !== null ? (
          <div class="space-y-1.5">
            <div class="flex items-center justify-between font-medium">
              <label for="tv-fill-progress">
                {isFloat ? 'Elapsed / Expected' : 'Level / Target'}
              </label>
              <span>{progressVal}%</span>
            </div>
            <progress
              id="tv-fill-progress"
              class="tv-progress"
              value={progressVal}
              max={100}
              style={{
                '--tv-progress-fill': isFloat ? 'var(--tv-estimated)' : 'var(--tv-primary)',
              } as JSX.CSSProperties}
            />
          </div>
        ) : (
          <p style={{ color: 'var(--tv-text-muted)' }}>
            {isFloat ? 'Idle or learning fill time.' : 'Level unavailable.'}
          </p>
        )}

        <dl class="grid grid-cols-2 sm:grid-cols-4 gap-3 pt-2 border-t" style={{ borderColor: 'var(--tv-border)' }}>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>{isFloat ? 'Elapsed' : 'Level'}</dt>
            <dd class="font-semibold mt-0.5">
              {isFloat
                ? formatDurationSec(pump?.currentSessionDurationSec)
                : `${startPct !== null ? `${formatNumber(startPct, 0)}%` : '—'} → ${currentPct !== null ? `${formatNumber(currentPct, 1)}%` : 'Unavailable'}`}
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>{isFloat ? 'Expected' : 'Target'}</dt>
            <dd class="font-semibold mt-0.5">
              {isFloat ? formatDurationSec(expectedFillSec) : `${formatNumber(targetPct, 0)}%`}
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Remaining</dt>
            <dd class="font-semibold mt-0.5">
              {pump?.estimatedRemainingFillSec !== null && pump?.estimatedRemainingFillSec !== undefined
                ? formatDurationSec(pump.estimatedRemainingFillSec)
                : prediction?.estimatedTimeToFullSec !== null && prediction?.estimatedTimeToFullSec !== undefined
                  ? formatDurationSec(prediction.estimatedTimeToFullSec)
                  : 'Unavailable'}
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Est. Range</dt>
            <dd class="font-semibold mt-0.5">
              {prediction?.estimatedTimeToFullLowerSec && prediction?.estimatedTimeToFullUpperSec
                ? `${formatDurationSec(prediction.estimatedTimeToFullLowerSec)} – ${formatDurationSec(prediction.estimatedTimeToFullUpperSec)}`
                : 'Unavailable'}
            </dd>
          </div>
        </dl>
      </div>
    </Card>
  );
}

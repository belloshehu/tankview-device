import type { JSX } from 'preact';
import type {
  CalibrationSensorSummary,
  FloatControlMode,
  PredictionSummaryData,
  PumpStatusData,
  SensorStatusData,
} from '../../types/telemetry';
import {
  formatAgeMs,
  formatDurationSec,
  formatFloatState,
  formatNumber,
  formatSensorType,
} from '../../utils/format';
import { Alert, Card, MeasurementValue, SensorStatus, SourceIndicator, StatusIndicator } from '../ui';

function describeFloatMode(mode?: FloatControlMode): string {
  switch (mode) {
    case 'CABLE_HYSTERESIS':
      return 'Cable hysteresis float (mechanically spans fill-start and full-stop levels)';
    case 'FIXED_HIGH_LEVEL':
      return 'Fixed high-level stop switch only (does not measure low threshold independently)';
    case 'FIXED_LOW_LEVEL':
      return 'Fixed low-level demand switch only (does not measure full stop independently)';
    case 'SUPPLEMENTARY':
      return 'Supplementary threshold switch backing a continuous sensor';
    default:
      return 'Single binary float switch (discrete threshold only)';
  }
}

export function FloatSwitchVisualization({
  sensor,
  calibration,
  pump,
  prediction,
  lastTransitionText,
}: {
  sensor: SensorStatusData;
  calibration: CalibrationSensorSummary | null;
  pump: PumpStatusData | null;
  prediction: PredictionSummaryData | null;
  lastTransitionText?: string;
}): JSX.Element {
  const isReached = sensor.floatSwitchState === 'THRESHOLD_REACHED';
  const isBelow = sensor.floatSwitchState === 'BELOW_THRESHOLD';
  const mode = sensor.floatControlMode ?? 'CABLE_HYSTERESIS';
  const fillingRequested =
    isBelow && (mode === 'CABLE_HYSTERESIS' || mode === 'FIXED_LOW_LEVEL');
  const stopRequested =
    isReached && (mode === 'CABLE_HYSTERESIS' || mode === 'FIXED_HIGH_LEVEL');

  return (
    <Card
      title="Float Switch Sensor (Factory Default)"
      subtitle="Discrete binary switching status — continuous %, depth, and volume are never fabricated"
      headerRight={<SensorStatus sensor={sensor} />}
    >
      <div class="space-y-3 text-xs">
        <div class="flex flex-wrap gap-2">
          <StatusIndicator
            label={formatFloatState(sensor.floatSwitchState)}
            tone={isReached ? 'success' : isBelow ? 'warning' : 'neutral'}
          />
          {fillingRequested && <StatusIndicator label="Filling Requested" tone="info" />}
          {stopRequested && <StatusIndicator label="Stop Requested" tone="success" />}
          <StatusIndicator
            label={
              (sensor.installationVerified ?? calibration?.installationVerified)
                ? 'Installation Verified'
                : 'Installation Unverified'
            }
            tone={(sensor.installationVerified ?? calibration?.installationVerified) ? 'success' : 'warning'}
          />
        </div>

        <p style={{ color: 'var(--tv-text-secondary)' }}>{describeFloatMode(mode)}</p>

        <dl class="grid grid-cols-2 sm:grid-cols-3 gap-3 pt-2 border-t" style={{ borderColor: 'var(--tv-border)' }}>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Configured Role</dt>
            <dd class="font-semibold mt-0.5">{sensor.floatRole ?? 'PRIMARY_THRESHOLD'}</dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Last Switch Transition</dt>
            <dd class="font-semibold mt-0.5">{lastTransitionText ?? 'No transition recorded'}</dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Current Pump Runtime</dt>
            <dd class="font-semibold mt-0.5">
              {pump ? formatDurationSec(pump.currentSessionDurationSec) : 'Unavailable'}
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Expected Fill Duration</dt>
            <dd class="font-semibold mt-0.5">
              {prediction?.expectedFillingDurationSec !== null &&
              prediction?.expectedFillingDurationSec !== undefined
                ? formatDurationSec(prediction.expectedFillingDurationSec)
                : 'Learning / Unavailable'}
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Learned Refill Cycle</dt>
            <dd class="font-semibold mt-0.5">
              {prediction?.expectedRefillCycleSec !== null &&
              prediction?.expectedRefillCycleSec !== undefined
                ? formatDurationSec(prediction.expectedRefillCycleSec)
                : 'Unavailable'}
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Measurement Age</dt>
            <dd class="font-semibold mt-0.5">{formatAgeMs(sensor.measurementAgeMs)}</dd>
          </div>
        </dl>
      </div>
    </Card>
  );
}

export function ReedSensorVisualization({
  sensor,
  calibration,
}: {
  sensor: SensorStatusData;
  calibration: CalibrationSensorSummary | null;
}): JSX.Element {
  const stepCount = sensor.reedStepCount ?? calibration?.stepCount ?? 5;
  const activeStep = sensor.discreteStepId ?? null;
  const isCalibrated = sensor.calibrationStatus === 'CALIBRATED';

  return (
    <Card
      title="Resistive Reed Ladder (Discrete Steps)"
      subtitle="Step-quantized water level with explicit lower and upper step bounds"
      headerRight={<SensorStatus sensor={sensor} />}
    >
      <div class="space-y-3 text-xs">
        {!isCalibrated && (
          <Alert variant="warning" title="Calibration Required">
            Reed ladder calibration is incomplete. Continuous level values are withheld until calibrated.
          </Alert>
        )}

        {/* Discrete Step Visual Bar */}
        <div class="flex items-center gap-1.5" role="list" aria-label="Calibrated reed switch steps">
          {Array.from({ length: Math.max(2, Math.min(12, stepCount)) }, (_, idx) => {
            const stepNum = idx + 1;
            const filled = activeStep !== null && stepNum <= activeStep;
            return (
              <div
                key={stepNum}
                role="listitem"
                class="flex-1 h-7 rounded-md border flex items-center justify-center font-mono text-[11px] font-semibold"
                style={{
                  backgroundColor: filled ? 'var(--tv-primary-soft)' : 'var(--tv-surface-subtle)',
                  borderColor: filled ? 'var(--tv-primary)' : 'var(--tv-border)',
                  color: filled ? 'var(--tv-primary)' : 'var(--tv-text-muted)',
                }}
              >
                S{stepNum}
              </div>
            );
          })}
        </div>

        <dl class="grid grid-cols-2 sm:grid-cols-4 gap-3 pt-2 border-t" style={{ borderColor: 'var(--tv-border)' }}>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Active Step</dt>
            <dd class="font-semibold mt-0.5">
              {activeStep !== null ? `Step ${activeStep} / ${stepCount}` : 'Unavailable'}
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Supported Range</dt>
            <dd class="font-semibold mt-0.5">
              {sensor.minPossibleLevelPct !== null &&
              sensor.minPossibleLevelPct !== undefined &&
              sensor.maxPossibleLevelPct !== null &&
              sensor.maxPossibleLevelPct !== undefined
                ? `${formatNumber(sensor.minPossibleLevelPct, 0)}% – ${formatNumber(sensor.maxPossibleLevelPct, 0)}%`
                : 'Unavailable'}
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Calibration</dt>
            <dd class="font-semibold mt-0.5">{sensor.calibrationStatus}</dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Measurement Age</dt>
            <dd class="font-semibold mt-0.5">{formatAgeMs(sensor.measurementAgeMs)}</dd>
          </div>
        </dl>
      </div>
    </Card>
  );
}

export function PressureSensorVisualization({
  sensor,
}: {
  sensor: SensorStatusData;
}): JSX.Element {
  const isCalibrated = sensor.calibrationStatus === 'CALIBRATED';

  return (
    <Card
      title="Hydrostatic Pressure Sensor (HX710B)"
      subtitle="Calibrated backend depth and geometry-mapped volume (zero frontend raw-ADC conversion)"
      headerRight={<SensorStatus sensor={sensor} />}
    >
      <div class="space-y-3 text-xs">
        {!isCalibrated && (
          <Alert variant="warning" title="Calibration Incomplete or Invalid">
            Hydrostatic pressure calibration is required before depth and volume readings can be trusted.
          </Alert>
        )}

        <dl class="grid grid-cols-2 sm:grid-cols-4 gap-3">
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Water Depth</dt>
            <dd class="font-semibold mt-0.5">
              <MeasurementValue value={sensor.waterDepthMeters} unit=" m" decimals={2} />
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Depth / Volume %</dt>
            <dd class="font-semibold mt-0.5">
              <MeasurementValue value={sensor.waterDepthPct ?? sensor.waterLevelPct} unit="%" />
              {sensor.waterVolumePct !== null &&
              sensor.waterVolumePct !== undefined &&
              sensor.waterDepthPct !== null &&
              sensor.waterDepthPct !== undefined &&
              Math.abs(sensor.waterVolumePct - sensor.waterDepthPct) >= 0.5 ? (
                <span class="block text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>
                  Vol: {formatNumber(sensor.waterVolumePct, 1)}%
                </span>
              ) : null}
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Water Volume</dt>
            <dd class="font-semibold mt-0.5">
              <MeasurementValue value={sensor.waterVolumeLiters} unit=" L" decimals={0} />
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Uncertainty & Age</dt>
            <dd class="font-semibold mt-0.5">
              {sensor.uncertaintyPct !== null ? `±${formatNumber(sensor.uncertaintyPct, 1)}%` : 'Unavailable'} ·{' '}
              {formatAgeMs(sensor.measurementAgeMs)}
            </dd>
          </div>
        </dl>
      </div>
    </Card>
  );
}

export function PredictiveTankVisualization({
  sensor,
  lastTrusted,
  prediction,
}: {
  sensor: SensorStatusData | null;
  lastTrusted: SensorStatusData | null;
  prediction: PredictionSummaryData | null;
}): JSX.Element {
  const spread =
    prediction &&
    prediction.estimatedLevelUpperPct !== null &&
    prediction.estimatedLevelLowerPct !== null
      ? prediction.estimatedLevelUpperPct - prediction.estimatedLevelLowerPct
      : null;
  const uncertaintyTooWide = spread !== null && spread > 45;
  const trustworthy =
    prediction !== null &&
    prediction.estimatedWaterLevelPct !== null &&
    prediction.confidenceLevel !== 'UNAVAILABLE' &&
    !uncertaintyTooWide;

  return (
    <Card
      title="Advisory Predictive Estimate (Sensor Fallback)"
      subtitle="Non-authoritative virtual estimate — physical predictive pumping remains disabled"
      headerRight={<SourceIndicator source={trustworthy ? 'ESTIMATED' : 'UNKNOWN'} />}
    >
      <div class="space-y-3 text-xs">
        <Alert variant={trustworthy ? 'warning' : 'danger'} title={trustworthy ? 'Advisory Estimate Only' : 'Water Level Unknown'}>
          {trustworthy
            ? 'Primary physical measurement is unavailable. Displayed water level is a statistical estimate with explicit uncertainty bounds and never overrides safety interlocks.'
            : 'Estimation uncertainty exceeds trustworthy limits or insufficient model history exists. Displaying UNKNOWN rather than fabricating a level.'}
        </Alert>

        <dl class="grid grid-cols-2 sm:grid-cols-4 gap-3">
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Estimated Level</dt>
            <dd class="font-semibold mt-0.5">
              {trustworthy ? (
                <MeasurementValue value={prediction.estimatedWaterLevelPct} unit="%" />
              ) : (
                'UNKNOWN'
              )}
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Estimation Bounds</dt>
            <dd class="font-semibold mt-0.5">
              {trustworthy &&
              prediction.estimatedLevelLowerPct !== null &&
              prediction.estimatedLevelUpperPct !== null
                ? `${formatNumber(prediction.estimatedLevelLowerPct, 0)}% – ${formatNumber(prediction.estimatedLevelUpperPct, 0)}%`
                : 'Unavailable'}
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Confidence / Model</dt>
            <dd class="font-semibold mt-0.5">
              {prediction ? `${prediction.confidenceLevel} (${prediction.overallState})` : 'Unavailable'}
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Last Trusted Reading</dt>
            <dd class="font-semibold mt-0.5">
              {lastTrusted?.waterLevelPct !== null && lastTrusted?.waterLevelPct !== undefined
                ? `${formatNumber(lastTrusted.waterLevelPct, 1)}% (${formatSensorType(lastTrusted.primarySensor)})`
                : sensor
                  ? `${sensor.sensorHealth}`
                  : 'None recorded'}
            </dd>
          </div>
        </dl>
      </div>
    </Card>
  );
}

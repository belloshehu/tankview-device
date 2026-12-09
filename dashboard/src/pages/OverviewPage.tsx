import type { JSX } from 'preact';
import {
  Clock,
  Droplets,
  Gauge,
  Pause,
  Play,
  Power,
  RefreshCw,
  Sparkles,
  Wand2,
} from 'lucide-preact';
import { navigate } from '../app/router';
import { connectionStatus, isDataStale } from '../stores/connectionStore';
import { deviceInfo } from '../stores/deviceStore';
import {
  animationsActive,
  animationsPausedByUser,
  toggleAnimationsPaused,
} from '../stores/monitoringUiStore';
import {
  deviceConfig,
  predictionSummary,
  publicHome,
  pumpStatus,
  safetyStatus,
  sensorStatus,
  telemetryError,
  telemetryLoading,
} from '../stores/telemetryStore';
import { hydrateDashboardTelemetry } from '../services/telemetryService';
import { formatDurationSec, formatSensorType } from '../utils/format';
import { Alert, Button, Card, ErrorState, Skeleton, StatusIndicator } from '../components/ui';
import { AnimatedTank } from '../components/tank/AnimatedTank';

function sensorStatusLabel(code: string): { label: string; tone: 'success' | 'warning' | 'danger' | 'neutral' } {
  switch (code) {
    case 'GOOD':
      return { label: 'Sensor OK', tone: 'success' };
    case 'CALIBRATION_NEEDED':
      return { label: 'Calibration needed', tone: 'warning' };
    case 'CHECK_SENSOR':
      return { label: 'Check sensor', tone: 'warning' };
    default:
      return { label: 'Unavailable', tone: 'neutral' };
  }
}

function sourceBadgeLabel(src: string): { label: string; tone: 'success' | 'info' | 'warning' | 'neutral' } {
  switch (src) {
    case 'MEASURED':
      return { label: 'Measured', tone: 'success' };
    case 'ESTIMATED':
      return { label: 'Estimated', tone: 'info' };
    case 'STALE':
      return { label: 'Stale', tone: 'warning' };
    default:
      return { label: 'Unavailable', tone: 'neutral' };
  }
}

function pumpModeLabel(mode: string | undefined): string {
  if (mode === 'AUTOMATIC') return 'Automatic';
  if (mode === 'MANUAL') return 'Manual';
  return 'Off';
}

function pumpStateBadge(state: string | undefined): { label: string; tone: 'success' | 'warning' | 'danger' | 'neutral' } {
  switch (state) {
    case 'RUNNING':
      return { label: 'Pump Running', tone: 'success' };
    case 'COOLDOWN':
      return { label: 'Cooling Down', tone: 'warning' };
    case 'STOPPED_PROTECTION':
      return { label: 'Stopped for Protection', tone: 'danger' };
    default:
      return { label: 'Pump Off', tone: 'neutral' };
  }
}

export function OverviewPage(): JSX.Element {
  const home = publicHome.value;
  const info = deviceInfo.value;
  const sensor = sensorStatus.value;
  const pump = pumpStatus.value;
  const cfg = deviceConfig.value;
  const safety = safetyStatus.value;
  const pred = predictionSummary.value;
  const conn = connectionStatus.value;
  const stale = isDataStale.value || conn === 'STALE_DATA';
  const loading = telemetryLoading.value;
  const err = telemetryError.value;
  const animEnabled = animationsActive.value;
  const userPaused = animationsPausedByUser.value;

  const primarySensor = home?.waterLevel.primarySensor ?? sensor?.primarySensor ?? 'FLOAT_SWITCH';
  const isFloat = primarySensor === 'FLOAT_SWITCH';
  const isReed = primarySensor === 'RESISTIVE_REED';

  const measuredLevelPct = isFloat
    ? null
    : (home?.waterLevel.waterLevelPct ?? (sensor?.measurementValid ? sensor.waterLevelPct : null));
  const advisoryFallbackActive = Boolean(
    !isFloat && measuredLevelPct === null && pred && pred.estimatedWaterLevelPct !== null && pred.confidenceLevel !== 'UNAVAILABLE',
  );
  const waterLevelPct = measuredLevelPct ?? (advisoryFallbackActive ? pred!.estimatedWaterLevelPct : null);
  const volumeLiters = isFloat
    ? null
    : (home?.waterLevel.waterVolumeLiters ?? (sensor?.measurementValid ? sensor.waterVolumeLiters : null));
  const capacityLiters = home?.waterLevel.tankCapacityLiters ?? cfg?.tank?.capacityLiters ?? null;
  const floatState = isFloat
    ? (home?.waterLevel.floatSwitchState ?? sensor?.floatSwitchState ?? 'UNKNOWN')
    : null;

  const sourceCls = stale
    ? 'STALE'
    : advisoryFallbackActive
      ? 'ESTIMATED'
      : (home?.waterLevel.sourceClassification ??
          (sensor?.measurementValid ? 'MEASURED' : 'UNAVAILABLE'));
  const sourceBadge = sourceBadgeLabel(sourceCls);

  const sensorBadge = sensorStatusLabel(
    home?.waterLevel.sensorStatus ??
      (sensor?.measurementValid && sensor.sensorHealth === 'HEALTHY' ? 'GOOD' : 'UNAVAILABLE'),
  );

  const pumpSimpleState =
    home?.pump.state ??
    (safety?.lockoutActive
      ? 'STOPPED_PROTECTION'
      : pump?.commandedRelayState === 'ON'
        ? 'RUNNING'
        : 'OFF');
  const pumpBadge = pumpStateBadge(pumpSimpleState);
  const opMode = home?.pump.operatingMode ?? pump?.operatingMode ?? 'OFF';

  const healthCategory =
    home?.health.category ?? (safety?.lockoutActive ? 'PUMP_STOPPED_PROTECTION' : 'NORMAL');
  const healthLabel =
    home?.health.label ??
    (healthCategory === 'PUMP_STOPPED_PROTECTION'
      ? 'Pump stopped for protection'
      : healthCategory === 'ATTENTION_REQUIRED'
        ? 'Attention required'
        : 'Normal');
  const warnings = home?.health.warnings ?? [];

  const estSec = home?.estimate.timeToTargetSec ?? (pump?.commandedRelayState === 'ON' ? pred?.estimatedTimeToFullSec ?? null : pred?.estimatedTimeToRefillSec ?? null);
  const estLabel = home?.estimate.targetLabel ?? (pump?.commandedRelayState === 'ON' ? 'Full' : 'Next refill');
  const todayRuntimeSec = home?.pump.todayRuntimeReliable ? home.pump.todayRuntimeSec : null;

  const tankHeadline = isFloat
    ? floatState === 'THRESHOLD_REACHED'
      ? 'Tank Full (Stop Level Reached)'
      : floatState === 'BELOW_THRESHOLD'
        ? 'Water Below Full Level'
        : 'Level Unavailable'
    : waterLevelPct !== null
      ? `${Math.round(waterLevelPct)}%`
      : 'Unavailable';

  return (
    <div class="space-y-5">
      {/* Header Row */}
      <div class="flex items-start justify-between gap-3 flex-wrap">
        <div>
          <h1 class="text-xl sm:text-2xl font-bold tracking-tight" style={{ color: 'var(--tv-text)' }}>
            {home?.deviceName ?? info?.deviceName ?? 'TankView'}
          </h1>
          <div class="mt-1.5 flex items-center gap-2 flex-wrap">
            <StatusIndicator
              tone={
                healthCategory === 'PUMP_STOPPED_PROTECTION'
                  ? 'danger'
                  : healthCategory === 'ATTENTION_REQUIRED'
                    ? 'warning'
                    : 'success'
              }
              label={healthLabel}
            />
            <StatusIndicator tone={sourceBadge.tone} label={sourceBadge.label} />
          </div>
        </div>

        <div class="flex items-center gap-2">
          <Button
            variant="secondary"
            size="sm"
            aria-label={userPaused ? 'Resume Animations' : 'Pause Animations'}
            onClick={toggleAnimationsPaused}
          >
            {userPaused ? <Play size={14} aria-hidden="true" /> : <Pause size={14} aria-hidden="true" />}
            <span>{userPaused ? 'Resume' : 'Pause'}</span>
          </Button>
          <Button
            variant="secondary"
            size="sm"
            loading={loading}
            onClick={() => void hydrateDashboardTelemetry(false)}
          >
            <RefreshCw size={14} aria-hidden="true" />
            Refresh
          </Button>
        </div>
      </div>

      {err && (
        <ErrorState
          title="Could not refresh status"
          message={err}
          onRetry={() => void hydrateDashboardTelemetry(true)}
        />
      )}

      {/* Non-blocking Guided Setup Prompt */}
      {home?.setupRecommended && (
        <Alert variant="info" title="Finish setting up TankView">
          <div class="flex flex-col sm:flex-row sm:items-center justify-between gap-3">
            <span>
              {home.factoryDefaultPasswordActive
                ? 'Set your personal administrator password and confirm your water sensor to enable automatic pumping.'
                : 'Confirm your water sensor and tank size to enable automatic pumping.'}
            </span>
            <Button variant="primary" size="sm" onClick={() => navigate('/wizard')}>
              <Wand2 size={14} aria-hidden="true" />
              Start Setup Wizard
            </Button>
          </div>
        </Alert>
      )}

      {/* User-Facing Plain-English Warnings (Prioritized Protection Stops First) */}
      {warnings.map((w, idx) => (
        <Alert
          key={`${w.title}-${idx}`}
          variant={w.isProtectionStop ? 'danger' : 'warning'}
          title={w.title}
        >
          <p>{w.message}</p>
          <p class="mt-1 text-xs font-medium">{w.action}</p>
        </Alert>
      ))}

      {loading && !home && !sensor ? (
        <div class="grid grid-cols-1 md:grid-cols-12 gap-5">
          <Skeleton className="md:col-span-5" height="19rem" />
          <Skeleton className="md:col-span-7" height="19rem" />
        </div>
      ) : (
        <div class="grid grid-cols-1 md:grid-cols-12 gap-5">
          {/* Primary Water Tank Card */}
          <Card
            className="md:col-span-5"
            title="Water Level"
            subtitle={formatSensorType(primarySensor)}
            headerRight={<StatusIndicator tone={sensorBadge.tone} label={sensorBadge.label} />}
          >
            <div class="space-y-3">
              <AnimatedTank
                geometry={cfg?.tank?.geometry ?? 'VERTICAL_CYLINDER'}
                depthPct={waterLevelPct}
                volumePct={isFloat ? null : (sensor?.waterVolumePct ?? waterLevelPct)}
                volumeLiters={volumeLiters}
                capacityLiters={capacityLiters}
                depthMeters={isFloat ? null : (sensor?.waterDepthMeters ?? null)}
                tankHeightMeters={cfg?.tank?.heightMeters ?? null}
                minPct={
                  isFloat
                    ? null
                    : advisoryFallbackActive
                      ? (pred?.estimatedLevelLowerPct ?? null)
                      : (sensor?.minPossibleLevelPct ?? null)
                }
                maxPct={
                  isFloat
                    ? null
                    : advisoryFallbackActive
                      ? (pred?.estimatedLevelUpperPct ?? null)
                      : (sensor?.maxPossibleLevelPct ?? null)
                }
                source={sourceCls === 'STALE' ? 'MEASURED' : sourceCls === 'UNAVAILABLE' ? 'UNKNOWN' : sourceCls}
                isFloatOnly={isFloat}
                floatSwitchState={floatState}
                connectionStatus={conn}
                sensorFaulty={!advisoryFallbackActive && (sensorBadge.tone === 'warning' || sensorBadge.tone === 'neutral')}
                stale={stale}
                inletActive={pumpSimpleState === 'RUNNING'}
                animationsEnabled={animEnabled}
              />

              <div class="text-center pt-1">
                <div class="text-2xl font-bold" style={{ color: 'var(--tv-text)' }}>
                  {tankHeadline}
                </div>
                {advisoryFallbackActive && (
                  <div class="text-xs font-medium mt-0.5" style={{ color: 'var(--tv-info-text)' }}>
                    Advisory Estimate (sensor reading unavailable)
                  </div>
                )}
                {isReed && sensor?.minPossibleLevelPct != null && sensor?.maxPossibleLevelPct != null && (
                  <div class="text-xs font-medium mt-0.5" style={{ color: 'var(--tv-text-secondary)' }}>
                    Step {sensor.discreteStepId ?? '—'} / {sensor.reedStepCount ?? 5} · {Math.round(sensor.minPossibleLevelPct)}% – {Math.round(sensor.maxPossibleLevelPct)}%
                  </div>
                )}
                <div class="text-xs mt-0.5" style={{ color: 'var(--tv-text-muted)' }}>
                  {isFloat
                    ? 'Float switch detects high/low level only (no percentage)'
                    : volumeLiters !== null && capacityLiters !== null
                      ? `${Math.round(volumeLiters).toLocaleString()} L of ${Math.round(capacityLiters).toLocaleString()} L`
                      : capacityLiters !== null
                        ? `Tank capacity: ${Math.round(capacityLiters).toLocaleString()} L`
                        : 'Set tank capacity in Settings to view liters'}
                </div>
              </div>
            </div>
          </Card>

          {/* Domestic Summary Grid */}
          <div class="md:col-span-7 grid grid-cols-1 sm:grid-cols-2 gap-4 content-start">
            <Card
              title="Pump"
              headerRight={<Power size={18} style={{ color: 'var(--tv-primary)' }} aria-hidden="true" />}
            >
              <div class="space-y-2.5">
                <div>
                  <StatusIndicator tone={pumpBadge.tone} label={pumpBadge.label} />
                </div>
                <div class="text-sm" style={{ color: 'var(--tv-text-secondary)' }}>
                  Mode: <strong style={{ color: 'var(--tv-text)' }}>{pumpModeLabel(opMode)}</strong>
                </div>
                {home?.pump.running && (
                  <div class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>
                    Running for {formatDurationSec(home.pump.currentSessionSec)}
                  </div>
                )}
                <div class="pt-1">
                  <Button variant="secondary" size="sm" onClick={() => navigate('/pump')}>
                    Open Pump Control
                  </Button>
                </div>
              </div>
            </Card>

            <Card
              title="Water Volume"
              headerRight={<Droplets size={18} style={{ color: 'var(--tv-primary)' }} aria-hidden="true" />}
            >
              <div class="space-y-1.5">
                <div class="text-2xl font-bold" style={{ color: 'var(--tv-text)' }}>
                  {isFloat
                    ? 'Not measured'
                    : volumeLiters !== null
                      ? `${Math.round(volumeLiters).toLocaleString()} L`
                      : 'Unavailable'}
                </div>
                <div class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>
                  {capacityLiters !== null
                    ? `Tank capacity: ${Math.round(capacityLiters).toLocaleString()} L`
                    : 'Tank capacity not set yet'}
                </div>
                {isFloat && (
                  <div class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>
                    Upgrade to a reed or pressure sensor for exact volume.
                  </div>
                )}
              </div>
            </Card>

            <Card
              title="Estimated Time"
              headerRight={<Sparkles size={18} style={{ color: 'var(--tv-primary)' }} aria-hidden="true" />}
            >
              <div class="space-y-1.5">
                {estSec !== null ? (
                  <>
                    <div class="text-2xl font-bold" style={{ color: 'var(--tv-text)' }}>
                      ~{formatDurationSec(Math.round(estSec))}
                    </div>
                    <div class="flex items-center gap-2 text-xs" style={{ color: 'var(--tv-text-muted)' }}>
                      <StatusIndicator tone="info" label="Estimated" />
                      <span>to {estLabel}</span>
                    </div>
                  </>
                ) : (
                  <>
                    <div class="text-lg font-semibold" style={{ color: 'var(--tv-text-muted)' }}>
                      Unavailable
                    </div>
                    <div class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>
                      TankView automatically learns fill time after a few normal cycles.
                    </div>
                  </>
                )}
              </div>
            </Card>

            <Card
              title="Today's Pumping"
              headerRight={<Clock size={18} style={{ color: 'var(--tv-primary)' }} aria-hidden="true" />}
            >
              <div class="space-y-1.5">
                <div class="text-2xl font-bold" style={{ color: 'var(--tv-text)' }}>
                  {todayRuntimeSec !== null ? formatDurationSec(todayRuntimeSec) : 'Unavailable'}
                </div>
                <div class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>
                  {todayRuntimeSec !== null
                    ? 'Total commanded pump run time today'
                    : 'Reliable daily total requires synced clock'}
                </div>
              </div>
            </Card>

            <Card
              className="sm:col-span-2"
              title="System Health"
              headerRight={<Gauge size={18} style={{ color: 'var(--tv-primary)' }} aria-hidden="true" />}
            >
              <div class="flex items-center justify-between gap-3 flex-wrap">
                <div>
                  <div class="text-sm font-semibold" style={{ color: 'var(--tv-text)' }}>
                    {home?.health.headline ?? healthLabel}
                  </div>
                  <div class="text-xs mt-0.5" style={{ color: 'var(--tv-text-muted)' }}>
                    {home?.health.recommendedAction ?? 'Everything is working normally.'}
                  </div>
                </div>
                <StatusIndicator tone={sensorBadge.tone} label={`${formatSensorType(primarySensor)} · ${sensorBadge.label}`} />
              </div>
            </Card>
          </div>
        </div>
      )}
    </div>
  );
}

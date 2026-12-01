import type { JSX } from 'preact';
import { Pause, Play, RefreshCw } from 'lucide-preact';
import {
  chartEvents,
  floatTransitions,
  liveLevelSamples,
} from '../stores/chartStore';
import { connectionStatus, dataAgeMs, isDataStale } from '../stores/connectionStore';
import { deviceInfo } from '../stores/deviceStore';
import {
  animationsActive,
  animationsPausedByUser,
  toggleAnimationsPaused,
} from '../stores/monitoringUiStore';
import { timeFormat } from '../stores/preferencesStore';
import {
  activeCalibration,
  activeFaults,
  deviceConfig,
  lastTrustedSensor,
  predictionSummary,
  pumpConfig,
  pumpStatus,
  safetyCapabilities,
  safetyStatus,
  sensorStatus,
  systemTime,
  telemetryError,
  telemetryLoading,
} from '../stores/telemetryStore';
import { hydrateDashboardTelemetry } from '../services/telemetryService';
import { formatClientTimeMs, formatDurationSec } from '../utils/format';
import { Button, Card, ErrorState, PageHeader, Skeleton } from '../components/ui';
import { AnimatedTank } from '../components/tank/AnimatedTank';
import {
  FloatSwitchVisualization,
  PredictiveTankVisualization,
  PressureSensorVisualization,
  ReedSensorVisualization,
} from '../components/tank/SensorVisualizations';
import {
  FillingProgress,
  PumpRuntimeCard,
  PumpVisualization,
  WaterFlowPipe,
  WaterMetrics,
} from '../components/monitoring/PumpAndFlow';
import { PredictiveSummaryCard } from '../components/prediction/PredictionWidgets';
import { FloatTransitionTimeline, LiveWaterLevelChart } from '../components/charts/LiveCharts';
import { PumpControlPanel } from '../components/controls/PumpControls';
import { FaultAlertBanner, SafetySummary, StaleDataIndicator } from '../components/safety/SafetyWidgets';

export function OverviewPage(): JSX.Element {
  const info = deviceInfo.value;
  const sensor = sensorStatus.value;
  const lastTrusted = lastTrustedSensor.value;
  const pump = pumpStatus.value;
  const pConfig = pumpConfig.value;
  const cfg = deviceConfig.value;
  const cal = activeCalibration.value;
  const safety = safetyStatus.value;
  const safetyCaps = safetyCapabilities.value;
  const faults = activeFaults.value;
  const pred = predictionSummary.value;
  const sTime = systemTime.value;
  const conn = connectionStatus.value;
  const ageMs = dataAgeMs.value;
  const stale = isDataStale.value || conn === 'STALE_DATA';
  const loading = telemetryLoading.value;
  const err = telemetryError.value;
  const animEnabled = animationsActive.value;
  const userPaused = animationsPausedByUser.value;

  const activeSourceType = sensor?.activeMeasurementSource ?? sensor?.primarySensor ?? 'NONE';
  const isFloatActive = activeSourceType === 'FLOAT_SWITCH';
  const isReedActive = activeSourceType === 'RESISTIVE_REED';
  const isPressureActive = activeSourceType === 'PRESSURE_HX710';

  const hasValidMeasured = Boolean(sensor && !isFloatActive && sensor.measurementValid && sensor.waterLevelPct !== null);
  const predSpread =
    pred && pred.estimatedLevelUpperPct !== null && pred.estimatedLevelLowerPct !== null
      ? pred.estimatedLevelUpperPct - pred.estimatedLevelLowerPct
      : null;
  const advisoryTrustworthy = Boolean(
    !hasValidMeasured &&
      !isFloatActive &&
      pred &&
      pred.estimatedWaterLevelPct !== null &&
      pred.confidenceLevel !== 'UNAVAILABLE' &&
      (predSpread === null || predSpread <= 45),
  );

  const tankDepthPct = hasValidMeasured
    ? (sensor!.waterDepthPct ?? sensor!.waterLevelPct)
    : advisoryTrustworthy
      ? pred!.estimatedWaterLevelPct
      : null;
  const tankMinPct = hasValidMeasured
    ? (sensor!.minPossibleLevelPct ??
      (sensor!.waterLevelPct !== null && sensor!.uncertaintyPct !== null
        ? Math.max(0, sensor!.waterLevelPct - sensor!.uncertaintyPct)
        : null))
    : advisoryTrustworthy
      ? pred!.estimatedLevelLowerPct
      : null;
  const tankMaxPct = hasValidMeasured
    ? (sensor!.maxPossibleLevelPct ??
      (sensor!.waterLevelPct !== null && sensor!.uncertaintyPct !== null
        ? Math.min(100, sensor!.waterLevelPct + sensor!.uncertaintyPct)
        : null))
    : advisoryTrustworthy
      ? pred!.estimatedLevelUpperPct
      : null;
  const tankSource = hasValidMeasured
    ? sensor!.sourceClassification
    : advisoryTrustworthy
      ? 'ESTIMATED'
      : 'UNKNOWN';

  const latestFloatTransition = floatTransitions.value[floatTransitions.value.length - 1];
  const lastTransitionText = latestFloatTransition
    ? `${latestFloatTransition.newReached ? 'High' : 'Below'} at ${formatClientTimeMs(latestFloatTransition.timeMs, timeFormat.value)}`
    : undefined;

  return (
    <div class="space-y-5">
      <PageHeader
        title="Live Monitoring Overview"
        description={
          info
            ? `${info.deviceName} (${info.deviceId}) · Uptime ${formatDurationSec(info.uptimeSec)}`
            : 'Real-time local monitoring of water tank, pump operation, predictions, and safety interlocks.'
        }
        badge={<StaleDataIndicator connectionStatus={conn} ageMs={ageMs} />}
        actions={
          <>
            {/* WCAG 2.2.2 Pause/Stop/Hide control (label toggles without aria-pressed) */}
            <Button variant="secondary" size="sm" onClick={toggleAnimationsPaused}>
              {userPaused ? (
                <>
                  <Play size={14} aria-hidden="true" />
                  Resume Animations
                </>
              ) : (
                <>
                  <Pause size={14} aria-hidden="true" />
                  Pause Animations
                </>
              )}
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
          </>
        }
      />

      {err && (
        <ErrorState
          title="Telemetry refresh failed"
          message={err}
          onRetry={() => void hydrateDashboardTelemetry(true)}
        />
      )}

      {/* Persistent real-time safety & fault alert banner */}
      <FaultAlertBanner safety={safety} faults={faults} />

      {loading && !sensor ? (
        <div class="grid grid-cols-1 lg:grid-cols-12 gap-5">
          <Skeleton className="lg:col-span-5" height="22rem" />
          <Skeleton className="lg:col-span-7" height="22rem" />
        </div>
      ) : (
        <>
          {/* Primary Real-Time Stage: Animated Tank + Pump/Flow + Sensor Panel */}
          <div class="grid grid-cols-1 lg:grid-cols-12 gap-5">
            <Card
              className="lg:col-span-5"
              title="Tank & Pump Live View"
              subtitle="Browser-rendered SVG synced to authoritative ESP32 telemetry"
            >
              <div class="space-y-4">
                <AnimatedTank
                  geometry={cfg?.tank?.geometry ?? 'VERTICAL_CYLINDER'}
                  depthPct={tankDepthPct}
                  volumePct={hasValidMeasured ? sensor?.waterVolumePct : null}
                  volumeLiters={hasValidMeasured ? sensor?.waterVolumeLiters : null}
                  capacityLiters={cfg?.tank?.capacityLiters ?? null}
                  depthMeters={hasValidMeasured ? sensor?.waterDepthMeters : null}
                  tankHeightMeters={cfg?.tank?.heightMeters ?? null}
                  minPct={tankMinPct}
                  maxPct={tankMaxPct}
                  source={tankSource}
                  isFloatOnly={isFloatActive}
                  floatSwitchState={sensor?.floatSwitchState ?? null}
                  connectionStatus={conn}
                  sensorFaulty={sensor?.sensorHealth === 'FAULTY' && !advisoryTrustworthy}
                  stale={stale}
                  inletActive={pump?.pumpState === 'RUNNING' && pump?.commandedRelayState === 'ON'}
                  animationsEnabled={animEnabled}
                />

                <div class="pt-3 border-t space-y-3" style={{ borderColor: 'var(--tv-border)' }}>
                  <WaterFlowPipe
                    pump={pump}
                    connectionStatus={conn}
                    faultActive={Boolean(safety?.lockoutActive || safety?.highestFaultSeverity === 'CRITICAL')}
                    animationsEnabled={animEnabled}
                  />
                  <PumpVisualization
                    pump={pump}
                    connectionStatus={conn}
                    animationsEnabled={animEnabled}
                  />
                </div>
              </div>
            </Card>

            <div class="lg:col-span-7 space-y-5">
              {sensor && isFloatActive ? (
                <FloatSwitchVisualization
                  sensor={sensor}
                  calibration={cal}
                  pump={pump}
                  prediction={pred}
                  lastTransitionText={lastTransitionText}
                />
              ) : sensor && isReedActive && sensor.measurementValid ? (
                <ReedSensorVisualization sensor={sensor} calibration={cal} />
              ) : sensor && isPressureActive && sensor.measurementValid ? (
                <PressureSensorVisualization sensor={sensor} />
              ) : (
                <PredictiveTankVisualization
                  sensor={sensor}
                  lastTrusted={lastTrusted}
                  prediction={pred}
                />
              )}

              <WaterMetrics sensor={sensor} config={cfg} prediction={pred} />
            </div>
          </div>

          {/* Pump Runtime, Filling Progress & Quick Controls */}
          <div class="grid grid-cols-1 lg:grid-cols-12 gap-5">
            <div class="lg:col-span-6 space-y-5">
              <PumpRuntimeCard pump={pump} safety={safety} animationsEnabled={animEnabled} />
              <FillingProgress sensor={sensor} pump={pump} config={cfg} prediction={pred} />
            </div>
            <div class="lg:col-span-6 space-y-5">
              <PumpControlPanel
                pump={pump}
                pumpConfig={pConfig}
                safety={safety}
                sensor={sensor}
                connectionStatus={conn}
              />
              <SafetySummary safety={safety} capabilities={safetyCaps} />
            </div>
          </div>

          {/* Predictive Summary & Live Water-Level Trend / Float Transition Timeline */}
          <div class="grid grid-cols-1 lg:grid-cols-12 gap-5">
            <div class="lg:col-span-6">
              <PredictiveSummaryCard prediction={pred} systemTime={sTime} />
            </div>
            <div class="lg:col-span-6">
              {isFloatActive ? (
                <FloatTransitionTimeline transitions={floatTransitions.value} />
              ) : (
                <LiveWaterLevelChart
                  samples={liveLevelSamples.value}
                  events={chartEvents.value}
                  isReed={isReedActive}
                />
              )}
            </div>
          </div>
        </>
      )}
    </div>
  );
}

import type { JSX } from 'preact';
import { chartEvents, floatTransitions, liveLevelSamples } from '../stores/chartStore';
import { connectionStatus, isDataStale } from '../stores/connectionStore';
import { animationsActive } from '../stores/monitoringUiStore';
import {
  activeCalibration,
  deviceConfig,
  lastTrustedSensor,
  predictionSummary,
  pumpStatus,
  sensorStatus,
} from '../stores/telemetryStore';
import { Card, PageHeader } from '../components/ui';
import { AnimatedTank } from '../components/tank/AnimatedTank';
import {
  FloatSwitchVisualization,
  PredictiveTankVisualization,
  PressureSensorVisualization,
  ReedSensorVisualization,
} from '../components/tank/SensorVisualizations';
import { WaterMetrics } from '../components/monitoring/PumpAndFlow';
import { FloatTransitionTimeline, LiveWaterLevelChart } from '../components/charts/LiveCharts';

export function MonitoringPage(): JSX.Element {
  const sensor = sensorStatus.value;
  const lastTrusted = lastTrustedSensor.value;
  const pump = pumpStatus.value;
  const cfg = deviceConfig.value;
  const cal = activeCalibration.value;
  const pred = predictionSummary.value;
  const conn = connectionStatus.value;
  const animEnabled = animationsActive.value;

  const activeType = sensor?.activeMeasurementSource ?? sensor?.primarySensor ?? 'NONE';
  const isFloat = activeType === 'FLOAT_SWITCH';
  const isReed = activeType === 'RESISTIVE_REED';
  const isPressure = activeType === 'PRESSURE_HX710';
  const validMeasured = Boolean(sensor && !isFloat && sensor.measurementValid && sensor.waterLevelPct !== null);

  return (
    <div class="space-y-5">
      <PageHeader
        title="Live Tank & Sensor Monitoring"
        description="Detailed live vessel visualization, sensor diagnostics, and real-time trend stream."
      />

      <div class="grid grid-cols-1 lg:grid-cols-12 gap-5">
        <Card className="lg:col-span-5" title="Animated Vessel State">
          <AnimatedTank
            geometry={cfg?.tank?.geometry ?? 'VERTICAL_CYLINDER'}
            depthPct={validMeasured ? (sensor!.waterDepthPct ?? sensor!.waterLevelPct) : (pred?.estimatedWaterLevelPct ?? null)}
            volumePct={validMeasured ? sensor?.waterVolumePct : null}
            volumeLiters={validMeasured ? sensor?.waterVolumeLiters : null}
            capacityLiters={cfg?.tank?.capacityLiters ?? null}
            depthMeters={validMeasured ? sensor?.waterDepthMeters : null}
            tankHeightMeters={cfg?.tank?.heightMeters ?? null}
            minPct={validMeasured ? (sensor?.minPossibleLevelPct ?? null) : (pred?.estimatedLevelLowerPct ?? null)}
            maxPct={validMeasured ? (sensor?.maxPossibleLevelPct ?? null) : (pred?.estimatedLevelUpperPct ?? null)}
            source={validMeasured ? sensor!.sourceClassification : (pred?.estimatedWaterLevelPct !== null ? 'ESTIMATED' : 'UNKNOWN')}
            isFloatOnly={isFloat}
            floatSwitchState={sensor?.floatSwitchState ?? null}
            connectionStatus={conn}
            sensorFaulty={sensor?.sensorHealth === 'FAULTY'}
            stale={isDataStale.value}
            inletActive={pump?.pumpState === 'RUNNING'}
            animationsEnabled={animEnabled}
          />
        </Card>

        <div class="lg:col-span-7 space-y-5">
          {sensor && isFloat ? (
            <FloatSwitchVisualization sensor={sensor} calibration={cal} pump={pump} prediction={pred} />
          ) : sensor && isReed && sensor.measurementValid ? (
            <ReedSensorVisualization sensor={sensor} calibration={cal} />
          ) : sensor && isPressure && sensor.measurementValid ? (
            <PressureSensorVisualization sensor={sensor} />
          ) : (
            <PredictiveTankVisualization sensor={sensor} lastTrusted={lastTrusted} prediction={pred} />
          )}

          <WaterMetrics sensor={sensor} config={cfg} prediction={pred} />
        </div>
      </div>

      {isFloat ? (
        <FloatTransitionTimeline transitions={floatTransitions.value} />
      ) : (
        <LiveWaterLevelChart samples={liveLevelSamples.value} events={chartEvents.value} isReed={isReed} />
      )}
    </div>
  );
}

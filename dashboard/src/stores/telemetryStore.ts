import { signal } from '@preact/signals';
import type {
  CalibrationSensorSummary,
  DeviceConfigResponse,
  FaultSummaryItem,
  NetworkStatusData,
  PredictionSummaryData,
  PumpConfigResponse,
  PumpStatusData,
  SafetyCapabilitiesData,
  SafetyStatusData,
  SensorStatusData,
  StatisticsSummaryData,
  SystemHealthData,
  SystemStorageData,
  SystemTasksData,
  SystemTimeData,
  WsEnvelope,
} from '../types/telemetry';
import {
  appendFloatTransition,
  appendLiveLevelSample,
  ensureChartCompatibility,
  recordChartEvent,
  resetChartBuffers,
} from './chartStore';
import { markDataFresh } from './connectionStore';
import { configRevision } from './deviceStore';
import { pushToast } from './toastStore';

export const sensorStatus = signal<SensorStatusData | null>(null);
export const lastTrustedSensor = signal<SensorStatusData | null>(null);
export const pumpStatus = signal<PumpStatusData | null>(null);
export const pumpConfig = signal<PumpConfigResponse | null>(null);
export const deviceConfig = signal<DeviceConfigResponse | null>(null);
export const activeCalibration = signal<CalibrationSensorSummary | null>(null);
export const systemTime = signal<SystemTimeData | null>(null);
export const safetyStatus = signal<SafetyStatusData | null>(null);
export const safetyCapabilities = signal<SafetyCapabilitiesData | null>(null);
export const activeFaults = signal<FaultSummaryItem[]>([]);
export const predictionSummary = signal<PredictionSummaryData | null>(null);
export const networkStatus = signal<NetworkStatusData | null>(null);
export const systemHealth = signal<SystemHealthData | null>(null);
export const systemTasks = signal<SystemTasksData | null>(null);
export const storageStatus = signal<SystemStorageData | null>(null);
export const statisticsSummary = signal<StatisticsSummaryData | null>(null);

export const telemetryBootId = signal<string | null>(null);
export const telemetrySequence = signal<number>(0);
export const snapshotRevision = signal<number>(0);
export const telemetryLoading = signal<boolean>(false);
export const telemetryError = signal<string | null>(null);

const notifiedFaultKeys = new Set<string>();

export interface WsApplyResult {
  applied: boolean;
  requiresResync: boolean;
  reason?: 'BOOT_ID_CHANGED' | 'SEQUENCE_GAP' | 'CONFIG_CHANGED' | 'SENSOR_SELECTION_CHANGED';
}

export function updateSensorSnapshot(next: SensorStatusData, seq = 0, sampleTimeMs = Date.now(), forceGap = false): void {
  const prev = sensorStatus.value;
  sensorStatus.value = next;

  if (next.measurementValid && next.sourceClassification === 'MEASURED') {
    lastTrustedSensor.value = next;
  }

  ensureChartCompatibility({
    bootId: telemetryBootId.value,
    configRevision: configRevision.value,
    calibrationRevision: next.calibrationRevision ?? activeCalibration.value?.calibrationRevision,
    sensorType: next.primarySensor,
  });

  if (prev && prev.primarySensor !== next.primarySensor) {
    recordChartEvent('SENSOR_CHANGE', `Sensor -> ${next.primarySensor}`, sampleTimeMs);
  }

  if (next.primarySensor === 'FLOAT_SWITCH') {
    if (
      prev &&
      prev.primarySensor === 'FLOAT_SWITCH' &&
      prev.floatSwitchState !== next.floatSwitchState &&
      next.floatSwitchState &&
      next.floatSwitchState !== 'UNKNOWN'
    ) {
      appendFloatTransition({
        id: `ws-ft-${seq}-${sampleTimeMs}`,
        sequence: seq,
        timeMs: sampleTimeMs,
        previousReached: prev.floatSwitchState === 'THRESHOLD_REACHED',
        newReached: next.floatSwitchState === 'THRESHOLD_REACHED',
        commandedPumpOn: pumpStatus.value?.commandedRelayState === 'ON',
      });
    }
    return;
  }

  const levelPct = next.measurementValid
    ? next.waterLevelPct
    : next.sourceClassification === 'ESTIMATED'
      ? (predictionSummary.value?.estimatedWaterLevelPct ?? null)
      : null;

  const minPct =
    next.minPossibleLevelPct ??
    (next.measurementValid && next.waterLevelPct !== null && next.uncertaintyPct !== null
      ? Math.max(0, next.waterLevelPct - next.uncertaintyPct)
      : (predictionSummary.value?.estimatedLevelLowerPct ?? null));
  const maxPct =
    next.maxPossibleLevelPct ??
    (next.measurementValid && next.waterLevelPct !== null && next.uncertaintyPct !== null
      ? Math.min(100, next.waterLevelPct + next.uncertaintyPct)
      : (predictionSummary.value?.estimatedLevelUpperPct ?? null));

  appendLiveLevelSample(
    {
      id: `ws-lvl-${seq || sampleTimeMs}`,
      sequence: seq,
      timeMs: sampleTimeMs,
      levelPct,
      minPct,
      maxPct,
      source: next.sourceClassification,
      discrete: next.primarySensor === 'RESISTIVE_REED',
    },
    forceGap,
  );
}

export function applyWsEnvelope(frame: WsEnvelope): WsApplyResult {
  let result: WsApplyResult = { applied: true, requiresResync: false };
  let bootChanged = false;
  let seqGap = false;

  if (frame.bootId) {
    if (telemetryBootId.value !== null && telemetryBootId.value !== frame.bootId) {
      bootChanged = true;
      telemetryBootId.value = frame.bootId;
      telemetrySequence.value = frame.sequence;
      resetChartBuffers();
      notifiedFaultKeys.clear();
      result = { applied: true, requiresResync: true, reason: 'BOOT_ID_CHANGED' };
    } else {
      telemetryBootId.value = frame.bootId;
    }
  }

  // Reject duplicate or out-of-order frames for the same bootId
  if (!bootChanged && telemetrySequence.value > 0 && frame.sequence <= telemetrySequence.value) {
    return { applied: false, requiresResync: false };
  }

  if (!bootChanged && telemetrySequence.value > 0 && frame.sequence > telemetrySequence.value + 1) {
    seqGap = true;
    result = { applied: true, requiresResync: true, reason: 'SEQUENCE_GAP' };
  }

  telemetrySequence.value = frame.sequence;

  const sampleTimeMs = frame.timestamp ? frame.timestamp * 1000 : Date.now();
  const data = frame.data as unknown;

  switch (frame.topic) {
    case 'sensor.measurement':
    case 'sensor.health':
      updateSensorSnapshot(data as SensorStatusData, frame.sequence, sampleTimeMs, seqGap);
      break;
    case 'sensor.selection':
      updateSensorSnapshot(data as SensorStatusData, frame.sequence, sampleTimeMs, true);
      result = { applied: true, requiresResync: true, reason: 'SENSOR_SELECTION_CHANGED' };
      break;
    case 'pump.status':
    case 'pump.session': {
      const prevPump = pumpStatus.value;
      const nextPump = data as PumpStatusData;
      pumpStatus.value = nextPump;
      if (prevPump && prevPump.pumpState !== nextPump.pumpState) {
        if (nextPump.pumpState === 'RUNNING') {
          recordChartEvent('PUMP_START', 'Pump Running', sampleTimeMs);
        } else if (prevPump.pumpState === 'RUNNING') {
          recordChartEvent('PUMP_STOP', `Pump ${nextPump.pumpState}`, sampleTimeMs);
        }
      }
      break;
    }
    case 'safety.status':
      safetyStatus.value = data as SafetyStatusData;
      break;
    case 'fault.active':
    case 'fault.event': {
      const payload = data as { active?: FaultSummaryItem[]; faults?: FaultSummaryItem[]; fault?: FaultSummaryItem };
      const list = Array.isArray(payload.active)
        ? payload.active
        : Array.isArray(payload.faults)
          ? payload.faults
          : payload.fault
            ? [payload.fault]
            : null;
      if (list) {
        activeFaults.value = list;
        for (const f of list) {
          const dedupKey = `${f.faultId}-${f.code}-${f.active}`;
          if (f.active && !notifiedFaultKeys.has(dedupKey)) {
            notifiedFaultKeys.add(dedupKey);
            recordChartEvent('FAULT', f.code, sampleTimeMs);
            const variant =
              f.severity === 'CRITICAL' || f.severity === 'HIGH'
                ? 'danger'
                : f.severity === 'WARNING'
                  ? 'warning'
                  : 'info';
            pushToast(`Fault: ${f.code}`, variant, f.correctiveAction, f.severity === 'CRITICAL' ? 8000 : 5000);
          }
        }
      }
      break;
    }
    case 'prediction.status':
    case 'prediction.estimate': {
      const pred = data as PredictionSummaryData;
      predictionSummary.value = pred;
      const curSensor = sensorStatus.value;
      if (
        curSensor &&
        curSensor.primarySensor !== 'FLOAT_SWITCH' &&
        !curSensor.measurementValid &&
        pred.estimatedWaterLevelPct !== null
      ) {
        appendLiveLevelSample(
          {
            id: `ws-est-${frame.sequence}`,
            sequence: frame.sequence,
            timeMs: sampleTimeMs,
            levelPct: pred.estimatedWaterLevelPct,
            minPct: pred.estimatedLevelLowerPct,
            maxPct: pred.estimatedLevelUpperPct,
            source: 'ESTIMATED',
            discrete: false,
          },
          seqGap,
        );
      }
      break;
    }
    case 'network.status':
      networkStatus.value = data as NetworkStatusData;
      break;
    case 'storage.status':
      storageStatus.value = data as SystemStorageData;
      break;
    case 'system.health':
      systemHealth.value = data as SystemHealthData;
      break;
    case 'configuration.changed':
      result = { applied: true, requiresResync: true, reason: 'CONFIG_CHANGED' };
      break;
    default:
      break;
  }

  snapshotRevision.value += 1;
  markDataFresh();
  return result;
}

export function resetTelemetryStore(): void {
  sensorStatus.value = null;
  lastTrustedSensor.value = null;
  pumpStatus.value = null;
  pumpConfig.value = null;
  deviceConfig.value = null;
  activeCalibration.value = null;
  systemTime.value = null;
  safetyStatus.value = null;
  safetyCapabilities.value = null;
  activeFaults.value = [];
  predictionSummary.value = null;
  networkStatus.value = null;
  systemHealth.value = null;
  systemTasks.value = null;
  storageStatus.value = null;
  statisticsSummary.value = null;
  telemetryBootId.value = null;
  telemetrySequence.value = 0;
  snapshotRevision.value = 0;
  telemetryLoading.value = false;
  telemetryError.value = null;
  notifiedFaultKeys.clear();
  resetChartBuffers();
}

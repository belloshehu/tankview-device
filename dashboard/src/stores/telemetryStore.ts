import { signal } from '@preact/signals';
import type {
  CalibrationSensorSummary,
  DeviceConfigResponse,
  FaultSummaryItem,
  FloatSwitchState,
  MeasurementSource,
  NetworkStatusData,
  PredictionSummaryData,
  PublicHomeData,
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
import type { SensorType } from '../types/api';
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
export const publicHome = signal<PublicHomeData | null>(null);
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
  const data = frame.data as Record<string, unknown>;

  switch (frame.topic) {
    case 'sensor.measurement':
    case 'sensor.health':
    case 'sensor.selection': {
      // ESP32 firmware emits compact WS deltas ({ sensorType, valid, waterLevelPct, highLevelActive })
      // while dev mock / REST emit full SensorStatusData objects. Merge deltas safely without
      // clobbering REST-hydrated fields like sourceClassification or sensorHealth.
      let mergedSensor: SensorStatusData;
      if (typeof data.primarySensor === 'string' && typeof data.sourceClassification === 'string') {
        mergedSensor = data as unknown as SensorStatusData;
      } else {
        const prev = sensorStatus.value;
        const activeType = (
          typeof data.sensorType === 'string'
            ? data.sensorType
            : (prev?.activeMeasurementSource ?? prev?.primarySensor ?? 'NONE')
        ) as SensorType;
        const valid =
          typeof data.valid === 'boolean'
            ? data.valid
            : (prev?.measurementValid ?? false);
        const levelPct =
          typeof data.waterLevelPct === 'number'
            ? data.waterLevelPct
            : data.waterLevelPct === null
              ? null
              : (prev?.waterLevelPct ?? null);
        let floatState: FloatSwitchState | null = prev?.floatSwitchState ?? null;
        if (typeof data.highLevelActive === 'boolean') {
          floatState = valid
            ? data.highLevelActive
              ? 'THRESHOLD_REACHED'
              : 'BELOW_THRESHOLD'
            : 'UNKNOWN';
        }
        const sourceClass: MeasurementSource = valid
          ? 'MEASURED'
          : (prev?.sourceClassification ?? 'UNKNOWN');

        mergedSensor = {
          primarySensor: prev?.primarySensor ?? activeType,
          secondarySensor: prev?.secondarySensor ?? 'NONE',
          activeMeasurementSource: activeType,
          sensorHealth: prev?.sensorHealth ?? (valid ? 'HEALTHY' : 'UNAVAILABLE'),
          measurementValid: valid,
          calibrationStatus: prev?.calibrationStatus ?? 'UNKNOWN',
          calibrationRevision: prev?.calibrationRevision,
          sourceClassification: sourceClass,
          waterDepthMeters: prev?.waterDepthMeters ?? null,
          waterDepthPct: prev?.waterDepthPct ?? null,
          waterLevelPct: levelPct,
          waterVolumeLiters: prev?.waterVolumeLiters ?? null,
          waterVolumePct: prev?.waterVolumePct ?? null,
          minPossibleLevelPct: prev?.minPossibleLevelPct ?? null,
          maxPossibleLevelPct: prev?.maxPossibleLevelPct ?? null,
          uncertaintyPct: prev?.uncertaintyPct ?? null,
          discreteStepId: prev?.discreteStepId ?? null,
          floatSwitchState: floatState,
          reedStepCount: prev?.reedStepCount,
          floatControlMode: prev?.floatControlMode,
          floatRole: prev?.floatRole,
          installationVerified: prev?.installationVerified,
          measurementAgeMs: 0,
        };
      }
      updateSensorSnapshot(
        mergedSensor,
        frame.sequence,
        sampleTimeMs,
        frame.topic === 'sensor.selection' ? true : seqGap,
      );
      if (frame.topic === 'sensor.selection') {
        result = { applied: true, requiresResync: true, reason: 'SENSOR_SELECTION_CHANGED' };
      }
      break;
    }
    case 'pump.status':
    case 'pump.session': {
      const prevPump = pumpStatus.value;
      const nextPump: PumpStatusData =
        typeof data.pumpState === 'string' && typeof data.operatingMode === 'string'
          ? (data as unknown as PumpStatusData)
          : {
              pumpState: (
                typeof data.pumpState === 'string'
                  ? data.pumpState
                  : typeof data.state === 'string'
                    ? data.state
                    : (prevPump?.pumpState ?? 'OFF')
              ) as PumpStatusData['pumpState'],
              commandedRelayState: (
                typeof data.commandedRelayState === 'string'
                  ? data.commandedRelayState
                  : (prevPump?.commandedRelayState ?? 'OFF')
              ) as PumpStatusData['commandedRelayState'],
              verifiedPhysicalPumpState: (
                typeof data.verifiedPhysicalPumpState === 'string'
                  ? data.verifiedPhysicalPumpState
                  : typeof data.verifiedPumpState === 'string'
                    ? data.verifiedPumpState
                    : (prevPump?.verifiedPhysicalPumpState ?? 'UNKNOWN')
              ) as PumpStatusData['verifiedPhysicalPumpState'],
              operatingMode: prevPump?.operatingMode ?? 'OFF',
              currentSessionDurationSec:
                typeof data.currentSessionDurationSec === 'number'
                  ? data.currentSessionDurationSec
                  : typeof data.runtimeSec === 'number'
                    ? data.runtimeSec
                    : (prevPump?.currentSessionDurationSec ?? 0),
              remainingPermittedRuntimeSec: prevPump?.remainingPermittedRuntimeSec ?? 0,
              cooldownRemainingSec: prevPump?.cooldownRemainingSec ?? 0,
              startAuthorized: prevPump?.startAuthorized ?? false,
              physicalActivationPermitted: prevPump?.physicalActivationPermitted ?? false,
              lastSafetyRejection: prevPump?.lastSafetyRejection ?? 'NONE',
              estimatedRemainingFillSec: prevPump?.estimatedRemainingFillSec ?? null,
            };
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
    case 'safety.status': {
      const prevSafety = safetyStatus.value;
      safetyStatus.value =
        typeof data.startAuthorized === 'boolean' && typeof data.highestFaultSeverity === 'string'
          ? (data as unknown as SafetyStatusData)
          : {
              safetyState: (
                typeof data.safetyState === 'string'
                  ? data.safetyState
                  : (prevSafety?.safetyState ?? 'NORMAL')
              ) as SafetyStatusData['safetyState'],
              startAuthorized: prevSafety?.startAuthorized ?? false,
              continueRunningAuthorized: prevSafety?.continueRunningAuthorized ?? false,
              activeFaultCount:
                typeof data.activeFaultCount === 'number'
                  ? data.activeFaultCount
                  : (prevSafety?.activeFaultCount ?? 0),
              highestFaultSeverity: prevSafety?.highestFaultSeverity ?? 'NONE',
              lockoutActive:
                typeof data.lockoutActive === 'boolean'
                  ? data.lockoutActive
                  : (prevSafety?.lockoutActive ?? false),
              recoveryEligible: prevSafety?.recoveryEligible ?? false,
              maxPermittedRuntimeSec: prevSafety?.maxPermittedRuntimeSec ?? 0,
              restartRestrictionRemainingSec: prevSafety?.restartRestrictionRemainingSec ?? 0,
              rejectionReason: prevSafety?.rejectionReason ?? 'NONE',
              requiredCorrectiveAction: prevSafety?.requiredCorrectiveAction ?? 'NONE',
            };
      break;
    }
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
      const prevPred = predictionSummary.value;
      const pred: PredictionSummaryData =
        typeof data.overallState === 'string' && typeof data.confidenceLevel === 'string'
          ? (data as unknown as PredictionSummaryData)
          : {
              view: prevPred?.view ?? 'summary',
              overallState: prevPred?.overallState ?? 'UNTRAINED',
              learningSampleCount:
                typeof data.learningSampleCount === 'number'
                  ? data.learningSampleCount
                  : typeof data.samples === 'number'
                    ? data.samples
                    : (prevPred?.learningSampleCount ?? 0),
              minRequiredSamples: prevPred?.minRequiredSamples ?? 5,
              modelRevision: prevPred?.modelRevision ?? 0,
              predictiveOperationAvailable: prevPred?.predictiveOperationAvailable ?? false,
              physicalPredictivePumpingEnabled:
                typeof data.physicalPredictivePumpingEnabled === 'boolean'
                  ? data.physicalPredictivePumpingEnabled
                  : typeof data.physicalPredictiveEnabled === 'boolean'
                    ? data.physicalPredictiveEnabled
                    : (prevPred?.physicalPredictivePumpingEnabled ?? false),
              expectedFillingDurationSec: prevPred?.expectedFillingDurationSec ?? null,
              estimatedNetFillRateLpm: prevPred?.estimatedNetFillRateLpm ?? null,
              estimatedNetDepletionLph: prevPred?.estimatedNetDepletionLph ?? null,
              estimatedWaterLevelPct: prevPred?.estimatedWaterLevelPct ?? null,
              estimatedLevelLowerPct: prevPred?.estimatedLevelLowerPct ?? null,
              estimatedLevelUpperPct: prevPred?.estimatedLevelUpperPct ?? null,
              estimatedTimeToFullSec: prevPred?.estimatedTimeToFullSec ?? null,
              estimatedTimeToRefillSec: prevPred?.estimatedTimeToRefillSec ?? null,
              confidenceLevel: prevPred?.confidenceLevel ?? 'UNAVAILABLE',
              confidenceScorePct: prevPred?.confidenceScorePct ?? 0,
              estimateAgeSec: prevPred?.estimateAgeSec ?? 0,
            };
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
    case 'network.status': {
      const prevNet = networkStatus.value;
      networkStatus.value =
        typeof data.networkState === 'string' && typeof data.staIp === 'string'
          ? (data as unknown as NetworkStatusData)
          : {
              operatingMode: prevNet?.operatingMode ?? 'STA',
              networkState:
                typeof data.networkState === 'string'
                  ? data.networkState
                  : typeof data.state === 'string'
                    ? data.state
                    : (prevNet?.networkState ?? 'UNKNOWN'),
              availability:
                typeof data.availability === 'string'
                  ? data.availability
                  : (prevNet?.availability ?? 'NO_LINK'),
              connectedSsid: prevNet?.connectedSsid ?? '',
              staIp: prevNet?.staIp ?? '0.0.0.0',
              apIp: prevNet?.apIp ?? '0.0.0.0',
              hostname: prevNet?.hostname ?? '',
              rssiDbm: typeof data.rssiDbm === 'number' ? data.rssiDbm : (prevNet?.rssiDbm ?? -127),
              connectionDurationSec: prevNet?.connectionDurationSec ?? 0,
              reconnectionCount: prevNet?.reconnectionCount ?? 0,
              mdnsActive: prevNet?.mdnsActive ?? false,
              timeValidity: prevNet?.timeValidity ?? 'UNAVAILABLE',
            };
      break;
    }
    case 'storage.status':
      storageStatus.value = data as unknown as SystemStorageData;
      break;
    case 'system.health':
      systemHealth.value = data as unknown as SystemHealthData;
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
  publicHome.value = null;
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

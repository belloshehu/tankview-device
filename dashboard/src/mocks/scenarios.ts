import type {
  DeviceCapabilitiesResponse,
  DeviceInfoResponse,
  PublicStatusResponse,
} from '../types/api';
import type {
  CalibrationSensorSummary,
  DeviceConfigResponse,
  FaultSummaryItem,
  FloatTransitionHistoryItem,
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
  WaterLevelHistoryItem,
} from '../types/telemetry';
import type { TransportSecurityMode, UserRole } from '../types/auth';

// Sentinel string audited by scripts/build_dashboard.mjs to guarantee mocks are stripped from production.
export const __TANKVIEW_MOCK_ONLY_MARKER__ = '__TANKVIEW_DEV_MOCK_ENGINE_DO_NOT_SHIP__';

export type MockScenarioId =
  | 'float_default'
  | 'float_request_fill'
  | 'float_request_stop'
  | 'reed_calibrated'
  | 'pressure_calibrated'
  | 'horizontal_cylinder'
  | 'tank_filling'
  | 'tank_depletion'
  | 'pump_start_pending'
  | 'pump_running_sim'
  | 'pump_stopping'
  | 'pump_cooldown'
  | 'sensor_failure'
  | 'secondary_sensor_active'
  | 'sensorless_advisory'
  | 'unknown_level'
  | 'low_confidence'
  | 'model_collecting'
  | 'model_ready'
  | 'critical_fault'
  | 'pump_lockout'
  | 'device_disconnected'
  | 'session_expired'
  | 'unauthorized_viewer';

export interface MockScenarioDescriptor {
  id: MockScenarioId;
  label: string;
  description: string;
}

export const MOCK_SCENARIOS: readonly MockScenarioDescriptor[] = [
  { id: 'float_default', label: 'Float Switch (Default)', description: 'Factory-default binary float switch (zero invented %/L)' },
  { id: 'float_request_fill', label: 'Float Requesting Fill', description: 'Cable hysteresis float below threshold requesting refill' },
  { id: 'float_request_stop', label: 'Float Requesting Stop', description: 'Float switch threshold reached (tank high / stop requested)' },
  { id: 'reed_calibrated', label: 'Calibrated Reed Sensor', description: 'Discrete 5-step resistive reed ladder with uncertainty band' },
  { id: 'pressure_calibrated', label: 'Calibrated Pressure (HX710B)', description: 'High-resolution hydrostatic sensor with measured volume' },
  { id: 'horizontal_cylinder', label: 'Horizontal Cylinder (Non-Linear)', description: 'Depth % (35%) differs from Volume % (31.2%) via backend TankModel' },
  { id: 'tank_filling', label: 'Tank Actively Filling', description: 'Pressure sensor rising during commanded fill session' },
  { id: 'tank_depletion', label: 'Tank Depleting', description: 'Pump stopped while level gradually decreases' },
  { id: 'pump_start_pending', label: 'Pump Start Pending', description: 'Start command queued and verifying safety interlocks' },
  { id: 'pump_running_sim', label: 'Pump Running (Simulated)', description: 'Commanded ON with unverified physical state (bench safety)' },
  { id: 'pump_stopping', label: 'Pump Stopping', description: 'Pump transitioning from running to cooldown' },
  { id: 'pump_cooldown', label: 'Pump Cooldown Active', description: 'Anti-short-cycle restart restriction active' },
  { id: 'sensor_failure', label: 'Sensor Failure', description: 'Primary HX710B faulty with active safety restriction' },
  { id: 'secondary_sensor_active', label: 'Secondary Failover Active', description: 'Primary failed; backend switched to secondary float switch' },
  { id: 'sensorless_advisory', label: 'Predictive Fallback (Advisory)', description: 'Sensor degraded; advisory virtual level with uncertainty band' },
  { id: 'unknown_level', label: 'Unknown Water Level', description: 'Sensor uncalibrated / uncertainty exceeded -> UNKNOWN' },
  { id: 'low_confidence', label: 'Low Prediction Confidence', description: 'Advisory estimates marked low confidence / stale' },
  { id: 'model_collecting', label: 'Model Collecting Data', description: 'Learning sample progress 2/6 required' },
  { id: 'model_ready', label: 'Prediction Model Ready', description: 'Calibrated model with high-confidence fill/refill bounds' },
  { id: 'critical_fault', label: 'Critical Safety Fault', description: 'Unacknowledged critical fault requiring corrective action' },
  { id: 'pump_lockout', label: 'Safety Lockout Active', description: 'Latched independent overflow interlock blocking start' },
  { id: 'device_disconnected', label: 'Network Disconnected', description: 'Simulates unreachable local ESP32 controller' },
  { id: 'session_expired', label: 'Session Expired (401)', description: 'Simulates expired/revoked authentication session' },
  { id: 'unauthorized_viewer', label: 'Viewer Role (Read-Only)', description: 'Simulates 403 RBAC restriction on pump controls' },
];

export interface MockDeviceSnapshot {
  deviceInfo: DeviceInfoResponse;
  capabilities: DeviceCapabilitiesResponse;
  publicStatus: PublicStatusResponse;
  deviceConfig: DeviceConfigResponse;
  pumpConfig: PumpConfigResponse;
  calibration: Record<string, CalibrationSensorSummary>;
  systemTime: SystemTimeData;
  sensor: SensorStatusData;
  pump: PumpStatusData;
  safety: SafetyStatusData;
  safetyCapabilities: SafetyCapabilitiesData;
  faults: FaultSummaryItem[];
  prediction: PredictionSummaryData;
  network: NetworkStatusData;
  systemHealth: SystemHealthData;
  systemTasks: SystemTasksData;
  storage: SystemStorageData;
  statistics: StatisticsSummaryData;
  levelHistory: WaterLevelHistoryItem[];
  floatHistory: FloatTransitionHistoryItem[];
  transportSecurityMode: TransportSecurityMode;
  recommendedRole?: UserRole;
  simulateDisconnected?: boolean;
  simulateSessionExpired?: boolean;
  driftPerTickPct?: number;
}

function makeSeededLevelHistory(sensorType: 'PRESSURE_HX710' | 'RESISTIVE_REED', endPct: number, slope: number): WaterLevelHistoryItem[] {
  const nowSec = Math.floor(Date.now() / 1000);
  const items: WaterLevelHistoryItem[] = [];
  for (let i = 0; i < 12; i++) {
    const pct = Math.max(5, Math.min(98, +(endPct - (11 - i) * slope).toFixed(1)));
    items.push({
      recordId: 100 + i,
      sequence: i + 1,
      bootId: 1,
      monotonicMs: 120_000 + i * 20_000,
      timestamp: nowSec - (11 - i) * 20,
      timeValidity: 'VALID_SYNCED',
      configurationRevision: 12,
      calibrationRevision: 2,
      dataQuality: 'VALID',
      sensorType,
      waterLevelPct: pct,
      waterVolumeLiters: Math.round(pct * 20),
    });
  }
  return items.reverse(); // Newest first like firmware
}

function makeSeededFloatHistory(): FloatTransitionHistoryItem[] {
  const nowSec = Math.floor(Date.now() / 1000);
  return [
    { recordId: 54, sequence: 4, bootId: 1, monotonicMs: 18_200_000, timestamp: nowSec - 900, timeValidity: 'VALID_SYNCED', configurationRevision: 12, calibrationRevision: 1, dataQuality: 'VALID', previousState: true, newState: false, commandedPumpOn: false },
    { recordId: 53, sequence: 3, bootId: 1, monotonicMs: 14_600_000, timestamp: nowSec - 4500, timeValidity: 'VALID_SYNCED', configurationRevision: 12, calibrationRevision: 1, dataQuality: 'VALID', previousState: false, newState: true, commandedPumpOn: true },
    { recordId: 52, sequence: 2, bootId: 1, monotonicMs: 13_800_000, timestamp: nowSec - 5300, timeValidity: 'VALID_SYNCED', configurationRevision: 12, calibrationRevision: 1, dataQuality: 'VALID', previousState: true, newState: false, commandedPumpOn: false },
    { recordId: 51, sequence: 1, bootId: 1, monotonicMs: 9_100_000, timestamp: nowSec - 10_000, timeValidity: 'VALID_SYNCED', configurationRevision: 12, calibrationRevision: 1, dataQuality: 'VALID', previousState: false, newState: true, commandedPumpOn: true },
  ];
}

function baseSnapshot(): MockDeviceSnapshot {
  const nowSec = Math.floor(Date.now() / 1000);
  return {
    deviceInfo: {
      deviceId: 'TV2-DEV-0042',
      deviceName: 'TankView Overhead Controller',
      firmwareVersion: '2.0.0-p12',
      hardwareRevision: 'TankView-V2',
      apiVersion: 'v1',
      uptimeSec: 18420,
    },
    capabilities: {
      apiVersion: 'v1',
      supportedSensors: ['FLOAT_SWITCH', 'RESISTIVE_REED', 'PRESSURE_HX710', 'NONE'],
      factoryDefaultSensor: 'FLOAT_SWITCH',
      supportedOperatingModes: ['OFF', 'AUTOMATIC', 'MANUAL', 'SERVICE'],
      communicationInterfaces: ['WIFI_STA', 'WIFI_AP', 'REST_V1', 'WEBSOCKET_V1', 'MDNS'],
      features: {
        offlineAutonomy: true,
        authenticationRequiredForControl: true,
        physicalPumpActivationPermitted: false,
        physicalPredictivePumpingEnabled: false,
        bleImplemented: false,
        cloudImplemented: false,
      },
    },
    publicStatus: {
      deviceId: 'TV2-DEV-0042',
      apiVersion: 'v1',
      firmwareVersion: '2.0.0-p12',
      systemStatus: 'ONLINE_LOCAL',
      uptimeSec: 18420,
      timeValidity: 'VALID_SYNCED',
      authenticationEnforced: true,
    },
    deviceConfig: {
      configurationRevision: 12,
      sensors: { primarySensor: 'FLOAT_SWITCH', secondarySensor: 'NONE', factoryDefault: 'FLOAT_SWITCH' },
      tank: { geometry: 'VERTICAL_CYLINDER', heightMeters: 2.0, capacityLiters: 2000 },
      pump: {
        autoStartThresholdPct: 25,
        autoStopThresholdPct: 90,
        maxContinuousRuntimeSec: 1800,
        minRestartIntervalSec: 120,
        maxStartsPerHour: 4,
      },
    },
    pumpConfig: {
      defaultMode: 'AUTOMATIC',
      autoStartThresholdPct: 25,
      autoStopThresholdPct: 90,
      maxContinuousRuntimeSec: 1800,
      maxManualRuntimeSec: 1200,
      minRestartIntervalSec: 120,
      dailyMaxRuntimeSec: 10800,
      maxStartsPerHour: 4,
      manualControlEnabled: true,
      predictiveModeEnabled: false,
    },
    calibration: {
      FLOAT_SWITCH: { sensorType: 'FLOAT_SWITCH', persisted: true, calibrationRevision: 1, normallyOpen: true, installationVerified: true },
      RESISTIVE_REED: { sensorType: 'RESISTIVE_REED', persisted: true, calibrationRevision: 2, stepCount: 5 },
      PRESSURE_HX710: { sensorType: 'PRESSURE_HX710', persisted: true, calibrationRevision: 2, calibrated: true },
    },
    systemTime: {
      bootId: 1,
      monotonicMs: 18_420_000,
      timeValidity: 'VALID_SYNCED',
      wallClockEpochSec: nowSec,
      syncAgeSec: 140,
      timezoneOffsetMinutes: 60,
    },
    sensor: {
      primarySensor: 'FLOAT_SWITCH',
      secondarySensor: 'NONE',
      activeMeasurementSource: 'FLOAT_SWITCH',
      sensorHealth: 'HEALTHY',
      measurementValid: true,
      calibrationStatus: 'CALIBRATED',
      sourceClassification: 'MEASURED',
      waterDepthMeters: null,
      waterDepthPct: null,
      waterLevelPct: null,
      waterVolumeLiters: null,
      waterVolumePct: null,
      minPossibleLevelPct: null,
      maxPossibleLevelPct: null,
      uncertaintyPct: null,
      discreteStepId: null,
      reedStepCount: 5,
      floatSwitchState: 'BELOW_THRESHOLD',
      floatControlMode: 'CABLE_HYSTERESIS',
      floatRole: 'PRIMARY_THRESHOLD',
      installationVerified: true,
      calibrationRevision: 1,
      measurementAgeMs: 420,
    },
    pump: {
      pumpState: 'IDLE',
      commandedRelayState: 'OFF',
      verifiedPhysicalPumpState: 'OFF',
      operatingMode: 'AUTOMATIC',
      currentSessionDurationSec: 0,
      remainingPermittedRuntimeSec: 1800,
      cooldownRemainingSec: 0,
      startAuthorized: true,
      physicalActivationPermitted: false,
      lastSafetyRejection: 'NONE',
      lastStopReason: 'TARGET_REACHED',
      estimatedRemainingFillSec: null,
      sessionStartLevelPct: null,
      flowFeedbackAvailable: false,
      verifiedFlowLpm: null,
    },
    safety: {
      safetyState: 'NORMAL',
      startAuthorized: true,
      continueRunningAuthorized: true,
      activeFaultCount: 0,
      highestFaultSeverity: 'NONE',
      lockoutActive: false,
      recoveryEligible: true,
      maxPermittedRuntimeSec: 1800,
      restartRestrictionRemainingSec: 0,
      rejectionReason: 'NONE',
      requiredCorrectiveAction: 'NONE',
    },
    safetyCapabilities: {
      independentOverflowHwAvailable: true,
      dryRunHwAvailable: false,
      contactorFeedbackAvailable: false,
      electricalSensingAvailable: false,
      physicalRelayActivationPermitted: false,
      predictiveActivationPermitted: false,
      safetyBypassSupported: false,
    },
    faults: [],
    prediction: {
      view: 'summary',
      overallState: 'LEARNING',
      learningSampleCount: 3,
      minRequiredSamples: 5,
      modelRevision: 1,
      predictiveOperationAvailable: false,
      physicalPredictivePumpingEnabled: false,
      expectedFillingDurationSec: 1740,
      expectedRefillCycleSec: 21600,
      estimatedNetFillRateLpm: null,
      estimatedNetDepletionLph: null,
      estimatedWaterLevelPct: null,
      estimatedLevelLowerPct: null,
      estimatedLevelUpperPct: null,
      estimatedTimeToFullSec: null,
      estimatedTimeToFullLowerSec: null,
      estimatedTimeToFullUpperSec: null,
      estimatedTimeToRefillSec: 18000,
      estimatedTimeToRefillLowerSec: 14400,
      estimatedTimeToRefillUpperSec: 21600,
      confidenceLevel: 'LOW',
      confidenceScorePct: 42,
      estimateAgeSec: 12,
      modelAgeSec: 3600,
      activeRecommendation: 'Learning normal filling behaviour from validated cycles.',
    },
    network: {
      operatingMode: 'AP_STA',
      networkState: 'CONNECTED',
      availability: 'LOCAL_LAN_ONLY',
      connectedSsid: 'Sightek-Facility-LAN',
      staIp: '192.168.1.42',
      apIp: '192.168.4.1',
      hostname: 'tankview.local',
      rssiDbm: -56,
      connectionDurationSec: 18390,
      reconnectionCount: 1,
      mdnsActive: true,
      timeValidity: 'VALID_SYNCED',
    },
    systemHealth: {
      uptimeSec: 18420,
      cpuUtilizationSupported: false,
      cpuUtilizationPct: null,
      freeHeapBytes: 152400,
      minFreeHeapBytes: 129840,
      lastLoopDurationUs: 840,
      maxLoopDurationUs: 2310,
      missedLoopDeadlines: 0,
      watchdogEnabled: true,
      lastShutdownLatencyUs: 145,
    },
    systemTasks: {
      cpuUtilizationSupported: false,
      multicoreActive: true,
      fallbackMode: false,
      tasks: [
        { name: 'ControlSafety', coreAffinity: 1, priority: 5, stackBytes: 6144, stackHighWaterFreeBytes: 2420, lastExecDurationUs: 320, missedDeadlines: 0 },
        { name: 'PredictionTask', coreAffinity: 0, priority: 2, stackBytes: 4096, stackHighWaterFreeBytes: 1840, lastExecDurationUs: 510, missedDeadlines: 0 },
        { name: 'StorageTask', coreAffinity: 0, priority: 2, stackBytes: 4096, stackHighWaterFreeBytes: 1710, lastExecDurationUs: 610, missedDeadlines: 0 },
        { name: 'NetworkTask', coreAffinity: 0, priority: 2, stackBytes: 6144, stackHighWaterFreeBytes: 2480, lastExecDurationUs: 980, missedDeadlines: 0 },
        { name: 'DisplayUI', coreAffinity: 0, priority: 1, stackBytes: 4096, stackHighWaterFreeBytes: 1960, lastExecDurationUs: 260, missedDeadlines: 0 },
        { name: 'AuthWorker', coreAffinity: 0, priority: 1, stackBytes: 4096, stackHighWaterFreeBytes: 1880, lastExecDurationUs: 410, missedDeadlines: 0 },
      ],
    },
    storage: {
      kvReady: true,
      fsMounted: true,
      fsTotalBytes: 524288,
      fsUsedBytes: 118784,
      fsFreeBytes: 405504,
      totalHistoricalRecords: 482,
      pendingQueueDepth: 0,
      droppedNonCritical: 0,
    },
    statistics: {
      category: 'all',
      window: 'lifetime',
      calendarAggregationAvailable: true,
      totalPumpingSessions: 14,
      completedSessions: 13,
      interruptedSessions: 1,
      totalCommandedRuntimeSec: 12600,
      averageFillingDurationSec: 900,
      volumetricStatsAvailable: false,
      observedNetDepletionLiters: null,
      criticalFaultCount: 0,
      sensorFailureCount: 0,
    },
    levelHistory: [],
    floatHistory: makeSeededFloatHistory(),
    transportSecurityMode: 'TLS_ACTIVE',
    driftPerTickPct: 0,
  };
}

export function createScenarioSnapshot(id: MockScenarioId): MockDeviceSnapshot {
  const s = baseSnapshot();

  switch (id) {
    case 'float_default':
      return s;

    case 'float_request_fill':
      s.sensor.floatSwitchState = 'BELOW_THRESHOLD';
      s.sensor.floatControlMode = 'CABLE_HYSTERESIS';
      s.pump.pumpState = 'RUNNING';
      s.pump.commandedRelayState = 'ON';
      s.pump.verifiedPhysicalPumpState = 'UNKNOWN';
      s.pump.currentSessionDurationSec = 410;
      s.pump.remainingPermittedRuntimeSec = 1390;
      s.pump.estimatedRemainingFillSec = 1330;
      return s;

    case 'float_request_stop':
      s.sensor.floatSwitchState = 'THRESHOLD_REACHED';
      s.sensor.floatControlMode = 'FIXED_HIGH_LEVEL';
      s.sensor.floatRole = 'HIGH_LEVEL';
      s.pump.pumpState = 'IDLE';
      s.pump.commandedRelayState = 'OFF';
      s.pump.verifiedPhysicalPumpState = 'OFF';
      s.pump.lastStopReason = 'FLOAT_HIGH_STOP';
      return s;

    case 'reed_calibrated':
      s.deviceConfig.sensors!.primarySensor = 'RESISTIVE_REED';
      s.sensor = {
        ...s.sensor,
        primarySensor: 'RESISTIVE_REED',
        activeMeasurementSource: 'RESISTIVE_REED',
        calibrationStatus: 'CALIBRATED',
        sourceClassification: 'MEASURED',
        waterDepthMeters: 1.4,
        waterDepthPct: 70.0,
        waterLevelPct: 70.0,
        waterVolumeLiters: 1400,
        waterVolumePct: 70.0,
        minPossibleLevelPct: 60.0,
        maxPossibleLevelPct: 80.0,
        uncertaintyPct: 10.0,
        discreteStepId: 4,
        reedStepCount: 5,
        floatSwitchState: null,
        calibrationRevision: 2,
        measurementAgeMs: 280,
      };
      s.levelHistory = makeSeededLevelHistory('RESISTIVE_REED', 70.0, 0);
      return s;

    case 'pressure_calibrated':
      s.deviceConfig.sensors!.primarySensor = 'PRESSURE_HX710';
      s.sensor = {
        ...s.sensor,
        primarySensor: 'PRESSURE_HX710',
        activeMeasurementSource: 'PRESSURE_HX710',
        calibrationStatus: 'CALIBRATED',
        sourceClassification: 'MEASURED',
        waterDepthMeters: 1.72,
        waterDepthPct: 86.0,
        waterLevelPct: 86.0,
        waterVolumeLiters: 1720,
        waterVolumePct: 86.0,
        minPossibleLevelPct: 84.5,
        maxPossibleLevelPct: 87.5,
        uncertaintyPct: 1.5,
        discreteStepId: null,
        floatSwitchState: null,
        calibrationRevision: 2,
        measurementAgeMs: 180,
      };
      s.levelHistory = makeSeededLevelHistory('PRESSURE_HX710', 86.0, 0.3);
      s.prediction = {
        ...s.prediction,
        overallState: 'READY',
        learningSampleCount: 16,
        minRequiredSamples: 5,
        predictiveOperationAvailable: true,
        expectedFillingDurationSec: 1500,
        estimatedNetFillRateLpm: 34.5,
        estimatedNetDepletionLph: 42.0,
        estimatedWaterLevelPct: 85.8,
        estimatedLevelLowerPct: 83.0,
        estimatedLevelUpperPct: 88.6,
        estimatedTimeToFullSec: 210,
        estimatedTimeToFullLowerSec: 180,
        estimatedTimeToFullUpperSec: 250,
        estimatedTimeToRefillSec: 25200,
        estimatedTimeToRefillLowerSec: 21600,
        estimatedTimeToRefillUpperSec: 28800,
        confidenceLevel: 'HIGH',
        confidenceScorePct: 88,
        activeRecommendation: 'Next refill likely within 6–8 hours.',
      };
      return s;

    case 'horizontal_cylinder':
      s.deviceConfig.sensors!.primarySensor = 'PRESSURE_HX710';
      s.deviceConfig.tank = { geometry: 'HORIZONTAL_CYLINDER', heightMeters: 1.5, capacityLiters: 3000 };
      s.sensor = {
        ...s.sensor,
        primarySensor: 'PRESSURE_HX710',
        activeMeasurementSource: 'PRESSURE_HX710',
        calibrationStatus: 'CALIBRATED',
        sourceClassification: 'MEASURED',
        waterDepthMeters: 0.525,
        waterDepthPct: 35.0,
        waterLevelPct: 35.0,
        waterVolumeLiters: 936,
        waterVolumePct: 31.2, // Explicitly non-linear: depth 35.0% != volume 31.2%
        minPossibleLevelPct: 33.5,
        maxPossibleLevelPct: 36.5,
        uncertaintyPct: 1.5,
        floatSwitchState: null,
        calibrationRevision: 2,
        measurementAgeMs: 220,
      };
      s.levelHistory = makeSeededLevelHistory('PRESSURE_HX710', 35.0, -0.2);
      return s;

    case 'tank_filling': {
      const p = createScenarioSnapshot('pressure_calibrated');
      p.sensor.waterDepthMeters = 1.04;
      p.sensor.waterDepthPct = 52.0;
      p.sensor.waterLevelPct = 52.0;
      p.sensor.waterVolumeLiters = 1040;
      p.sensor.waterVolumePct = 52.0;
      p.sensor.minPossibleLevelPct = 50.5;
      p.sensor.maxPossibleLevelPct = 53.5;
      p.pump = {
        ...p.pump,
        pumpState: 'RUNNING',
        commandedRelayState: 'ON',
        verifiedPhysicalPumpState: 'UNKNOWN',
        operatingMode: 'AUTOMATIC',
        currentSessionDurationSec: 320,
        remainingPermittedRuntimeSec: 1480,
        estimatedRemainingFillSec: 460,
        sessionStartLevelPct: 26.0,
      };
      p.prediction.estimatedTimeToFullSec = 460;
      p.prediction.estimatedTimeToFullLowerSec = 410;
      p.prediction.estimatedTimeToFullUpperSec = 520;
      p.levelHistory = makeSeededLevelHistory('PRESSURE_HX710', 52.0, 1.4);
      p.driftPerTickPct = 0.4;
      return p;
    }

    case 'tank_depletion': {
      const p = createScenarioSnapshot('pressure_calibrated');
      p.sensor.waterDepthMeters = 1.24;
      p.sensor.waterDepthPct = 62.0;
      p.sensor.waterLevelPct = 62.0;
      p.sensor.waterVolumeLiters = 1240;
      p.sensor.waterVolumePct = 62.0;
      p.levelHistory = makeSeededLevelHistory('PRESSURE_HX710', 62.0, -0.5);
      p.driftPerTickPct = -0.2;
      return p;
    }

    case 'pump_start_pending': {
      const p = createScenarioSnapshot('pressure_calibrated');
      p.pump.pumpState = 'START_PENDING';
      p.pump.commandedRelayState = 'OFF';
      p.pump.verifiedPhysicalPumpState = 'OFF';
      p.pump.operatingMode = 'MANUAL';
      return p;
    }

    case 'pump_running_sim': {
      const p = createScenarioSnapshot('tank_filling');
      p.sensor.sourceClassification = 'SIMULATED';
      p.pump.operatingMode = 'MANUAL';
      return p;
    }

    case 'pump_stopping': {
      const p = createScenarioSnapshot('pressure_calibrated');
      p.pump.pumpState = 'STOPPING';
      p.pump.commandedRelayState = 'OFF';
      p.pump.verifiedPhysicalPumpState = 'UNKNOWN';
      p.pump.currentSessionDurationSec = 610;
      return p;
    }

    case 'pump_cooldown': {
      const p = createScenarioSnapshot('pressure_calibrated');
      p.pump.pumpState = 'COOLDOWN';
      p.pump.commandedRelayState = 'OFF';
      p.pump.verifiedPhysicalPumpState = 'OFF';
      p.pump.cooldownRemainingSec = 95;
      p.pump.startAuthorized = false;
      p.pump.lastSafetyRejection = 'COOLDOWN_ACTIVE';
      p.safety.startAuthorized = false;
      p.safety.restartRestrictionRemainingSec = 95;
      p.safety.rejectionReason = 'COOLDOWN_ACTIVE';
      p.safety.requiredCorrectiveAction = 'Wait for anti-short-cycle cooldown timer to expire.';
      return p;
    }

    case 'sensor_failure':
      s.deviceConfig.sensors!.primarySensor = 'PRESSURE_HX710';
      s.sensor = {
        ...s.sensor,
        primarySensor: 'PRESSURE_HX710',
        activeMeasurementSource: 'NONE',
        sensorHealth: 'FAULTY',
        measurementValid: false,
        calibrationStatus: 'CALIBRATED',
        sourceClassification: 'UNKNOWN',
        waterDepthMeters: null,
        waterDepthPct: null,
        waterLevelPct: null,
        waterVolumeLiters: null,
        waterVolumePct: null,
        minPossibleLevelPct: null,
        maxPossibleLevelPct: null,
        uncertaintyPct: null,
        floatSwitchState: null,
        measurementAgeMs: 24500,
      };
      s.safety = {
        ...s.safety,
        safetyState: 'RESTRICTED',
        startAuthorized: false,
        activeFaultCount: 1,
        highestFaultSeverity: 'HIGH',
        rejectionReason: 'PRIMARY_SENSOR_FAULTY',
        requiredCorrectiveAction: 'Inspect HX710B wiring and pressure tube before restarting.',
      };
      s.pump.startAuthorized = false;
      s.pump.lastSafetyRejection = 'PRIMARY_SENSOR_FAULTY';
      s.faults = [
        {
          faultId: 101,
          code: 'SENS_HX710_TIMEOUT',
          category: 'SENSOR',
          severity: 'HIGH',
          confidence: 'CONFIRMED',
          active: true,
          acknowledged: false,
          latched: false,
          correctiveAction: 'Check HX710B power, SCK/DOUT lines, and pressure tube seal.',
        },
      ];
      return s;

    case 'secondary_sensor_active':
      s.deviceConfig.sensors = { primarySensor: 'PRESSURE_HX710', secondarySensor: 'FLOAT_SWITCH', factoryDefault: 'FLOAT_SWITCH' };
      s.sensor = {
        ...s.sensor,
        primarySensor: 'PRESSURE_HX710',
        secondarySensor: 'FLOAT_SWITCH',
        activeMeasurementSource: 'FLOAT_SWITCH',
        sensorHealth: 'DEGRADED',
        measurementValid: true,
        sourceClassification: 'MEASURED',
        waterDepthMeters: null,
        waterDepthPct: null,
        waterLevelPct: null,
        waterVolumeLiters: null,
        waterVolumePct: null,
        uncertaintyPct: null,
        floatSwitchState: 'BELOW_THRESHOLD',
        floatControlMode: 'SUPPLEMENTARY',
        floatRole: 'SECONDARY_THRESHOLD',
        measurementAgeMs: 310,
      };
      s.safety.safetyState = 'DEGRADED';
      s.safety.activeFaultCount = 1;
      s.safety.highestFaultSeverity = 'WARNING';
      s.safety.requiredCorrectiveAction = 'Primary HX710B offline; running on backend-selected secondary Float Switch.';
      s.faults = [
        {
          faultId: 109,
          code: 'SENS_FAILOVER_ACTIVE',
          category: 'SENSOR',
          severity: 'WARNING',
          confidence: 'CONFIRMED',
          active: true,
          acknowledged: false,
          latched: false,
          correctiveAction: 'Inspect primary HX710B sensor while secondary float switch provides threshold coverage.',
        },
      ];
      return s;

    case 'sensorless_advisory':
      s.deviceConfig.sensors!.primarySensor = 'PRESSURE_HX710';
      s.sensor = {
        ...s.sensor,
        primarySensor: 'PRESSURE_HX710',
        activeMeasurementSource: 'NONE',
        sensorHealth: 'DEGRADED',
        measurementValid: false,
        calibrationStatus: 'CALIBRATED',
        sourceClassification: 'ESTIMATED',
        waterDepthMeters: null,
        waterDepthPct: null,
        waterLevelPct: null,
        waterVolumeLiters: null,
        waterVolumePct: null,
        uncertaintyPct: null,
        floatSwitchState: null,
        measurementAgeMs: 18200,
      };
      s.prediction = {
        ...s.prediction,
        overallState: 'DEGRADED',
        learningSampleCount: 12,
        minRequiredSamples: 5,
        modelRevision: 4,
        predictiveOperationAvailable: true,
        physicalPredictivePumpingEnabled: false,
        expectedFillingDurationSec: 840,
        estimatedNetFillRateLpm: 28.4,
        estimatedNetDepletionLph: 42.0,
        estimatedWaterLevelPct: 58.0,
        estimatedLevelLowerPct: 48.0,
        estimatedLevelUpperPct: 68.0,
        estimatedTimeToFullSec: 360,
        estimatedTimeToFullLowerSec: 290,
        estimatedTimeToFullUpperSec: 440,
        estimatedTimeToRefillSec: 16200,
        estimatedTimeToRefillLowerSec: 12600,
        estimatedTimeToRefillUpperSec: 19800,
        confidenceLevel: 'MODERATE',
        confidenceScorePct: 64,
        estimateAgeSec: 18,
        activeRecommendation: 'Sensor failed; displaying an advisory estimate only.',
      };
      s.safety = {
        ...s.safety,
        safetyState: 'DEGRADED',
        activeFaultCount: 1,
        highestFaultSeverity: 'WARNING',
        rejectionReason: 'NONE',
        requiredCorrectiveAction: 'Primary sensor degraded; predictive level is advisory only.',
      };
      s.levelHistory = makeSeededLevelHistory('PRESSURE_HX710', 61.0, -0.3);
      return s;

    case 'unknown_level':
      s.deviceConfig.sensors!.primarySensor = 'PRESSURE_HX710';
      s.sensor = {
        ...s.sensor,
        primarySensor: 'PRESSURE_HX710',
        activeMeasurementSource: 'PRESSURE_HX710',
        sensorHealth: 'CALIBRATION_REQUIRED',
        measurementValid: false,
        calibrationStatus: 'UNCALIBRATED',
        sourceClassification: 'UNKNOWN',
        waterDepthMeters: null,
        waterDepthPct: null,
        waterLevelPct: null,
        waterVolumeLiters: null,
        waterVolumePct: null,
        uncertaintyPct: null,
        floatSwitchState: null,
        measurementAgeMs: 900,
      };
      s.prediction.overallState = 'UNTRAINED';
      s.prediction.estimatedWaterLevelPct = null;
      s.prediction.confidenceLevel = 'UNAVAILABLE';
      s.prediction.activeRecommendation = 'Prediction unavailable because insufficient valid data exists.';
      return s;

    case 'low_confidence': {
      const p = createScenarioSnapshot('sensorless_advisory');
      p.prediction.overallState = 'STALE';
      p.prediction.confidenceLevel = 'VERY_LOW';
      p.prediction.confidenceScorePct = 18;
      p.prediction.estimateAgeSec = 14400;
      p.prediction.estimatedLevelLowerPct = 20;
      p.prediction.estimatedLevelUpperPct = 90;
      p.prediction.activeRecommendation = 'Model estimate is stale and confidence is very low.';
      return p;
    }

    case 'model_collecting': {
      const r = createScenarioSnapshot('reed_calibrated');
      r.prediction = {
        ...r.prediction,
        overallState: 'COLLECTING_DATA',
        learningSampleCount: 2,
        minRequiredSamples: 6,
        expectedFillingDurationSec: null,
        estimatedTimeToRefillSec: null,
        confidenceLevel: 'VERY_LOW',
        confidenceScorePct: 22,
        activeRecommendation: 'Learning normal filling behaviour (2 of 6 validated cycles collected).',
      };
      return r;
    }

    case 'model_ready':
      return createScenarioSnapshot('pressure_calibrated');

    case 'critical_fault': {
      const p = createScenarioSnapshot('pressure_calibrated');
      p.safety = {
        ...p.safety,
        safetyState: 'SHUTDOWN_REQUIRED',
        startAuthorized: false,
        continueRunningAuthorized: false,
        activeFaultCount: 1,
        highestFaultSeverity: 'CRITICAL',
        lockoutActive: false,
        rejectionReason: 'MAX_RUNTIME_EXCEEDED',
        requiredCorrectiveAction: 'Inspect pump supply and tank inlet before acknowledging fault.',
      };
      p.pump.startAuthorized = false;
      p.pump.lastSafetyRejection = 'MAX_RUNTIME_EXCEEDED';
      p.faults = [
        {
          faultId: 201,
          code: 'PUMP_MAX_RUNTIME',
          category: 'PUMP',
          severity: 'CRITICAL',
          confidence: 'CONFIRMED',
          active: true,
          acknowledged: false,
          latched: false,
          correctiveAction: 'Inspect water supply and inlet flow; pump stopped automatically at max runtime.',
        },
      ];
      return p;
    }

    case 'pump_lockout':
      s.sensor.floatSwitchState = 'THRESHOLD_REACHED';
      s.pump = {
        ...s.pump,
        pumpState: 'FAULT_LOCKOUT',
        commandedRelayState: 'OFF',
        verifiedPhysicalPumpState: 'OFF',
        startAuthorized: false,
        lastSafetyRejection: 'OVERFLOW_INTERLOCK_LATCHED',
      };
      s.safety = {
        ...s.safety,
        safetyState: 'LOCKOUT',
        startAuthorized: false,
        continueRunningAuthorized: false,
        activeFaultCount: 1,
        highestFaultSeverity: 'CRITICAL',
        lockoutActive: true,
        recoveryEligible: true,
        rejectionReason: 'INDEPENDENT_OVERFLOW_SWITCH_TRIGGERED',
        requiredCorrectiveAction: 'Verify tank overflow line is clear and independent float switch returned to normal before requesting reset.',
      };
      s.faults = [
        {
          faultId: 204,
          code: 'SAFE_OVERFLOW_INTERLOCK',
          category: 'SAFETY',
          severity: 'CRITICAL',
          confidence: 'CONFIRMED',
          active: true,
          acknowledged: false,
          latched: true,
          correctiveAction: 'Inspect tank overflow condition and confirm physical switch clearance.',
        },
      ];
      return s;

    case 'device_disconnected':
      s.simulateDisconnected = true;
      return s;

    case 'session_expired':
      s.simulateSessionExpired = true;
      return s;

    case 'unauthorized_viewer':
      s.recommendedRole = 'VIEWER';
      return s;
  }
}

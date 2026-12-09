import type { PumpOperatingMode, SensorType, TimeValidity } from './api';

export type MeasurementSource = 'MEASURED' | 'ESTIMATED' | 'SIMULATED' | 'UNKNOWN';

export type TankGeometryType =
  | 'UNCONFIGURED'
  | 'VERTICAL_CYLINDER'
  | 'RECTANGULAR'
  | 'HORIZONTAL_CYLINDER'
  | 'CUSTOM_LOOKUP_TABLE';

export type FloatControlMode =
  | 'CABLE_HYSTERESIS'
  | 'FIXED_HIGH_LEVEL'
  | 'FIXED_LOW_LEVEL'
  | 'SUPPLEMENTARY'
  | 'UNKNOWN';

export type FloatSwitchRole =
  | 'PRIMARY_THRESHOLD'
  | 'SECONDARY_THRESHOLD'
  | 'HIGH_LEVEL'
  | 'LOW_LEVEL'
  | 'SOURCE_WATER'
  | 'UNKNOWN';

export type SensorHealth =
  | 'UNCONFIGURED'
  | 'INITIALIZING'
  | 'CALIBRATION_REQUIRED'
  | 'HEALTHY'
  | 'DEGRADED'
  | 'SUSPECT'
  | 'STALE'
  | 'FAULTY'
  | 'UNAVAILABLE';

export type FloatSwitchState = 'THRESHOLD_REACHED' | 'BELOW_THRESHOLD' | 'UNKNOWN';

export interface SensorStatusData {
  primarySensor: SensorType;
  secondarySensor: SensorType;
  activeMeasurementSource: SensorType;
  sensorHealth: SensorHealth;
  measurementValid: boolean;
  calibrationStatus: string;
  sourceClassification: MeasurementSource;
  waterDepthMeters: number | null;
  waterDepthPct?: number | null;
  waterLevelPct: number | null;
  waterVolumeLiters: number | null;
  waterVolumePct?: number | null;
  minPossibleLevelPct?: number | null;
  maxPossibleLevelPct?: number | null;
  uncertaintyPct: number | null;
  discreteStepId?: number | null;
  reedStepCount?: number;
  floatSwitchState: FloatSwitchState | null;
  floatControlMode?: FloatControlMode;
  floatRole?: FloatSwitchRole;
  installationVerified?: boolean;
  calibrationRevision?: number;
  measurementAgeMs: number;
}

export interface TankConfigSummary {
  geometry: TankGeometryType;
  heightMeters: number;
  capacityLiters: number;
}

export interface DeviceConfigResponse {
  configurationRevision: number;
  sensors?: {
    primarySensor: SensorType;
    secondarySensor: SensorType;
    factoryDefault: SensorType;
  };
  tank?: TankConfigSummary;
  pump?: {
    autoStartThresholdPct: number;
    autoStopThresholdPct: number;
    maxContinuousRuntimeSec: number;
    minRestartIntervalSec: number;
    maxStartsPerHour: number;
  };
}

export interface PumpConfigResponse {
  defaultMode: PumpOperatingMode;
  autoStartThresholdPct: number;
  autoStopThresholdPct: number;
  maxContinuousRuntimeSec: number;
  maxManualRuntimeSec: number;
  minRestartIntervalSec: number;
  dailyMaxRuntimeSec: number;
  maxStartsPerHour: number;
  manualControlEnabled: boolean;
  predictiveModeEnabled: boolean;
}

export interface CalibrationSensorSummary {
  sensorType: SensorType;
  persisted: boolean;
  calibrationRevision: number;
  calibrated?: boolean;
  stepCount?: number;
  normallyOpen?: boolean;
  installationVerified?: boolean;
}

export interface SystemTimeData {
  bootId: number;
  monotonicMs: number;
  timeValidity: TimeValidity;
  wallClockEpochSec: number | null;
  syncAgeSec: number | null;
  timezoneOffsetMinutes: number;
}

export interface HistoryPageResponse<T> {
  recordType: string;
  totalRecords: number;
  limit: number;
  cursor: number;
  items: T[];
  returned: number;
  hasMore: boolean;
  nextCursor: number | null;
}

export interface WaterLevelHistoryItem {
  recordId: number;
  sequence: number;
  bootId: number;
  monotonicMs: number;
  timestamp: number | null;
  timeValidity: TimeValidity;
  configurationRevision: number;
  calibrationRevision: number;
  dataQuality: string;
  sensorType: SensorType;
  waterLevelPct: number | null;
  waterVolumeLiters: number | null;
}

export interface FloatTransitionHistoryItem {
  recordId: number;
  sequence: number;
  bootId: number;
  monotonicMs: number;
  timestamp: number | null;
  timeValidity: TimeValidity;
  configurationRevision: number;
  calibrationRevision: number;
  dataQuality: string;
  previousState: boolean;
  newState: boolean;
  commandedPumpOn: boolean;
}

export type PumpFsmState =
  | 'INITIALIZING'
  | 'DISABLED'
  | 'OFF'
  | 'IDLE'
  | 'START_PENDING'
  | 'RUNNING'
  | 'STOPPING'
  | 'COOLDOWN'
  | 'CONFIGURATION_PENDING'
  | 'FAULT_LOCKOUT';

export interface PumpStatusData {
  pumpState: PumpFsmState;
  commandedRelayState: 'ON' | 'OFF';
  verifiedPhysicalPumpState: 'RUNNING' | 'OFF' | 'UNKNOWN';
  operatingMode: PumpOperatingMode;
  currentSessionDurationSec: number;
  remainingPermittedRuntimeSec: number;
  cooldownRemainingSec: number;
  startAuthorized: boolean;
  physicalActivationPermitted: boolean;
  lastSafetyRejection: string;
  lastStopReason?: string;
  estimatedRemainingFillSec: number | null;
  sessionStartLevelPct?: number | null;
  flowFeedbackAvailable?: boolean;
  verifiedFlowLpm?: number | null;
}

export type SafetyState =
  | 'NORMAL'
  | 'DEGRADED'
  | 'RESTRICTED'
  | 'SHUTDOWN_REQUIRED'
  | 'LOCKOUT'
  | 'RECOVERY_PENDING';

export interface SafetyStatusData {
  safetyState: SafetyState;
  startAuthorized: boolean;
  continueRunningAuthorized: boolean;
  activeFaultCount: number;
  highestFaultSeverity: string;
  lockoutActive: boolean;
  recoveryEligible: boolean;
  maxPermittedRuntimeSec: number;
  restartRestrictionRemainingSec: number;
  rejectionReason: string;
  requiredCorrectiveAction: string;
}

export interface SafetyCapabilitiesData {
  independentOverflowHwAvailable: boolean;
  dryRunHwAvailable: boolean;
  contactorFeedbackAvailable: boolean;
  electricalSensingAvailable: boolean;
  physicalRelayActivationPermitted: boolean;
  predictiveActivationPermitted: boolean;
  safetyBypassSupported: boolean;
}

export interface FaultSummaryItem {
  faultId: number;
  code: string;
  category: string;
  severity: string;
  confidence: string;
  active: boolean;
  acknowledged: boolean;
  latched: boolean;
  correctiveAction: string;
}

export type PredictionModelState =
  | 'UNTRAINED'
  | 'COLLECTING_DATA'
  | 'LEARNING'
  | 'READY'
  | 'DEGRADED'
  | 'STALE'
  | 'INVALIDATED'
  | 'DISABLED'
  | 'UNKNOWN';

export interface PredictionSummaryData {
  view: string;
  overallState: PredictionModelState;
  learningSampleCount: number;
  minRequiredSamples: number;
  modelRevision: number;
  predictiveOperationAvailable: boolean;
  physicalPredictivePumpingEnabled: boolean;
  expectedFillingDurationSec: number | null;
  expectedRefillCycleSec?: number | null;
  estimatedNetFillRateLpm: number | null;
  estimatedNetDepletionLph: number | null;
  estimatedWaterLevelPct: number | null;
  estimatedLevelLowerPct: number | null;
  estimatedLevelUpperPct: number | null;
  estimatedTimeToFullSec: number | null;
  estimatedTimeToFullLowerSec?: number | null;
  estimatedTimeToFullUpperSec?: number | null;
  estimatedTimeToRefillSec: number | null;
  estimatedTimeToRefillLowerSec?: number | null;
  estimatedTimeToRefillUpperSec?: number | null;
  confidenceLevel: 'HIGH' | 'MODERATE' | 'LOW' | 'VERY_LOW' | 'UNAVAILABLE';
  confidenceScorePct: number;
  estimateAgeSec: number;
  modelAgeSec?: number;
  activeRecommendation?: string | null;
}

export type WifiOperatingMode = 'DISABLED' | 'AP' | 'STA' | 'AP+STA';

export interface NetworkStatusData {
  operatingMode: string;
  networkState: string;
  apState?: string;
  apPolicy?: string;
  availability: string;
  connectedSsid: string;
  apSsid?: string;
  staIp: string;
  apIp: string;
  apClientCount?: number;
  hostname: string;
  rssiDbm: number;
  connectionDurationSec: number;
  reconnectionCount: number;
  mdnsActive: boolean;
  bleSupported?: boolean;
  directApUrl?: string;
  supportedModes?: string[];
  timeValidity: TimeValidity;
}

export interface SystemHealthData {
  uptimeSec: number;
  cpuUtilizationSupported: boolean;
  cpuUtilizationPct: number | null;
  freeHeapBytes: number;
  minFreeHeapBytes: number;
  lastLoopDurationUs: number;
  maxLoopDurationUs: number;
  missedLoopDeadlines: number;
  watchdogEnabled: boolean;
  lastShutdownLatencyUs: number;
}

export interface SystemTaskInfo {
  name: string;
  coreAffinity: number;
  priority: number;
  stackBytes: number;
  stackHighWaterFreeBytes: number;
  lastExecDurationUs: number;
  missedDeadlines: number;
}

export interface SystemTasksData {
  cpuUtilizationSupported: boolean;
  multicoreActive: boolean;
  fallbackMode: boolean;
  tasks: SystemTaskInfo[];
}

export interface SystemStorageData {
  kvReady: boolean;
  fsMounted: boolean;
  fsTotalBytes: number;
  fsUsedBytes: number;
  fsFreeBytes: number;
  totalHistoricalRecords: number;
  pendingQueueDepth: number;
  droppedNonCritical: number;
}

export interface StatisticsSummaryData {
  category: string;
  window: string;
  calendarAggregationAvailable: boolean;
  totalPumpingSessions: number;
  completedSessions: number;
  interruptedSessions: number;
  totalCommandedRuntimeSec: number;
  averageFillingDurationSec: number;
  volumetricStatsAvailable?: boolean;
  observedNetDepletionLiters?: number | null;
  criticalFaultCount?: number;
  sensorFailureCount?: number;
}

export type ConnectionStatus =
  | 'CONNECTING'
  | 'CONNECTED'
  | 'RECONNECTING'
  | 'DISCONNECTED'
  | 'STALE_DATA'
  | 'SESSION_EXPIRED'
  | 'TRANSPORT_RESTRICTED';

export type WsTopic =
  | 'device.status'
  | 'sensor.measurement'
  | 'sensor.health'
  | 'sensor.selection'
  | 'pump.status'
  | 'pump.session'
  | 'command.result'
  | 'safety.status'
  | 'fault.active'
  | 'fault.event'
  | 'prediction.status'
  | 'prediction.estimate'
  | 'network.status'
  | 'storage.status'
  | 'system.health'
  | 'configuration.changed'
  | 'diagnostics.status'
  | 'diagnostics.finding'
  | 'diagnostics.performance'
  | 'maintenance.due'
  | 'maintenance.updated';

export type WsMessageType =
  | 'telemetry'
  | 'event'
  | 'snapshot'
  | 'command_result'
  | 'heartbeat'
  | 'error';

export interface WsEnvelope<T = Record<string, unknown>> {
  version: number;
  type: WsMessageType;
  topic: WsTopic;
  sequence: number;
  bootId: string;
  timestamp: number | null;
  uptimeMs: number;
  data: T;
}

// ============================================================================
// Phase 13: Historical Analytics, Energy, Calibration & Admin Settings Types
// ============================================================================

export interface PumpSessionHistoryItem {
  recordId: number;
  sequence: number;
  bootId: number;
  monotonicMs: number;
  timestamp: number | null;
  timeValidity: TimeValidity;
  configurationRevision: number;
  calibrationRevision: number;
  dataQuality: string;
  sessionId: number;
  durationSec: number;
  durationKnown?: boolean;
  normalCompletion: boolean;
  interrupted?: boolean;
  physicalOperationVerified?: boolean;
  timingLearningEligible?: boolean;
  volumetricLearningEligible?: boolean;
  safetyEventCount?: number;
  operatingMode?: PumpOperatingMode;
  primarySensor: SensorType;
  activeMeasurementSource?: SensorType;
  startLevelPct?: number | null;
  endLevelPct?: number | null;
  estimatedVolumeDeltaLiters?: number | null;
}

export interface ConsumptionObservationHistoryItem {
  recordId: number;
  sequence: number;
  bootId: number;
  monotonicMs: number;
  timestamp: number | null;
  timeValidity: TimeValidity;
  configurationRevision: number;
  calibrationRevision: number;
  dataQuality: string;
  sensorType: SensorType;
  observationDurationSec: number;
  floatIntervalOnly: boolean;
  startLevelPct: number | null;
  endLevelPct: number | null;
  observedNetVolumeReductionLiters: number | null;
  uncertaintyPct: number | null;
}

export interface FaultHistoryItem {
  recordId: number;
  sequence: number;
  bootId: number;
  monotonicMs: number;
  timestamp: number | null;
  timeValidity: TimeValidity;
  configurationRevision: number;
  calibrationRevision: number;
  dataQuality: string;
  faultId: number;
  code: string;
  category: string;
  severity: string;
  confidence: string;
  occurrenceCount: number;
  acknowledged: boolean;
  recoveryEligible: boolean;
  relatedSessionId: number;
}

export interface EnergyConfigData {
  enabled: boolean;
  electricalSensingAvailable: boolean;
  ratedInputPowerKw: number | null;
  ratedHorsepower: number | null;
  motorEfficiency: number | null;
  electricityTariff: number | null;
  currencyCode: string;
  tariffSourceNote?: string;
}

export interface EnergyEstimateData {
  energyAvailable: boolean;
  costAvailable: boolean;
  isEstimated: boolean;
  electricalSensingAvailable: boolean;
  powerBasis: string;
  runtimeBasis: string;
  unavailableReason: string;
  effectivePowerKw: number | null;
  estimatedEnergyKwh: number | null;
  estimatedCost: number | null;
  currencyCode: string;
}

export interface AnalyticsSummaryData {
  window: string;
  calendarAggregationAvailable: boolean;
  hasUnsyncedRecords: boolean;
  sessionsScanned: number;
  totalSessionsStored: number;
  completedSessions: number;
  interruptedSessions: number;
  abnormalSessions: number;
  incompleteSessions: number;
  totalCommandedRuntimeSec: number;
  runtimePhysicallyVerified: boolean;
  minFillingDurationSec: number | null;
  avgFillingDurationSec: number | null;
  medianFillingDurationSec: number | null;
  maxFillingDurationSec: number | null;
  earliestSequence: number | null;
  latestSequence: number | null;
  volumetricDepletionAvailable: boolean;
  observedNetDepletionLiters: number | null;
  volumetricObservationCount: number;
  floatIntervalObservationCount: number;
  energy: EnergyEstimateData;
}

export interface PredictionModelsData {
  view: string;
  overallState: PredictionModelState;
  learningSampleCount: number;
  minRequiredSamples: number;
  modelRevision: number;
  predictiveOperationAvailable: boolean;
  physicalPredictivePumpingEnabled: boolean;
  durationModelState: PredictionModelState;
  rateModelState: PredictionModelState;
  floatModelState: PredictionModelState;
  consumptionModelState: PredictionModelState;
  modelAgeSec: number;
}

export interface PredictionDiagnosticsData {
  view: string;
  overallState: PredictionModelState;
  learningSampleCount: number;
  minRequiredSamples: number;
  modelRevision: number;
  lastComputeDurationUs: number;
  lastTrainingDurationUs: number;
  modelDriftDetected: boolean;
  increasingFillingDuration: boolean;
  decliningNetFillRate: boolean;
  durationMaeSec: number | null;
  durationNormalizedMaePct: number | null;
}

export interface CalibrationPreviewPoint {
  index: number;
  rawValue: number;
  referenceValue: number;
}

export interface CalibrationPreviewData {
  sessionActive: boolean;
  sessionId: number;
  sensorType: SensorType;
  samplesCollected: number;
  previousCalibrationPreserved: boolean;
  autoRestartsPump: boolean;
  previewValid: boolean;
  validationMessage: string;
  points: CalibrationPreviewPoint[];
  rawSpan: number | null;
  referenceSpan: number | null;
  countsPerUnit: number | null;
}

export interface NetworkConfigData {
  operatingMode: string;
  apPolicy?: string;
  apSsid?: string;
  apIp?: string;
  apState?: string;
  apClientCount?: number;
  hasStaCredentials: boolean;
  configuredSsid: string;
  hostname: string;
  autoReconnectEnabled: boolean;
  mdnsActive: boolean;
  ntpEnabled: boolean;
  timezoneOffsetMinutes: number;
  bleSupported?: boolean;
  supportedModes?: string[];
}

export interface NetworkModeUpdateResponse {
  commandId: string;
  status: string;
  targetMode: string;
  directApUrl: string;
}

export interface ScannedWifiNetwork {
  ssid: string;
  rssiDbm: number;
  channel: number;
}

export interface UserAccountItem {
  userId: number;
  username: string;
  displayName: string;
  role: 'VIEWER' | 'OPERATOR' | 'SERVICE_TECHNICIAN' | 'ADMINISTRATOR';
  status: 'ACTIVE' | 'DISABLED' | 'EXPIRED';
  activeSessions?: number;
}

export interface SecurityAuditItem {
  eventId: number;
  type: string;
  userId: number;
  channel: string;
  success: boolean;
  detail: string;
  monotonicMs: number;
}

export interface ConfigBackupData {
  backupSchemaVersion: string;
  sanitized: boolean;
  importSupported: boolean;
  configurationRevision: number;
  excludedSecretCategories: string[];
  device: { deviceId: string; firmwareVersion: string };
  sensors?: { primarySensor: SensorType; secondarySensor: SensorType };
  tank?: { geometry: TankGeometryType; configured: boolean; capacityLiters: number; heightMeters: number };
  pump?: {
    mode: PumpOperatingMode;
    maxContinuousRuntimeSec: number;
    minRestartIntervalSec: number;
    maxStartsPerHour: number;
    autoStartThresholdPct: number;
    autoStopThresholdPct: number;
  };
  energy?: EnergyConfigData;
}

// ============================================================================
// Phase 14: Runtime Resource Diagnostics & Operating Profile Types
// ============================================================================

export type ResourcePressureState = 'NORMAL' | 'ELEVATED' | 'HIGH' | 'CRITICAL';
export type OperatingProfile = 'STANDALONE' | 'LOCAL_WEB' | 'MOBILE' | 'CONNECTED' | 'FULL';
export type SystemReadinessState =
  | 'BOOTING'
  | 'INITIALIZING'
  | 'CONFIGURATION_REQUIRED'
  | 'CALIBRATION_REQUIRED'
  | 'OPERATIONAL'
  | 'DEGRADED'
  | 'RESOURCE_RESTRICTED'
  | 'RECOVERY_REQUIRED'
  | 'SAFE_MODE'
  | 'CRITICAL_FAILURE';

export interface SystemResourcesData {
  resourcePressure: ResourcePressureState;
  operatingProfile: OperatingProfile;
  systemReadiness: SystemReadinessState;
  criticalControlProtected: boolean;
  hardware: {
    chipModel: string;
    chipRevision: number;
    chipCores: number;
    cpuFreqMhz: number;
    physicalFlashBytes: number;
    appPartitionBytes: number;
    sketchSizeBytes: number;
    psramSizeBytes: number;
    freePsramBytes: number;
  };
  heap: {
    totalHeapBytes: number;
    freeInternalHeapBytes: number;
    minFreeHeapBytes: number;
    largestFreeBlockBytes: number;
    fragmentationPct: number;
    minTaskStackFreeBytes: number;
  };
  admission: {
    allowNewWsClients: boolean;
    allowHistoricalExport: boolean;
    allowBackgroundTraining: boolean;
    effectiveHistoryPageLimit: number;
    telemetryIntervalMultiplier: number;
    allocationFailures: number;
    queueSaturationEvents: number;
    restrictionEvents: number;
  };
  compileFeatures: {
    webServer: boolean;
    webSocket: boolean;
    historicalAnalytics: boolean;
    historicalExport: boolean;
    extendedDiagnostics: boolean;
    ble: boolean;
    firebase: boolean;
    ota: boolean;
  };
  ble?: {
    available: boolean;
    enabled: boolean;
    advertising: boolean;
    connected: boolean;
    connectedClients: number;
    pairingWindowOpen: boolean;
    pairingRemainingSec: number;
    resourceRestricted: boolean;
    state: string;
    advertisingName: string;
    bondCount: number;
    maxBonds: number;
    negotiatedMtu: number;
  };
}

export interface SystemProfileData {
  activeProfile: OperatingProfile;
  supportedProfiles: OperatingProfile[];
  futureProfiles: OperatingProfile[];
  autoStartsPumpOnChange: boolean;
}

// ============================================================================
// Phase 16: Predictive Maintenance & Advanced Fault Diagnostics Types
// ============================================================================

export type HealthIndicator =
  | 'UNKNOWN'
  | 'HEALTHY'
  | 'MONITORING'
  | 'ATTENTION_REQUIRED'
  | 'INVESTIGATION_REQUIRED';

export type BaselineReadinessState =
  | 'UNTRAINED'
  | 'COLLECTING_DATA'
  | 'LEARNING'
  | 'READY'
  | 'DEGRADED'
  | 'STALE'
  | 'INVALIDATED';

export type DiagnosticTrendDirection =
  | 'INSUFFICIENT'
  | 'IMPROVING'
  | 'STABLE'
  | 'DETERIORATING';

export type DiagnosticConfidence = 'UNAVAILABLE' | 'VERY_LOW' | 'LOW' | 'MODERATE' | 'HIGH';

export type DiagnosticCapabilityState =
  | 'SUPPORTED'
  | 'PARTIALLY_SUPPORTED'
  | 'NOT_SUPPORTED'
  | 'INSUFFICIENT_DATA'
  | 'CALIBRATION_REQUIRED'
  | 'DISABLED';

export type MaintenanceCategory =
  | 'PUMP_INSPECTION'
  | 'PUMP_SERVICING'
  | 'PIPE_INSPECTION'
  | 'SENSOR_INSPECTION'
  | 'CALIBRATION_REVIEW'
  | 'TANK_CLEANING'
  | 'ELECTRICAL_INSPECTION'
  | 'CONTROLLER_INSPECTION';

export interface DiagnosticStatusData {
  overallHealth: HealthIndicator;
  pumpHealth: HealthIndicator;
  sensorHealth: HealthIndicator;
  waterSystemHealth: HealthIndicator;
  controllerHealth: HealthIndicator;
  maintenanceHealth: HealthIndicator;
  pumpBaselineReadiness: BaselineReadinessState;
  depletionBaselineReadiness: BaselineReadinessState;
  overallConfidence: DiagnosticConfidence;
  activeFindingCount: number;
  dueScheduleCount: number;
  overdueScheduleCount: number;
  eligibleSessionsCount: number;
  excludedSessionsCount: number;
  resourceDeferred: boolean;
  postMaintenanceVerifying: boolean;
  shortStatus: string;
  remainingUsefulLifeSupported: boolean;
}

export interface DiagnosticCapabilitiesData {
  pumpPerformanceMonitoring: DiagnosticCapabilityState;
  abnormalDepletionAnalysis: DiagnosticCapabilityState;
  excessiveCyclingDetection: DiagnosticCapabilityState;
  sensorDegradationDiagnostics: DiagnosticCapabilityState;
  secondarySensorCrossCheck: DiagnosticCapabilityState;
  timeOfDayPatternAnalysis: DiagnosticCapabilityState;
  predictionResidualAnalysis: DiagnosticCapabilityState;
  motorCurrentMonitoring: DiagnosticCapabilityState;
  supplyVoltageMonitoring: DiagnosticCapabilityState;
  electricalPowerMonitoring: DiagnosticCapabilityState;
  flowMeterVerification: DiagnosticCapabilityState;
  motorTemperatureMonitoring: DiagnosticCapabilityState;
  vibrationMonitoring: DiagnosticCapabilityState;
  contactorAuxiliaryFeedback: DiagnosticCapabilityState;
  independentDryRunHardware: DiagnosticCapabilityState;
  sourceWaterSensing: DiagnosticCapabilityState;
}

export interface DiagnosticFindingData {
  findingId: number;
  code: string;
  category: string;
  classification: string;
  severity: string;
  confidence: DiagnosticConfidence;
  status: string;
  firstObservedSec: number;
  lastObservedSec: number;
  observationCount: number;
  baselineValue: number;
  currentValue: number;
  deviationPct: number;
  suspectedCauses: string;
  recommendedAction: string;
  requiredVerification: string;
  configRevision: number;
  modelRevision: number;
  safetyEvaluationRequested: boolean;
}

export interface PumpPerformanceDiagData {
  health: HealthIndicator;
  baselineReadiness: BaselineReadinessState;
  fillDurationTrend: DiagnosticTrendDirection;
  netFillRateTrend: DiagnosticTrendDirection;
  cyclingTrend: DiagnosticTrendDirection;
  eligibleSessions: number;
  baselineFillDurationSec: number;
  recentFillDurationSec: number;
  fillDurationDeviationPct: number;
  baselineNetFillRateLpm: number;
  recentNetFillRateLpm: number;
  netFillRateDeviationPct: number;
  rateBasisNote: string;
  pumpEfficiencySupported: boolean;
}

export interface SensorPerformanceDiagData {
  health: HealthIndicator;
  baselineSensorNoise: number;
  recentSensorNoise: number;
  predictionMaeSec: number;
  autoRecalibrationEnabled: boolean;
}

export interface DepletionDiagData {
  health: HealthIndicator;
  baselineReadiness: BaselineReadinessState;
  depletionTrend: DiagnosticTrendDirection;
  baselineDepletionLph: number;
  recentDepletionLph: number;
  classificationNote: string;
}

export interface SabiDudeSummaryData {
  schemaVersion: string;
  onDeviceLlm: boolean;
  cloudRequiredForDiagnostics: boolean;
  overallHealth: HealthIndicator;
  shortStatus: string;
  confidence: DiagnosticConfidence;
  activeSafetyFaults: number;
  capabilities: DiagnosticCapabilitiesData;
  activeFindings: DiagnosticFindingData[];
}

export interface MaintenanceScheduleData {
  category: MaintenanceCategory;
  enabled: boolean;
  intervalRuntimeHours: number;
  intervalStartCount: number;
  intervalCalendarDays: number;
  lastCompletedHours: number;
  lastCompletedStarts: number;
  due: boolean;
  overdue: boolean;
}

export interface MaintenanceRecordData {
  recordId: number;
  category: MaintenanceCategory;
  completedUptimeSec: number;
  operatingHoursAtService: number;
  startCountAtService: number;
  relatedFindingId: number;
  technicianId: string;
  notes: string;
  verificationPending: boolean;
  improvementVerified: boolean;
}

// ============================================================================
// Phase 18.1: Domestic Public Home & Display Settings Types
// ============================================================================

export type DomesticHealthCategory =
  | 'NORMAL'
  | 'ATTENTION_REQUIRED'
  | 'PUMP_STOPPED_PROTECTION';

export interface DomesticWarningItem {
  title: string;
  message: string;
  action: string;
  isProtectionStop: boolean;
}

export interface PublicHomeData {
  branding: string;
  deviceName: string;
  deviceId: string;
  firmwareVersion: string;
  waterLevel: {
    primarySensor: SensorType;
    sourceClassification: 'MEASURED' | 'ESTIMATED' | 'STALE' | 'UNAVAILABLE';
    sensorStatus: 'GOOD' | 'CHECK_SENSOR' | 'CALIBRATION_NEEDED' | 'UNAVAILABLE';
    measurementValid: boolean;
    tankCapacityLiters: number | null;
    waterLevelPct: number | null;
    waterVolumeLiters: number | null;
    floatSwitchState: FloatSwitchState | null;
  };
  pump: {
    state: 'OFF' | 'RUNNING' | 'COOLDOWN' | 'STOPPED_PROTECTION';
    operatingMode: 'AUTOMATIC' | 'MANUAL' | 'OFF';
    running: boolean;
    currentSessionSec: number;
    cooldownRemainingSec: number;
    todayRuntimeSec: number | null;
    todayRuntimeReliable: boolean;
  };
  estimate: {
    source: 'ESTIMATED' | 'UNAVAILABLE';
    targetLabel: string | null;
    timeToTargetSec: number | null;
    confidencePct: number;
  };
  health: {
    category: DomesticHealthCategory;
    label: string;
    headline: string;
    recommendedAction: string;
    resetRequired: boolean;
    warnings: DomesticWarningItem[];
  };
  setupRecommended: boolean;
  factoryDefaultPasswordActive: boolean;
}

export interface DisplayConfigData {
  contrast: number;
  minContrast: number;
  maxContrast: number;
  defaultContrast: number;
  sleepTimeoutSec: number;
  allowedTimeoutsSec: number[];
}

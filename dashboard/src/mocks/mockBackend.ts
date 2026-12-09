import type { ApiEnvelope, ApiMeta, PublicStatusResponse, PumpOperatingMode } from '../types/api';
import type {
  AuthSessionResponse,
  AuthStatusResponse,
  CsrfResponse,
  LoginRequest,
  LoginResponse,
  Permission,
  RecoveryRequest,
  RecoveryResponse,
  SetupRequest,
  SetupResponse,
  SetupStatusResponse,
  TransportSecurityMode,
  UserRole,
} from '../types/auth';
import type { CommandQueuedData, CommandStatusData } from '../types/commands';
import type {
  AnalyticsSummaryData,
  CalibrationPreviewData,
  ConfigBackupData,
  ConsumptionObservationHistoryItem,
  DiagnosticCapabilitiesData,
  DiagnosticFindingData,
  DisplayConfigData,
  EnergyConfigData,
  FaultHistoryItem,
  MaintenanceCategory,
  MaintenanceRecordData,
  MaintenanceScheduleData,
  NetworkConfigData,
  OperatingProfile,
  PredictionDiagnosticsData,
  PredictionModelsData,
  PublicHomeData,
  PumpSessionHistoryItem,
  ScannedWifiNetwork,
  SecurityAuditItem,
  SystemResourcesData,
  TankGeometryType,
  WsEnvelope,
  WsTopic,
} from '../types/telemetry';
import type { SensorType } from '../types/api';
import {
  __TANKVIEW_MOCK_ONLY_MARKER__,
  createScenarioSnapshot,
  type MockDeviceSnapshot,
  type MockScenarioId,
} from './scenarios';

void __TANKVIEW_MOCK_ONLY_MARKER__;

const ROLE_PERMISSIONS: Record<UserRole, Permission[]> = {
  VIEWER: [
    'DEVICE_READ',
    'SENSOR_READ',
    'PUMP_READ',
    'SAFETY_READ',
    'HISTORY_READ',
    'STATISTICS_READ',
    'PREDICTION_READ',
    'NETWORK_READ',
  ],
  OPERATOR: [
    'DEVICE_READ',
    'SENSOR_READ',
    'PUMP_READ',
    'PUMP_START',
    'PUMP_STOP',
    'PUMP_MODE_CHANGE',
    'SAFETY_READ',
    'FAULT_ACKNOWLEDGE',
    'HISTORY_READ',
    'STATISTICS_READ',
    'PREDICTION_READ',
    'NETWORK_READ',
  ],
  SERVICE_TECHNICIAN: [
    'DEVICE_READ',
    'SENSOR_READ',
    'SENSOR_CONFIGURE',
    'SENSOR_CALIBRATE',
    'PUMP_READ',
    'PUMP_START',
    'PUMP_STOP',
    'PUMP_MODE_CHANGE',
    'PUMP_CONFIGURE',
    'SAFETY_READ',
    'FAULT_ACKNOWLEDGE',
    'FAULT_RESET_REQUEST',
    'HISTORY_READ',
    'STATISTICS_READ',
    'PREDICTION_READ',
    'PREDICTION_RESET',
    'NETWORK_READ',
    'NETWORK_CONFIGURE',
    'SYSTEM_DIAGNOSTICS',
  ],
  ADMINISTRATOR: [
    'DEVICE_READ',
    'SENSOR_READ',
    'SENSOR_CONFIGURE',
    'SENSOR_CALIBRATE',
    'PUMP_READ',
    'PUMP_START',
    'PUMP_STOP',
    'PUMP_MODE_CHANGE',
    'PUMP_CONFIGURE',
    'SAFETY_READ',
    'FAULT_ACKNOWLEDGE',
    'FAULT_RESET_REQUEST',
    'HISTORY_READ',
    'STATISTICS_READ',
    'PREDICTION_READ',
    'PREDICTION_RESET',
    'NETWORK_READ',
    'NETWORK_CONFIGURE',
    'SYSTEM_DIAGNOSTICS',
    'USER_MANAGE',
    'SECURITY_CONFIGURE',
    'SECURITY_AUDIT_READ',
  ],
};

interface MockUser {
  userId: number;
  username: string;
  displayName: string;
  role: UserRole;
  status?: 'ACTIVE' | 'DISABLED';
  devPassphrase: string;
}

interface MockSession {
  sessionId: string;
  csrfToken: string;
  user: MockUser;
  credentialRevision: number;
  mustChangePassword?: boolean;
}

export interface MockHttpResult {
  status: number;
  headers: Record<string, string>;
  body: unknown;
}

type WsListener = (frame: WsEnvelope) => void;

const MOCK_PHYSICAL_CHALLENGE = 'MOCK99';

class TankViewMockBackend {
  private scenarioId: MockScenarioId = 'float_default';
  private snapshot: MockDeviceSnapshot = createScenarioSnapshot('float_default');
  private setupCompleted = true;
  private physicalAuthActive = false;
  private physicalAuthRemainingSec = 0;
  private transportSecurityMode: TransportSecurityMode = 'TLS_ACTIVE';
  private configRevision = 12;
  private reqCounter = 1;
  private cmdCounter = 1;
  private wsSeq = 1;
  private bootNum = 1;
  private failedLogins = 0;
  private rateLimitUntilMs = 0;
  private session: MockSession | null = null;
  private displayContrast = 200;
  private displayTimeoutSec = 0;
  private factoryDefaultPasswordActive = false;
  private commands = new Map<string, CommandStatusData>();
  private wsListeners = new Set<WsListener>();
  private tickTimer: ReturnType<typeof setInterval> | null = null;

  private users: MockUser[] = [
    { userId: 1, username: 'admin', displayName: 'Facility Administrator', role: 'ADMINISTRATOR', status: 'ACTIVE', devPassphrase: 'TankView!Admin2026' },
    { userId: 2, username: 'operator', displayName: 'Pump Operator', role: 'OPERATOR', status: 'ACTIVE', devPassphrase: 'TankView!Oper2026' },
    { userId: 3, username: 'tech', displayName: 'Service Technician', role: 'SERVICE_TECHNICIAN', status: 'ACTIVE', devPassphrase: 'TankView!Tech2026' },
    { userId: 4, username: 'viewer', displayName: 'Read-Only Viewer', role: 'VIEWER', status: 'ACTIVE', devPassphrase: 'TankView!View2026' },
  ];

  // Phase 13 state: Energy config, bounded histories, calibration session, network & audit
  private energyConfig: EnergyConfigData = {
    enabled: false,
    electricalSensingAvailable: false,
    ratedInputPowerKw: null,
    ratedHorsepower: null,
    motorEfficiency: null,
    electricityTariff: null,
    currencyCode: 'NGN',
    tariffSourceNote: 'user_configured_no_hardcoded_default',
  };
  private calSession: {
    active: boolean;
    sessionId: number;
    sensorType: SensorType;
    samples: Array<{ rawValue: number; referenceValue: number }>;
  } = { active: false, sessionId: 0, sensorType: 'NONE', samples: [] };
  private networkConfig: NetworkConfigData = {
    operatingMode: 'AP_STA',
    hasStaCredentials: true,
    configuredSsid: 'Sightek-Facility-LAN',
    hostname: 'tankview.local',
    autoReconnectEnabled: true,
    mdnsActive: true,
    ntpEnabled: true,
    timezoneOffsetMinutes: 60,
  };
  private scannedNetworks: ScannedWifiNetwork[] = [
    { ssid: 'Sightek-Facility-LAN', rssiDbm: -54, channel: 6 },
    { ssid: 'Estate-Borehole-Net', rssiDbm: -71, channel: 11 },
    { ssid: 'Backup-Router-2G', rssiDbm: -80, channel: 1 },
  ];
  private auditEvents: SecurityAuditItem[] = [
    { eventId: 103, type: 'AUTH_LOGIN_SUCCESS', userId: 1, channel: 'rest', success: true, detail: 'session_created', monotonicMs: 18_100_000 },
    { eventId: 102, type: 'CONFIG_UPDATED', userId: 1, channel: 'rest', success: true, detail: 'tank_geometry_rev_12', monotonicMs: 14_200_000 },
    { eventId: 101, type: 'CALIBRATION_COMMIT', userId: 3, channel: 'rest', success: true, detail: 'PRESSURE_HX710_rev_2', monotonicMs: 9_600_000 },
  ];
  private activeProfile: OperatingProfile = 'LOCAL_WEB';
  private mockDiagFindings: DiagnosticFindingData[] = [
    {
      findingId: 1,
      code: 'PUMP_FILL_SLOWING',
      category: 'PUMP_PERFORMANCE',
      classification: 'SUSPECTED_EQUIPMENT_PROBLEM',
      severity: 'WARNING',
      confidence: 'MODERATE',
      status: 'ACTIVE',
      firstObservedSec: 12_400,
      lastObservedSec: 17_900,
      observationCount: 3,
      baselineValue: 880,
      currentValue: 1120,
      deviationPct: 27.3,
      suspectedCauses: 'Pump wear, inlet restriction, low supply voltage, or concurrent draw',
      recommendedAction: 'Inspect water supply, pump inlet, and pipes; verify voltage with qualified technician',
      requiredVerification: 'Compare next 3 normal filling sessions after inspection',
      configRevision: 12,
      modelRevision: 4,
      safetyEvaluationRequested: false,
    },
  ];
  private mockMaintSchedules: MaintenanceScheduleData[] = [
    { category: 'PUMP_INSPECTION', enabled: true, intervalRuntimeHours: 250, intervalStartCount: 500, intervalCalendarDays: 90, lastCompletedHours: 120, lastCompletedStarts: 240, due: true, overdue: false },
    { category: 'SENSOR_INSPECTION', enabled: true, intervalRuntimeHours: 0, intervalStartCount: 300, intervalCalendarDays: 60, lastCompletedHours: 0, lastCompletedStarts: 180, due: false, overdue: false },
    { category: 'CALIBRATION_REVIEW', enabled: true, intervalRuntimeHours: 0, intervalStartCount: 0, intervalCalendarDays: 180, lastCompletedHours: 0, lastCompletedStarts: 0, due: false, overdue: false },
    { category: 'PIPE_INSPECTION', enabled: true, intervalRuntimeHours: 300, intervalStartCount: 600, intervalCalendarDays: 120, lastCompletedHours: 120, lastCompletedStarts: 240, due: false, overdue: false },
    { category: 'CONTROLLER_INSPECTION', enabled: true, intervalRuntimeHours: 0, intervalStartCount: 0, intervalCalendarDays: 90, lastCompletedHours: 0, lastCompletedStarts: 0, due: false, overdue: false },
  ];
  private mockMaintRecords: MaintenanceRecordData[] = [
    {
      recordId: 1,
      category: 'TANK_CLEANING',
      completedUptimeSec: 4200,
      operatingHoursAtService: 118,
      startCountAtService: 235,
      relatedFindingId: 0,
      technicianId: 'tech',
      notes: 'Flushed sediment and verified float travel',
      verificationPending: false,
      improvementVerified: true,
    },
  ];
  private mockMaintRecordCounter = 2;
  private seededSessions: PumpSessionHistoryItem[] = [
    { recordId: 306, sequence: 18, bootId: 1, monotonicMs: 17_900_000, timestamp: Math.floor(Date.now() / 1000) - 1800, timeValidity: 'VALID_SYNCED', configurationRevision: 12, calibrationRevision: 2, dataQuality: 'VALID', sessionId: 18, durationSec: 880, durationKnown: true, normalCompletion: true, interrupted: false, physicalOperationVerified: false, timingLearningEligible: true, volumetricLearningEligible: true, safetyEventCount: 0, operatingMode: 'AUTOMATIC', primarySensor: 'PRESSURE_HX710', activeMeasurementSource: 'PRESSURE_HX710', startLevelPct: 24.5, endLevelPct: 90.0, estimatedVolumeDeltaLiters: 1310 },
    { recordId: 305, sequence: 17, bootId: 1, monotonicMs: 14_100_000, timestamp: Math.floor(Date.now() / 1000) - 7200, timeValidity: 'VALID_SYNCED', configurationRevision: 12, calibrationRevision: 2, dataQuality: 'VALID', sessionId: 17, durationSec: 920, durationKnown: true, normalCompletion: true, interrupted: false, physicalOperationVerified: false, timingLearningEligible: true, volumetricLearningEligible: true, safetyEventCount: 0, operatingMode: 'AUTOMATIC', primarySensor: 'PRESSURE_HX710', activeMeasurementSource: 'PRESSURE_HX710', startLevelPct: 23.0, endLevelPct: 90.2, estimatedVolumeDeltaLiters: 1344 },
    { recordId: 304, sequence: 16, bootId: 1, monotonicMs: 10_500_000, timestamp: Math.floor(Date.now() / 1000) - 18_000, timeValidity: 'VALID_SYNCED', configurationRevision: 12, calibrationRevision: 2, dataQuality: 'INCOMPLETE', sessionId: 16, durationSec: 410, durationKnown: true, normalCompletion: false, interrupted: true, physicalOperationVerified: false, timingLearningEligible: false, volumetricLearningEligible: false, safetyEventCount: 1, operatingMode: 'MANUAL', primarySensor: 'PRESSURE_HX710', activeMeasurementSource: 'PRESSURE_HX710', startLevelPct: 30.0, endLevelPct: 61.5, estimatedVolumeDeltaLiters: 630 },
    { recordId: 303, sequence: 15, bootId: 1, monotonicMs: 6_200_000, timestamp: null, timeValidity: 'UNSYNCHRONIZED', configurationRevision: 11, calibrationRevision: 1, dataQuality: 'VALID', sessionId: 15, durationSec: 1940, durationKnown: true, normalCompletion: true, interrupted: false, physicalOperationVerified: false, timingLearningEligible: false, volumetricLearningEligible: false, safetyEventCount: 0, operatingMode: 'AUTOMATIC', primarySensor: 'FLOAT_SWITCH', activeMeasurementSource: 'FLOAT_SWITCH', startLevelPct: null, endLevelPct: null, estimatedVolumeDeltaLiters: null },
    { recordId: 302, sequence: 14, bootId: 1, monotonicMs: 3_100_000, timestamp: Math.floor(Date.now() / 1000) - 43_200, timeValidity: 'VALID_SYNCED', configurationRevision: 12, calibrationRevision: 2, dataQuality: 'VALID', sessionId: 14, durationSec: 895, durationKnown: true, normalCompletion: true, interrupted: false, physicalOperationVerified: false, timingLearningEligible: true, volumetricLearningEligible: true, safetyEventCount: 0, operatingMode: 'AUTOMATIC', primarySensor: 'PRESSURE_HX710', activeMeasurementSource: 'PRESSURE_HX710', startLevelPct: 25.2, endLevelPct: 89.8, estimatedVolumeDeltaLiters: 1292 },
  ];
  private seededObservations: ConsumptionObservationHistoryItem[] = [
    { recordId: 403, sequence: 9, bootId: 1, monotonicMs: 16_800_000, timestamp: Math.floor(Date.now() / 1000) - 3600, timeValidity: 'VALID_SYNCED', configurationRevision: 12, calibrationRevision: 2, dataQuality: 'VALID', sensorType: 'PRESSURE_HX710', observationDurationSec: 3600, floatIntervalOnly: false, startLevelPct: 84.0, endLevelPct: 71.5, observedNetVolumeReductionLiters: 250.0, uncertaintyPct: 1.5 },
    { recordId: 402, sequence: 8, bootId: 1, monotonicMs: 12_900_000, timestamp: Math.floor(Date.now() / 1000) - 10_800, timeValidity: 'VALID_SYNCED', configurationRevision: 12, calibrationRevision: 2, dataQuality: 'VALID', sensorType: 'PRESSURE_HX710', observationDurationSec: 5400, floatIntervalOnly: false, startLevelPct: 71.5, endLevelPct: 52.0, observedNetVolumeReductionLiters: 390.0, uncertaintyPct: 1.5 },
    { recordId: 401, sequence: 7, bootId: 1, monotonicMs: 8_200_000, timestamp: null, timeValidity: 'UNSYNCHRONIZED', configurationRevision: 11, calibrationRevision: 1, dataQuality: 'VALID', sensorType: 'FLOAT_SWITCH', observationDurationSec: 7200, floatIntervalOnly: true, startLevelPct: null, endLevelPct: null, observedNetVolumeReductionLiters: null, uncertaintyPct: null },
  ];
  private seededFaultHistory: FaultHistoryItem[] = [
    { recordId: 503, sequence: 5, bootId: 1, monotonicMs: 15_200_000, timestamp: Math.floor(Date.now() / 1000) - 5400, timeValidity: 'VALID_SYNCED', configurationRevision: 12, calibrationRevision: 2, dataQuality: 'VALID', faultId: 204, code: 'MAX_RUNTIME_EXCEEDED', category: 'PUMP', severity: 'CRITICAL', confidence: 'CONFIRMED', occurrenceCount: 1, acknowledged: true, recoveryEligible: true, relatedSessionId: 16 },
    { recordId: 502, sequence: 4, bootId: 1, monotonicMs: 9_400_000, timestamp: Math.floor(Date.now() / 1000) - 21_600, timeValidity: 'VALID_SYNCED', configurationRevision: 12, calibrationRevision: 2, dataQuality: 'VALID', faultId: 203, code: 'SENSOR_STALE_DATA', category: 'SENSOR', severity: 'WARNING', confidence: 'SUSPECTED', occurrenceCount: 2, acknowledged: true, recoveryEligible: true, relatedSessionId: 15 },
    { recordId: 501, sequence: 3, bootId: 1, monotonicMs: 4_100_000, timestamp: null, timeValidity: 'UNSYNCHRONIZED', configurationRevision: 11, calibrationRevision: 1, dataQuality: 'VALID', faultId: 202, code: 'DRY_RUN_SUSPECTED', category: 'HYDRAULIC', severity: 'WARNING', confidence: 'SUSPECTED', occurrenceCount: 1, acknowledged: false, recoveryEligible: true, relatedSessionId: 14 },
  ];

  private computeMockEnergy(totalRuntimeSec: number): AnalyticsSummaryData['energy'] {
    const cfg = this.energyConfig;
    let kw: number | null = null;
    let basis = 'UNCONFIGURED';
    let reason = 'ratedInputPowerKw or ratedHorsepower must be configured';
    if (cfg.ratedInputPowerKw && cfg.ratedInputPowerKw > 0) {
      kw = cfg.ratedInputPowerKw;
      basis = 'RATED_INPUT_POWER_KW';
      reason = '';
    } else if (cfg.ratedHorsepower && cfg.ratedHorsepower > 0) {
      if (!cfg.motorEfficiency || cfg.motorEfficiency < 0.15) {
        reason = 'motorEfficiency required for mechanical HP estimation';
      } else {
        kw = +((cfg.ratedHorsepower * 0.746) / cfg.motorEfficiency).toFixed(3);
        basis = 'MECHANICAL_HP_WITH_EFFICIENCY';
        reason = '';
      }
    }
    const kwh = kw !== null ? +(kw * (totalRuntimeSec / 3600)).toFixed(3) : null;
    const cost = kwh !== null && cfg.electricityTariff && cfg.electricityTariff > 0
      ? +(kwh * cfg.electricityTariff).toFixed(2)
      : null;
    return {
      energyAvailable: kwh !== null,
      costAvailable: cost !== null,
      isEstimated: true,
      electricalSensingAvailable: false,
      powerBasis: basis,
      runtimeBasis: 'commanded_runtime',
      unavailableReason: reason,
      effectivePowerKw: kw,
      estimatedEnergyKwh: kwh,
      estimatedCost: cost,
      currencyCode: cfg.currencyCode || 'NGN',
    };
  }

  private sanitizeCsvCell(val: string): string {
    const hazard = /^[=+\-@\t\r]/.test(val);
    const needsQuotes = hazard || /[,"\n\r]/.test(val);
    const clean = val.replace(/\r|\n/g, ' ').replace(/"/g, '""');
    const prefixed = hazard ? `'${clean}` : clean;
    return needsQuotes ? `"${prefixed}"` : prefixed;
  }

  private bootId(): string {
    return `boot-${String(this.bootNum).padStart(3, '0')}`;
  }

  getScenarioId(): MockScenarioId {
    return this.scenarioId;
  }

  getPhysicalChallengeHint(): string {
    return MOCK_PHYSICAL_CHALLENGE;
  }

  getTransportMode(): TransportSecurityMode {
    return this.transportSecurityMode;
  }

  isSetupCompleted(): boolean {
    return this.setupCompleted;
  }

  setSetupCompleted(completed: boolean): void {
    this.setupCompleted = completed;
    if (!completed) {
      this.session = null;
      this.physicalAuthActive = true;
      this.physicalAuthRemainingSec = 180;
    }
  }

  setFactoryDefaultPasswordActive(active: boolean): void {
    this.factoryDefaultPasswordActive = active;
    if (active) {
      this.session = null;
    }
  }

  private buildPublicHomeData(): PublicHomeData {
    const s = this.snapshot.sensor;
    const p = this.snapshot.pump;
    const sf = this.snapshot.safety;
    const pred = this.snapshot.prediction;
    const isFloat = s.primarySensor === 'FLOAT_SWITCH';
    const isLocked = Boolean(sf.lockoutActive || sf.safetyState === 'LOCKOUT' || sf.safetyState === 'SHUTDOWN_REQUIRED');
    const warnings = this.snapshot.faults
      .filter((f) => f.active)
      .slice(0, 4)
      .map((f) => ({
        title: f.code === 'MAX_RUNTIME_EXCEEDED' ? 'Pump ran too long' : f.code === 'SENSOR_UNAVAILABLE' ? 'Sensor disconnected' : 'Attention required',
        message: f.code ? `Check system (${f.code.replace(/_/g, ' ').toLowerCase()}).` : 'Check controller status.',
        action: f.correctiveAction || 'Inspect tank and sensor.',
        isProtectionStop: Boolean(f.latched || f.severity === 'CRITICAL'),
      }));
    const category = isLocked
      ? 'PUMP_STOPPED_PROTECTION'
      : warnings.length > 0 || s.sensorHealth !== 'HEALTHY'
        ? 'ATTENTION_REQUIRED'
        : 'NORMAL';
    const label =
      category === 'PUMP_STOPPED_PROTECTION'
        ? 'Pump stopped for protection'
        : category === 'ATTENTION_REQUIRED'
          ? 'Attention required'
          : 'Normal';
    const simpleMode =
      p.operatingMode === 'AUTOMATIC' || p.operatingMode === 'MANUAL' ? p.operatingMode : 'OFF';
    const simplePumpState = isLocked
      ? 'STOPPED_PROTECTION'
      : p.commandedRelayState === 'ON'
        ? 'RUNNING'
        : p.cooldownRemainingSec > 0
          ? 'COOLDOWN'
          : 'OFF';
    const targetSec =
      p.commandedRelayState === 'ON'
        ? pred.estimatedTimeToFullSec
        : pred.estimatedTimeToRefillSec;
    const targetLabel =
      targetSec !== null
        ? p.commandedRelayState === 'ON'
          ? 'Full'
          : 'Next refill'
        : null;
    return {
      branding: 'TankView',
      deviceName: this.snapshot.deviceInfo.deviceName,
      deviceId: this.snapshot.deviceInfo.deviceId,
      firmwareVersion: this.snapshot.deviceInfo.firmwareVersion,
      waterLevel: {
        primarySensor: s.primarySensor,
        sourceClassification: !s.measurementValid
          ? 'UNAVAILABLE'
          : s.sourceClassification === 'ESTIMATED'
            ? 'ESTIMATED'
            : 'MEASURED',
        sensorStatus:
          s.calibrationStatus === 'UNCALIBRATED' && !isFloat
            ? 'CALIBRATION_NEEDED'
            : s.measurementValid && s.sensorHealth === 'HEALTHY'
              ? 'GOOD'
              : s.measurementValid
                ? 'CHECK_SENSOR'
                : 'UNAVAILABLE',
        measurementValid: s.measurementValid,
        tankCapacityLiters: this.snapshot.deviceConfig.tank?.capacityLiters ?? null,
        waterLevelPct: isFloat ? null : s.waterLevelPct,
        waterVolumeLiters: isFloat ? null : s.waterVolumeLiters,
        floatSwitchState: isFloat ? (s.floatSwitchState ?? 'UNKNOWN') : null,
      },
      pump: {
        state: simplePumpState,
        operatingMode: simpleMode,
        running: p.commandedRelayState === 'ON',
        currentSessionSec: p.currentSessionDurationSec,
        cooldownRemainingSec: p.cooldownRemainingSec,
        todayRuntimeSec: 1140 + p.currentSessionDurationSec,
        todayRuntimeReliable: true,
      },
      estimate: {
        source: targetSec !== null ? 'ESTIMATED' : 'UNAVAILABLE',
        targetLabel,
        timeToTargetSec: targetSec,
        confidencePct: pred.confidenceScorePct,
      },
      health: {
        category,
        label,
        headline: warnings[0]?.title ?? (category === 'NORMAL' ? 'System normal' : label),
        recommendedAction:
          warnings[0]?.action ??
          (category === 'NORMAL'
            ? 'Everything is working normally.'
            : 'Inspect tank and sensor, then reset protection if needed.'),
        resetRequired: isLocked,
        warnings,
      },
      setupRecommended: Boolean(!s.installationVerified || this.factoryDefaultPasswordActive),
      factoryDefaultPasswordActive: this.factoryDefaultPasswordActive,
    };
  }

  setTransportMode(mode: TransportSecurityMode): void {
    this.transportSecurityMode = mode;
    this.snapshot.transportSecurityMode = mode;
  }

  triggerPhysicalAuth(): void {
    this.physicalAuthActive = true;
    this.physicalAuthRemainingSec = 180;
  }

  simulateDeviceRestart(): void {
    this.bootNum += 1;
    this.wsSeq = 1;
    this.snapshot.deviceInfo.uptimeSec = 4;
    this.snapshot.publicStatus.uptimeSec = 4;
    this.snapshot.systemTime.bootId = this.bootNum;
    this.snapshot.pump.pumpState = 'IDLE';
    this.snapshot.pump.commandedRelayState = 'OFF';
    this.snapshot.pump.verifiedPhysicalPumpState = 'OFF';
    this.snapshot.pump.currentSessionDurationSec = 0;
    this.emitFrame('heartbeat', 'system.health', this.snapshot.systemHealth);
  }

  setSimulatedWaterLevel(pct: number): void {
    const clamped = Math.max(0, Math.min(100, pct));
    if (this.snapshot.sensor.primarySensor === 'FLOAT_SWITCH') {
      this.snapshot.sensor.floatSwitchState = clamped >= 85 ? 'THRESHOLD_REACHED' : 'BELOW_THRESHOLD';
    } else {
      const h = this.snapshot.deviceConfig.tank?.heightMeters ?? 2.0;
      const cap = this.snapshot.deviceConfig.tank?.capacityLiters ?? 2000;
      this.snapshot.sensor.waterDepthPct = +clamped.toFixed(1);
      this.snapshot.sensor.waterLevelPct = +clamped.toFixed(1);
      this.snapshot.sensor.waterDepthMeters = +((clamped / 100) * h).toFixed(2);
      const isHoriz = this.snapshot.deviceConfig.tank?.geometry === 'HORIZONTAL_CYLINDER';
      const volFrac = isHoriz ? this.horizontalCylFrac(clamped / 100) : clamped / 100;
      this.snapshot.sensor.waterVolumePct = +(volFrac * 100).toFixed(1);
      this.snapshot.sensor.waterVolumeLiters = Math.round(volFrac * cap);
      const unc = this.snapshot.sensor.uncertaintyPct ?? 1.5;
      this.snapshot.sensor.minPossibleLevelPct = Math.max(0, +(clamped - unc).toFixed(1));
      this.snapshot.sensor.maxPossibleLevelPct = Math.min(100, +(clamped + unc).toFixed(1));
      this.snapshot.sensor.measurementValid = true;
      this.snapshot.sensor.measurementAgeMs = 150;
    }
    this.emitFrame('telemetry', 'sensor.measurement', this.snapshot.sensor);
  }

  setSimulatedTankGeometry(geometry: TankGeometryType): void {
    if (this.snapshot.deviceConfig.tank) {
      this.snapshot.deviceConfig.tank.geometry = geometry;
      this.configRevision += 1;
      if (this.snapshot.sensor.waterDepthPct !== null && this.snapshot.sensor.waterDepthPct !== undefined) {
        this.setSimulatedWaterLevel(this.snapshot.sensor.waterDepthPct);
      }
      this.emitFrame('event', 'configuration.changed', { configurationRevision: this.configRevision });
    }
  }

  private horizontalCylFrac(hFrac: number): number {
    const x = Math.max(0, Math.min(1, hFrac));
    const r = 1;
    const h = 2 * x;
    const theta = Math.acos(Math.max(-1, Math.min(1, (r - h) / r)));
    const area = r * r * theta - (r - h) * Math.sqrt(Math.max(0, 2 * r * h - h * h));
    return area / (Math.PI * r * r);
  }

  setScenario(id: MockScenarioId): void {
    this.scenarioId = id;
    this.snapshot = createScenarioSnapshot(id);
    this.snapshot.transportSecurityMode = this.transportSecurityMode;
    this.configRevision += 1;
    this.snapshot.deviceConfig.configurationRevision = this.configRevision;

    if (id === 'unauthorized_viewer') {
      const viewer = this.users.find((u) => u.role === 'VIEWER')!;
      this.session = {
        sessionId: 'mock-sess-viewer',
        csrfToken: 'mock-csrf-viewer',
        user: viewer,
        credentialRevision: 1,
      };
    } else if (id === 'session_expired') {
      this.session = null;
    }

    this.broadcastTelemetryBurst();
  }

  switchMockRole(role: UserRole): void {
    const user = this.users.find((u) => u.role === role);
    if (!user) return;
    this.session = {
      sessionId: `mock-sess-${role.toLowerCase()}`,
      csrfToken: `mock-csrf-${role.toLowerCase()}-${Date.now()}`,
      user,
      credentialRevision: 1,
    };
  }

  subscribeWs(listener: WsListener): () => void {
    this.wsListeners.add(listener);
    this.ensureTickTimer();
    return () => {
      this.wsListeners.delete(listener);
      if (this.wsListeners.size === 0 && this.tickTimer) {
        clearInterval(this.tickTimer);
        this.tickTimer = null;
      }
    };
  }

  emitInitialWsSnapshot(): void {
    if (!this.session || this.snapshot.simulateDisconnected) return;
    this.emitFrame('snapshot', 'sensor.measurement', this.snapshot.sensor);
    this.emitFrame('snapshot', 'pump.status', this.snapshot.pump);
    this.emitFrame('snapshot', 'safety.status', this.snapshot.safety);
    this.emitFrame('snapshot', 'fault.active', { active: this.snapshot.faults });
    this.emitFrame('snapshot', 'prediction.status', this.snapshot.prediction);
    this.emitFrame('snapshot', 'network.status', this.snapshot.network);
    this.emitFrame('snapshot', 'system.health', this.snapshot.systemHealth);
  }

  private ensureTickTimer(): void {
    if (this.tickTimer) return;
    this.tickTimer = setInterval(() => {
      if (this.snapshot.simulateDisconnected || !this.session) return;
      this.snapshot.deviceInfo.uptimeSec += 2;
      this.snapshot.publicStatus.uptimeSec += 2;
      this.snapshot.systemHealth.uptimeSec += 2;

      if (this.snapshot.pump.pumpState === 'RUNNING') {
        this.snapshot.pump.currentSessionDurationSec += 2;
        this.snapshot.pump.remainingPermittedRuntimeSec = Math.max(
          0,
          this.snapshot.pump.remainingPermittedRuntimeSec - 2,
        );
        if (this.snapshot.pump.estimatedRemainingFillSec !== null) {
          this.snapshot.pump.estimatedRemainingFillSec = Math.max(
            0,
            this.snapshot.pump.estimatedRemainingFillSec - 2,
          );
        }
      } else if (this.snapshot.pump.pumpState === 'COOLDOWN' && this.snapshot.pump.cooldownRemainingSec > 0) {
        this.snapshot.pump.cooldownRemainingSec = Math.max(0, this.snapshot.pump.cooldownRemainingSec - 2);
      }

      if (
        this.snapshot.driftPerTickPct &&
        this.snapshot.sensor.primarySensor !== 'FLOAT_SWITCH' &&
        this.snapshot.sensor.waterDepthPct !== null &&
        this.snapshot.sensor.waterDepthPct !== undefined
      ) {
        this.setSimulatedWaterLevel(this.snapshot.sensor.waterDepthPct + this.snapshot.driftPerTickPct);
      } else {
        this.emitFrame('telemetry', 'sensor.measurement', this.snapshot.sensor);
      }

      this.emitFrame('telemetry', 'pump.status', this.snapshot.pump);
      this.emitFrame('heartbeat', 'system.health', this.snapshot.systemHealth);
    }, 2000);
  }

  private broadcastTelemetryBurst(): void {
    if (this.snapshot.simulateDisconnected || !this.session) return;
    this.emitFrame('telemetry', 'sensor.measurement', this.snapshot.sensor);
    this.emitFrame('telemetry', 'pump.status', this.snapshot.pump);
    this.emitFrame('telemetry', 'safety.status', this.snapshot.safety);
    this.emitFrame('event', 'fault.active', { active: this.snapshot.faults });
    this.emitFrame('telemetry', 'prediction.status', this.snapshot.prediction);
  }

  private emitFrame<T>(type: WsEnvelope['type'], topic: WsTopic, data: T): void {
    const frame: WsEnvelope = {
      version: 1,
      type,
      topic,
      sequence: this.wsSeq++,
      bootId: this.bootId(),
      timestamp: Math.floor(Date.now() / 1000),
      uptimeMs: this.snapshot.deviceInfo.uptimeSec * 1000,
      data: data as unknown as Record<string, unknown>,
    };
    this.wsListeners.forEach((cb) => cb(frame));
  }

  private meta(): ApiMeta {
    return {
      apiVersion: 'v1',
      requestId: `mock-${this.reqCounter++}`,
      configRevision: this.configRevision,
    };
  }

  private ok<T>(data: T, status = 200): MockHttpResult {
    const body: ApiEnvelope<T> = { success: true, data, meta: this.meta() };
    return { status, headers: { 'content-type': 'application/json' }, body };
  }

  private err(
    status: number,
    code: string,
    message: string,
    detail: string | null = null,
    extraHeaders: Record<string, string> = {},
  ): MockHttpResult {
    const body: ApiEnvelope<never> = {
      success: false,
      error: { code, message, detail },
      meta: this.meta(),
    };
    return { status, headers: { 'content-type': 'application/json', ...extraHeaders }, body };
  }

  private isTransportPermitted(): boolean {
    return this.transportSecurityMode === 'TLS_ACTIVE' || this.transportSecurityMode === 'MOCK_ISOLATED_TEST';
  }

  private requireAuth(method: string, headers: Record<string, string>, perm?: Permission): MockHttpResult | null {
    if (!this.isTransportPermitted()) {
      return this.err(
        503,
        'TRANSPORT_SECURITY_REQUIRED',
        'Authenticated endpoints require TLS transport security (DEC-SEC-01).',
        'Provision a valid local TLS certificate on the ESP32 before authenticating.',
      );
    }
    if (!this.setupCompleted) {
      return this.err(403, 'SETUP_REQUIRED', 'Initial administrator setup must be completed first.');
    }
    if (!this.session || this.snapshot.simulateSessionExpired) {
      return this.err(401, 'SESSION_EXPIRED', 'Authentication session is missing or expired.');
    }
    if (method !== 'GET' && method !== 'HEAD') {
      const csrf = headers['x-csrf-token'] ?? headers['X-CSRF-Token'] ?? '';
      if (!csrf || csrf !== this.session.csrfToken) {
        return this.err(403, 'CSRF_INVALID', 'Missing or invalid CSRF token.');
      }
    }
    if (perm) {
      const perms = ROLE_PERMISSIONS[this.session.user.role];
      if (!perms.includes(perm)) {
        return this.err(403, 'FORBIDDEN', `Role ${this.session.user.role} lacks required permission ${perm}.`);
      }
    }
    return null;
  }

  async handleRequest(
    method: string,
    path: string,
    body?: unknown,
    headers: Record<string, string> = {},
  ): Promise<MockHttpResult> {
    if (this.snapshot.simulateDisconnected) {
      throw new TypeError('Failed to fetch: TankView device unreachable (mock scenario)');
    }

    const upper = method.toUpperCase();
    const cleanPath = path.split('?')[0] ?? path;

    // --- Public unauthenticated discovery endpoints (aligned with ApiRouter.cpp) ---
    if (upper === 'GET' && cleanPath === '/api/v1/status') {
      return this.ok<PublicStatusResponse>(this.snapshot.publicStatus);
    }
    if (upper === 'GET' && cleanPath === '/api/v1/public/home') {
      return this.ok<PublicHomeData>(this.buildPublicHomeData());
    }
    if (cleanPath === '/api/v1/display/config') {
      if (!this.session) {
        return this.err(401, 'UNAUTHORIZED', 'Administrator sign-in required.');
      }
      if (upper === 'PUT') {
        const req = (body ?? {}) as { contrast?: number; sleepTimeoutSec?: number };
        if (typeof req.contrast === 'number') {
          if (req.contrast < 150 || req.contrast > 235) {
            return this.err(422, 'INVALID_CONTRAST', 'Contrast must be between 150 and 235.');
          }
          this.displayContrast = Math.round(req.contrast);
        }
        if (typeof req.sleepTimeoutSec === 'number') {
          if (![0, 30, 60, 300].includes(req.sleepTimeoutSec)) {
            return this.err(422, 'INVALID_TIMEOUT', 'Timeout must be 0, 30, 60, or 300 seconds.');
          }
          this.displayTimeoutSec = req.sleepTimeoutSec;
        }
      }
      const dPayload: DisplayConfigData = {
        contrast: this.displayContrast,
        minContrast: 150,
        maxContrast: 235,
        defaultContrast: 200,
        sleepTimeoutSec: this.displayTimeoutSec,
        allowedTimeoutsSec: [0, 30, 60, 300],
      };
      return this.ok(dPayload);
    }
    if (upper === 'GET' && cleanPath === '/api/v1/device') {
      return this.ok(this.snapshot.deviceInfo);
    }
    if (upper === 'GET' && cleanPath === '/api/v1/capabilities') {
      return this.ok(this.snapshot.capabilities);
    }
    if (upper === 'GET' && cleanPath === '/api/v1/auth/status') {
      const payload: AuthStatusResponse = {
        authenticationEnforced: true,
        singleAdminMode: this.factoryDefaultPasswordActive || this.setupCompleted,
        factoryDefaultActive: this.factoryDefaultPasswordActive,
        initialSetupCompleted: this.setupCompleted,
        credentialStoreCorrupted: false,
        transportSecurityMode: this.transportSecurityMode,
        authenticatedEndpointsPermitted: this.isTransportPermitted(),
        nvsEncryptionActive: false,
        physicalAuthActive: this.physicalAuthActive,
        minPasswordLength: this.factoryDefaultPasswordActive ? 8 : 15,
        maxPasswordLength: 64,
      };
      return this.ok(payload);
    }
    if (upper === 'GET' && cleanPath === '/api/v1/auth/setup/status') {
      const payload: SetupStatusResponse = {
        setupRequired: !this.setupCompleted,
        setupCompleted: this.setupCompleted,
        singleAdminMode: this.factoryDefaultPasswordActive || this.setupCompleted,
        factoryDefaultActive: this.factoryDefaultPasswordActive,
        recoveryRequired: false,
        physicalAuthActive: this.physicalAuthActive,
        physicalAuthRemainingSec: this.physicalAuthRemainingSec,
        authenticatedEndpointsPermitted: this.isTransportPermitted(),
      };
      return this.ok(payload);
    }

    // --- Auth endpoints ---
    if (upper === 'POST' && cleanPath === '/api/v1/auth/login') {
      if (!this.isTransportPermitted()) {
        return this.err(503, 'TRANSPORT_SECURITY_REQUIRED', 'TLS is required before signing in.');
      }
      if (!this.setupCompleted) {
        return this.err(403, 'SETUP_REQUIRED', 'Complete initial administrator setup first.');
      }
      const now = Date.now();
      if (now < this.rateLimitUntilMs) {
        const retry = Math.max(1, Math.ceil((this.rateLimitUntilMs - now) / 1000));
        return this.err(429, 'RATE_LIMITED', 'Too many failed login attempts. Try again later.', null, {
          'retry-after': String(retry),
        });
      }
      const req = (body ?? {}) as Partial<LoginRequest>;
      const uname = (req.username ?? '').trim() || 'admin';
      if (this.factoryDefaultPasswordActive && uname === 'admin' && req.password === 'admin') {
        this.failedLogins = 0;
        const adminUser = this.users[0]!;
        this.session = {
          sessionId: `mock-sess-factory-${Date.now()}`,
          csrfToken: `mock-csrf-factory-${Date.now()}`,
          user: adminUser,
          credentialRevision: 0,
          mustChangePassword: true,
        };
        const resp: LoginResponse = {
          userId: adminUser.userId,
          username: 'admin',
          role: 'ADMINISTRATOR',
          sessionId: this.session.sessionId,
          csrfToken: this.session.csrfToken,
          mustChangePassword: true,
          idleTimeoutSec: 1800,
          absoluteTimeoutSec: 28800,
          permissions: ROLE_PERMISSIONS.ADMINISTRATOR,
        };
        return this.ok(resp);
      }
      const user = this.users.find(
        (u) => u.username === uname && u.devPassphrase === (req.password ?? ''),
      );
      if (!user) {
        this.failedLogins += 1;
        if (this.failedLogins >= 5) {
          this.rateLimitUntilMs = now + 30_000;
          this.failedLogins = 0;
          return this.err(429, 'RATE_LIMITED', 'Login temporarily throttled due to repeated failures.', null, {
            'retry-after': '30',
          });
        }
        return this.err(401, 'INVALID_CREDENTIALS', 'Invalid username or password.');
      }
      this.failedLogins = 0;
      this.snapshot.simulateSessionExpired = false;
      this.session = {
        sessionId: `mock-sess-${Date.now()}`,
        csrfToken: `mock-csrf-${Date.now()}`,
        user,
        credentialRevision: 1,
      };
      const resp: LoginResponse = {
        userId: user.userId,
        username: user.username,
        role: user.role,
        sessionId: this.session.sessionId,
        csrfToken: this.session.csrfToken,
        idleTimeoutSec: 1800,
        absoluteTimeoutSec: 28800,
        permissions: ROLE_PERMISSIONS[user.role],
      };
      return this.ok(resp);
    }

    if (upper === 'POST' && cleanPath === '/api/v1/auth/password/change') {
      if (!this.session) {
        return this.err(401, 'UNAUTHORIZED', 'Sign in first.');
      }
      const req = (body ?? {}) as { currentPassword?: string; newPassword?: string };
      const cur = req.currentPassword ?? '';
      const next = req.newPassword ?? '';
      const validCur = this.session.mustChangePassword
        ? cur === 'admin'
        : cur === this.session.user.devPassphrase;
      if (!validCur) {
        return this.err(401, 'INVALID_CREDENTIALS', 'Current password is incorrect.');
      }
      if (next.length < 8 || next.toLowerCase().includes('admin')) {
        return this.err(400, 'AUTH_WEAK_PASSWORD', 'Choose a password of at least 8 characters without "admin".');
      }
      this.session.user.devPassphrase = next;
      this.factoryDefaultPasswordActive = false;
      this.setupCompleted = true;
      this.session = {
        ...this.session,
        sessionId: `mock-sess-pw-${Date.now()}`,
        csrfToken: `mock-csrf-pw-${Date.now()}`,
        mustChangePassword: false,
      };
      return this.ok({
        passwordChanged: true,
        mustChangePassword: false,
        sessionId: this.session.sessionId,
        csrfToken: this.session.csrfToken,
      });
    }

    if (upper === 'POST' && cleanPath === '/api/v1/auth/setup') {
      if (!this.isTransportPermitted()) {
        return this.err(503, 'TRANSPORT_SECURITY_REQUIRED', 'TLS is required for administrator setup.');
      }
      if (this.setupCompleted) {
        return this.err(409, 'SETUP_ALREADY_COMPLETED', 'Initial administrator setup is already complete.');
      }
      const req = (body ?? {}) as Partial<SetupRequest>;
      if (!this.physicalAuthActive || (req.physicalChallenge ?? '').trim().toUpperCase() !== MOCK_PHYSICAL_CHALLENGE) {
        return this.err(403, 'PHYSICAL_AUTH_REQUIRED', 'Valid physical GLCD challenge code is required.');
      }
      if (!req.username || !req.password || req.password.length < 15) {
        return this.err(400, 'INVALID_REQUEST', 'Username and a password of at least 15 characters are required.');
      }
      const adminUser: MockUser = {
        userId: 1,
        username: req.username.trim(),
        displayName: (req.displayName ?? req.username).trim(),
        role: 'ADMINISTRATOR',
        devPassphrase: req.password,
      };
      this.users[0] = adminUser;
      this.setupCompleted = true;
      this.physicalAuthActive = false;
      this.physicalAuthRemainingSec = 0;
      this.session = {
        sessionId: `mock-sess-setup-${Date.now()}`,
        csrfToken: `mock-csrf-setup-${Date.now()}`,
        user: adminUser,
        credentialRevision: 1,
      };
      const resp: SetupResponse = {
        userId: adminUser.userId,
        username: adminUser.username,
        role: adminUser.role,
        sessionId: this.session.sessionId,
        csrfToken: this.session.csrfToken,
      };
      return this.ok(resp, 201);
    }

    if (upper === 'POST' && cleanPath === '/api/v1/auth/recovery') {
      if (!this.isTransportPermitted()) {
        return this.err(503, 'TRANSPORT_SECURITY_REQUIRED', 'TLS is required for password recovery.');
      }
      const req = (body ?? {}) as Partial<RecoveryRequest>;
      if (!this.physicalAuthActive || (req.physicalChallenge ?? '').trim().toUpperCase() !== MOCK_PHYSICAL_CHALLENGE) {
        return this.err(403, 'PHYSICAL_AUTH_REQUIRED', 'Physical authorization on the controller GLCD is required.');
      }
      if (!req.newPassword || req.newPassword.length < 15) {
        return this.err(400, 'INVALID_REQUEST', 'New password must be at least 15 characters.');
      }
      const admin = this.users.find((u) => u.role === 'ADMINISTRATOR')!;
      admin.devPassphrase = req.newPassword;
      this.session = null;
      this.physicalAuthActive = false;
      this.physicalAuthRemainingSec = 0;
      const resp: RecoveryResponse = {
        recovered: true,
        adminUserId: admin.userId,
        allSessionsRevoked: true,
        operationalDataPreserved: true,
      };
      return this.ok(resp);
    }

    if (upper === 'GET' && cleanPath === '/api/v1/auth/session') {
      const authErr = this.requireAuth(upper, headers);
      if (authErr) return authErr;
      const s = this.session!;
      const payload: AuthSessionResponse = {
        authenticated: true,
        userId: s.user.userId,
        username: s.user.username,
        sessionId: s.sessionId,
        role: s.user.role,
        authMethod: 'COOKIE',
        mustChangePassword: Boolean(s.mustChangePassword),
        credentialRevision: s.credentialRevision,
      };
      return this.ok(payload);
    }

    if (upper === 'GET' && cleanPath === '/api/v1/auth/me') {
      const authErr = this.requireAuth(upper, headers);
      if (authErr) return authErr;
      const u = this.session!.user;
      return this.ok({
        userId: u.userId,
        username: u.username,
        displayName: u.displayName,
        mustChangePassword: Boolean(this.session!.mustChangePassword),
        role: u.role,
        status: 'ACTIVE',
        permissions: ROLE_PERMISSIONS[u.role],
      });
    }

    if (upper === 'GET' && cleanPath === '/api/v1/auth/csrf') {
      const authErr = this.requireAuth(upper, headers);
      if (authErr) return authErr;
      const payload: CsrfResponse = {
        csrfToken: this.session!.csrfToken,
        sessionId: this.session!.sessionId,
      };
      return this.ok(payload);
    }

    if (upper === 'POST' && cleanPath === '/api/v1/auth/logout') {
      const authErr = this.requireAuth(upper, headers);
      if (authErr) return authErr;
      this.session = null;
      return this.ok({ loggedOut: true });
    }

    // --- Protected Configuration, Telemetry & History Routes ---
    if (upper === 'GET' && cleanPath === '/api/v1/config') {
      const authErr = this.requireAuth(upper, headers, 'DEVICE_READ');
      return authErr ?? this.ok(this.snapshot.deviceConfig);
    }
    if (upper === 'GET' && cleanPath === '/api/v1/pump/config') {
      const authErr = this.requireAuth(upper, headers, 'PUMP_READ');
      return authErr ?? this.ok(this.snapshot.pumpConfig);
    }
    if (upper === 'GET' && cleanPath === '/api/v1/system/time') {
      const authErr = this.requireAuth(upper, headers, 'DEVICE_READ');
      return authErr ?? this.ok(this.snapshot.systemTime);
    }
    if (upper === 'GET' && cleanPath === '/api/v1/calibration/preview') {
      const authErr = this.requireAuth(upper, headers, 'SENSOR_READ');
      if (authErr) return authErr;
      const pts = this.calSession.samples.map((s, idx) => ({ index: idx, rawValue: s.rawValue, referenceValue: s.referenceValue }));
      const active = this.calSession.active;
      let valid = false;
      let msg = 'No active calibration session';
      let rawSpan: number | null = null;
      let refSpan: number | null = null;
      let countsPerUnit: number | null = null;
      if (active) {
        if (this.calSession.sensorType === 'FLOAT_SWITCH') {
          valid = true;
          msg = 'Float switch wiring & role verification ready to commit';
        } else if (pts.length < 2) {
          msg = 'At least 2 distinct ascending reference points are required';
        } else {
          let mono = true;
          let distinct = true;
          for (let i = 1; i < pts.length; i++) {
            if (pts[i]!.referenceValue <= pts[i - 1]!.referenceValue) mono = false;
            if (Math.abs(pts[i]!.rawValue - pts[i - 1]!.rawValue) < 1) distinct = false;
          }
          valid = mono && distinct;
          msg = valid
            ? 'Calibration curve validated by firmware; ready to commit'
            : 'Reference values must be strictly ascending with distinct raw readings';
          if (valid) {
            rawSpan = pts[pts.length - 1]!.rawValue - pts[0]!.rawValue;
            refSpan = pts[pts.length - 1]!.referenceValue - pts[0]!.referenceValue;
            countsPerUnit = Math.abs(refSpan) > 1e-4 ? +(rawSpan / refSpan).toFixed(2) : null;
          }
        }
      }
      const preview: CalibrationPreviewData = {
        sessionActive: active,
        sessionId: active ? this.calSession.sessionId : 0,
        sensorType: active ? this.calSession.sensorType : 'NONE',
        samplesCollected: pts.length,
        previousCalibrationPreserved: true,
        autoRestartsPump: false,
        previewValid: valid,
        validationMessage: msg,
        points: pts,
        rawSpan,
        referenceSpan: refSpan,
        countsPerUnit,
      };
      return this.ok(preview);
    }
    if (upper === 'GET' && cleanPath.startsWith('/api/v1/calibration/')) {
      const authErr = this.requireAuth(upper, headers, 'SENSOR_READ');
      if (authErr) return authErr;
      const sensorKey = cleanPath.replace('/api/v1/calibration/', '');
      const rec = this.snapshot.calibration[sensorKey];
      return rec ? this.ok(rec) : this.err(404, 'SENSOR_NOT_FOUND', 'Unsupported calibration sensor.');
    }
    if (upper === 'GET' && cleanPath === '/api/v1/history/levels') {
      const authErr = this.requireAuth(upper, headers, 'HISTORY_READ');
      if (authErr) return authErr;
      return this.ok({
        recordType: 'WATER_LEVEL',
        totalRecords: this.snapshot.levelHistory.length,
        limit: 20,
        cursor: 0,
        items: this.snapshot.levelHistory,
        returned: this.snapshot.levelHistory.length,
        hasMore: false,
        nextCursor: null,
      });
    }
    if (upper === 'GET' && cleanPath === '/api/v1/history/float-transitions') {
      const authErr = this.requireAuth(upper, headers, 'HISTORY_READ');
      if (authErr) return authErr;
      return this.ok({
        recordType: 'FLOAT_TRANSITION',
        totalRecords: this.snapshot.floatHistory.length,
        limit: 20,
        cursor: 0,
        items: this.snapshot.floatHistory,
        returned: this.snapshot.floatHistory.length,
        hasMore: false,
        nextCursor: null,
      });
    }
    if (upper === 'GET' && cleanPath === '/api/v1/sensors/status') {
      const authErr = this.requireAuth(upper, headers, 'SENSOR_READ');
      return authErr ?? this.ok(this.snapshot.sensor);
    }
    if (upper === 'GET' && cleanPath === '/api/v1/pump/status') {
      const authErr = this.requireAuth(upper, headers, 'PUMP_READ');
      return authErr ?? this.ok(this.snapshot.pump);
    }
    if (upper === 'GET' && cleanPath === '/api/v1/safety/status') {
      const authErr = this.requireAuth(upper, headers, 'SAFETY_READ');
      return authErr ?? this.ok(this.snapshot.safety);
    }
    if (upper === 'GET' && cleanPath === '/api/v1/safety/capabilities') {
      const authErr = this.requireAuth(upper, headers, 'SAFETY_READ');
      return authErr ?? this.ok(this.snapshot.safetyCapabilities);
    }
    if (upper === 'GET' && cleanPath === '/api/v1/faults') {
      const authErr = this.requireAuth(upper, headers, 'SAFETY_READ');
      return authErr ?? this.ok({ active: this.snapshot.faults });
    }
    if (upper === 'GET' && cleanPath === '/api/v1/predictions') {
      const authErr = this.requireAuth(upper, headers, 'PREDICTION_READ');
      return authErr ?? this.ok(this.snapshot.prediction);
    }
    if (upper === 'GET' && cleanPath === '/api/v1/network/status') {
      const authErr = this.requireAuth(upper, headers, 'NETWORK_READ');
      return authErr ?? this.ok(this.snapshot.network);
    }
    if (upper === 'GET' && cleanPath === '/api/v1/statistics') {
      const authErr = this.requireAuth(upper, headers, 'STATISTICS_READ');
      return authErr ?? this.ok(this.snapshot.statistics);
    }
    if (upper === 'GET' && cleanPath === '/api/v1/system/health') {
      const authErr = this.requireAuth(upper, headers, 'SYSTEM_DIAGNOSTICS');
      return authErr ?? this.ok(this.snapshot.systemHealth);
    }
    if (upper === 'GET' && cleanPath === '/api/v1/system/tasks') {
      const authErr = this.requireAuth(upper, headers, 'SYSTEM_DIAGNOSTICS');
      return authErr ?? this.ok(this.snapshot.systemTasks);
    }
    if (upper === 'GET' && cleanPath === '/api/v1/system/storage') {
      const authErr = this.requireAuth(upper, headers, 'SYSTEM_DIAGNOSTICS');
      return authErr ?? this.ok(this.snapshot.storage);
    }
    if (upper === 'GET' && cleanPath === '/api/v1/system/resources') {
      const authErr = this.requireAuth(upper, headers, 'SYSTEM_DIAGNOSTICS');
      if (authErr) return authErr;
      const freeHeap = this.snapshot.systemHealth.freeHeapBytes;
      const largestBlock = Math.round(freeHeap * 0.62);
      const res: SystemResourcesData = {
        resourcePressure: freeHeap <= 24576 ? 'CRITICAL' : freeHeap <= 40960 ? 'HIGH' : freeHeap <= 65536 ? 'ELEVATED' : 'NORMAL',
        operatingProfile: this.activeProfile,
        systemReadiness: this.snapshot.safety.lockoutActive ? 'RECOVERY_REQUIRED' : 'OPERATIONAL',
        criticalControlProtected: true,
        hardware: {
          chipModel: 'ESP32-D0WDQ6 (Simulated)',
          chipRevision: 1,
          chipCores: 2,
          cpuFreqMhz: 240,
          physicalFlashBytes: 4_194_304,
          appPartitionBytes: 1_703_936,
          sketchSizeBytes: 1_510_000,
          psramSizeBytes: 0,
          freePsramBytes: 0,
        },
        heap: {
          totalHeapBytes: 327_680,
          freeInternalHeapBytes: freeHeap,
          minFreeHeapBytes: this.snapshot.systemHealth.minFreeHeapBytes,
          largestFreeBlockBytes: largestBlock,
          fragmentationPct: Math.max(0, Math.round(100 - (largestBlock / Math.max(1, freeHeap)) * 100)),
          minTaskStackFreeBytes: 1710,
        },
        admission: {
          allowNewWsClients: this.activeProfile === 'LOCAL_WEB',
          allowHistoricalExport: this.activeProfile === 'LOCAL_WEB',
          allowBackgroundTraining: true,
          effectiveHistoryPageLimit: 20,
          telemetryIntervalMultiplier: 1,
          allocationFailures: 0,
          queueSaturationEvents: 0,
          restrictionEvents: 0,
        },
        compileFeatures: {
          webServer: true,
          webSocket: true,
          historicalAnalytics: true,
          historicalExport: true,
          extendedDiagnostics: true,
          ble: true,
          firebase: false,
          ota: false,
        },
        ble: {
          available: true,
          enabled: true,
          advertising: true,
          connected: false,
          connectedClients: 0,
          pairingWindowOpen: false,
          pairingRemainingSec: 0,
          resourceRestricted: false,
          state: 'ADVERTISING',
          advertisingName: 'TankView-8F32A1',
          bondCount: 1,
          maxBonds: 4,
          negotiatedMtu: 23,
        },
      };
      return this.ok(res);
    }
    if (upper === 'GET' && cleanPath === '/api/v1/system/profile') {
      const authErr = this.requireAuth(upper, headers, 'SYSTEM_DIAGNOSTICS');
      if (authErr) return authErr;
      return this.ok({
        activeProfile: this.activeProfile,
        supportedProfiles: ['STANDALONE', 'LOCAL_WEB', 'MOBILE'],
        futureProfiles: ['CONNECTED', 'FULL'],
        autoStartsPumpOnChange: false,
      });
    }
    if (upper === 'PUT' && cleanPath === '/api/v1/system/profile') {
      const authErr = this.requireAuth(upper, headers, 'SECURITY_CONFIGURE');
      if (authErr) return authErr;
      const req = (body ?? {}) as { profile?: OperatingProfile };
      if (req.profile !== 'STANDALONE' && req.profile !== 'LOCAL_WEB' && req.profile !== 'MOBILE') {
        return this.err(501, 'PROFILE_UNAVAILABLE', 'Requested operating profile requires unimplemented future services (Firebase/FULL coexistence).');
      }
      this.activeProfile = req.profile;
      return this.ok({
        activeProfile: this.activeProfile,
        autoStartsPumpOnChange: false,
        message: 'Operating profile updated; pump remains unaffected.',
      });
    }

    // --- Asynchronous Pump & Fault Commands (aligned with ApiRouter.cpp) ---
    if (upper === 'POST' && cleanPath === '/api/v1/pump/start') {
      const authErr = this.requireAuth(upper, headers, 'PUMP_START');
      if (authErr) return authErr;
      const req = (body ?? {}) as { durationSec?: number; configurationRevision?: number };
      if (typeof req.durationSec !== 'number' || req.durationSec <= 0) {
        return this.err(422, 'MISSING_BOUNDED_DURATION', 'Explicit bounded durationSec is required for manual start.');
      }
      if (req.durationSec > this.snapshot.pumpConfig.maxManualRuntimeSec) {
        return this.err(422, 'DURATION_OUT_OF_RANGE', 'durationSec exceeds permitted manual runtime bound.');
      }
      if (req.configurationRevision && req.configurationRevision !== this.configRevision) {
        return this.err(409, 'CONFIG_REVISION_CONFLICT', 'Stale configurationRevision supplied.');
      }
      const commandId = `cmd-${this.cmdCounter++}`;
      const now = Date.now();
      if (!this.snapshot.safety.startAuthorized || this.snapshot.safety.lockoutActive) {
        const rejected: CommandStatusData = {
          commandId,
          commandType: 'PUMP_START',
          status: 'REJECTED',
          createdAtMs: now,
          updatedAtMs: now,
          rejectionReason: this.snapshot.safety.rejectionReason || 'SAFETY_INTERLOCK_ACTIVE',
          detail: this.snapshot.safety.requiredCorrectiveAction || 'Pump start blocked by SafetyManager.',
        };
        this.commands.set(commandId, rejected);
        return this.err(409, 'SAFETY_REJECTED', rejected.rejectionReason ?? 'Safety rejected start.', rejected.detail);
      }
      const queued: CommandStatusData = {
        commandId,
        commandType: 'PUMP_START',
        status: 'QUEUED',
        createdAtMs: now,
        updatedAtMs: now,
        rejectionReason: null,
        detail: `Queued bounded ${req.durationSec}s start (physical relay remains locked OFF in bench mode).`,
      };
      this.commands.set(commandId, queued);
      setTimeout(() => {
        const completed: CommandStatusData = {
          ...queued,
          status: 'COMPLETED',
          updatedAtMs: Date.now(),
        };
        this.commands.set(commandId, completed);
        this.snapshot.pump.pumpState = 'RUNNING';
        this.snapshot.pump.commandedRelayState = 'ON';
        this.snapshot.pump.verifiedPhysicalPumpState = 'UNKNOWN';
        this.snapshot.pump.remainingPermittedRuntimeSec = req.durationSec!;
        this.emitFrame('command_result', 'command.result', completed);
        this.emitFrame('telemetry', 'pump.status', this.snapshot.pump);
      }, 350);
      return this.ok<CommandQueuedData>({ commandId, status: 'QUEUED' }, 202);
    }

    if (upper === 'POST' && cleanPath === '/api/v1/pump/stop') {
      const authErr = this.requireAuth(upper, headers, 'PUMP_STOP');
      if (authErr) return authErr;
      const commandId = `cmd-${this.cmdCounter++}`;
      const now = Date.now();
      const completed: CommandStatusData = {
        commandId,
        commandType: 'PUMP_STOP',
        status: 'COMPLETED',
        createdAtMs: now,
        updatedAtMs: now,
        rejectionReason: null,
        detail: 'Pump stop command executed.',
      };
      this.commands.set(commandId, completed);
      this.snapshot.pump.pumpState = 'IDLE';
      this.snapshot.pump.commandedRelayState = 'OFF';
      this.snapshot.pump.verifiedPhysicalPumpState = 'OFF';
      this.snapshot.pump.currentSessionDurationSec = 0;
      this.emitFrame('command_result', 'command.result', completed);
      this.emitFrame('telemetry', 'pump.status', this.snapshot.pump);
      return this.ok<CommandQueuedData>({ commandId, status: 'QUEUED' }, 202);
    }

    if (upper === 'PUT' && cleanPath === '/api/v1/pump/mode') {
      const authErr = this.requireAuth(upper, headers, 'PUMP_MODE_CHANGE');
      if (authErr) return authErr;
      const req = (body ?? {}) as { mode?: PumpOperatingMode; configurationRevision?: number };
      if (!req.mode) {
        return this.err(422, 'MISSING_MODE', 'mode field required.');
      }
      if (req.mode === 'PREDICTIVE') {
        return this.err(422, 'PREDICTIVE_MODE_DISABLED', 'Physical predictive pumping remains disabled.', 'DEC-SEC-04');
      }
      const commandId = `cmd-${this.cmdCounter++}`;
      this.snapshot.pump.operatingMode = req.mode;
      this.configRevision += 1;
      this.emitFrame('telemetry', 'pump.status', this.snapshot.pump);
      return this.ok<CommandQueuedData>({ commandId, status: 'COMPLETED' }, 202);
    }

    if (upper === 'POST' && cleanPath === '/api/v1/faults/acknowledge') {
      const authErr = this.requireAuth(upper, headers, 'FAULT_ACKNOWLEDGE');
      if (authErr) return authErr;
      const req = (body ?? {}) as { faultId?: number };
      this.snapshot.faults = this.snapshot.faults.map((f) =>
        req.faultId === undefined || f.faultId === req.faultId ? { ...f, acknowledged: true } : f,
      );
      const commandId = `cmd-${this.cmdCounter++}`;
      this.emitFrame('event', 'fault.active', { active: this.snapshot.faults });
      return this.ok<CommandQueuedData>({ commandId, status: 'COMPLETED', clearsActiveUnsafeCondition: false }, 202);
    }

    if (upper === 'POST' && cleanPath === '/api/v1/faults/reset') {
      const authErr = this.requireAuth(upper, headers, 'FAULT_RESET_REQUEST');
      if (authErr) return authErr;
      const req = (body ?? {}) as { confirmed?: boolean };
      if (!req.confirmed) {
        return this.err(422, 'CONFIRMATION_REQUIRED', 'confirmed=true is required for fault reset.');
      }
      if (!this.snapshot.safety.recoveryEligible) {
        return this.err(409, 'SAFETY_RECOVERY_INELIGIBLE', 'Unsafe condition still active; cannot reset lockout.');
      }
      this.snapshot.faults = [];
      this.snapshot.safety.lockoutActive = false;
      this.snapshot.safety.activeFaultCount = 0;
      this.snapshot.safety.safetyState = 'NORMAL';
      this.snapshot.safety.startAuthorized = true;
      this.snapshot.pump.pumpState = 'IDLE';
      this.snapshot.pump.startAuthorized = true;
      const commandId = `cmd-${this.cmdCounter++}`;
      this.emitFrame('telemetry', 'safety.status', this.snapshot.safety);
      this.emitFrame('event', 'fault.active', { active: [] });
      this.emitFrame('telemetry', 'pump.status', this.snapshot.pump);
      return this.ok<CommandQueuedData>({ commandId, status: 'COMPLETED', autoStartsPump: false }, 202);
    }

    if (upper === 'GET' && cleanPath.startsWith('/api/v1/commands/')) {
      const authErr = this.requireAuth(upper, headers, 'DEVICE_READ');
      if (authErr) return authErr;
      const id = cleanPath.replace('/api/v1/commands/', '');
      const cmd = this.commands.get(id);
      if (!cmd) return this.err(404, 'COMMAND_NOT_FOUND', `Command ${id} not found.`);
      return this.ok(cmd);
    }

    // --- Phase 13: Analytics, Energy, Paginated History, Export, Calibration, Config & Admin ---
    const qs = new URLSearchParams(path.includes('?') ? (path.split('?')[1] ?? '') : '');
    const parsePageParams = (): { limit: number; cursor: number } | MockHttpResult => {
      const limit = Number.parseInt(qs.get('limit') ?? '10', 10);
      const cursor = Math.max(0, Number.parseInt(qs.get('cursor') ?? '0', 10) || 0);
      if (!Number.isFinite(limit) || limit < 1 || limit > 20) {
        return this.err(422, 'INVALID_PAGE_LIMIT', 'limit must be within 1..20');
      }
      return { limit, cursor };
    };

    if (upper === 'GET' && cleanPath === '/api/v1/history/sessions') {
      const authErr = this.requireAuth(upper, headers, 'HISTORY_READ');
      if (authErr) return authErr;
      const pg = parsePageParams();
      if ('status' in pg) return pg;
      const slice = this.seededSessions.slice(pg.cursor, pg.cursor + pg.limit);
      const next = pg.cursor + slice.length;
      return this.ok({
        recordType: 'PUMP_SESSION',
        totalRecords: this.seededSessions.length,
        limit: pg.limit,
        cursor: pg.cursor,
        items: slice,
        returned: slice.length,
        hasMore: next < this.seededSessions.length,
        nextCursor: next < this.seededSessions.length ? next : null,
      });
    }

    if (upper === 'GET' && cleanPath === '/api/v1/history/observations') {
      const authErr = this.requireAuth(upper, headers, 'HISTORY_READ');
      if (authErr) return authErr;
      const pg = parsePageParams();
      if ('status' in pg) return pg;
      const slice = this.seededObservations.slice(pg.cursor, pg.cursor + pg.limit);
      const next = pg.cursor + slice.length;
      return this.ok({
        recordType: 'CONSUMPTION_OBSERVATION',
        totalRecords: this.seededObservations.length,
        limit: pg.limit,
        cursor: pg.cursor,
        items: slice,
        returned: slice.length,
        hasMore: next < this.seededObservations.length,
        nextCursor: next < this.seededObservations.length ? next : null,
      });
    }

    if (upper === 'GET' && cleanPath === '/api/v1/history/faults') {
      const authErr = this.requireAuth(upper, headers, 'SAFETY_READ');
      if (authErr) return authErr;
      const pg = parsePageParams();
      if ('status' in pg) return pg;
      const slice = this.seededFaultHistory.slice(pg.cursor, pg.cursor + pg.limit);
      const next = pg.cursor + slice.length;
      return this.ok({
        recordType: 'FAULT_RECORD',
        totalRecords: this.seededFaultHistory.length,
        limit: pg.limit,
        cursor: pg.cursor,
        items: slice,
        returned: slice.length,
        hasMore: next < this.seededFaultHistory.length,
        nextCursor: next < this.seededFaultHistory.length ? next : null,
      });
    }

    if (upper === 'GET' && cleanPath === '/api/v1/analytics/summary') {
      const authErr = this.requireAuth(upper, headers, 'STATISTICS_READ');
      if (authErr) return authErr;
      const completed = this.seededSessions.filter((s) => s.normalCompletion && s.durationSec > 0);
      const durs = completed.map((s) => s.durationSec).sort((a, b) => a - b);
      const totalRuntime = this.seededSessions.reduce((acc, s) => acc + s.durationSec, 0);
      const median = durs.length > 0 ? durs[Math.floor(durs.length / 2)]! : null;
      const avg = durs.length > 0 ? Math.round(durs.reduce((a, b) => a + b, 0) / durs.length) : null;
      const abnormal = median ? durs.filter((d) => d > median * 2).length : 0;
      const isFloatOnly = this.snapshot.sensor.primarySensor === 'FLOAT_SWITCH';
      const volObs = this.seededObservations.filter((o) => !o.floatIntervalOnly && o.observedNetVolumeReductionLiters !== null);
      const summary: AnalyticsSummaryData = {
        window: qs.get('window') ?? 'recent',
        calendarAggregationAvailable: this.snapshot.systemTime.timeValidity === 'VALID_SYNCED',
        hasUnsyncedRecords: this.seededSessions.some((s) => s.timeValidity !== 'VALID_SYNCED'),
        sessionsScanned: this.seededSessions.length,
        totalSessionsStored: this.seededSessions.length,
        completedSessions: completed.length,
        interruptedSessions: this.seededSessions.filter((s) => s.interrupted).length,
        abnormalSessions: abnormal,
        incompleteSessions: this.seededSessions.filter((s) => s.dataQuality === 'INCOMPLETE').length,
        totalCommandedRuntimeSec: totalRuntime,
        runtimePhysicallyVerified: false,
        minFillingDurationSec: durs.length > 0 ? durs[0]! : null,
        avgFillingDurationSec: avg,
        medianFillingDurationSec: median,
        maxFillingDurationSec: durs.length > 0 ? durs[durs.length - 1]! : null,
        earliestSequence: this.seededSessions.length > 0 ? this.seededSessions[this.seededSessions.length - 1]!.sequence : null,
        latestSequence: this.seededSessions.length > 0 ? this.seededSessions[0]!.sequence : null,
        volumetricDepletionAvailable: !isFloatOnly && volObs.length > 0,
        observedNetDepletionLiters: !isFloatOnly && volObs.length > 0
          ? +volObs.reduce((a, b) => a + (b.observedNetVolumeReductionLiters ?? 0), 0).toFixed(1)
          : null,
        volumetricObservationCount: volObs.length,
        floatIntervalObservationCount: this.seededObservations.filter((o) => o.floatIntervalOnly).length,
        energy: this.computeMockEnergy(totalRuntime),
      };
      return this.ok(summary);
    }

    if (upper === 'GET' && cleanPath === '/api/v1/energy/config') {
      const authErr = this.requireAuth(upper, headers, 'STATISTICS_READ');
      return authErr ?? this.ok(this.energyConfig);
    }

    if (upper === 'PATCH' && cleanPath === '/api/v1/energy/config') {
      const authErr = this.requireAuth(upper, headers, 'PUMP_CONFIGURE');
      if (authErr) return authErr;
      const req = (body ?? {}) as Partial<EnergyConfigData> & { configurationRevision?: number };
      if (req.configurationRevision && req.configurationRevision !== this.configRevision) {
        return this.err(409, 'CONFIG_REVISION_CONFLICT', 'Stale configurationRevision supplied.');
      }
      const next: EnergyConfigData = {
        ...this.energyConfig,
        ratedInputPowerKw: req.ratedInputPowerKw !== undefined ? (req.ratedInputPowerKw && req.ratedInputPowerKw > 0 ? req.ratedInputPowerKw : null) : this.energyConfig.ratedInputPowerKw,
        ratedHorsepower: req.ratedHorsepower !== undefined ? (req.ratedHorsepower && req.ratedHorsepower > 0 ? req.ratedHorsepower : null) : this.energyConfig.ratedHorsepower,
        motorEfficiency: req.motorEfficiency !== undefined ? (req.motorEfficiency && req.motorEfficiency > 0 ? req.motorEfficiency : null) : this.energyConfig.motorEfficiency,
        electricityTariff: req.electricityTariff !== undefined ? (req.electricityTariff && req.electricityTariff > 0 ? req.electricityTariff : null) : this.energyConfig.electricityTariff,
        currencyCode: req.currencyCode ? req.currencyCode.toUpperCase() : this.energyConfig.currencyCode,
      };
      if (next.motorEfficiency !== null && (next.motorEfficiency < 0.15 || next.motorEfficiency > 1.0)) {
        return this.err(422, 'INVALID_ENERGY_CONFIG', 'motorEfficiency must be within 0.15..1.00');
      }
      if (!/^[A-Z]{3,6}$/.test(next.currencyCode)) {
        return this.err(422, 'INVALID_CURRENCY_CODE', 'currencyCode must be 3..6 uppercase ASCII characters');
      }
      next.enabled = Boolean(next.ratedInputPowerKw || (next.ratedHorsepower && next.motorEfficiency));
      this.energyConfig = next;
      this.configRevision += 1;
      return this.ok(this.energyConfig);
    }

    if (upper === 'GET' && cleanPath.startsWith('/api/v1/export/')) {
      const authErr = this.requireAuth(upper, headers, 'HISTORY_READ');
      if (authErr) return authErr;
      const collection = cleanPath.replace('/api/v1/export/', '');
      const fmt = qs.get('format') ?? 'json';
      const pg = parsePageParams();
      if ('status' in pg) return pg;
      if (fmt !== 'csv' && fmt !== 'json') {
        return this.err(422, 'INVALID_EXPORT_FORMAT', 'format must be json or csv');
      }
      if (fmt === 'json') {
        return this.handleRequest('GET', `/api/v1/history/${collection}?limit=${pg.limit}&cursor=${pg.cursor}`, undefined, headers);
      }
      const header = `# tankview_export,collection=${collection.toUpperCase()},cursor=${pg.cursor},limit=${pg.limit},sanitized=true\nrecordId,sequence,bootId,monotonicMs,timestamp,timeValidity,configRevision,calRevision,dataQuality,summary\n`;
      const rows: string[] = [];
      if (collection === 'sessions') {
        for (const s of this.seededSessions.slice(pg.cursor, pg.cursor + pg.limit)) {
          rows.push(`${s.recordId},${s.sequence},${s.bootId},${s.monotonicMs},${s.timestamp ?? 'null'},${s.timeValidity},${s.configurationRevision},${s.calibrationRevision},${s.dataQuality},${this.sanitizeCsvCell(`session=${s.sessionId};dur=${s.durationSec};ok=${s.normalCompletion ? 1 : 0}`)}`);
        }
      } else if (collection === 'faults') {
        for (const f of this.seededFaultHistory.slice(pg.cursor, pg.cursor + pg.limit)) {
          rows.push(`${f.recordId},${f.sequence},${f.bootId},${f.monotonicMs},${f.timestamp ?? 'null'},${f.timeValidity},${f.configurationRevision},${f.calibrationRevision},${f.dataQuality},${this.sanitizeCsvCell(f.code)}`);
        }
      } else if (collection === 'observations') {
        for (const o of this.seededObservations.slice(pg.cursor, pg.cursor + pg.limit)) {
          rows.push(`${o.recordId},${o.sequence},${o.bootId},${o.monotonicMs},${o.timestamp ?? 'null'},${o.timeValidity},${o.configurationRevision},${o.calibrationRevision},${o.dataQuality},${this.sanitizeCsvCell(o.observedNetVolumeReductionLiters !== null ? `deltaL=${o.observedNetVolumeReductionLiters}` : 'float_interval_only')}`);
        }
      } else if (collection === 'levels') {
        for (const l of this.snapshot.levelHistory.slice(pg.cursor, pg.cursor + pg.limit)) {
          rows.push(`${l.recordId},${l.sequence},${l.bootId},${l.monotonicMs},${l.timestamp ?? 'null'},${l.timeValidity},${l.configurationRevision},${l.calibrationRevision},${l.dataQuality},${this.sanitizeCsvCell(l.waterLevelPct !== null ? `pct=${l.waterLevelPct}` : 'pct=unavailable')}`);
        }
      } else if (collection === 'float-transitions') {
        for (const ft of this.snapshot.floatHistory.slice(pg.cursor, pg.cursor + pg.limit)) {
          rows.push(`${ft.recordId},${ft.sequence},${ft.bootId},${ft.monotonicMs},${ft.timestamp ?? 'null'},${ft.timeValidity},${ft.configurationRevision},${ft.calibrationRevision},${ft.dataQuality},${this.sanitizeCsvCell(`from=${ft.previousState ? 1 : 0};to=${ft.newState ? 1 : 0}`)}`);
        }
      }
      return { status: 200, headers: { 'content-type': 'text/csv; charset=utf-8' }, body: header + rows.join('\n') + '\n' };
    }

    if (upper === 'GET' && cleanPath === '/api/v1/predictions/models') {
      const authErr = this.requireAuth(upper, headers, 'PREDICTION_READ');
      if (authErr) return authErr;
      const p = this.snapshot.prediction;
      const models: PredictionModelsData = {
        view: 'models',
        overallState: p.overallState,
        learningSampleCount: p.learningSampleCount,
        minRequiredSamples: p.minRequiredSamples,
        modelRevision: p.modelRevision,
        predictiveOperationAvailable: p.predictiveOperationAvailable,
        physicalPredictivePumpingEnabled: false,
        durationModelState: p.overallState,
        rateModelState: this.snapshot.sensor.primarySensor === 'FLOAT_SWITCH' ? 'UNTRAINED' : p.overallState,
        floatModelState: 'LEARNING',
        consumptionModelState: this.snapshot.sensor.primarySensor === 'FLOAT_SWITCH' ? 'UNTRAINED' : p.overallState,
        modelAgeSec: p.modelAgeSec ?? 3600,
      };
      return this.ok(models);
    }

    if (upper === 'GET' && cleanPath === '/api/v1/predictions/diagnostics') {
      const authErr = this.requireAuth(upper, headers, 'PREDICTION_READ');
      if (authErr) return authErr;
      const p = this.snapshot.prediction;
      const diag: PredictionDiagnosticsData = {
        view: 'diagnostics',
        overallState: p.overallState,
        learningSampleCount: p.learningSampleCount,
        minRequiredSamples: p.minRequiredSamples,
        modelRevision: p.modelRevision,
        lastComputeDurationUs: 460,
        lastTrainingDurationUs: 1120,
        modelDriftDetected: p.overallState === 'DEGRADED' || p.confidenceLevel === 'LOW',
        increasingFillingDuration: false,
        decliningNetFillRate: false,
        durationMaeSec: p.learningSampleCount >= 2 ? 28.4 : null,
        durationNormalizedMaePct: p.learningSampleCount >= 2 ? 3.2 : null,
      };
      return this.ok(diag);
    }

    if (upper === 'POST' && cleanPath === '/api/v1/predictions/reset') {
      const authErr = this.requireAuth(upper, headers, 'PREDICTION_RESET');
      if (authErr) return authErr;
      const req = (body ?? {}) as { confirmed?: boolean };
      if (!req.confirmed) return this.err(422, 'CONFIRMATION_REQUIRED', 'confirmed=true required to reset learned models.');
      this.snapshot.prediction.overallState = 'UNTRAINED';
      this.snapshot.prediction.learningSampleCount = 0;
      this.snapshot.prediction.modelRevision += 1;
      this.snapshot.prediction.confidenceLevel = 'UNAVAILABLE';
      this.snapshot.prediction.confidenceScorePct = 0;
      this.snapshot.prediction.expectedFillingDurationSec = null;
      this.emitFrame('telemetry', 'prediction.status', this.snapshot.prediction);
      return this.ok<CommandQueuedData>({ commandId: `cmd-${this.cmdCounter++}`, status: 'COMPLETED' }, 202);
    }

    if (upper === 'POST' && cleanPath === '/api/v1/calibration/start') {
      const authErr = this.requireAuth(upper, headers, 'SENSOR_CALIBRATE');
      if (authErr) return authErr;
      if (this.snapshot.pump.pumpState === 'RUNNING') {
        return this.err(409, 'PUMP_RUNNING', 'Cannot start calibration while pump is running.');
      }
      const req = (body ?? {}) as { sensorType?: SensorType };
      if (!req.sensorType || req.sensorType === 'NONE') {
        return this.err(422, 'UNSUPPORTED_CALIBRATION_SENSOR', 'Valid sensorType required.');
      }
      this.calSession = {
        active: true,
        sessionId: this.calSession.sessionId + 1,
        sensorType: req.sensorType,
        samples: [],
      };
      return this.ok({
        sessionActive: true,
        sessionId: this.calSession.sessionId,
        sensorType: req.sensorType,
        timeoutSec: 300,
        autoRestartsPump: false,
      });
    }

    if (upper === 'POST' && cleanPath === '/api/v1/calibration/sample') {
      const authErr = this.requireAuth(upper, headers, 'SENSOR_CALIBRATE');
      if (authErr) return authErr;
      if (!this.calSession.active) {
        return this.err(409, 'NO_ACTIVE_CALIBRATION', 'No active calibration session.');
      }
      const req = (body ?? {}) as { rawValue?: number; referenceValue?: number; sampleSpread?: number };
      if (typeof req.rawValue !== 'number' || typeof req.referenceValue !== 'number' || req.referenceValue < 0) {
        return this.err(422, 'INVALID_CALIBRATION_SAMPLE', 'Finite rawValue and non-negative referenceValue required.');
      }
      const maxSpread = this.calSession.sensorType === 'PRESSURE_HX710' ? 5000 : 50;
      if (req.sampleSpread !== undefined && (req.sampleSpread < 0 || req.sampleSpread > maxSpread)) {
        return this.err(422, 'UNSTABLE_CALIBRATION_SAMPLE', 'Sensor reading spread exceeds stability threshold; wait for reading to settle.');
      }
      this.calSession.samples.push({ rawValue: req.rawValue, referenceValue: req.referenceValue });
      return this.ok({
        sessionId: this.calSession.sessionId,
        sensorType: this.calSession.sensorType,
        samplesCollected: this.calSession.samples.length,
        sampleAccepted: true,
      });
    }

    if (upper === 'POST' && cleanPath === '/api/v1/calibration/commit') {
      const authErr = this.requireAuth(upper, headers, 'SENSOR_CALIBRATE');
      if (authErr) return authErr;
      if (!this.calSession.active) return this.err(409, 'NO_ACTIVE_CALIBRATION', 'No active calibration session to commit.');
      const st = this.calSession.sensorType;
      if (st !== 'FLOAT_SWITCH' && this.calSession.samples.length < 2) {
        return this.err(422, 'INCOMPLETE_CALIBRATION', 'At least 2 ordered calibration points required.');
      }
      const existing = this.snapshot.calibration[st];
      if (existing) {
        existing.calibrationRevision += 1;
        existing.persisted = true;
        if (st === 'PRESSURE_HX710') existing.calibrated = true;
        if (st === 'FLOAT_SWITCH') existing.installationVerified = true;
      }
      this.calSession.active = false;
      this.calSession.samples = [];
      this.configRevision += 1;
      return this.ok({ committed: true, sensorType: st });
    }

    if (upper === 'POST' && cleanPath === '/api/v1/calibration/cancel') {
      const authErr = this.requireAuth(upper, headers, 'SENSOR_CALIBRATE');
      if (authErr) return authErr;
      this.calSession.active = false;
      this.calSession.samples = [];
      return this.ok({ cancelled: true, previousCalibrationPreserved: true });
    }

    if (upper === 'PUT' && cleanPath === '/api/v1/sensors/selection') {
      const authErr = this.requireAuth(upper, headers, 'SENSOR_CONFIGURE');
      if (authErr) return authErr;
      const req = (body ?? {}) as { primarySensor?: SensorType; secondarySensor?: SensorType; configurationRevision?: number };
      if (req.configurationRevision && req.configurationRevision !== this.configRevision) {
        return this.err(409, 'CONFIG_REVISION_CONFLICT', 'Stale configurationRevision supplied.');
      }
      if (!req.primarySensor) return this.err(422, 'INVALID_SENSOR', 'primarySensor required.');
      if (this.snapshot.deviceConfig.sensors) {
        this.snapshot.deviceConfig.sensors.primarySensor = req.primarySensor;
        this.snapshot.deviceConfig.sensors.secondarySensor = req.secondarySensor ?? 'NONE';
      }
      this.snapshot.sensor.primarySensor = req.primarySensor;
      this.snapshot.sensor.secondarySensor = req.secondarySensor ?? 'NONE';
      this.snapshot.sensor.activeMeasurementSource = req.primarySensor;
      this.configRevision += 1;
      this.snapshot.deviceConfig.configurationRevision = this.configRevision;
      this.emitFrame('event', 'configuration.changed', { configurationRevision: this.configRevision });
      return this.ok<CommandQueuedData>({ commandId: `cmd-${this.cmdCounter++}`, status: 'COMPLETED' }, 202);
    }

    if (upper === 'PATCH' && (cleanPath === '/api/v1/config' || cleanPath === '/api/v1/pump/config')) {
      const authErr = this.requireAuth(upper, headers, 'PUMP_CONFIGURE');
      if (authErr) return authErr;
      const req = (body ?? {}) as Record<string, unknown>;
      if (req.disableSafety || req.bypassSafety || req.enablePhysicalPredictive) {
        return this.err(422, 'SAFETY_POLICY_VIOLATION', 'Configuration changes cannot weaken mandatory safety rules.');
      }
      const rev = typeof req.configurationRevision === 'number' ? req.configurationRevision : 0;
      if (rev && rev !== this.configRevision) {
        return this.err(409, 'CONFIG_REVISION_CONFLICT', 'Stale configurationRevision supplied.');
      }
      if (typeof req.maxContinuousRuntimeSec === 'number') {
        if (req.maxContinuousRuntimeSec < 30 || req.maxContinuousRuntimeSec > 7200) {
          return this.err(422, 'INVALID_RUNTIME_LIMIT', 'maxContinuousRuntimeSec must be within 30..7200 s.');
        }
        this.snapshot.pumpConfig.maxContinuousRuntimeSec = req.maxContinuousRuntimeSec;
        if (this.snapshot.deviceConfig.pump) this.snapshot.deviceConfig.pump.maxContinuousRuntimeSec = req.maxContinuousRuntimeSec;
      }
      if (typeof req.minRestartIntervalSec === 'number') {
        this.snapshot.pumpConfig.minRestartIntervalSec = req.minRestartIntervalSec;
        if (this.snapshot.deviceConfig.pump) this.snapshot.deviceConfig.pump.minRestartIntervalSec = req.minRestartIntervalSec;
      }
      if (typeof req.autoStartThresholdPct === 'number' && typeof req.autoStopThresholdPct === 'number') {
        if (req.autoStartThresholdPct < 5 || req.autoStopThresholdPct > 98 || req.autoStopThresholdPct - req.autoStartThresholdPct < 5) {
          return this.err(422, 'INVALID_THRESHOLDS', 'Thresholds must satisfy 5 <= start <= stop-5 <= 98.');
        }
        this.snapshot.pumpConfig.autoStartThresholdPct = req.autoStartThresholdPct;
        this.snapshot.pumpConfig.autoStopThresholdPct = req.autoStopThresholdPct;
        if (this.snapshot.deviceConfig.pump) {
          this.snapshot.deviceConfig.pump.autoStartThresholdPct = req.autoStartThresholdPct;
          this.snapshot.deviceConfig.pump.autoStopThresholdPct = req.autoStopThresholdPct;
        }
      }
      if (typeof req.geometry === 'string' && this.snapshot.deviceConfig.tank) {
        this.snapshot.deviceConfig.tank.geometry = req.geometry as TankGeometryType;
      }
      if (typeof req.heightMeters === 'number' && this.snapshot.deviceConfig.tank) {
        this.snapshot.deviceConfig.tank.heightMeters = req.heightMeters;
      }
      if (typeof req.capacityLiters === 'number' && this.snapshot.deviceConfig.tank) {
        this.snapshot.deviceConfig.tank.capacityLiters = req.capacityLiters;
      }
      this.configRevision += 1;
      this.snapshot.deviceConfig.configurationRevision = this.configRevision;
      this.emitFrame('event', 'configuration.changed', { configurationRevision: this.configRevision });
      return this.ok<CommandQueuedData>({ commandId: `cmd-${this.cmdCounter++}`, status: 'COMPLETED' }, 202);
    }

    if (upper === 'GET' && cleanPath === '/api/v1/network/config') {
      const authErr = this.requireAuth(upper, headers, 'NETWORK_READ');
      return authErr ?? this.ok(this.networkConfig);
    }
    if (upper === 'GET' && cleanPath === '/api/v1/network/scan') {
      const authErr = this.requireAuth(upper, headers, 'NETWORK_READ');
      return authErr ?? this.ok({ networks: this.scannedNetworks });
    }
    if (upper === 'POST' && cleanPath === '/api/v1/network/scan') {
      const authErr = this.requireAuth(upper, headers, 'NETWORK_CONFIGURE');
      return authErr ?? this.ok<CommandQueuedData>({ commandId: `cmd-${this.cmdCounter++}`, status: 'COMPLETED' }, 202);
    }
    if (upper === 'POST' && cleanPath === '/api/v1/network/reconnect') {
      const authErr = this.requireAuth(upper, headers, 'NETWORK_CONFIGURE');
      return authErr ?? this.ok<CommandQueuedData>({ commandId: `cmd-${this.cmdCounter++}`, status: 'QUEUED' }, 202);
    }

    if (upper === 'GET' && cleanPath === '/api/v1/users') {
      const authErr = this.requireAuth(upper, headers, 'USER_MANAGE');
      if (authErr) return authErr;
      return this.ok({
        users: this.users.map((u) => ({
          userId: u.userId,
          username: u.username,
          displayName: u.displayName,
          role: u.role,
          status: u.status ?? 'ACTIVE',
          activeSessions: this.session?.user.userId === u.userId ? 1 : 0,
        })),
      });
    }
    if (upper === 'POST' && cleanPath === '/api/v1/users') {
      const authErr = this.requireAuth(upper, headers, 'USER_MANAGE');
      if (authErr) return authErr;
      const req = (body ?? {}) as { username?: string; displayName?: string; role?: UserRole; password?: string };
      if (!req.username || !req.password || req.password.length < 15) {
        return this.err(422, 'INVALID_USER', 'Username and passphrase (>= 15 chars) are required.');
      }
      if (this.users.length >= 8) {
        return this.err(409, 'USER_LIMIT_REACHED', 'Maximum 8 local users supported on ESP32.');
      }
      if (this.users.some((u) => u.username.toLowerCase() === req.username!.toLowerCase())) {
        return this.err(409, 'DUPLICATE_USERNAME', 'Username already exists.');
      }
      const nextId = Math.max(0, ...this.users.map((u) => u.userId)) + 1;
      const created: MockUser = {
        userId: nextId,
        username: req.username.trim(),
        displayName: (req.displayName ?? req.username).trim(),
        role: req.role ?? 'VIEWER',
        status: 'ACTIVE',
        devPassphrase: req.password,
      };
      this.users.push(created);
      this.auditEvents.unshift({ eventId: Date.now() % 10000, type: 'USER_CREATED', userId: this.session!.user.userId, channel: 'rest', success: true, detail: created.username, monotonicMs: Date.now() % 1000000 });
      return this.ok({ userId: created.userId, username: created.username, displayName: created.displayName, role: created.role, status: 'ACTIVE' }, 201);
    }
    const userMatch = cleanPath.match(/^\/api\/v1\/users\/(\d+)(?:\/(password\/reset|sessions\/revoke))?$/);
    if (userMatch) {
      const authErr = this.requireAuth(upper, headers, 'USER_MANAGE');
      if (authErr) return authErr;
      const targetId = Number.parseInt(userMatch[1]!, 10);
      const subAction = userMatch[2];
      const target = this.users.find((u) => u.userId === targetId);
      if (!target) return this.err(404, 'USER_NOT_FOUND', 'Target user not found.');
      const activeAdmins = this.users.filter((u) => u.role === 'ADMINISTRATOR' && (u.status ?? 'ACTIVE') === 'ACTIVE');

      if (upper === 'PATCH' && !subAction) {
        const req = (body ?? {}) as { role?: UserRole; status?: 'ACTIVE' | 'DISABLED'; displayName?: string };
        const demotingLastAdmin =
          target.role === 'ADMINISTRATOR' &&
          activeAdmins.length <= 1 &&
          ((req.role && req.role !== 'ADMINISTRATOR') || req.status === 'DISABLED');
        if (demotingLastAdmin) {
          return this.err(409, 'LAST_ADMIN_PROTECTED', 'Cannot disable or demote the last active administrator.');
        }
        if (req.role) target.role = req.role;
        if (req.status) target.status = req.status;
        if (req.displayName) target.displayName = req.displayName;
        return this.ok({ userId: target.userId, username: target.username, displayName: target.displayName, role: target.role, status: target.status ?? 'ACTIVE' });
      }
      if (upper === 'DELETE' && !subAction) {
        if (target.role === 'ADMINISTRATOR' && activeAdmins.length <= 1) {
          return this.err(409, 'LAST_ADMIN_PROTECTED', 'Cannot delete the last active administrator.');
        }
        this.users = this.users.filter((u) => u.userId !== targetId);
        return this.ok({ deleted: true });
      }
      if (upper === 'POST' && subAction === 'password/reset') {
        const req = (body ?? {}) as { newPassword?: string };
        if (!req.newPassword || req.newPassword.length < 15) {
          return this.err(422, 'WEAK_PASSWORD', 'New passphrase must be at least 15 characters.');
        }
        target.devPassphrase = req.newPassword;
        return this.ok({ reset: true });
      }
      if (upper === 'POST' && subAction === 'sessions/revoke') {
        return this.ok({ revoked: true });
      }
    }

    if (upper === 'GET' && cleanPath === '/api/v1/security/audit') {
      const authErr = this.requireAuth(upper, headers, 'SECURITY_AUDIT_READ');
      if (authErr) return authErr;
      return this.ok({ events: this.auditEvents });
    }

    if (upper === 'GET' && cleanPath === '/api/v1/firmware/status') {
      const authErr = this.requireAuth(upper, headers, 'SYSTEM_DIAGNOSTICS');
      if (authErr) return authErr;
      return this.ok({
        firmwareVersion: '2.0.0-p17',
        buildId: '202612050000',
        gitCommit: 'a5e76b0',
        releaseChannel: 'dev',
        hardwareRevision: 'V2',
        securityVersion: 1,
        configSchemaVersion: 2,
        storageSchemaVersion: 1,
        bleProtocolVersion: 1,
        state: 'IDLE',
        lastError: 'NONE',
        dualSlotSupported: true,
        rollbackSupported: true,
        signedVerificationEnabled: true,
        signingKeyConfigured: true,
        pendingBootVerify: false,
        recoveryActive: false,
        recoveryReason: 'NONE',
        runningSlot: 'app0',
        targetSlot: 'app1',
        slotCapacityBytes: 1703936,
        minSecurityVersionFloor: 1,
        bytesReceived: 0,
        totalBytes: 0,
        progressPercent: 0,
        cancellable: false,
        targetVersion: '',
        lastResultMessage: 'idle',
      });
    }

    if (upper === 'POST' && cleanPath === '/api/v1/firmware/begin') {
      const authErr = this.requireAuth(upper, headers, 'SECURITY_CONFIGURE');
      if (authErr) return authErr;
      return this.ok({ state: 'DOWNLOADING', detail: 'ota_session_prepared' });
    }

    if (upper === 'POST' && cleanPath === '/api/v1/firmware/upload') {
      const authErr = this.requireAuth(upper, headers, 'SECURITY_CONFIGURE');
      if (authErr) return authErr;
      return this.ok({ state: 'READY_TO_REBOOT', detail: 'verified_ready_to_reboot' });
    }

    if (upper === 'POST' && cleanPath === '/api/v1/firmware/cancel') {
      const authErr = this.requireAuth(upper, headers, 'SECURITY_CONFIGURE');
      if (authErr) return authErr;
      return this.ok({ state: 'IDLE', detail: 'update_cancelled' });
    }

    if (upper === 'POST' && cleanPath === '/api/v1/firmware/reboot') {
      const authErr = this.requireAuth(upper, headers, 'SECURITY_CONFIGURE');
      if (authErr) return authErr;
      return this.ok({ state: 'REBOOTING', detail: 'reboot_initiated' });
    }

    if (upper === 'POST' && cleanPath === '/api/v1/firmware/rollback') {
      const authErr = this.requireAuth(upper, headers, 'SECURITY_CONFIGURE');
      if (authErr) return authErr;
      return this.ok({ state: 'ROLLED_BACK', detail: 'rollback_initiated' });
    }

    if (upper === 'GET' && cleanPath === '/api/v1/security/status') {
      const authErr = this.requireAuth(upper, headers, 'SYSTEM_DIAGNOSTICS');
      if (authErr) return authErr;
      const tMode = this.getTransportMode();
      return this.ok({
        transportMode: tMode,
        tlsActive: tMode === 'TLS_ACTIVE',
        perDeviceCertProvisioned: tMode === 'TLS_ACTIVE',
        certFingerprintSha256: 'a'.repeat(64),
        secureBootEnabled: false,
        flashEncryptionEnabled: false,
        nvsEncryptionEnabled: false,
        maxConcurrentTlsSockets: 2,
        estimatedHeapPerTlsSocketBytes: 40960,
        signedOtaVerificationEnabled: true,
        efuseAntiRollbackEnabled: false,
        softwareDowngradeProtectionEnabled: true,
        releaseChannel: 'dev',
        productionBuild: false,
      });
    }

    if (upper === 'POST' && cleanPath === '/api/v1/system/factory-reset') {
      const authErr = this.requireAuth(upper, headers, 'SECURITY_CONFIGURE');
      if (authErr) return authErr;
      const b = (body ?? {}) as { scope?: string };
      return this.ok({
        scope: b.scope ?? 'NETWORK_ONLY',
        safetyLockoutPreserved: true,
        manufacturingIdentityPreserved: true,
        floatSwitchRestored: b.scope === 'CONFIG_ONLY' || b.scope === 'FULL_FACTORY_RESET',
        rebootRecommended: b.scope === 'FULL_FACTORY_RESET',
        detail: 'scoped_reset_complete',
      });
    }

    if (upper === 'GET' && cleanPath === '/api/v1/config/backup') {
      const authErr = this.requireAuth(upper, headers, 'SECURITY_CONFIGURE');
      if (authErr) return authErr;
      const backup: ConfigBackupData = {
        backupSchemaVersion: '1.0.0',
        sanitized: true,
        importSupported: false,
        configurationRevision: this.configRevision,
        excludedSecretCategories: [
          'wifi_passwords',
          'user_password_hashes',
          'session_tokens',
          'recovery_secrets',
          'tls_private_keys',
        ],
        device: {
          deviceId: this.snapshot.deviceInfo.deviceId,
          firmwareVersion: this.snapshot.deviceInfo.firmwareVersion,
        },
        sensors: {
          primarySensor: this.snapshot.sensor.primarySensor,
          secondarySensor: this.snapshot.sensor.secondarySensor,
        },
        tank: this.snapshot.deviceConfig.tank
          ? {
              geometry: this.snapshot.deviceConfig.tank.geometry,
              configured: this.snapshot.deviceConfig.tank.geometry !== 'UNCONFIGURED',
              capacityLiters: this.snapshot.deviceConfig.tank.capacityLiters,
              heightMeters: this.snapshot.deviceConfig.tank.heightMeters,
            }
          : undefined,
        pump: {
          mode: this.snapshot.pump.operatingMode,
          maxContinuousRuntimeSec: this.snapshot.pumpConfig.maxContinuousRuntimeSec,
          minRestartIntervalSec: this.snapshot.pumpConfig.minRestartIntervalSec,
          maxStartsPerHour: this.snapshot.pumpConfig.maxStartsPerHour,
          autoStartThresholdPct: this.snapshot.pumpConfig.autoStartThresholdPct,
          autoStopThresholdPct: this.snapshot.pumpConfig.autoStopThresholdPct,
        },
        energy: this.energyConfig,
      };
      return this.ok(backup);
    }

    // --- Phase 16: Predictive Maintenance & Advanced Fault Diagnostics ---
    const buildMockCaps = (): DiagnosticCapabilitiesData => {
      const isFloat = this.snapshot.sensor.primarySensor === 'FLOAT_SWITCH';
      const hasSecondary = this.snapshot.sensor.secondarySensor !== 'NONE';
      const synced = this.snapshot.systemTime.timeValidity === 'VALID_SYNCED';
      return {
        pumpPerformanceMonitoring: isFloat ? 'PARTIALLY_SUPPORTED' : 'SUPPORTED',
        abnormalDepletionAnalysis: isFloat ? 'PARTIALLY_SUPPORTED' : 'SUPPORTED',
        excessiveCyclingDetection: 'SUPPORTED',
        sensorDegradationDiagnostics: 'SUPPORTED',
        secondarySensorCrossCheck: hasSecondary ? 'SUPPORTED' : 'NOT_SUPPORTED',
        timeOfDayPatternAnalysis: synced ? 'SUPPORTED' : 'INSUFFICIENT_DATA',
        predictionResidualAnalysis: 'SUPPORTED',
        motorCurrentMonitoring: 'NOT_SUPPORTED',
        supplyVoltageMonitoring: 'NOT_SUPPORTED',
        electricalPowerMonitoring: 'NOT_SUPPORTED',
        flowMeterVerification: 'NOT_SUPPORTED',
        motorTemperatureMonitoring: 'NOT_SUPPORTED',
        vibrationMonitoring: 'NOT_SUPPORTED',
        contactorAuxiliaryFeedback: 'NOT_SUPPORTED',
        independentDryRunHardware: 'NOT_SUPPORTED',
        sourceWaterSensing: 'NOT_SUPPORTED',
      };
    };

    if (upper === 'GET' && cleanPath === '/api/v1/diagnostics/status') {
      const authErr = this.requireAuth(upper, headers, 'PREDICTION_READ');
      if (authErr) return authErr;
      const activeCount = this.mockDiagFindings.filter((f) => f.status !== 'RESOLVED' && f.status !== 'INVALIDATED').length;
      const dueCount = this.mockMaintSchedules.filter((s) => s.due).length;
      const overdueCount = this.mockMaintSchedules.filter((s) => s.overdue).length;
      const verifying = this.mockMaintRecords.some((r) => r.verificationPending);
      return this.ok({
        overallHealth: activeCount > 0 ? 'ATTENTION_REQUIRED' : dueCount > 0 ? 'MONITORING' : 'HEALTHY',
        pumpHealth: activeCount > 0 ? 'ATTENTION_REQUIRED' : 'HEALTHY',
        sensorHealth: 'HEALTHY',
        waterSystemHealth: 'HEALTHY',
        controllerHealth: 'HEALTHY',
        maintenanceHealth: overdueCount > 0 ? 'INVESTIGATION_REQUIRED' : dueCount > 0 ? 'ATTENTION_REQUIRED' : 'HEALTHY',
        pumpBaselineReadiness: 'READY',
        depletionBaselineReadiness: 'READY',
        overallConfidence: 'MODERATE',
        activeFindingCount: activeCount,
        dueScheduleCount: dueCount,
        overdueScheduleCount: overdueCount,
        eligibleSessionsCount: 14,
        excludedSessionsCount: 2,
        resourceDeferred: false,
        postMaintenanceVerifying: verifying,
        shortStatus: activeCount > 0 ? 'CHECK PUMP/FILL' : 'SYSTEM HEALTHY',
        remainingUsefulLifeSupported: false,
      });
    }

    if (upper === 'GET' && cleanPath === '/api/v1/diagnostics/capabilities') {
      const authErr = this.requireAuth(upper, headers, 'PREDICTION_READ');
      if (authErr) return authErr;
      return this.ok(buildMockCaps());
    }

    if (upper === 'GET' && cleanPath === '/api/v1/diagnostics/findings') {
      const authErr = this.requireAuth(upper, headers, 'PREDICTION_READ');
      if (authErr) return authErr;
      return this.ok({ findings: this.mockDiagFindings });
    }

    const findingAckMatch = cleanPath.match(/^\/api\/v1\/diagnostics\/findings\/(\d+)\/acknowledge$/);
    if (upper === 'POST' && findingAckMatch) {
      const authErr = this.requireAuth(upper, headers, 'FAULT_ACKNOWLEDGE');
      if (authErr) return authErr;
      const fid = Number.parseInt(findingAckMatch[1]!, 10);
      const found = this.mockDiagFindings.find((f) => f.findingId === fid);
      if (!found) return this.err(404, 'FINDING_NOT_FOUND', 'Active finding ID not found.');
      found.status = 'ACKNOWLEDGED';
      return this.ok({ findingId: fid, status: 'ACKNOWLEDGED', clearsUnderlyingCondition: false });
    }

    const findingGetMatch = cleanPath.match(/^\/api\/v1\/diagnostics\/findings\/(\d+)$/);
    if (upper === 'GET' && findingGetMatch) {
      const authErr = this.requireAuth(upper, headers, 'PREDICTION_READ');
      if (authErr) return authErr;
      const fid = Number.parseInt(findingGetMatch[1]!, 10);
      const found = this.mockDiagFindings.find((f) => f.findingId === fid);
      return found ? this.ok(found) : this.err(404, 'FINDING_NOT_FOUND', 'Finding ID not found.');
    }

    if (upper === 'GET' && cleanPath === '/api/v1/diagnostics/pump-performance') {
      const authErr = this.requireAuth(upper, headers, 'PREDICTION_READ');
      if (authErr) return authErr;
      return this.ok({
        health: this.mockDiagFindings.length > 0 ? 'ATTENTION_REQUIRED' : 'HEALTHY',
        baselineReadiness: 'READY',
        fillDurationTrend: 'DETERIORATING',
        netFillRateTrend: 'DETERIORATING',
        cyclingTrend: 'STABLE',
        eligibleSessions: 14,
        baselineFillDurationSec: 880,
        recentFillDurationSec: 1120,
        fillDurationDeviationPct: 27.3,
        baselineNetFillRateLpm: 89.2,
        recentNetFillRateLpm: 70.1,
        netFillRateDeviationPct: -21.4,
        rateBasisNote: 'observed_tank_net_accumulation_not_flow_meter',
        pumpEfficiencySupported: false,
      });
    }

    if (upper === 'GET' && cleanPath === '/api/v1/diagnostics/sensor-performance') {
      const authErr = this.requireAuth(upper, headers, 'PREDICTION_READ');
      if (authErr) return authErr;
      return this.ok({
        health: 'HEALTHY',
        baselineSensorNoise: 0.42,
        recentSensorNoise: 0.45,
        predictionMaeSec: 28.4,
        autoRecalibrationEnabled: false,
      });
    }

    if (upper === 'GET' && cleanPath === '/api/v1/diagnostics/depletion') {
      const authErr = this.requireAuth(upper, headers, 'PREDICTION_READ');
      if (authErr) return authErr;
      return this.ok({
        health: 'HEALTHY',
        baselineReadiness: 'READY',
        depletionTrend: 'STABLE',
        baselineDepletionLph: 68.5,
        recentDepletionLph: 71.2,
        classificationNote: 'observed_pump_off_net_depletion_not_confirmed_leak',
      });
    }

    if (upper === 'GET' && cleanPath === '/api/v1/diagnostics/sabidude-summary') {
      const authErr = this.requireAuth(upper, headers, 'PREDICTION_READ');
      if (authErr) return authErr;
      const activeFindings = this.mockDiagFindings.filter((f) => f.status !== 'RESOLVED' && f.status !== 'INVALIDATED');
      return this.ok({
        schemaVersion: 'sabidude-diag-v1',
        onDeviceLlm: false,
        cloudRequiredForDiagnostics: false,
        overallHealth: activeFindings.length > 0 ? 'ATTENTION_REQUIRED' : 'HEALTHY',
        shortStatus: activeFindings.length > 0 ? 'CHECK PUMP/FILL' : 'SYSTEM HEALTHY',
        confidence: 'MODERATE',
        activeSafetyFaults: this.snapshot.faults.length,
        capabilities: buildMockCaps(),
        activeFindings,
      });
    }

    if (upper === 'GET' && cleanPath === '/api/v1/maintenance/schedules') {
      const authErr = this.requireAuth(upper, headers, 'PREDICTION_READ');
      if (authErr) return authErr;
      return this.ok({ schedules: this.mockMaintSchedules });
    }

    if (upper === 'GET' && cleanPath === '/api/v1/maintenance/records') {
      const authErr = this.requireAuth(upper, headers, 'PREDICTION_READ');
      if (authErr) return authErr;
      return this.ok({ records: this.mockMaintRecords });
    }

    if (upper === 'POST' && cleanPath === '/api/v1/maintenance/records') {
      const authErr = this.requireAuth(upper, headers, 'FAULT_ACKNOWLEDGE');
      if (authErr) return authErr;
      const req = (body ?? {}) as { category?: MaintenanceCategory; notes?: string; relatedFindingId?: number };
      if (!req.category) {
        return this.err(422, 'MISSING_CATEGORY', 'category is required.');
      }
      const recId = this.mockMaintRecordCounter++;
      const newRec: MaintenanceRecordData = {
        recordId: recId,
        category: req.category,
        completedUptimeSec: this.snapshot.systemHealth.uptimeSec,
        operatingHoursAtService: 140,
        startCountAtService: 275,
        relatedFindingId: req.relatedFindingId ?? 0,
        technicianId: this.session?.user.username ?? 'local',
        notes: (req.notes ?? '').slice(0, 47),
        verificationPending: true,
        improvementVerified: false,
      };
      this.mockMaintRecords = [newRec, ...this.mockMaintRecords].slice(0, 12);
      this.mockMaintSchedules = this.mockMaintSchedules.map((s) =>
        s.category === req.category ? { ...s, due: false, overdue: false } : s,
      );
      return this.ok(
        {
          recordId: recId,
          category: req.category,
          verificationPending: true,
          clearsSafetyLockout: false,
        },
        201,
      );
    }

    return this.err(404, 'ENDPOINT_NOT_FOUND', `No mock route for ${upper} ${cleanPath}`);
  }
}

export const mockBackend = new TankViewMockBackend();

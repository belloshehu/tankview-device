import { apiRequest } from './apiClient';
import type { SensorType } from '../types/api';
import type { CommandQueuedData } from '../types/commands';
import type {
  CalibrationPreviewData,
  CalibrationSensorSummary,
  ConfigBackupData,
  DepletionDiagData,
  DeviceConfigResponse,
  DiagnosticCapabilitiesData,
  DiagnosticFindingData,
  DiagnosticStatusData,
  DisplayConfigData,
  EnergyConfigData,
  MaintenanceCategory,
  MaintenanceRecordData,
  MaintenanceScheduleData,
  NetworkConfigData,
  NetworkModeUpdateResponse,
  OperatingProfile,
  PumpConfigResponse,
  PumpPerformanceDiagData,
  SabiDudeSummaryData,
  ScannedWifiNetwork,
  SecurityAuditItem,
  SensorPerformanceDiagData,
  SystemProfileData,
  SystemResourcesData,
  SystemStorageData,
  UserAccountItem,
  WifiOperatingMode,
} from '../types/telemetry';
import type { UserRole } from '../types/auth';

export async function fetchDeviceConfig(): Promise<DeviceConfigResponse> {
  return apiRequest<DeviceConfigResponse>('/api/v1/config');
}

export async function fetchDisplayConfig(): Promise<DisplayConfigData> {
  return apiRequest<DisplayConfigData>('/api/v1/display/config');
}

export async function updateDisplayConfig(payload: {
  contrast?: number;
  sleepTimeoutSec?: number;
}): Promise<DisplayConfigData> {
  return apiRequest<DisplayConfigData>('/api/v1/display/config', {
    method: 'PUT',
    body: payload,
  });
}

export async function patchDeviceConfig(payload: Record<string, unknown>): Promise<CommandQueuedData> {
  return apiRequest<CommandQueuedData>('/api/v1/config', {
    method: 'PATCH',
    body: payload,
  });
}

export async function fetchPumpConfig(): Promise<PumpConfigResponse> {
  return apiRequest<PumpConfigResponse>('/api/v1/pump/config');
}

export async function patchPumpConfig(payload: Record<string, unknown>): Promise<CommandQueuedData> {
  return apiRequest<CommandQueuedData>('/api/v1/pump/config', {
    method: 'PATCH',
    body: payload,
  });
}

export async function updateSensorSelection(payload: {
  primarySensor: SensorType;
  secondarySensor: SensorType;
  configurationRevision?: number;
}): Promise<CommandQueuedData> {
  return apiRequest<CommandQueuedData>('/api/v1/sensors/selection', {
    method: 'PUT',
    body: payload,
  });
}

export async function fetchEnergyConfig(): Promise<EnergyConfigData> {
  return apiRequest<EnergyConfigData>('/api/v1/energy/config');
}

export async function patchEnergyConfig(payload: {
  ratedInputPowerKw?: number;
  ratedHorsepower?: number;
  motorEfficiency?: number;
  electricityTariff?: number;
  currencyCode?: string;
  configurationRevision?: number;
}): Promise<EnergyConfigData> {
  return apiRequest<EnergyConfigData>('/api/v1/energy/config', {
    method: 'PATCH',
    body: payload,
  });
}

export async function fetchCalibrationSensor(sensorType: SensorType): Promise<CalibrationSensorSummary> {
  return apiRequest<CalibrationSensorSummary>(`/api/v1/calibration/${sensorType}`);
}

export async function startCalibrationSession(sensorType: SensorType): Promise<{
  sessionActive: boolean;
  sessionId: number;
  sensorType: SensorType;
  timeoutSec: number;
  autoRestartsPump: boolean;
}> {
  return apiRequest('/api/v1/calibration/start', {
    method: 'POST',
    body: { sensorType },
  });
}

export async function recordCalibrationSample(payload: {
  rawValue: number;
  referenceValue: number;
  sampleSpread?: number;
}): Promise<{
  sessionId: number;
  sensorType: SensorType;
  samplesCollected: number;
  sampleAccepted: boolean;
}> {
  return apiRequest('/api/v1/calibration/sample', {
    method: 'POST',
    body: payload,
  });
}

export async function fetchCalibrationPreview(): Promise<CalibrationPreviewData> {
  return apiRequest<CalibrationPreviewData>('/api/v1/calibration/preview');
}

export async function commitCalibrationSession(): Promise<{
  committed: boolean;
  sensorType: SensorType;
}> {
  return apiRequest('/api/v1/calibration/commit', {
    method: 'POST',
    body: {},
  });
}

export async function cancelCalibrationSession(): Promise<{
  cancelled: boolean;
  previousCalibrationPreserved: boolean;
}> {
  return apiRequest('/api/v1/calibration/cancel', {
    method: 'POST',
    body: {},
  });
}

export async function fetchNetworkConfig(): Promise<NetworkConfigData> {
  return apiRequest<NetworkConfigData>('/api/v1/network/config');
}

export async function fetchNetworkScanResults(): Promise<{ networks: ScannedWifiNetwork[] }> {
  return apiRequest<{ networks: ScannedWifiNetwork[] }>('/api/v1/network/scan');
}

export async function triggerNetworkScan(): Promise<CommandQueuedData> {
  return apiRequest<CommandQueuedData>('/api/v1/network/scan', { method: 'POST', body: {} });
}

export async function triggerNetworkReconnect(): Promise<CommandQueuedData> {
  return apiRequest<CommandQueuedData>('/api/v1/network/reconnect', { method: 'POST', body: {} });
}

export async function updateNetworkMode(payload: {
  mode: WifiOperatingMode;
  staSsid?: string;
  staPassword?: string;
}): Promise<NetworkModeUpdateResponse> {
  return apiRequest<NetworkModeUpdateResponse>('/api/v1/network/mode', {
    method: 'PUT',
    body: payload,
  });
}

export async function fetchUsers(): Promise<{ users: UserAccountItem[] }> {
  return apiRequest<{ users: UserAccountItem[] }>('/api/v1/users');
}

export async function createUserAccount(payload: {
  username: string;
  displayName: string;
  role: UserRole;
  password: string;
}): Promise<UserAccountItem> {
  return apiRequest<UserAccountItem>('/api/v1/users', {
    method: 'POST',
    body: payload,
  });
}

export async function updateUserAccount(
  userId: number,
  payload: { role?: UserRole; status?: 'ACTIVE' | 'DISABLED'; displayName?: string },
): Promise<UserAccountItem> {
  return apiRequest<UserAccountItem>(`/api/v1/users/${userId}`, {
    method: 'PATCH',
    body: payload,
  });
}

export async function deleteUserAccount(userId: number): Promise<{ deleted: boolean }> {
  return apiRequest<{ deleted: boolean }>(`/api/v1/users/${userId}`, {
    method: 'DELETE',
  });
}

export async function resetUserPassword(userId: number, newPassword: string): Promise<{ reset: boolean }> {
  return apiRequest<{ reset: boolean }>(`/api/v1/users/${userId}/password/reset`, {
    method: 'POST',
    body: { newPassword },
  });
}

export async function revokeUserSessions(userId: number): Promise<{ revoked: boolean }> {
  return apiRequest<{ revoked: boolean }>(`/api/v1/users/${userId}/sessions/revoke`, {
    method: 'POST',
    body: {},
  });
}

export async function fetchSecurityAudit(limit = 16): Promise<{ events: SecurityAuditItem[] }> {
  return apiRequest<{ events: SecurityAuditItem[] }>(`/api/v1/security/audit?limit=${limit}`);
}

export async function fetchStorageDiagnostics(): Promise<SystemStorageData> {
  return apiRequest<SystemStorageData>('/api/v1/system/storage');
}

export async function fetchSanitizedConfigBackup(): Promise<ConfigBackupData> {
  return apiRequest<ConfigBackupData>('/api/v1/config/backup');
}

export async function fetchSystemResources(): Promise<SystemResourcesData> {
  return apiRequest<SystemResourcesData>('/api/v1/system/resources');
}

export async function fetchSystemProfile(): Promise<SystemProfileData> {
  return apiRequest<SystemProfileData>('/api/v1/system/profile');
}

export async function updateSystemProfile(profile: OperatingProfile): Promise<{
  activeProfile: OperatingProfile;
  autoStartsPumpOnChange: boolean;
  message: string;
}> {
  return apiRequest('/api/v1/system/profile', {
    method: 'PUT',
    body: { profile },
  });
}

// ============================================================================
// Phase 16: Predictive Maintenance & Advanced Fault Diagnostics API
// ============================================================================

export async function fetchDiagnosticStatus(): Promise<DiagnosticStatusData> {
  return apiRequest<DiagnosticStatusData>('/api/v1/diagnostics/status');
}

export async function fetchDiagnosticCapabilities(): Promise<DiagnosticCapabilitiesData> {
  return apiRequest<DiagnosticCapabilitiesData>('/api/v1/diagnostics/capabilities');
}

export async function fetchDiagnosticFindings(): Promise<{ findings: DiagnosticFindingData[] }> {
  return apiRequest<{ findings: DiagnosticFindingData[] }>('/api/v1/diagnostics/findings');
}

export async function acknowledgeDiagnosticFinding(findingId: number): Promise<{
  findingId: number;
  status: string;
  clearsUnderlyingCondition: boolean;
}> {
  return apiRequest(`/api/v1/diagnostics/findings/${findingId}/acknowledge`, {
    method: 'POST',
    body: {},
  });
}

export async function fetchPumpPerformanceDiagnostics(): Promise<PumpPerformanceDiagData> {
  return apiRequest<PumpPerformanceDiagData>('/api/v1/diagnostics/pump-performance');
}

export async function fetchSensorPerformanceDiagnostics(): Promise<SensorPerformanceDiagData> {
  return apiRequest<SensorPerformanceDiagData>('/api/v1/diagnostics/sensor-performance');
}

export async function fetchDepletionDiagnostics(): Promise<DepletionDiagData> {
  return apiRequest<DepletionDiagData>('/api/v1/diagnostics/depletion');
}

export async function fetchSabiDudeSummary(): Promise<SabiDudeSummaryData> {
  return apiRequest<SabiDudeSummaryData>('/api/v1/diagnostics/sabidude-summary');
}

export async function fetchMaintenanceSchedules(): Promise<{ schedules: MaintenanceScheduleData[] }> {
  return apiRequest<{ schedules: MaintenanceScheduleData[] }>('/api/v1/maintenance/schedules');
}

export async function fetchMaintenanceRecords(): Promise<{ records: MaintenanceRecordData[] }> {
  return apiRequest<{ records: MaintenanceRecordData[] }>('/api/v1/maintenance/records');
}

export async function createMaintenanceRecord(payload: {
  category: MaintenanceCategory;
  notes?: string;
  relatedFindingId?: number;
}): Promise<{
  recordId: number;
  category: MaintenanceCategory;
  verificationPending: boolean;
  clearsSafetyLockout: boolean;
}> {
  return apiRequest('/api/v1/maintenance/records', {
    method: 'POST',
    body: payload,
  });
}

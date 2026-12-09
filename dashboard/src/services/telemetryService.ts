import type {
  CalibrationSensorSummary,
  DeviceConfigResponse,
  FaultSummaryItem,
  FloatTransitionHistoryItem,
  HistoryPageResponse,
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
  WaterLevelHistoryItem,
} from '../types/telemetry';
import { canViewPermission, hasPermission, isAuthenticated } from '../stores/authStore';
import { seedFloatTransitionHistory, seedLevelHistory } from '../stores/chartStore';
import { markDataFresh } from '../stores/connectionStore';
import {
  activeCalibration,
  activeFaults,
  deviceConfig,
  networkStatus,
  predictionSummary,
  publicHome,
  pumpConfig,
  pumpStatus,
  safetyCapabilities,
  safetyStatus,
  sensorStatus,
  snapshotRevision,
  statisticsSummary,
  storageStatus,
  systemHealth,
  systemTasks,
  systemTime,
  telemetryError,
  telemetryLoading,
  updateSensorSnapshot,
} from '../stores/telemetryStore';
import { apiRequest, isApiClientError } from './apiClient';

let inflightHydration: Promise<void> | null = null;

async function safeFetch<T>(path: string, onSuccess: (data: T) => void): Promise<void> {
  try {
    const data = await apiRequest<T>(path, { skipAuthHooks: !isAuthenticated.value });
    onSuccess(data);
  } catch (err) {
    if (
      isApiClientError(err) &&
      (err.appError.category === 'NETWORK_UNAVAILABLE' ||
        (isAuthenticated.value &&
          (err.appError.category === 'UNAUTHORIZED' ||
            err.appError.category === 'TRANSPORT_RESTRICTED')))
    ) {
      throw err;
    }
  }
}

export async function hydrateDashboardTelemetry(seedCharts = true): Promise<void> {
  if (inflightHydration) {
    return inflightHydration;
  }

  telemetryLoading.value = true;
  telemetryError.value = null;

  inflightHydration = (async () => {
    try {
      const jobs: Array<Promise<void>> = [
        safeFetch<PublicHomeData>('/api/v1/public/home', (d) => {
          publicHome.value = d;
        }),
      ];

      const signedIn = isAuthenticated.value;

      if (canViewPermission('DEVICE_READ')) {
        jobs.push(
          safeFetch<SystemTimeData>('/api/v1/system/time', (d) => {
            systemTime.value = d;
          }),
        );
        if (signedIn) {
          jobs.push(
            safeFetch<DeviceConfigResponse>('/api/v1/config', (d) => {
              deviceConfig.value = d;
            }),
          );
        }
      }
      if (canViewPermission('SENSOR_READ')) {
        jobs.push(
          safeFetch<SensorStatusData>('/api/v1/sensors/status', (d) => {
            updateSensorSnapshot(d, 0, Date.now(), false);
          }),
        );
      }
      if (canViewPermission('PUMP_READ')) {
        jobs.push(
          safeFetch<PumpStatusData>('/api/v1/pump/status', (d) => {
            pumpStatus.value = d;
          }),
        );
        if (signedIn) {
          jobs.push(
            safeFetch<PumpConfigResponse>('/api/v1/pump/config', (d) => {
              pumpConfig.value = d;
            }),
          );
        }
      }
      if (canViewPermission('SAFETY_READ')) {
        jobs.push(
          safeFetch<SafetyStatusData>('/api/v1/safety/status', (d) => {
            safetyStatus.value = d;
          }),
          safeFetch<SafetyCapabilitiesData>('/api/v1/safety/capabilities', (d) => {
            safetyCapabilities.value = d;
          }),
        );
        if (signedIn) {
          jobs.push(
            safeFetch<{ active?: FaultSummaryItem[]; faults?: FaultSummaryItem[] }>('/api/v1/faults', (d) => {
              const list = Array.isArray(d.active) ? d.active : Array.isArray(d.faults) ? d.faults : [];
              activeFaults.value = list;
            }),
          );
        }
      }
      if (canViewPermission('PREDICTION_READ')) {
        jobs.push(
          safeFetch<PredictionSummaryData>('/api/v1/predictions', (d) => {
            predictionSummary.value = d;
          }),
        );
      }
      if (hasPermission('NETWORK_READ')) {
        jobs.push(
          safeFetch<NetworkStatusData>('/api/v1/network/status', (d) => {
            networkStatus.value = d;
          }),
        );
      }
      if (canViewPermission('STATISTICS_READ')) {
        jobs.push(
          safeFetch<StatisticsSummaryData>('/api/v1/statistics', (d) => {
            statisticsSummary.value = d;
          }),
        );
      }
      if (hasPermission('SYSTEM_DIAGNOSTICS')) {
        jobs.push(
          safeFetch<SystemHealthData>('/api/v1/system/health', (d) => {
            systemHealth.value = d;
          }),
          safeFetch<SystemTasksData>('/api/v1/system/tasks', (d) => {
            systemTasks.value = d;
          }),
          safeFetch<SystemStorageData>('/api/v1/system/storage', (d) => {
            storageStatus.value = d;
          }),
        );
      }

      await Promise.all(jobs);

      // Follow-up bounded queries dependent on active primarySensor
      const activePrimary = sensorStatus.value?.primarySensor;
      const followUps: Array<Promise<void>> = [];

      if (activePrimary && activePrimary !== 'NONE' && signedIn && canViewPermission('SENSOR_READ')) {
        followUps.push(
          safeFetch<CalibrationSensorSummary>(`/api/v1/calibration/${activePrimary}`, (d) => {
            activeCalibration.value = d;
          }),
        );
      }

      if (seedCharts && signedIn && canViewPermission('HISTORY_READ')) {
        if (activePrimary === 'FLOAT_SWITCH') {
          followUps.push(
            safeFetch<HistoryPageResponse<FloatTransitionHistoryItem>>(
              '/api/v1/history/float-transitions?limit=20',
              (d) => {
                if (Array.isArray(d.items)) {
                  seedFloatTransitionHistory(d.items);
                }
              },
            ),
          );
        } else {
          followUps.push(
            safeFetch<HistoryPageResponse<WaterLevelHistoryItem>>(
              '/api/v1/history/levels?limit=20',
              (d) => {
                if (Array.isArray(d.items)) {
                  seedLevelHistory(d.items);
                }
              },
            ),
          );
        }
      }

      if (followUps.length > 0) {
        await Promise.all(followUps);
      }

      snapshotRevision.value += 1;
      markDataFresh();
    } catch (err) {
      if (isApiClientError(err)) {
        telemetryError.value = err.appError.userMessage;
      } else {
        telemetryError.value = 'Unable to load controller telemetry.';
      }
    } finally {
      telemetryLoading.value = false;
      inflightHydration = null;
    }
  })();

  return inflightHydration;
}

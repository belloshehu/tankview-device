import { apiGetText, apiRequest } from './apiClient';
import type {
  AnalyticsSummaryData,
  ConsumptionObservationHistoryItem,
  FaultHistoryItem,
  FloatTransitionHistoryItem,
  HistoryPageResponse,
  PredictionDiagnosticsData,
  PredictionModelsData,
  PredictionSummaryData,
  PumpSessionHistoryItem,
  WaterLevelHistoryItem,
} from '../types/telemetry';
import type { CommandQueuedData } from '../types/commands';

export type HistoryCollection =
  | 'sessions'
  | 'levels'
  | 'float-transitions'
  | 'observations'
  | 'faults';

export interface HistoryQueryParams {
  limit?: number;
  cursor?: number;
  configurationRevision?: number;
  calibrationRevision?: number;
  dataQuality?: string;
}

function buildQuery(params: HistoryQueryParams): string {
  const sp = new URLSearchParams();
  if (params.limit !== undefined) sp.set('limit', String(Math.min(20, Math.max(1, params.limit))));
  if (params.cursor !== undefined && params.cursor > 0) sp.set('cursor', String(params.cursor));
  if (params.configurationRevision !== undefined) {
    sp.set('configurationRevision', String(params.configurationRevision));
  }
  if (params.calibrationRevision !== undefined) {
    sp.set('calibrationRevision', String(params.calibrationRevision));
  }
  if (params.dataQuality) sp.set('dataQuality', params.dataQuality);
  const qs = sp.toString();
  return qs ? `?${qs}` : '';
}

export async function fetchAnalyticsSummary(window = 'recent'): Promise<AnalyticsSummaryData> {
  return apiRequest<AnalyticsSummaryData>(
    `/api/v1/analytics/summary?window=${encodeURIComponent(window)}`,
  );
}

export async function fetchPumpSessionsPage(
  params: HistoryQueryParams = { limit: 10 },
): Promise<HistoryPageResponse<PumpSessionHistoryItem>> {
  return apiRequest<HistoryPageResponse<PumpSessionHistoryItem>>(
    `/api/v1/history/sessions${buildQuery(params)}`,
  );
}

export async function fetchWaterLevelsPage(
  params: HistoryQueryParams = { limit: 20 },
): Promise<HistoryPageResponse<WaterLevelHistoryItem>> {
  return apiRequest<HistoryPageResponse<WaterLevelHistoryItem>>(
    `/api/v1/history/levels${buildQuery(params)}`,
  );
}

export async function fetchFloatTransitionsPage(
  params: HistoryQueryParams = { limit: 20 },
): Promise<HistoryPageResponse<FloatTransitionHistoryItem>> {
  return apiRequest<HistoryPageResponse<FloatTransitionHistoryItem>>(
    `/api/v1/history/float-transitions${buildQuery(params)}`,
  );
}

export async function fetchConsumptionObservationsPage(
  params: HistoryQueryParams = { limit: 15 },
): Promise<HistoryPageResponse<ConsumptionObservationHistoryItem>> {
  return apiRequest<HistoryPageResponse<ConsumptionObservationHistoryItem>>(
    `/api/v1/history/observations${buildQuery(params)}`,
  );
}

export async function fetchFaultHistoryPage(
  params: HistoryQueryParams = { limit: 15 },
): Promise<HistoryPageResponse<FaultHistoryItem>> {
  return apiRequest<HistoryPageResponse<FaultHistoryItem>>(
    `/api/v1/history/faults${buildQuery(params)}`,
  );
}

export async function exportHistoryCollection(
  collection: HistoryCollection,
  format: 'csv' | 'json',
  limit = 20,
  cursor = 0,
): Promise<string> {
  const safeLimit = Math.min(20, Math.max(1, limit));
  const path = `/api/v1/export/${collection}?format=${format}&limit=${safeLimit}&cursor=${Math.max(0, cursor)}`;
  if (format === 'csv') {
    return apiGetText(path);
  }
  const data = await apiRequest<HistoryPageResponse<unknown>>(path);
  return JSON.stringify(
    {
      exportedBy: 'TankView 2.0 Local Dashboard',
      sanitized: true,
      collection,
      cursor,
      limit: safeLimit,
      data,
    },
    null,
    2,
  );
}

export function triggerLocalDownload(filename: string, content: string, mimeType: string): void {
  if (typeof document === 'undefined' || typeof URL === 'undefined' || typeof URL.createObjectURL !== 'function') {
    return;
  }
  const blob = new Blob([content], { type: mimeType });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = filename;
  a.rel = 'noopener';
  document.body.appendChild(a);
  a.click();
  document.body.removeChild(a);
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

export async function fetchPredictionSummary(): Promise<PredictionSummaryData> {
  return apiRequest<PredictionSummaryData>('/api/v1/predictions');
}

export async function fetchPredictionModels(): Promise<PredictionModelsData> {
  return apiRequest<PredictionModelsData>('/api/v1/predictions/models');
}

export async function fetchPredictionDiagnostics(): Promise<PredictionDiagnosticsData> {
  return apiRequest<PredictionDiagnosticsData>('/api/v1/predictions/diagnostics');
}

export async function resetPredictionModels(): Promise<CommandQueuedData> {
  return apiRequest<CommandQueuedData>('/api/v1/predictions/reset', {
    method: 'POST',
    body: { confirmed: true },
  });
}

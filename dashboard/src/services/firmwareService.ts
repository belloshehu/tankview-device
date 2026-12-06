import { apiRequest, apiUploadBinary, type BinaryUploadOptions } from './apiClient';
import type {
  FactoryResetResponse,
  FactoryResetScope,
  FirmwareManifestPayload,
  FirmwareStatusData,
  SecurityPostureData,
} from '../types/firmware';

export function fetchFirmwareStatus(): Promise<FirmwareStatusData> {
  return apiRequest<FirmwareStatusData>('/api/v1/firmware/status', { method: 'GET' });
}

export function fetchSecurityStatus(): Promise<SecurityPostureData> {
  return apiRequest<SecurityPostureData>('/api/v1/security/status', { method: 'GET' });
}

export function beginFirmwareUpdate(
  manifest: FirmwareManifestPayload,
  physicalChallenge: string,
): Promise<{ state: string; detail: string }> {
  return apiRequest<{ state: string; detail: string }>('/api/v1/firmware/begin', {
    method: 'POST',
    body: { ...manifest, physicalChallenge },
    timeoutMs: 15000,
  });
}

export function uploadFirmwareBinary(
  file: Blob | ArrayBuffer,
  options?: BinaryUploadOptions,
): Promise<{ state: string; detail: string }> {
  return apiUploadBinary<{ state: string; detail: string }>('/api/v1/firmware/upload', file, options);
}

export function cancelFirmwareUpdate(): Promise<{ state: string; detail: string }> {
  return apiRequest<{ state: string; detail: string }>('/api/v1/firmware/cancel', {
    method: 'POST',
    body: {},
  });
}

export function rebootIntoNewFirmware(): Promise<{ state: string; detail: string }> {
  return apiRequest<{ state: string; detail: string }>('/api/v1/firmware/reboot', {
    method: 'POST',
    body: {},
  });
}

export function triggerFirmwareRollback(): Promise<{ state: string; detail: string }> {
  return apiRequest<{ state: string; detail: string }>('/api/v1/firmware/rollback', {
    method: 'POST',
    body: {},
  });
}

export function executeFactoryReset(
  scope: FactoryResetScope,
  physicalChallenge: string,
): Promise<FactoryResetResponse> {
  return apiRequest<FactoryResetResponse>('/api/v1/system/factory-reset', {
    method: 'POST',
    body: { scope, physicalChallenge },
    timeoutMs: 15000,
  });
}

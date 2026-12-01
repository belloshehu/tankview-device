import { signal } from '@preact/signals';
import type {
  DeviceCapabilitiesResponse,
  DeviceInfoResponse,
  PublicStatusResponse,
} from '../types/api';

export const deviceInfo = signal<DeviceInfoResponse | null>(null);
export const deviceCapabilities = signal<DeviceCapabilitiesResponse | null>(null);
export const publicStatus = signal<PublicStatusResponse | null>(null);
export const configRevision = signal<number>(0);

export function updateConfigRevision(rev: number): void {
  if (Number.isFinite(rev) && rev >= 0) {
    configRevision.value = rev;
  }
}

export function resetDeviceStore(): void {
  deviceInfo.value = null;
  deviceCapabilities.value = null;
  publicStatus.value = null;
  configRevision.value = 0;
}

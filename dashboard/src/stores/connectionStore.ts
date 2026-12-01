import { computed, signal } from '@preact/signals';
import type { ConnectionStatus } from '../types/telemetry';

export const STALE_THRESHOLD_MS = 15_000;

export const connectionStatus = signal<ConnectionStatus>('DISCONNECTED');
export const wsConnected = signal<boolean>(false);
export const lastDataReceivedAtMs = signal<number | null>(null);
export const reconnectAttempt = signal<number>(0);
export const nextRetrySec = signal<number | null>(null);
export const clockTickMs = signal<number>(Date.now());

export const dataAgeMs = computed<number | null>(() => {
  const last = lastDataReceivedAtMs.value;
  if (last === null) return null;
  return Math.max(0, clockTickMs.value - last);
});

export const isDataStale = computed<boolean>(() => {
  const age = dataAgeMs.value;
  return age !== null && age > STALE_THRESHOLD_MS;
});

export function markDataFresh(nowMs = Date.now()): void {
  lastDataReceivedAtMs.value = nowMs;
  clockTickMs.value = nowMs;
  if (connectionStatus.value === 'STALE_DATA') {
    connectionStatus.value = wsConnected.value ? 'CONNECTED' : 'RECONNECTING';
  }
}

export function setConnectionStatus(status: ConnectionStatus): void {
  connectionStatus.value = status;
  if (status === 'CONNECTED') {
    wsConnected.value = true;
    reconnectAttempt.value = 0;
    nextRetrySec.value = null;
  } else if (
    status === 'DISCONNECTED' ||
    status === 'RECONNECTING' ||
    status === 'SESSION_EXPIRED' ||
    status === 'TRANSPORT_RESTRICTED'
  ) {
    wsConnected.value = false;
  }
}

export function resetConnectionStore(): void {
  connectionStatus.value = 'DISCONNECTED';
  wsConnected.value = false;
  lastDataReceivedAtMs.value = null;
  reconnectAttempt.value = 0;
  nextRetrySec.value = null;
}

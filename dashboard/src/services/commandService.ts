import type { PumpOperatingMode } from '../types/api';
import type { CommandQueuedData, CommandStatusData } from '../types/commands';
import { applyCommandStatusUpdate, upsertTrackedCommand } from '../stores/commandStore';
import { wsConnected } from '../stores/connectionStore';
import { configRevision } from '../stores/deviceStore';
import { pushToast } from '../stores/toastStore';
import { apiRequest, isApiClientError } from './apiClient';
import { hydrateDashboardTelemetry } from './telemetryService';

const TERMINAL_STATUSES = new Set(['COMPLETED', 'REJECTED', 'EXPIRED', 'FAILED']);

let startInFlight = false;
let dedupCounter = 1;

export function isStartSubmissionInFlight(): boolean {
  return startInFlight;
}

async function pollCommandUntilTerminal(commandId: string, maxPolls = 6): Promise<void> {
  for (let i = 0; i < maxPolls; i++) {
    await new Promise((r) => setTimeout(r, 700));
    try {
      const status = await apiRequest<CommandStatusData>(`/api/v1/commands/${encodeURIComponent(commandId)}`);
      applyCommandStatusUpdate(status);
      if (TERMINAL_STATUSES.has(status.status)) {
        void hydrateDashboardTelemetry(false);
        return;
      }
    } catch {
      return;
    }
  }
}

async function submitTrackedCommand(
  label: string,
  path: string,
  method: 'POST' | 'PUT',
  body?: unknown,
  commandKey?: string,
): Promise<CommandQueuedData | null> {
  // Never optimistically flip pump state to RUNNING and NEVER auto-retry pump start.
  const tempId = `pending-${Date.now()}-${dedupCounter++}`;
  const submittedAtMs = Date.now();
  upsertTrackedCommand({
    commandId: tempId,
    commandKey,
    label,
    status: 'RECEIVED',
    submittedAtMs,
    updatedAtMs: submittedAtMs,
    rejectionReason: null,
    detail: 'Submitting command to CommandGateway...',
  });

  try {
    const queued = await apiRequest<CommandQueuedData>(path, { method, body });
    upsertTrackedCommand(
      {
        commandId: queued.commandId,
        commandKey,
        label,
        status: queued.status,
        submittedAtMs,
        updatedAtMs: Date.now(),
        rejectionReason: null,
        detail: 'Acknowledged by CommandGateway; awaiting authoritative controller execution telemetry.',
      },
      tempId,
    );
    pushToast(`${label} accepted`, 'info', `Command ${queued.commandId} (${queued.status})`);

    if (!wsConnected.value && !TERMINAL_STATUSES.has(queued.status)) {
      void pollCommandUntilTerminal(queued.commandId);
    }
    return queued;
  } catch (err) {
    const reason = isApiClientError(err) ? err.appError.userMessage : 'Command submission failed.';
    const status =
      isApiClientError(err) &&
      (err.appError.category === 'NETWORK_UNAVAILABLE' || err.appError.category === 'TIMEOUT')
        ? 'FAILED'
        : 'REJECTED';
    upsertTrackedCommand({
      commandId: tempId,
      commandKey,
      label,
      status,
      submittedAtMs,
      updatedAtMs: Date.now(),
      rejectionReason: reason,
      detail: isApiClientError(err) ? err.appError.detail : null,
    });
    pushToast(`${label} ${status.toLowerCase()}`, 'danger', reason);
    return null;
  }
}

/**
 * Submits a manual pump start request with mandatory bounded durationSec.
 * Prevents duplicate concurrent submissions and NEVER auto-retries on network failure.
 */
export async function requestPumpStart(durationSec: number): Promise<CommandQueuedData | null> {
  if (startInFlight) {
    return null;
  }
  const boundedSec = Math.round(durationSec);
  if (!Number.isFinite(boundedSec) || boundedSec < 1) {
    pushToast('Invalid duration', 'danger', 'Specify a valid bounded manual runtime in seconds.');
    return null;
  }

  startInFlight = true;
  const commandKey = `start-${Date.now()}-${dedupCounter++}`;
  try {
    return await submitTrackedCommand(
      `Manual Start (${Math.round(boundedSec / 60)}m / ${boundedSec}s)`,
      '/api/v1/pump/start',
      'POST',
      {
        durationSec: boundedSec,
        configurationRevision: configRevision.value || undefined,
        commandKey,
      },
      commandKey,
    );
  } finally {
    startInFlight = false;
  }
}

/**
 * Submits an immediate authorized pump stop request (no artificial confirmation delay).
 * Note: This is a network command, NOT an independent hardware emergency stop.
 */
export function requestPumpStop(emergency = false): Promise<CommandQueuedData | null> {
  return submitTrackedCommand(
    emergency ? 'Priority Network Stop' : 'Pump Stop',
    '/api/v1/pump/stop',
    'POST',
    { emergency },
  );
}

/**
 * Requests an operating mode change using exact ApiRouter.cpp contract ({ mode, configurationRevision }).
 */
export function requestPumpModeChange(mode: PumpOperatingMode): Promise<CommandQueuedData | null> {
  return submitTrackedCommand(`Mode -> ${mode}`, '/api/v1/pump/mode', 'PUT', {
    mode,
    configurationRevision: configRevision.value || undefined,
  });
}

export function requestFaultAcknowledge(faultId?: number): Promise<CommandQueuedData | null> {
  return submitTrackedCommand(
    faultId ? `Acknowledge Fault #${faultId}` : 'Acknowledge Active Faults',
    '/api/v1/faults/acknowledge',
    'POST',
    faultId !== undefined ? { faultId } : {},
  );
}

export function requestFaultReset(): Promise<CommandQueuedData | null> {
  return submitTrackedCommand(
    'Reset Cleared Fault Lockout',
    '/api/v1/faults/reset',
    'POST',
    { confirmed: true },
  );
}

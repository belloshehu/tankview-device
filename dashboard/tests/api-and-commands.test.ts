import { beforeEach, describe, expect, it } from 'vitest';
import { mockBackend } from '../src/mocks/mockBackend';
import { apiRequest, isApiClientError } from '../src/services/apiClient';
import { initializeApplication } from '../src/services/authService';
import { requestPumpModeChange, requestPumpStart, requestPumpStop } from '../src/services/commandService';
import { authState, clearAuthSession } from '../src/stores/authStore';
import { resetCommandStore, trackedCommands } from '../src/stores/commandStore';
import { configRevision } from '../src/stores/deviceStore';
import { pumpStatus } from '../src/stores/telemetryStore';

describe('API client error normalization, CSRF enforcement, and CommandService', () => {
  beforeEach(async () => {
    resetCommandStore();
    mockBackend.setTransportMode('TLS_ACTIVE');
    mockBackend.setSetupCompleted(true);
    mockBackend.setScenario('float_default');
    mockBackend.switchMockRole('ADMINISTRATOR');
    await initializeApplication();
  });

  it('tracks configRevision from API response metadata', async () => {
    expect(configRevision.value).toBeGreaterThan(0);
    const prev = configRevision.value;
    await requestPumpModeChange('MANUAL');
    expect(configRevision.value).toBeGreaterThanOrEqual(prev);
  });

  it('enforces FORBIDDEN (403) when VIEWER attempts bounded pump start', async () => {
    mockBackend.switchMockRole('VIEWER');
    await initializeApplication();

    try {
      await apiRequest('/api/v1/pump/start', { method: 'POST', body: { durationSec: 300 } });
      expect.fail('Expected 403 FORBIDDEN');
    } catch (err) {
      expect(isApiClientError(err)).toBe(true);
      if (isApiClientError(err)) {
        expect(err.appError.category).toBe('FORBIDDEN');
        expect(err.appError.httpStatus).toBe(403);
      }
    }
  });

  it('rejects unbounded pump start without durationSec (422 INVALID_REQUEST)', async () => {
    try {
      await apiRequest('/api/v1/pump/start', { method: 'POST', body: {} });
      expect.fail('Expected 422 MISSING_BOUNDED_DURATION');
    } catch (err) {
      expect(isApiClientError(err)).toBe(true);
      if (isApiClientError(err)) {
        expect(err.appError.category).toBe('INVALID_REQUEST');
        expect(err.appError.code).toBe('MISSING_BOUNDED_DURATION');
      }
    }
  });

  it('classifies safety lockout rejection as SAFETY_DENIED and never marks pump running optimistically', async () => {
    mockBackend.setScenario('pump_lockout');
    await initializeApplication();

    const result = await requestPumpStart(300);
    expect(result).toBeNull();
    expect(pumpStatus.value?.pumpState).toBe('FAULT_LOCKOUT');
    expect(trackedCommands.value[0]?.status).toBe('REJECTED');
  });

  it('submits bounded pump start and stop through CommandGateway without optimistic running flip', async () => {
    const startRes = await requestPumpStart(300);
    expect(startRes).not.toBeNull();
    // Immediately after submission, pump state has NOT been optimistically flipped to RUNNING
    expect(pumpStatus.value?.pumpState).toBe('IDLE');
    expect(trackedCommands.value[0]?.status).toBe('QUEUED');

    const stopRes = await requestPumpStop();
    expect(stopRes).not.toBeNull();
    expect(pumpStatus.value?.commandedRelayState).toBe('OFF');
  });

  it('handles session expiry cleanly by clearing auth state', async () => {
    mockBackend.setScenario('session_expired');
    try {
      await apiRequest('/api/v1/sensors/status');
      expect.fail('Expected 401 SESSION_EXPIRED');
    } catch (err) {
      expect(isApiClientError(err)).toBe(true);
      if (isApiClientError(err)) {
        expect(err.appError.category).toBe('UNAUTHORIZED');
      }
      expect(authState.value).toBe('SESSION_EXPIRED');
    }
  });

  it('handles device disconnected network errors cleanly', async () => {
    mockBackend.setScenario('device_disconnected');
    clearAuthSession('UNAUTHENTICATED');
    try {
      await apiRequest('/api/v1/device', { skipAuthHooks: true });
      expect.fail('Expected NETWORK_UNAVAILABLE');
    } catch (err) {
      expect(isApiClientError(err)).toBe(true);
      if (isApiClientError(err)) {
        expect(err.appError.category).toBe('NETWORK_UNAVAILABLE');
      }
    }
  });
});

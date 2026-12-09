import type {
  DeviceCapabilitiesResponse,
  DeviceInfoResponse,
  PublicStatusResponse,
} from '../types/api';
import type {
  AuthSessionResponse,
  AuthStatusResponse,
  AuthUserProfile,
  CsrfResponse,
  LoginResponse,
  RecoveryRequest,
  RecoveryResponse,
  SetupRequest,
  SetupResponse,
  SetupStatusResponse,
} from '../types/auth';
import {
  authError,
  authState,
  authStatus,
  clearAuthSession,
  isAuthenticated,
  setAuthenticatedSession,
  setupStatus,
} from '../stores/authStore';
import { resetCommandStore } from '../stores/commandStore';
import { resetConnectionStore, setConnectionStatus } from '../stores/connectionStore';
import { deviceCapabilities, deviceInfo, publicStatus } from '../stores/deviceStore';
import { resetTelemetryStore } from '../stores/telemetryStore';
import { pushToast } from '../stores/toastStore';
import { apiRequest, isApiClientError, registerApiAuthHooks } from './apiClient';
import { hydrateDashboardTelemetry } from './telemetryService';
import { websocketService } from './websocketService';

let hooksInitialized = false;

export function handleSessionExpired(): void {
  if (!isAuthenticated.value) {
    return;
  }
  websocketService.disconnect();
  resetTelemetryStore();
  resetCommandStore();
  clearAuthSession('SESSION_EXPIRED');
  setConnectionStatus('SESSION_EXPIRED');
  authError.value = 'Your session expired or was revoked. Please sign in again.';
}

export function handleTransportRestricted(detail: string | null): void {
  clearAuthSession('TRANSPORT_RESTRICTED');
  authError.value =
    detail ??
    'Controller enforces TLS transport security (DEC-SEC-01) before authenticated admin and control endpoints are permitted.';
}

/**
 * Handles detected ESP32 restart (bootId change): invalidates obsolete telemetry,
 * clears live chart buffers, revalidates authentication, and reloads authoritative state.
 */
export async function handleDeviceRestart(): Promise<void> {
  pushToast('Controller restarted', 'warning', 'Revalidating session and loading authoritative telemetry...');
  resetTelemetryStore();
  resetCommandStore();
  await initializeApplication();
}

function ensureHooks(): void {
  if (hooksInitialized) return;
  hooksInitialized = true;
  registerApiAuthHooks({
    onSessionExpired: handleSessionExpired,
    onTransportRestricted: handleTransportRestricted,
  });
  websocketService.configure({
    onSessionExpired: handleSessionExpired,
    onResync: (reason) => {
      if (reason === 'BOOT_ID_CHANGED') {
        void handleDeviceRestart();
      } else {
        void hydrateDashboardTelemetry(reason === 'SENSOR_SELECTION_CHANGED');
      }
    },
  });
}

export async function initializeApplication(): Promise<void> {
  ensureHooks();
  authState.value = 'INITIALIZING';
  authError.value = null;

  try {
    // Aligned verbatim with lib/WebServer/ApiRouter.cpp Section 9 public routes
    const [info, caps, pubStatus, aStatus, sStatus] = await Promise.all([
      apiRequest<DeviceInfoResponse>('/api/v1/device', { skipAuthHooks: true }),
      apiRequest<DeviceCapabilitiesResponse>('/api/v1/capabilities', { skipAuthHooks: true }),
      apiRequest<PublicStatusResponse>('/api/v1/status', { skipAuthHooks: true }),
      apiRequest<AuthStatusResponse>('/api/v1/auth/status', { skipAuthHooks: true }),
      apiRequest<SetupStatusResponse>('/api/v1/auth/setup/status', { skipAuthHooks: true }),
    ]);

    deviceInfo.value = info;
    deviceCapabilities.value = caps;
    publicStatus.value = pubStatus;
    authStatus.value = aStatus;
    setupStatus.value = sStatus;

    if (!aStatus.authenticatedEndpointsPermitted) {
      handleTransportRestricted(
        `Transport security mode is ${aStatus.transportSecurityMode}. Local TLS certificate provisioning is required for admin sign-in and pump control; read-only monitoring remains available.`,
      );
      await hydrateDashboardTelemetry(true);
      websocketService.connect();
      return;
    }

    if ((sStatus.setupRequired || !aStatus.initialSetupCompleted) && !aStatus.singleAdminMode) {
      clearAuthSession('SETUP_REQUIRED');
      await hydrateDashboardTelemetry(true);
      websocketService.connect();
      return;
    }

    try {
      const session = await apiRequest<AuthSessionResponse>('/api/v1/auth/session', {
        skipAuthHooks: true,
      });
      if (session.authenticated) {
        const [me, csrf] = await Promise.all([
          apiRequest<AuthUserProfile>('/api/v1/auth/me', { skipAuthHooks: true }),
          apiRequest<CsrfResponse>('/api/v1/auth/csrf', { skipAuthHooks: true }),
        ]);
        setAuthenticatedSession(
          { ...me, mustChangePassword: Boolean(me.mustChangePassword ?? session.mustChangePassword) },
          session.sessionId,
          csrf.csrfToken,
        );
        await hydrateDashboardTelemetry(true);
        websocketService.connect();
        return;
      }
    } catch (err) {
      if (isApiClientError(err) && err.appError.category === 'TRANSPORT_RESTRICTED') {
        handleTransportRestricted(err.appError.detail);
        await hydrateDashboardTelemetry(true);
        websocketService.connect();
        return;
      }
    }

    clearAuthSession('UNAUTHENTICATED');
    await hydrateDashboardTelemetry(true);
    websocketService.connect();
  } catch (err) {
    websocketService.disconnect();
    clearAuthSession('CONNECTION_UNAVAILABLE');
    setConnectionStatus('DISCONNECTED');
    authError.value = isApiClientError(err)
      ? err.appError.userMessage
      : 'Unable to communicate with the TankView controller.';
  }
}

export async function refreshSetupStatus(): Promise<SetupStatusResponse | null> {
  try {
    const sStatus = await apiRequest<SetupStatusResponse>('/api/v1/auth/setup/status', {
      skipAuthHooks: true,
    });
    setupStatus.value = sStatus;
    return sStatus;
  } catch {
    return null;
  }
}

export async function loginWithPassword(
  username: string,
  password: string,
): Promise<{ ok: boolean; mustChangePassword?: boolean; error?: string; retryAfterSec?: number | null }> {
  ensureHooks();
  authState.value = 'AUTHENTICATING';
  authError.value = null;

  try {
    const trimmedUser = username.trim() || 'admin';
    const res = await apiRequest<LoginResponse>('/api/v1/auth/login', {
      method: 'POST',
      body: { username: trimmedUser, password, authMode: 'cookie' },
      skipAuthHooks: true,
    });

    const profile: AuthUserProfile = {
      userId: res.userId,
      username: res.username,
      role: res.role,
      mustChangePassword: Boolean(res.mustChangePassword),
      permissions: res.permissions,
    };
    setAuthenticatedSession(profile, res.sessionId, res.csrfToken);
    if (!profile.mustChangePassword) {
      await hydrateDashboardTelemetry(true);
      websocketService.connect();
      pushToast('Administrator unlocked', 'success', 'You can now adjust pump controls and settings.');
    } else {
      pushToast(
        'Password change required',
        'warning',
        'Set a personal administrator password before changing settings or controlling the pump.',
      );
    }
    return { ok: true, mustChangePassword: Boolean(res.mustChangePassword) };
  } catch (err) {
    if (isApiClientError(err)) {
      if (err.appError.category === 'TRANSPORT_RESTRICTED') {
        handleTransportRestricted(err.appError.detail);
      } else {
        authState.value = 'UNAUTHENTICATED';
        authError.value = err.appError.userMessage;
      }
      return {
        ok: false,
        error: err.appError.userMessage,
        retryAfterSec: err.appError.retryAfterSec,
      };
    }
    authState.value = 'UNAUTHENTICATED';
    authError.value = 'Unexpected authentication error.';
    return { ok: false, error: authError.value };
  }
}

export async function completeInitialSetup(
  req: SetupRequest,
): Promise<{ ok: boolean; error?: string }> {
  ensureHooks();
  authState.value = 'AUTHENTICATING';
  authError.value = null;

  try {
    const res = await apiRequest<SetupResponse>('/api/v1/auth/setup', {
      method: 'POST',
      body: { ...req, authMode: 'cookie' },
      skipAuthHooks: true,
    });

    const me = await apiRequest<AuthUserProfile>('/api/v1/auth/me', { skipAuthHooks: true });
    setAuthenticatedSession(me, res.sessionId, res.csrfToken);
    if (setupStatus.value) {
      setupStatus.value = { ...setupStatus.value, setupRequired: false, setupCompleted: true };
    }
    if (authStatus.value) {
      authStatus.value = { ...authStatus.value, initialSetupCompleted: true };
    }
    await hydrateDashboardTelemetry(true);
    websocketService.connect();
    pushToast('Administrator configured', 'success', 'Initial controller setup is complete.');
    return { ok: true };
  } catch (err) {
    authState.value = 'SETUP_REQUIRED';
    const msg = isApiClientError(err) ? err.appError.userMessage : 'Setup request failed.';
    authError.value = msg;
    return { ok: false, error: msg };
  }
}

export async function completePasswordRecovery(
  req: RecoveryRequest,
): Promise<{ ok: boolean; data?: RecoveryResponse; error?: string }> {
  ensureHooks();
  try {
    const res = await apiRequest<RecoveryResponse>('/api/v1/auth/recovery', {
      method: 'POST',
      body: req,
      skipAuthHooks: true,
    });
    clearAuthSession('UNAUTHENTICATED');
    pushToast('Password recovered', 'success', 'Sign in with your new administrator password.');
    return { ok: true, data: res };
  } catch (err) {
    const msg = isApiClientError(err) ? err.appError.userMessage : 'Password recovery failed.';
    return { ok: false, error: msg };
  }
}

export async function changeOwnPassword(
  currentPassword: string,
  newPassword: string,
): Promise<{ ok: boolean; error?: string }> {
  ensureHooks();
  try {
    const res = await apiRequest<{
      passwordChanged: boolean;
      mustChangePassword?: boolean;
      sessionId: string;
      csrfToken: string;
    }>('/api/v1/auth/password/change', {
      method: 'POST',
      body: { currentPassword, newPassword },
    });
    const me = await apiRequest<AuthUserProfile>('/api/v1/auth/me', { skipAuthHooks: true });
    setAuthenticatedSession(
      { ...me, mustChangePassword: false },
      res.sessionId,
      res.csrfToken,
    );
    if (authStatus.value) {
      authStatus.value = {
        ...authStatus.value,
        initialSetupCompleted: true,
        factoryDefaultActive: false,
      };
    }
    if (setupStatus.value) {
      setupStatus.value = {
        ...setupStatus.value,
        setupRequired: false,
        setupCompleted: true,
        factoryDefaultActive: false,
      };
    }
    await hydrateDashboardTelemetry(true);
    websocketService.connect();
    pushToast('Password updated', 'success', 'Your new administrator password is now active.');
    return { ok: true };
  } catch (err) {
    const msg = isApiClientError(err) ? err.appError.userMessage : 'Unable to update password.';
    return { ok: false, error: msg };
  }
}

export async function logoutSession(): Promise<void> {
  try {
    await apiRequest('/api/v1/auth/logout', { method: 'POST', body: {}, skipAuthHooks: true });
  } catch {
    // Always clean up local state even if device is unreachable
  } finally {
    websocketService.disconnect();
    resetTelemetryStore();
    resetCommandStore();
    resetConnectionStore();
    clearAuthSession('UNAUTHENTICATED');
    pushToast('Signed out', 'info', 'Switched to public read-only monitoring mode.');
    void hydrateDashboardTelemetry(true);
    websocketService.connect();
  }
}

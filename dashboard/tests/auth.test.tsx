import { beforeEach, describe, expect, it } from 'vitest';
import { fireEvent, render, screen, waitFor } from '@testing-library/preact';
import { mockBackend } from '../src/mocks/mockBackend';
import {
  authState,
  clearAuthSession,
  csrfToken,
  currentUser,
} from '../src/stores/authStore';
import { sensorStatus } from '../src/stores/telemetryStore';
import {
  completeInitialSetup,
  completePasswordRecovery,
  initializeApplication,
  loginWithPassword,
  logoutSession,
} from '../src/services/authService';
import { LoginPage } from '../src/pages/LoginPage';
import { SetupPage } from '../src/pages/SetupPage';
import { RecoveryPage } from '../src/pages/RecoveryPage';

describe('Authentication lifecycle, setup, recovery, and transport security', () => {
  beforeEach(() => {
    window.localStorage.clear();
    mockBackend.setTransportMode('TLS_ACTIVE');
    mockBackend.setSetupCompleted(true);
    mockBackend.setScenario('float_default');
    clearAuthSession('UNAUTHENTICATED');
  });

  it('authenticates with valid credentials and stores zero credentials in localStorage', async () => {
    const res = await loginWithPassword('admin', 'TankView!Admin2026');
    expect(res.ok).toBe(true);
    expect(authState.value).toBe('AUTHENTICATED');
    expect(currentUser.value?.role).toBe('ADMINISTRATOR');
    expect(csrfToken.value).toBeTruthy();
    expect(sensorStatus.value).not.toBeNull();

    // Verify zero secrets leaked to localStorage
    const allStorage = JSON.stringify(window.localStorage);
    expect(allStorage).not.toContain('TankView!Admin2026');
    expect(allStorage).not.toContain(csrfToken.value ?? 'csrf');
  });

  it('rejects invalid credentials and surfaces rate limiting after repeated failures', async () => {
    let lastRes = await loginWithPassword('admin', 'WrongPassword12345');
    expect(lastRes.ok).toBe(false);
    for (let i = 0; i < 4; i++) {
      lastRes = await loginWithPassword('admin', 'WrongPassword12345');
    }
    expect(lastRes.ok).toBe(false);
    expect(lastRes.retryAfterSec).toBeGreaterThan(0);
  });

  it('clears session, CSRF token, and telemetry completely on logout', async () => {
    mockBackend.switchMockRole('ADMINISTRATOR');
    await initializeApplication();
    expect(authState.value).toBe('AUTHENTICATED');
    expect(sensorStatus.value).not.toBeNull();

    await logoutSession();
    expect(authState.value).toBe('UNAUTHENTICATED');
    expect(currentUser.value).toBeNull();
    expect(csrfToken.value).toBeNull();
    expect(sensorStatus.value).toBeNull();
  });

  it('enforces fail-closed TLS transport security (503 TRANSPORT_SECURITY_REQUIRED)', async () => {
    mockBackend.setTransportMode('TLS_REQUIRED_UNPROVISIONED');
    await initializeApplication();
    expect(authState.value).toBe('TRANSPORT_RESTRICTED');

    render(<LoginPage />);
    expect(screen.getByText(/TLS transport security required/i)).toBeTruthy();
    const submitBtn = screen.getByRole('button', { name: /Sign In/i }) as HTMLButtonElement;
    expect(submitBtn.disabled).toBe(true);
  });

  it('completes first-time administrator setup only with valid GLCD physical challenge', async () => {
    mockBackend.setSetupCompleted(false);
    await initializeApplication();
    expect(authState.value).toBe('SETUP_REQUIRED');

    const bad = await completeInitialSetup({
      username: 'newadmin',
      displayName: 'New Admin',
      password: 'StrongOfflinePassphrase!2026',
      physicalChallenge: 'BAD000',
    });
    expect(bad.ok).toBe(false);

    const good = await completeInitialSetup({
      username: 'newadmin',
      displayName: 'New Admin',
      password: 'StrongOfflinePassphrase!2026',
      physicalChallenge: 'MOCK99',
    });
    expect(good.ok).toBe(true);
    expect(authState.value).toBe('AUTHENTICATED');
    expect(currentUser.value?.username).toBe('newadmin');
  });

  it('renders SetupPage with NIST length guidance and validates inputs on submit', async () => {
    mockBackend.setSetupCompleted(false);
    await initializeApplication();

    render(<SetupPage />);
    const submit = screen.getByRole('button', { name: /Complete Administrator Setup/i });
    fireEvent.click(submit);

    await waitFor(() => {
      expect(screen.getByText(/Enter the 6-character challenge code shown on the GLCD screen/i)).toBeTruthy();
      expect(screen.getByText(/at least 15 characters/i)).toBeTruthy();
    });
  });

  it('performs offline password recovery with GLCD physical challenge and preserves operational data', async () => {
    mockBackend.triggerPhysicalAuth();
    const rec = await completePasswordRecovery({
      physicalChallenge: 'MOCK99',
      newPassword: 'RecoveredPassphrase!2026',
    });
    expect(rec.ok).toBe(true);
    expect(rec.data?.operationalDataPreserved).toBe(true);
    expect(rec.data?.allSessionsRevoked).toBe(true);

    render(<RecoveryPage />);
    expect(screen.getByText(/Offline Password Recovery/i)).toBeTruthy();
  });
});

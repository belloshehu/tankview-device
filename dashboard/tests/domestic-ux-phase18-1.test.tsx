import { beforeEach, describe, expect, it } from 'vitest';
import { fireEvent, render, screen, waitFor } from '@testing-library/preact';
import { mockBackend } from '../src/mocks/mockBackend';
import { clearAuthSession, mustChangePassword } from '../src/stores/authStore';
import { initializeApplication, loginWithPassword } from '../src/services/authService';
import { resolveActiveRoute } from '../src/app/router';
import { OverviewPage } from '../src/pages/OverviewPage';
import { DomesticSettingsHubPage, DisplaySettingsPage } from '../src/pages/DomesticSettingsPages';
import { SetupWizardPage } from '../src/pages/SetupWizardPage';
import { ChangePasswordPage } from '../src/pages/LoginPage';

describe('Phase 18.1 Domestic UX Simplification & Single-Admin Security', () => {
  beforeEach(() => {
    mockBackend.setTransportMode('TLS_ACTIVE');
    mockBackend.setSetupCompleted(true);
    mockBackend.setFactoryDefaultPasswordActive(false);
    mockBackend.setScenario('float_default');
    clearAuthSession('UNAUTHENTICATED');
  });

  it('opens Public Home without sign-in and never invents percentages for a binary float switch', async () => {
    await initializeApplication();
    render(<OverviewPage />);

    expect(screen.getAllByText(/Normal/i).length).toBeGreaterThan(0);
    expect(screen.getByText(/Float switch detects high\/low level only/i)).toBeTruthy();
    expect(screen.getAllByText(/Not measured/i).length).toBeGreaterThan(0);
  });

  it('enforces mandatory initial password change before allowing Control or Settings access', async () => {
    mockBackend.setFactoryDefaultPasswordActive(true);
    await initializeApplication();

    const loginRes = await loginWithPassword('admin', 'admin');
    expect(loginRes.ok).toBe(true);
    expect(loginRes.mustChangePassword).toBe(true);
    expect(mustChangePassword.value).toBe(true);

    // Control and Settings are blocked by mandatory password change gate
    expect(resolveActiveRoute('/pump').routeId).toBe('change-password');
    expect(resolveActiveRoute('/settings').routeId).toBe('change-password');
    // Public Home remains readable
    expect(resolveActiveRoute('/overview').routeId).toBe('overview');

    render(<ChangePasswordPage />);
    expect(screen.getByText(/Set Your Administrator Password/i)).toBeTruthy();
  });

  it('organizes Settings strictly into the 7 domestic groups', async () => {
    mockBackend.switchMockRole('ADMINISTRATOR');
    await initializeApplication();

    render(<DomesticSettingsHubPage />);
    expect(screen.getByText('Water Level Sensor')).toBeTruthy();
    expect(screen.getByText('Tank Settings')).toBeTruthy();
    expect(screen.getByText('Pumping Settings')).toBeTruthy();
    expect(screen.getByText('Connectivity')).toBeTruthy();
    expect(screen.getByText('Display')).toBeTruthy();
    expect(screen.getByText('Security')).toBeTruthy();
    expect(screen.getByText('Advanced Settings')).toBeTruthy();
  });

  it('loads and saves Display contrast and sleep timeout settings', async () => {
    mockBackend.switchMockRole('ADMINISTRATOR');
    await initializeApplication();

    render(<DisplaySettingsPage />);
    await waitFor(() => {
      expect(screen.getByText(/Screen Contrast/i)).toBeTruthy();
    });
    const saveBtn = screen.getByRole('button', { name: /Save Display Settings/i });
    fireEvent.click(saveBtn);
    await waitFor(() => {
      expect(screen.getAllByText(/200/).length).toBeGreaterThan(0);
    });
  });

  it('renders the optional 6-step offline Guided Setup Wizard', async () => {
    mockBackend.switchMockRole('ADMINISTRATOR');
    await initializeApplication();

    render(<SetupWizardPage />);
    expect(screen.getByText(/Guided Initial Setup/i)).toBeTruthy();
    expect(screen.getByText(/Step 2 of 6/i)).toBeTruthy();
    expect(screen.getAllByText(/Water Level Sensor/i).length).toBeGreaterThan(0);
  });
});

import { beforeEach, describe, expect, it } from 'vitest';
import { render, screen } from '@testing-library/preact';
import { mockBackend } from '../src/mocks/mockBackend';
import { clearAuthSession } from '../src/stores/authStore';
import { initializeApplication } from '../src/services/authService';
import { resolveActiveRoute } from '../src/app/router';
import { DashboardLayout } from '../src/layouts/DashboardLayout';

describe('Protected routing and Role-Based Access Control (RBAC)', () => {
  beforeEach(() => {
    mockBackend.setTransportMode('TLS_ACTIVE');
    mockBackend.setSetupCompleted(true);
    mockBackend.setFactoryDefaultPasswordActive(false);
    mockBackend.setScenario('float_default');
    clearAuthSession('UNAUTHENTICATED');
  });

  it('allows unauthenticated access to Public Home while requiring administrator sign-in for Control and Settings', () => {
    expect(resolveActiveRoute('/overview').routeId).toBe('overview');
    expect(resolveActiveRoute('/recovery').routeId).toBe('recovery');
    expect(resolveActiveRoute('/pump').routeId).toBe('login');
    expect(resolveActiveRoute('/settings').routeId).toBe('login');
    expect(resolveActiveRoute('/settings/users').routeId).toBe('login');
    expect(resolveActiveRoute('/diagnostics').routeId).toBe('login');
    expect(resolveActiveRoute('/wizard').routeId).toBe('login');
  });

  it('keeps Public Home accessible when initial setup is pending while redirecting protected routes', async () => {
    mockBackend.setSetupCompleted(false);
    await initializeApplication();
    expect(resolveActiveRoute('/overview').routeId).toBe('overview');
    expect(resolveActiveRoute('/settings').routeId).toBe('setup');
  });

  it('renders strictly 3 primary domestic tabs (Home, Control, Settings) and denies VIEWER access to Admin routes', async () => {
    mockBackend.switchMockRole('VIEWER');
    await initializeApplication();

    expect(resolveActiveRoute('/overview').routeId).toBe('overview');
    expect(resolveActiveRoute('/diagnostics').routeId).toBe('access-denied');
    expect(resolveActiveRoute('/settings/users').routeId).toBe('access-denied');
    expect(resolveActiveRoute('/nonexistent-route').routeId).toBe('not-found');

    render(
      <DashboardLayout currentPath="/overview">
        <div>Home Body</div>
      </DashboardLayout>,
    );
    expect(screen.getAllByText('Home').length).toBeGreaterThan(0);
    expect(screen.getAllByText('Control').length).toBeGreaterThan(0);
    expect(screen.getAllByText('Settings').length).toBeGreaterThan(0);
    expect(screen.queryByText('Analytics')).toBeNull();
    expect(screen.queryByText('Predictions')).toBeNull();
    expect(screen.queryByText('Maintenance')).toBeNull();
    expect(screen.queryByText('Diagnostics')).toBeNull();
  });

  it('permits ADMINISTRATOR access to Control, Settings, Wizard, and Advanced routes', async () => {
    mockBackend.switchMockRole('ADMINISTRATOR');
    await initializeApplication();

    expect(resolveActiveRoute('/pump').routeId).toBe('pump');
    expect(resolveActiveRoute('/settings').routeId).toBe('settings');
    expect(resolveActiveRoute('/settings/display').routeId).toBe('settings-display');
    expect(resolveActiveRoute('/settings/security').routeId).toBe('settings-security');
    expect(resolveActiveRoute('/settings/advanced').routeId).toBe('settings-advanced');
    expect(resolveActiveRoute('/wizard').routeId).toBe('wizard');
    expect(resolveActiveRoute('/diagnostics').routeId).toBe('diagnostics');
    expect(resolveActiveRoute('/login').routeId).toBe('overview');
  });
});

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
    mockBackend.setScenario('float_default');
    clearAuthSession('UNAUTHENTICATED');
  });

  it('allows unauthenticated access to public monitoring routes while redirecting admin routes to /login', () => {
    expect(resolveActiveRoute('/overview').routeId).toBe('overview');
    expect(resolveActiveRoute('/monitoring').routeId).toBe('monitoring');
    expect(resolveActiveRoute('/pump').routeId).toBe('pump');
    expect(resolveActiveRoute('/safety').routeId).toBe('safety');
    expect(resolveActiveRoute('/recovery').routeId).toBe('recovery');
    expect(resolveActiveRoute('/settings').routeId).toBe('login');
    expect(resolveActiveRoute('/settings/users').routeId).toBe('login');
    expect(resolveActiveRoute('/diagnostics').routeId).toBe('login');
  });

  it('keeps public monitoring accessible during SETUP_REQUIRED while redirecting auth/admin routes to /setup', async () => {
    mockBackend.setSetupCompleted(false);
    await initializeApplication();
    expect(resolveActiveRoute('/overview').routeId).toBe('overview');
    expect(resolveActiveRoute('/login').routeId).toBe('setup');
    expect(resolveActiveRoute('/settings').routeId).toBe('setup');
  });

  it('denies VIEWER access to Diagnostics and Settings routes and hides unauthorized nav links', async () => {
    mockBackend.switchMockRole('VIEWER');
    await initializeApplication();

    expect(resolveActiveRoute('/overview').routeId).toBe('overview');
    expect(resolveActiveRoute('/pump').routeId).toBe('pump');
    expect(resolveActiveRoute('/diagnostics').routeId).toBe('access-denied');
    expect(resolveActiveRoute('/settings/users').routeId).toBe('access-denied');
    expect(resolveActiveRoute('/nonexistent-route').routeId).toBe('not-found');

    render(
      <DashboardLayout currentPath="/overview">
        <div>Overview Body</div>
      </DashboardLayout>,
    );
    expect(screen.getAllByText('Overview').length).toBeGreaterThan(0);
    expect(screen.queryByText('Diagnostics')).toBeNull();
    expect(screen.queryByText('Settings')).toBeNull();
  });

  it('permits ADMINISTRATOR access to Diagnostics and User Management routes', async () => {
    mockBackend.switchMockRole('ADMINISTRATOR');
    await initializeApplication();

    expect(resolveActiveRoute('/diagnostics').routeId).toBe('diagnostics');
    expect(resolveActiveRoute('/settings/users').routeId).toBe('settings-users');
    expect(resolveActiveRoute('/login').routeId).toBe('overview');
  });
});

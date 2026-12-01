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

  it('redirects unauthenticated users from protected routes to /login while allowing /recovery', () => {
    expect(resolveActiveRoute('/overview').routeId).toBe('login');
    expect(resolveActiveRoute('/pump').routeId).toBe('login');
    expect(resolveActiveRoute('/recovery').routeId).toBe('recovery');
  });

  it('forces SETUP_REQUIRED users to /setup regardless of hash path', async () => {
    mockBackend.setSetupCompleted(false);
    await initializeApplication();
    expect(resolveActiveRoute('/overview').routeId).toBe('setup');
    expect(resolveActiveRoute('/login').routeId).toBe('setup');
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

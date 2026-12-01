import { beforeEach, describe, expect, it } from 'vitest';
import { fireEvent, render, screen, waitFor } from '@testing-library/preact';
import { mockBackend } from '../src/mocks/mockBackend';
import { initializeApplication } from '../src/services/authService';
import { PredictionsDiagnosticsPage } from '../src/pages/PredictionsDiagnosticsPage';
import { SafetyPage } from '../src/pages/SafetyPage';
import {
  EnergySettingsPage,
  StorageBackupPage,
  TankGeometrySettingsPage,
  UserManagementPage,
} from '../src/pages/SettingsPages';

describe('Phase 13 Predictions Diagnostics, Fault History, Settings, Users & Backup', () => {
  beforeEach(async () => {
    mockBackend.setTransportMode('TLS_ACTIVE');
    mockBackend.setSetupCompleted(true);
    mockBackend.setScenario('model_ready');
    mockBackend.switchMockRole('ADMINISTRATOR');
    await initializeApplication();
  });

  it('renders Predictive Intelligence Diagnostics and supports confirmed model reset', async () => {
    render(<PredictionsDiagnosticsPage />);

    await waitFor(() => {
      expect(screen.getByText('Predictive Intelligence Diagnostics')).toBeTruthy();
      expect(screen.getByText(/Advisory Only — Physical Predictive Pumping Disabled/i)).toBeTruthy();
      expect(screen.getByText(/Duration MAE/i)).toBeTruthy();
    });

    fireEvent.click(screen.getByRole('button', { name: /Reset Learned Models/i }));
    const confirmBtns = await screen.findAllByRole('button', { name: /Reset Learned Models/i });
    fireEvent.click(confirmBtns[confirmBtns.length - 1]!);

    await waitFor(() => {
      expect(screen.getAllByText('UNTRAINED').length).toBeGreaterThan(0);
    });
  });

  it('renders SafetyPage with paginated Historical Fault Register and severity filter', async () => {
    render(<SafetyPage />);

    await waitFor(() => {
      expect(screen.getByText('Historical Fault Register')).toBeTruthy();
      expect(screen.getByText(/MAX_RUNTIME_EXCEEDED/i)).toBeTruthy();
      expect(screen.getByText(/DRY_RUN_SUSPECTED/i)).toBeTruthy();
    });

    const sevSelect = screen.getByLabelText(/Filter by Severity/i) as HTMLSelectElement;
    fireEvent.change(sevSelect, { target: { value: 'CRITICAL' } });

    await waitFor(() => {
      expect(screen.getByText(/MAX_RUNTIME_EXCEEDED/i)).toBeTruthy();
      expect(screen.queryByText(/DRY_RUN_SUSPECTED/i)).toBeNull();
    });
  });

  it('updates Tank Geometry non-linear preview for Horizontal Cylinder and saves to controller', async () => {
    render(<TankGeometrySettingsPage />);

    // Wait for initial config fetch to complete (Rev badge appears)
    await waitFor(() => {
      expect(screen.getByText(/Rev #/i)).toBeTruthy();
    });

    const geoSelect = screen.getByLabelText(/Tank Geometry Type/i) as HTMLSelectElement;
    fireEvent.change(geoSelect, { target: { value: 'HORIZONTAL_CYLINDER' } });

    // At 35.0% depth, horizontal cylinder volume % is ~31.2% (non-linear)
    await waitFor(() => {
      expect(screen.getByText(/31\.2%/)).toBeTruthy();
    });

    const saveBtn = screen.getByRole('button', { name: /Save Changes/i }) as HTMLButtonElement;
    await waitFor(() => expect(saveBtn.disabled).toBe(false));
    fireEvent.click(saveBtn);
    await waitFor(() => {
      expect(screen.getByText(/Tank geometry updated on ESP32/i)).toBeTruthy();
    });
  });

  it('configures Energy Settings with NGN default and zero hardcoded tariff', async () => {
    render(<EnergySettingsPage />);

    await waitFor(() => {
      expect(screen.getByLabelText(/Electricity Tariff \(NGN per kWh\)/i)).toBeTruthy();
    });

    const kwInput = screen.getByLabelText(/Rated Electrical Input Power/i) as HTMLInputElement;
    const tariffInput = screen.getByLabelText(/Electricity Tariff/i) as HTMLInputElement;
    fireEvent.input(kwInput, { target: { value: '1.1' } });
    fireEvent.input(tariffInput, { target: { value: '209.5' } });

    const saveBtn = screen.getByRole('button', { name: /Save Changes/i }) as HTMLButtonElement;
    await waitFor(() => expect(saveBtn.disabled).toBe(false));
    fireEvent.click(saveBtn);

    await waitFor(() => {
      expect(screen.getByText(/Energy & electricity tariff parameters saved/i)).toBeTruthy();
    });
  });

  it('lists local RBAC users, shows Security Audit Log, and exports sanitized config backup without secrets', async () => {
    const { unmount } = render(<UserManagementPage />);
    await waitFor(() => {
      expect(screen.getByText('Facility Administrator')).toBeTruthy();
    });

    fireEvent.click(screen.getByRole('tab', { name: /Security Audit Log/i }));
    await waitFor(() => {
      expect(screen.getByText(/AUTH_LOGIN_SUCCESS/i)).toBeTruthy();
    });
    unmount();

    render(<StorageBackupPage />);
    const exportBtn = await screen.findByRole('button', { name: /Download Sanitized Backup JSON/i });
    fireEvent.click(exportBtn);

    await waitFor(() => {
      const pre = screen.getByText(/"sanitized": true/i);
      expect(pre.textContent).toContain('"importSupported": false');
      expect(pre.textContent).not.toContain('TankView!Admin2026');
      expect(pre.textContent).not.toContain('passwordHash');
    });
  });
});

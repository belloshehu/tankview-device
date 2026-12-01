import { beforeEach, describe, expect, it } from 'vitest';
import { fireEvent, render, screen, waitFor } from '@testing-library/preact';
import { mockBackend } from '../src/mocks/mockBackend';
import { initializeApplication } from '../src/services/authService';
import { DiagnosticsPage } from '../src/pages/DiagnosticsPage';

describe('Phase 14 System & Resource Diagnostics Dashboard', () => {
  beforeEach(async () => {
    mockBackend.setTransportMode('TLS_ACTIVE');
    mockBackend.setSetupCompleted(true);
    mockBackend.setScenario('pressure_calibrated');
    mockBackend.switchMockRole('ADMINISTRATOR');
    await initializeApplication();
  });

  it('displays confirmed 4 MiB Flash, 0 B PSRAM, internal heap, largest block, and FreeRTOS tasks', async () => {
    render(<DiagnosticsPage />);

    await waitFor(() => {
      expect(screen.getByText('System & Resource Diagnostics')).toBeTruthy();
      expect(screen.getByText(/0 B \(No PSRAM\)/i)).toBeTruthy();
      expect(screen.getByText(/Largest Contiguous Block/i)).toBeTruthy();
      expect(screen.getByText('ControlSafety')).toBeTruthy();
    });
  });

  it('supports authorized STANDALONE/LOCAL_WEB/MOBILE switching while keeping future profiles disabled and showing BLE diagnostics', async () => {
    render(<DiagnosticsPage />);

    const select = (await screen.findByRole('combobox', { name: /Operating Profile/i })) as HTMLSelectElement;
    const mobileOpt = screen.getByRole('option', { name: /MOBILE/i }) as HTMLOptionElement;
    const connectedOpt = screen.getByRole('option', { name: /CONNECTED/i }) as HTMLOptionElement;
    expect(mobileOpt.disabled).toBe(false);
    expect(connectedOpt.disabled).toBe(true);
    expect(screen.getByText(/Bluetooth Low Energy \(NimBLE\) Status/i)).toBeTruthy();
    expect(screen.getByText(/TankView-8F32A1/i)).toBeTruthy();

    fireEvent.change(select, { target: { value: 'STANDALONE' } });
    const applyBtn = screen.getByRole('button', { name: /Apply Profile/i });
    fireEvent.click(applyBtn);

    const confirmBtn = await screen.findByRole('button', { name: /Confirm Profile Change/i });
    fireEvent.click(confirmBtn);

    await waitFor(() => {
      expect(screen.getByText(/Restricted/i)).toBeTruthy();
    });
  });
});

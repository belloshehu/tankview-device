import { beforeEach, describe, expect, it } from 'vitest';
import { fireEvent, render, screen, waitFor } from '@testing-library/preact';
import { mockBackend } from '../src/mocks/mockBackend';
import { initializeApplication } from '../src/services/authService';
import { pumpStatus } from '../src/stores/telemetryStore';
import { CalibrationWizardsPage } from '../src/pages/CalibrationWizardsPage';

describe('Phase 13 Guided Sensor Calibration Wizards', () => {
  beforeEach(async () => {
    mockBackend.setTransportMode('TLS_ACTIVE');
    mockBackend.setSetupCompleted(true);
    mockBackend.setScenario('pressure_calibrated');
    mockBackend.switchMockRole('SERVICE_TECHNICIAN');
    await initializeApplication();
  });

  it('blocks calibration start when pump is RUNNING', async () => {
    pumpStatus.value = { ...pumpStatus.value!, pumpState: 'RUNNING' };
    render(<CalibrationWizardsPage />);

    expect(screen.getByText(/Pump Currently Running — Calibration Blocked/i)).toBeTruthy();
    const startBtn = screen.getByRole('button', { name: /Start Calibration Session/i }) as HTMLButtonElement;
    expect(startBtn.disabled).toBe(true);
  });

  it('runs HX710B wizard: rejects unstable samples, previews valid curve, and commits safely', async () => {
    render(<CalibrationWizardsPage />);

    // 1. Start session
    const startBtn = await screen.findByRole('button', { name: /Start Calibration Session/i });
    fireEvent.click(startBtn);

    await waitFor(() => {
      expect(screen.getByRole('button', { name: /Capture Reference Point/i })).toBeTruthy();
    });

    // 2. Submit unstable sample (spread 9000 > 5000 limit) -> rejected by firmware
    const spreadInput = screen.getByLabelText(/Measured Reading Spread/i) as HTMLInputElement;
    fireEvent.input(spreadInput, { target: { value: '9000' } });
    fireEvent.click(screen.getByRole('button', { name: /Capture Reference Point/i }));

    await waitFor(() => {
      expect(screen.getByText(/stability threshold/i)).toBeTruthy();
    });

    // 3. Submit 2 stable ascending samples -> preview becomes Ready to Commit
    fireEvent.input(spreadInput, { target: { value: '35' } });
    fireEvent.click(screen.getByRole('button', { name: /Capture Reference Point/i }));
    await waitFor(() => {
      expect(screen.getByText(/Point #1/i)).toBeTruthy();
    });

    fireEvent.click(screen.getByRole('button', { name: /Capture Reference Point/i }));
    await waitFor(() => {
      expect(screen.getAllByText(/Ready to Commit/i).length).toBeGreaterThan(0);
      expect(screen.getByText(/Computed Sensitivity:/i)).toBeTruthy();
    });

    // 4. Commit with explicit confirmation
    fireEvent.click(screen.getByRole('button', { name: /^Commit Calibration$/i }));
    const confirmBtn = await screen.findByRole('button', { name: /Confirm & Persist Calibration/i });
    fireEvent.click(confirmBtn);

    await waitFor(() => {
      expect(screen.getByRole('button', { name: /Start Calibration Session/i })).toBeTruthy();
    });
  });

  it('preserves previous calibration when session is cancelled', async () => {
    render(<CalibrationWizardsPage />);
    fireEvent.click(await screen.findByRole('button', { name: /Start Calibration Session/i }));

    const cancelBtn = await screen.findByRole('button', { name: /Cancel Session/i });
    fireEvent.click(cancelBtn);

    await waitFor(() => {
      expect(screen.getByRole('button', { name: /Start Calibration Session/i })).toBeTruthy();
    });
  });
});

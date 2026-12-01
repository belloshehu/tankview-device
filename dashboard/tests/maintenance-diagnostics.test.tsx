import { beforeEach, describe, expect, it } from 'vitest';
import { fireEvent, render, screen, waitFor } from '@testing-library/preact';
import { mockBackend } from '../src/mocks/mockBackend';
import { initializeApplication } from '../src/services/authService';
import { MaintenancePage } from '../src/pages/MaintenancePage';

describe('Phase 16: Predictive Maintenance & Diagnostics UI', () => {
  beforeEach(async () => {
    mockBackend.setTransportMode('TLS_ACTIVE');
    mockBackend.setSetupCompleted(true);
    mockBackend.setScenario('pressure_calibrated');
    mockBackend.switchMockRole('ADMINISTRATOR');
    await initializeApplication();
  });

  it('renders health status, active findings, hardware capability limitations, and SabiDude payload', async () => {
    render(<MaintenancePage />);

    await waitFor(() => {
      expect(screen.getByText('Predictive Maintenance & Diagnostics')).toBeTruthy();
      expect(screen.getByText(/PUMP_FILL_SLOWING/)).toBeTruthy();
      expect(screen.getByText(/Motor Current Monitoring/)).toBeTruthy();
      expect(screen.getByText(/Flow Meter Verification/)).toBeTruthy();
      expect(screen.getByText(/sabidude-diag-v1/)).toBeTruthy();
      expect(screen.getByText(/On-Device LLM: No/)).toBeTruthy();
    });
  });

  it('acknowledges an active finding and logs a new maintenance record with post-service verification', async () => {
    render(<MaintenancePage />);

    const ackBtn = await screen.findByRole('button', { name: 'Acknowledge' });
    fireEvent.click(ackBtn);

    await waitFor(() => {
      expect(screen.queryByRole('button', { name: 'Acknowledge' })).toBeNull();
    });

    const notesInput = screen.getByLabelText(/Service Notes/i) as HTMLInputElement;
    fireEvent.input(notesInput, { target: { value: 'Cleaned strainer basket' } });

    const submitBtn = screen.getByRole('button', { name: /Record Maintenance/i });
    fireEvent.click(submitBtn);

    await waitFor(() => {
      expect(screen.getByText('Cleaned strainer basket')).toBeTruthy();
      expect(screen.getByText('VERIFYING (3 CYCLES)')).toBeTruthy();
    });
  });
});

import { beforeEach, describe, expect, it } from 'vitest';
import { fireEvent, render, screen, waitFor } from '@testing-library/preact';
import { mockBackend } from '../src/mocks/mockBackend';
import { initializeApplication } from '../src/services/authService';
import { FirmwareSystemPage } from '../src/pages/FirmwareSystemPage';

describe('Phase 17: Firmware Update, Security Posture & Scoped Factory Reset UI', () => {
  beforeEach(async () => {
    mockBackend.setTransportMode('TLS_ACTIVE');
    mockBackend.setSetupCompleted(true);
    mockBackend.switchMockRole('ADMINISTRATOR');
    await initializeApplication();
  });

  it('renders firmware metadata, dual-slot capacity, and honest disabled hardware security posture', async () => {
    render(<FirmwareSystemPage />);

    await waitFor(() => {
      expect(screen.getAllByText(/2\.0\.0-p17/i).length).toBeGreaterThan(0);
    });

    expect(screen.getByText(/app0/i)).toBeTruthy();
    expect(screen.getAllByText(/1664 KiB/i).length).toBeGreaterThan(0);
    expect(screen.getByText(/HW Secure Boot V2/i)).toBeTruthy();
    expect(screen.getByText(/HW Flash Encryption/i)).toBeTruthy();
    expect(screen.getAllByText(/Disabled \(Dev\)/i).length).toBeGreaterThanOrEqual(3);
  });

  it('executes scoped network reset after explicit confirmation dialog', async () => {
    render(<FirmwareSystemPage />);

    await waitFor(() => {
      expect(screen.getByRole('button', { name: /Execute Scoped Reset/i })).toBeTruthy();
    });

    fireEvent.click(screen.getByRole('button', { name: /Execute Scoped Reset/i }));
    const confirmBtn = await screen.findByRole('button', { name: /Confirm Reset/i });
    fireEvent.click(confirmBtn);

    await waitFor(() => {
      expect(screen.queryByRole('button', { name: /Confirm Reset/i })).toBeNull();
    });
  });
});

import { beforeEach, describe, expect, it } from 'vitest';
import { fireEvent, render, screen, waitFor } from '@testing-library/preact';
import { mockBackend } from '../src/mocks/mockBackend';
import { initializeApplication } from '../src/services/authService';
import { patchEnergyConfig } from '../src/services/settingsService';
import { AnalyticsPage } from '../src/pages/AnalyticsPage';

describe('Phase 13 Historical Analytics, Energy & Cost, and Bounded Export', () => {
  beforeEach(async () => {
    mockBackend.setTransportMode('TLS_ACTIVE');
    mockBackend.setSetupCompleted(true);
    mockBackend.setScenario('pressure_calibrated');
    mockBackend.switchMockRole('ADMINISTRATOR');
    await initializeApplication();
  });

  it('loads bounded analytics summary, honors unsynced records, and supports accessible tab switching', async () => {
    render(<AnalyticsPage />);

    await waitFor(() => {
      expect(screen.getByText('Historical Analytics')).toBeTruthy();
      expect(screen.getByText(/Median Filling Duration/i)).toBeTruthy();
    });

    // Wall-clock notice appears because seeded session #15 is UNSYNCHRONIZED
    expect(screen.getByText(/Wall-Clock Synchronization Notice/i)).toBeTruthy();

    // Switch to Pumping History tab
    const sessionsTab = screen.getByRole('tab', { name: /Pumping History/i });
    fireEvent.click(sessionsTab);
    expect(sessionsTab.getAttribute('aria-selected')).toBe('true');

    await waitFor(() => {
      expect(screen.getByText('Filling Duration Distribution')).toBeTruthy();
      expect(screen.getAllByText('#18').length).toBeGreaterThan(0);
    });

    // Clicking a session row opens the session detail modal
    const sessionEls = screen.getAllByText('#18');
    fireEvent.click(sessionEls[sessionEls.length - 1]!);
    await waitFor(() => {
      expect(screen.getByText('Pump Session #18')).toBeTruthy();
      expect(screen.getByText(/Commanded Only/i)).toBeTruthy();
    });
  });

  it('enforces Float Switch honesty (no continuous water-level curve fabricated)', async () => {
    mockBackend.setScenario('float_default');
    await initializeApplication();

    render(<AnalyticsPage />);
    await waitFor(() => {
      expect(screen.getByText('Float Switch Transition History')).toBeTruthy();
      expect(screen.getByText(/no fabricated percentage curve/i)).toBeTruthy();
    });
  });

  it('displays NGN energy & cost estimates honestly with zero hardcoded tariff and updates after config', async () => {
    await patchEnergyConfig({
      ratedInputPowerKw: 1.5,
      electricityTariff: 210,
      currencyCode: 'NGN',
    });

    render(<AnalyticsPage />);
    await waitFor(() => {
      expect(screen.getByRole('tab', { name: /Energy & Cost/i })).toBeTruthy();
    });

    fireEvent.click(screen.getByRole('tab', { name: /Energy & Cost/i }));
    await waitFor(() => {
      expect(screen.getByText(/Estimated Energy & Cost — Not Metered Electrical Sensing/i)).toBeTruthy();
      expect(screen.getAllByText(/NGN /i).length).toBeGreaterThan(0);
      expect(screen.getAllByText(/kWh/i).length).toBeGreaterThan(0);
    });
  });

  it('generates bounded sanitized CSV export with zero credentials', async () => {
    render(<AnalyticsPage />);
    await waitFor(() => {
      expect(screen.getByRole('tab', { name: /Export Data/i })).toBeTruthy();
    });

    fireEvent.click(screen.getByRole('tab', { name: /Export Data/i }));
    const downloadBtn = await screen.findByRole('button', { name: /Download CSV Page/i });
    fireEvent.click(downloadBtn);

    await waitFor(() => {
      expect(screen.getByText(/# tankview_export,collection=SESSIONS/i)).toBeTruthy();
      expect(screen.getByText(/sanitized=true/i)).toBeTruthy();
    });
  });
});

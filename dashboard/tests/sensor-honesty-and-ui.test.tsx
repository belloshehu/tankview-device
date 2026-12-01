import { beforeEach, describe, expect, it } from 'vitest';
import { fireEvent, render, screen } from '@testing-library/preact';
import { mockBackend } from '../src/mocks/mockBackend';
import { initializeApplication } from '../src/services/authService';
import {
  initPreferencesListeners,
  resolvedTheme,
  setThemePreference,
  themePreference,
  toggleThemeComfort,
} from '../src/stores/preferencesStore';
import { OverviewPage } from '../src/pages/OverviewPage';
import { PreferencesPage } from '../src/pages/PreferencesPage';
import {
  ConfirmationDialog,
  MeasurementValue,
  PumpStatus,
  SourceIndicator,
} from '../src/components/ui';

describe('Sensor capability honesty, pump verification honesty, theme system, and UI primitives', () => {
  beforeEach(async () => {
    window.localStorage.clear();
    initPreferencesListeners();
    mockBackend.setTransportMode('TLS_ACTIVE');
    mockBackend.setSetupCompleted(true);
    mockBackend.switchMockRole('ADMINISTRATOR');
  });

  it('never invents percentage or liter values for default binary float switch', async () => {
    mockBackend.setScenario('float_default');
    await initializeApplication();

    render(<OverviewPage />);
    expect(screen.getAllByText(/Below Threshold/i).length).toBeGreaterThan(0);
    expect(screen.getAllByText(/Float threshold only/i).length).toBeGreaterThan(0);
    expect(screen.queryByText(/0\.0%/)).toBeNull();
  });

  it('renders measured level, depth, volume, and Measured badge for calibrated pressure sensor', async () => {
    mockBackend.setScenario('pressure_calibrated');
    await initializeApplication();

    render(<OverviewPage />);
    expect(screen.getAllByText(/86\.0/).length).toBeGreaterThan(0);
    expect(screen.getAllByText(/1720/).length).toBeGreaterThan(0);
    expect(screen.getAllByText(/Measured/i).length).toBeGreaterThan(0);
  });

  it('visually distinguishes advisory estimated virtual level from measured readings', async () => {
    mockBackend.setScenario('sensorless_advisory');
    await initializeApplication();

    render(<OverviewPage />);
    expect(screen.getAllByText(/Advisory Estimate/i).length).toBeGreaterThan(0);
    expect(screen.getAllByText(/58\.0/).length).toBeGreaterThan(0);
    expect(screen.getAllByText(/Estimated/i).length).toBeGreaterThan(0);
  });

  it('displays Commanded Relay vs Verified Physical Pump State separately', () => {
    render(
      <PumpStatus
        pump={{
          pumpState: 'RUNNING',
          commandedRelayState: 'ON',
          verifiedPhysicalPumpState: 'UNKNOWN',
          operatingMode: 'MANUAL',
          currentSessionDurationSec: 120,
          remainingPermittedRuntimeSec: 1680,
          cooldownRemainingSec: 0,
          startAuthorized: true,
          physicalActivationPermitted: false,
          lastSafetyRejection: '',
          estimatedRemainingFillSec: 400,
        }}
      />,
    );
    expect(screen.getByText(/Commanded Relay:/i)).toBeTruthy();
    expect(screen.getByText(/Verified Physical:/i)).toBeTruthy();
    expect(screen.getByText(/Physical relay locked OFF/i)).toBeTruthy();
  });

  it('never renders 0 for null MeasurementValue and always shows text label on SourceIndicator', () => {
    render(
      <div>
        <MeasurementValue value={null} unit="%" />
        <SourceIndicator source="ESTIMATED" />
      </div>,
    );
    expect(screen.getByText('Unavailable')).toBeTruthy();
    expect(screen.queryByText('0%')).toBeNull();
    expect(screen.getByText('Estimated')).toBeTruthy();
  });

  it('syncs Light/Dark/System theme to <meta name="color-scheme"> and localStorage without secrets', () => {
    setThemePreference('dark');
    expect(themePreference.value).toBe('dark');
    expect(resolvedTheme.value).toBe('dark');
    expect(window.localStorage.getItem('tv_theme_scheme')).toBe('dark');
    const meta = document.querySelector<HTMLMetaElement>('meta[name="color-scheme"]');
    expect(meta?.content).toBe('dark');

    toggleThemeComfort();
    expect(themePreference.value).toBe('light');
    expect(meta?.content).toBe('light');

    render(<PreferencesPage />);
    const systemRadio = screen.getByLabelText(/System \(Currently/i);
    fireEvent.click(systemRadio);
    expect(themePreference.value).toBe('system');
    expect(window.localStorage.getItem('tv_theme_scheme')).toBeNull();
    expect(meta?.content).toBe('light dark');
  });

  it('renders native ConfirmationDialog cleanly with Cancel and Confirm controls', () => {
    let confirmed = false;
    render(
      <ConfirmationDialog
        open
        title="Confirm Pump Start"
        message="Proceed with command?"
        onConfirm={() => {
          confirmed = true;
        }}
        onCancel={() => undefined}
      />,
    );
    expect(screen.getByText('Confirm Pump Start')).toBeTruthy();
    fireEvent.click(screen.getByRole('button', { name: 'Confirm' }));
    expect(confirmed).toBe(true);
  });
});

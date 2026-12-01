import { beforeEach, describe, expect, it } from 'vitest';
import { fireEvent, render, screen } from '@testing-library/preact';
import { mockBackend } from '../src/mocks/mockBackend';
import { initializeApplication } from '../src/services/authService';
import {
  animationsActive,
  animationsPausedByUser,
  setAnimationsPaused,
} from '../src/stores/monitoringUiStore';
import { AnimatedTank } from '../src/components/tank/AnimatedTank';
import { OverviewPage } from '../src/pages/OverviewPage';

describe('Phase 12 AnimatedTank, tank geometry awareness, sensor views & reduced motion', () => {
  beforeEach(async () => {
    setAnimationsPaused(false);
    mockBackend.setTransportMode('TLS_ACTIVE');
    mockBackend.setSetupCompleted(true);
    mockBackend.switchMockRole('ADMINISTRATOR');
  });

  it('renders empty, intermediate, full, unknown, faulty, and disconnected tank states accurately', () => {
    const { rerender } = render(
      <AnimatedTank
        geometry="VERTICAL_CYLINDER"
        depthPct={0}
        source="MEASURED"
        connectionStatus="CONNECTED"
        animationsEnabled
      />,
    );
    expect(screen.getByText('0.0%')).toBeTruthy();

    rerender(
      <AnimatedTank
        geometry="RECTANGULAR"
        depthPct={100}
        volumeLiters={2000}
        capacityLiters={2000}
        source="MEASURED"
        connectionStatus="CONNECTED"
        animationsEnabled
      />,
    );
    expect(screen.getByText('100.0%')).toBeTruthy();

    rerender(
      <AnimatedTank
        geometry="VERTICAL_CYLINDER"
        depthPct={null}
        source="UNKNOWN"
        connectionStatus="CONNECTED"
        animationsEnabled
      />,
    );
    expect(screen.getByText('UNKNOWN')).toBeTruthy();

    rerender(
      <AnimatedTank
        geometry="VERTICAL_CYLINDER"
        depthPct={55}
        source="MEASURED"
        connectionStatus="DISCONNECTED"
        animationsEnabled
      />,
    );
    expect(screen.getByText('OFFLINE')).toBeTruthy();

    rerender(
      <AnimatedTank
        geometry="VERTICAL_CYLINDER"
        depthPct={null}
        source="UNKNOWN"
        connectionStatus="CONNECTED"
        sensorFaulty
        animationsEnabled
      />,
    );
    expect(screen.getByText('FAULT')).toBeTruthy();
  });

  it('distinguishes depth % from volume % on non-linear horizontal cylinder tanks', async () => {
    mockBackend.setScenario('horizontal_cylinder');
    await initializeApplication();

    render(<OverviewPage />);
    expect(screen.getAllByText(/Horizontal Cylinder/i).length).toBeGreaterThan(0);
    expect(screen.getAllByText(/Depth 35\.0% ≠ Vol 31\.2%/i).length).toBeGreaterThan(0);
  });

  it('renders discrete calibrated reed steps and lower/upper percentage bounds', async () => {
    mockBackend.setScenario('reed_calibrated');
    await initializeApplication();

    render(<OverviewPage />);
    expect(screen.getAllByText(/Resistive Reed Ladder/i).length).toBeGreaterThan(0);
    expect(screen.getByText(/Step 4 \/ 5/i)).toBeTruthy();
    expect(screen.getByText(/60% – 80%/i)).toBeTruthy();
  });

  it('provides WCAG 2.2.2 Pause/Resume Animations control that pauses CSS animations', async () => {
    mockBackend.setScenario('pressure_calibrated');
    await initializeApplication();

    render(<OverviewPage />);
    const pauseBtn = screen.getByRole('button', { name: /Pause Animations/i });
    expect(animationsActive.value).toBe(true);
    fireEvent.click(pauseBtn);
    expect(animationsPausedByUser.value).toBe(true);
    expect(animationsActive.value).toBe(false);
    expect(screen.getByRole('button', { name: /Resume Animations/i })).toBeTruthy();
  });
});

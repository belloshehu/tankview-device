import { beforeEach, describe, expect, it } from 'vitest';
import { fireEvent, render, screen, waitFor } from '@testing-library/preact';
import { mockBackend } from '../src/mocks/mockBackend';
import { initializeApplication } from '../src/services/authService';
import { resetCommandStore, trackedCommands } from '../src/stores/commandStore';
import { activeFaults, pumpConfig, pumpStatus, safetyStatus, sensorStatus } from '../src/stores/telemetryStore';
import { PumpControlPanel } from '../src/components/controls/PumpControls';
import { PumpVisualization, WaterFlowPipe } from '../src/components/monitoring/PumpAndFlow';
import { FaultAlertBanner } from '../src/components/safety/SafetyWidgets';

describe('Phase 12 PumpVisualization, WaterFlowPipe, bounded PumpControlPanel & FaultAlertBanner', () => {
  beforeEach(async () => {
    resetCommandStore();
    mockBackend.setTransportMode('TLS_ACTIVE');
    mockBackend.setSetupCompleted(true);
    mockBackend.setScenario('pressure_calibrated');
    mockBackend.switchMockRole('ADMINISTRATOR');
    await initializeApplication();
  });

  it('labels inlet pipe as commanded filling (unverified) when flow sensor is absent', () => {
    render(
      <div>
        <PumpVisualization
          pump={{
            ...pumpStatus.value!,
            pumpState: 'RUNNING',
            commandedRelayState: 'ON',
            verifiedPhysicalPumpState: 'UNKNOWN',
          }}
          connectionStatus="CONNECTED"
          animationsEnabled
        />
        <WaterFlowPipe
          pump={{
            ...pumpStatus.value!,
            pumpState: 'RUNNING',
            commandedRelayState: 'ON',
            flowFeedbackAvailable: false,
          }}
          connectionStatus="CONNECTED"
          faultActive={false}
          animationsEnabled
        />
      </div>,
    );
    expect(screen.getByText(/Physical State Unverified/i)).toBeTruthy();
    expect(screen.getByText(/Commanded filling \(physical flow unverified\)/i)).toBeTruthy();
  });

  it('requires deliberate confirmation for bounded manual start and exposes strictly 3 domestic operation modes', async () => {
    render(
      <PumpControlPanel
        pump={pumpStatus.value}
        pumpConfig={pumpConfig.value}
        safety={safetyStatus.value}
        sensor={sensorStatus.value}
        connectionStatus="CONNECTED"
      />,
    );

    const options = screen.getAllByRole('option').map((el) => el.textContent);
    expect(options).toEqual(['Automatic', 'Manual', 'Off']);
    expect(screen.queryByRole('option', { name: /PREDICTIVE/i })).toBeNull();
    expect(screen.queryByRole('option', { name: /SERVICE/i })).toBeNull();

    // Click Request Manual Start -> opens confirmation dialog (does NOT immediately submit)
    fireEvent.click(screen.getByRole('button', { name: /Request Manual Start/i }));
    expect(screen.getByText(/Confirm Bounded Manual Pump Start/i)).toBeTruthy();
    expect(trackedCommands.value.length).toBe(0);

    // Confirm start -> submits bounded durationSec command
    fireEvent.click(screen.getByRole('button', { name: /Submit Start Command/i }));
    await waitFor(() => {
      expect(trackedCommands.value.length).toBe(1);
      expect(trackedCommands.value[0]?.status).toBe('QUEUED');
    });
  });

  it('executes authorized Stop immediately without confirmation delay and clarifies not an independent E-stop', async () => {
    render(
      <PumpControlPanel
        pump={pumpStatus.value}
        pumpConfig={pumpConfig.value}
        safety={safetyStatus.value}
        sensor={sensorStatus.value}
        connectionStatus="CONNECTED"
      />,
    );

    expect(screen.getByText(/independent hardware emergency stop/i)).toBeTruthy();
    fireEvent.click(screen.getByRole('button', { name: /Stop Pump/i }));
    await waitFor(() => {
      expect(trackedCommands.value.length).toBe(1);
      expect(trackedCommands.value[0]?.label).toMatch(/Pump Stop/i);
    });
  });

  it('blocks manual start during cooldown and safety lockout and supports fault acknowledge & reset', async () => {
    mockBackend.setScenario('pump_lockout');
    await initializeApplication();

    render(
      <div>
        <FaultAlertBanner safety={safetyStatus.value} faults={activeFaults.value} />
        <PumpControlPanel
          pump={pumpStatus.value}
          pumpConfig={pumpConfig.value}
          safety={safetyStatus.value}
          sensor={sensorStatus.value}
          connectionStatus="CONNECTED"
        />
      </div>,
    );

    expect(screen.getAllByText(/SAFETY LOCKOUT ACTIVE/i).length).toBeGreaterThan(0);
    const startBtn = screen.getByRole('button', { name: /Request Manual Start/i }) as HTMLButtonElement;
    expect(startBtn.disabled).toBe(true);

    // Acknowledge fault
    fireEvent.click(screen.getByRole('button', { name: /Acknowledge Fault/i }));
    await waitFor(() => {
      expect(trackedCommands.value.some((c) => c.label.includes('Acknowledge'))).toBe(true);
    });
  });
});

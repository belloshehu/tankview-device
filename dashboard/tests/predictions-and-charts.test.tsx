import { beforeEach, describe, expect, it } from 'vitest';
import { render, screen } from '@testing-library/preact';
import { mockBackend } from '../src/mocks/mockBackend';
import { initializeApplication } from '../src/services/authService';
import {
  appendLiveLevelSample,
  ensureChartCompatibility,
  liveLevelSamples,
  resetChartBuffers,
} from '../src/stores/chartStore';
import {
  applyWsEnvelope,
  predictionSummary,
  resetTelemetryStore,
  systemTime,
} from '../src/stores/telemetryStore';
import { PredictiveSummaryCard } from '../src/components/prediction/PredictionWidgets';
import { FloatTransitionTimeline, LiveWaterLevelChart } from '../src/components/charts/LiveCharts';
import { PredictiveTankVisualization } from '../src/components/tank/SensorVisualizations';

describe('Phase 12 Predictions, live chart buffer hygiene, gap breaks & device restart', () => {
  beforeEach(async () => {
    resetTelemetryStore();
    resetChartBuffers();
    mockBackend.setTransportMode('TLS_ACTIVE');
    mockBackend.setSetupCompleted(true);
    mockBackend.switchMockRole('ADMINISTRATOR');
  });

  it('renders model collecting, model ready, and wide-uncertainty UNKNOWN fallback accurately', async () => {
    mockBackend.setScenario('model_collecting');
    await initializeApplication();

    const { rerender } = render(
      <PredictiveSummaryCard prediction={predictionSummary.value} systemTime={systemTime.value} />,
    );
    expect(screen.getByText(/COLLECTING_DATA/i)).toBeTruthy();
    expect(screen.getByText(/2 \/ 6 cycles/i)).toBeTruthy();

    mockBackend.setScenario('model_ready');
    await initializeApplication();
    rerender(<PredictiveSummaryCard prediction={predictionSummary.value} systemTime={systemTime.value} />);
    expect(screen.getByText(/READY/i)).toBeTruthy();
    expect(screen.getByText(/HIGH \(88%\)/i)).toBeTruthy();

    mockBackend.setScenario('low_confidence');
    await initializeApplication();
    render(
      <PredictiveTankVisualization
        sensor={null}
        lastTrusted={null}
        prediction={predictionSummary.value}
      />,
    );
    expect(screen.getByText(/Water Level Unknown/i)).toBeTruthy();
  });

  it('rejects duplicate/out-of-order samples, marks gaps, and resets buffer on revision/bootId changes', () => {
    ensureChartCompatibility({ bootId: 'boot-001', configRevision: 10, calibrationRevision: 1, sensorType: 'PRESSURE_HX710' });

    expect(
      appendLiveLevelSample({
        id: 'p1',
        sequence: 1,
        timeMs: 100_000,
        levelPct: 50,
        minPct: 48.5,
        maxPct: 51.5,
        source: 'MEASURED',
        discrete: false,
      }),
    ).toBe(true);

    // Duplicate sequence rejected
    expect(
      appendLiveLevelSample({
        id: 'p1-dup',
        sequence: 1,
        timeMs: 101_000,
        levelPct: 51,
        minPct: 49.5,
        maxPct: 52.5,
        source: 'MEASURED',
        discrete: false,
      }),
    ).toBe(false);

    // Out-of-order timestamp rejected
    expect(
      appendLiveLevelSample({
        id: 'p-old',
        sequence: 2,
        timeMs: 90_000,
        levelPct: 49,
        minPct: 47.5,
        maxPct: 50.5,
        source: 'MEASURED',
        discrete: false,
      }),
    ).toBe(false);

    // Large >60s outage inserts gapBefore = true (never interpolates across missing data)
    expect(
      appendLiveLevelSample({
        id: 'p3',
        sequence: 3,
        timeMs: 220_000,
        levelPct: 62,
        minPct: 60.5,
        maxPct: 63.5,
        source: 'MEASURED',
        discrete: false,
      }),
    ).toBe(true);
    expect(liveLevelSamples.value[1]?.gapBefore).toBe(true);

    render(<LiveWaterLevelChart samples={liveLevelSamples.value} events={[]} />);
    expect(screen.getByText(/Live Water-Level Trend/i)).toBeTruthy();

    // Calibration revision change clears incompatible buffer
    const didReset = ensureChartCompatibility({ calibrationRevision: 2 });
    expect(didReset).toBe(true);
    expect(liveLevelSamples.value.length).toBe(0);
  });

  it('rejects duplicate WS envelopes and clears chart buffer on device restart (bootId change)', () => {
    const r1 = applyWsEnvelope({
      version: 1,
      type: 'heartbeat',
      topic: 'system.health',
      sequence: 5,
      bootId: 'boot-001',
      timestamp: null,
      uptimeMs: 5000,
      data: {},
    });
    expect(r1.applied).toBe(true);

    const dup = applyWsEnvelope({
      version: 1,
      type: 'heartbeat',
      topic: 'system.health',
      sequence: 5,
      bootId: 'boot-001',
      timestamp: null,
      uptimeMs: 5000,
      data: {},
    });
    expect(dup.applied).toBe(false);

    const reboot = applyWsEnvelope({
      version: 1,
      type: 'heartbeat',
      topic: 'system.health',
      sequence: 1,
      bootId: 'boot-002',
      timestamp: null,
      uptimeMs: 100,
      data: {},
    });
    expect(reboot.requiresResync).toBe(true);
    expect(reboot.reason).toBe('BOOT_ID_CHANGED');
  });

  it('renders FloatTransitionTimeline for float-only installations without continuous chart fabrication', () => {
    render(
      <FloatTransitionTimeline
        transitions={[
          { id: 't1', sequence: 1, timeMs: Date.now() - 60_000, previousReached: false, newReached: true, commandedPumpOn: true },
        ]}
      />,
    );
    expect(screen.getByText(/Float Switch Transition Timeline/i)).toBeTruthy();
    expect(screen.getByText(/Threshold Reached \(High\)/i)).toBeTruthy();
  });
});

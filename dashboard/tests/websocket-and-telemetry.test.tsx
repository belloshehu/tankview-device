import { beforeEach, describe, expect, it } from 'vitest';
import { render, screen } from '@testing-library/preact';
import {
  applyWsEnvelope,
  pumpStatus,
  resetTelemetryStore,
  sensorStatus,
  telemetryBootId,
  telemetrySequence,
} from '../src/stores/telemetryStore';
import {
  clockTickMs,
  isDataStale,
  markDataFresh,
  resetConnectionStore,
  STALE_THRESHOLD_MS,
} from '../src/stores/connectionStore';
import { ConnectionIndicator, SourceIndicator } from '../src/components/ui';

describe('WebSocket telemetry store, sequence/bootId resync, and staleness detection', () => {
  beforeEach(() => {
    resetTelemetryStore();
    resetConnectionStore();
  });

  it('applies sensor and pump frames and updates sequence and bootId', () => {
    const r1 = applyWsEnvelope({
      version: 1,
      type: 'telemetry',
      topic: 'sensor.measurement',
      sequence: 10,
      bootId: 'boot-A',
      timestamp: null,
      uptimeMs: 1000,
      data: {
        primarySensor: 'PRESSURE_HX710',
        secondarySensor: 'NONE',
        activeMeasurementSource: 'PRESSURE_HX710',
        sensorHealth: 'HEALTHY',
        measurementValid: true,
        calibrationStatus: 'CALIBRATED',
        sourceClassification: 'MEASURED',
        waterDepthMeters: 1.5,
        waterLevelPct: 75.0,
        waterVolumeLiters: 1500,
        uncertaintyPct: 1.5,
        floatSwitchState: null,
        measurementAgeMs: 120,
      },
    });
    expect(r1.requiresResync).toBe(false);
    expect(sensorStatus.value?.waterLevelPct).toBe(75.0);
    expect(telemetryBootId.value).toBe('boot-A');
    expect(telemetrySequence.value).toBe(10);

    const r2 = applyWsEnvelope({
      version: 1,
      type: 'telemetry',
      topic: 'pump.status',
      sequence: 11,
      bootId: 'boot-A',
      timestamp: null,
      uptimeMs: 2000,
      data: {
        pumpState: 'RUNNING',
        commandedRelayState: 'ON',
        verifiedPhysicalPumpState: 'UNKNOWN',
        operatingMode: 'AUTOMATIC',
        currentSessionDurationSec: 45,
        remainingPermittedRuntimeSec: 1755,
        cooldownRemainingSec: 0,
        startAuthorized: true,
        physicalActivationPermitted: false,
        lastSafetyRejection: '',
        estimatedRemainingFillSec: 300,
      },
    });
    expect(r2.requiresResync).toBe(false);
    expect(pumpStatus.value?.pumpState).toBe('RUNNING');
  });

  it('flags resync on sequence gaps, bootId change, or configuration.changed', () => {
    applyWsEnvelope({
      version: 1,
      type: 'heartbeat',
      topic: 'system.health',
      sequence: 1,
      bootId: 'boot-A',
      timestamp: null,
      uptimeMs: 100,
      data: {},
    });

    const gap = applyWsEnvelope({
      version: 1,
      type: 'heartbeat',
      topic: 'system.health',
      sequence: 5,
      bootId: 'boot-A',
      timestamp: null,
      uptimeMs: 500,
      data: {},
    });
    expect(gap.requiresResync).toBe(true);
    expect(gap.reason).toBe('SEQUENCE_GAP');

    const reboot = applyWsEnvelope({
      version: 1,
      type: 'heartbeat',
      topic: 'system.health',
      sequence: 1,
      bootId: 'boot-B',
      timestamp: null,
      uptimeMs: 50,
      data: {},
    });
    expect(reboot.requiresResync).toBe(true);
    expect(reboot.reason).toBe('BOOT_ID_CHANGED');

    const cfg = applyWsEnvelope({
      version: 1,
      type: 'event',
      topic: 'configuration.changed',
      sequence: 2,
      bootId: 'boot-B',
      timestamp: null,
      uptimeMs: 60,
      data: {},
    });
    expect(cfg.requiresResync).toBe(true);
    expect(cfg.reason).toBe('CONFIG_CHANGED');
  });

  it('detects stale telemetry after STALE_THRESHOLD_MS and renders accessible ConnectionIndicator', () => {
    const t0 = 1_000_000;
    markDataFresh(t0);
    expect(isDataStale.value).toBe(false);

    clockTickMs.value = t0 + STALE_THRESHOLD_MS + 1000;
    expect(isDataStale.value).toBe(true);

    render(<ConnectionIndicator status="STALE_DATA" ageMs={18000} />);
    expect(screen.getByText(/Stale/i)).toBeTruthy();
  });

  it('merges compact ESP32 WebSocket frames without losing sourceClassification or crashing SourceIndicator', () => {
    applyWsEnvelope({
      version: 1,
      type: 'telemetry',
      topic: 'sensor.measurement',
      sequence: 1,
      bootId: 'boot-881',
      timestamp: 1796463148,
      uptimeMs: 275000,
      data: {
        sensorType: 'FLOAT_SWITCH',
        valid: false,
        waterLevelPct: null,
        highLevelActive: false,
      },
    });
    expect(sensorStatus.value?.primarySensor).toBe('FLOAT_SWITCH');
    expect(sensorStatus.value?.sourceClassification).toBe('UNKNOWN');

    applyWsEnvelope({
      version: 1,
      type: 'telemetry',
      topic: 'pump.status',
      sequence: 2,
      bootId: 'boot-881',
      timestamp: 1796463149,
      uptimeMs: 276000,
      data: {
        state: 'DISABLED',
        commandedRelayState: 'OFF',
        verifiedPumpState: 'UNKNOWN',
        runtimeSec: 0,
      },
    });
    expect(pumpStatus.value?.pumpState).toBe('DISABLED');
    expect(pumpStatus.value?.verifiedPhysicalPumpState).toBe('UNKNOWN');

    render(<SourceIndicator source={sensorStatus.value!.sourceClassification} ageMs={0} />);
    expect(screen.getByText(/Unknown/i)).toBeTruthy();
  });
});

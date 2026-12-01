import type { JSX } from 'preact';
import { useCallback, useEffect, useState } from 'preact/hooks';
import { CheckCircle2, Play, RotateCcw, Sliders } from 'lucide-preact';
import {
  Alert,
  Button,
  Card,
  ConfirmationDialog,
  Input,
  PageHeader,
  Select,
  StatusIndicator,
} from '../components/ui';
import { CalibrationPreviewChart } from '../components/charts/AnalyticsCharts';
import {
  cancelCalibrationSession,
  commitCalibrationSession,
  fetchCalibrationPreview,
  fetchCalibrationSensor,
  recordCalibrationSample,
  startCalibrationSession,
} from '../services/settingsService';
import { isApiClientError } from '../services/apiClient';
import { hasPermission } from '../stores/authStore';
import { pumpStatus, sensorStatus } from '../stores/telemetryStore';
import { pushToast } from '../stores/toastStore';
import type { SensorType } from '../types/api';
import type { CalibrationPreviewData, CalibrationSensorSummary } from '../types/telemetry';
import { navigate } from '../app/router';

export function CalibrationWizardsPage(): JSX.Element {
  const canCalibrate = hasPermission('SENSOR_CALIBRATE');
  const isPumpRunning = pumpStatus.value?.pumpState === 'RUNNING';
  const liveSensor = sensorStatus.value;

  const [selectedSensor, setSelectedSensor] = useState<SensorType>(
    liveSensor?.primarySensor && liveSensor.primarySensor !== 'NONE'
      ? liveSensor.primarySensor
      : 'PRESSURE_HX710',
  );
  const [sensorSummary, setSensorSummary] = useState<CalibrationSensorSummary | null>(null);
  const [preview, setPreview] = useState<CalibrationPreviewData | null>(null);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [confirmCommit, setConfirmCommit] = useState(false);

  // Sample capture fields (validated strictly by firmware)
  const [rawInput, setRawInput] = useState('100000');
  const [refInput, setRefInput] = useState('0.0');
  const [spreadInput, setSpreadInput] = useState('40');

  const refreshState = useCallback(async (sensor: SensorType) => {
    try {
      const [sum, prev] = await Promise.all([
        fetchCalibrationSensor(sensor),
        fetchCalibrationPreview(),
      ]);
      setSensorSummary(sum);
      setPreview(prev);
    } catch {
      // ignore if offline
    }
  }, []);

  useEffect(() => {
    void refreshState(selectedSensor);
  }, [refreshState, selectedSensor]);

  const handleStart = async (): Promise<void> => {
    setBusy(true);
    setError(null);
    try {
      const started = await startCalibrationSession(selectedSensor);
      pushToast(
        `Calibration Session #${started.sessionId} Started`,
        'info',
        `Timeout: ${started.timeoutSec}s. Previous valid calibration remains protected until commit.`,
      );
      await refreshState(selectedSensor);
    } catch (err) {
      setError(isApiClientError(err) ? err.appError.userMessage : 'Unable to start calibration session.');
    } finally {
      setBusy(false);
    }
  };

  const handleRecordSample = async (e: Event): Promise<void> => {
    e.preventDefault();
    setBusy(true);
    setError(null);
    const rawValue = Number.parseFloat(rawInput);
    const referenceValue = Number.parseFloat(refInput);
    const sampleSpread = spreadInput.trim() ? Number.parseFloat(spreadInput) : undefined;
    if (!Number.isFinite(rawValue) || !Number.isFinite(referenceValue) || referenceValue < 0) {
      setError('Enter a finite raw sensor reading and non-negative reference depth/level.');
      setBusy(false);
      return;
    }
    try {
      const res = await recordCalibrationSample({ rawValue, referenceValue, sampleSpread });
      pushToast(
        `Sample #${res.samplesCollected} Recorded`,
        'success',
        'Firmware validated sample stability and stored it in the active calibration session.',
      );
      await refreshState(selectedSensor);
      // Pre-increment suggestion for next sample
      if (selectedSensor === 'PRESSURE_HX710') {
        setRawInput(String(Math.round(rawValue + 150000)));
        setRefInput(String(+(referenceValue + 2.0).toFixed(2)));
      } else {
        setRawInput(String(Math.round(rawValue + 250)));
        setRefInput(String(Math.min(100, +(referenceValue + 25).toFixed(1))));
      }
    } catch (err) {
      setError(isApiClientError(err) ? err.appError.userMessage : 'Calibration sample rejected by firmware.');
    } finally {
      setBusy(false);
    }
  };

  const handleCommit = async (): Promise<void> => {
    setBusy(true);
    setError(null);
    try {
      const res = await commitCalibrationSession();
      setConfirmCommit(false);
      pushToast(
        'Calibration Committed',
        'success',
        `${res.sensorType} calibration persisted on ESP32. Pump remains OFF (zero auto-restart).`,
      );
      await refreshState(selectedSensor);
    } catch (err) {
      setError(isApiClientError(err) ? err.appError.userMessage : 'Commit failed; previous calibration preserved.');
    } finally {
      setBusy(false);
    }
  };

  const handleCancel = async (): Promise<void> => {
    setBusy(true);
    setError(null);
    try {
      await cancelCalibrationSession();
      pushToast(
        'Calibration Cancelled',
        'info',
        'Active session discarded safely. Previous valid calibration remains intact.',
      );
      await refreshState(selectedSensor);
    } catch (err) {
      setError(isApiClientError(err) ? err.appError.userMessage : 'Cancel failed.');
    } finally {
      setBusy(false);
    }
  };

  const unitLabel = selectedSensor === 'PRESSURE_HX710' ? 'm' : '%';

  return (
    <div class="space-y-6">
      <PageHeader
        title="Guided Sensor Calibration Wizards"
        description="Firmware-authoritative calibration for Float Switch, Resistive Reed Ladder, and HX710B Pressure sensors."
        actions={
          <Button variant="secondary" size="sm" onClick={() => navigate('/settings')}>
            Back to Settings
          </Button>
        }
      />

      {!canCalibrate && (
        <Alert variant="warning" title="Technician or Administrator Role Required">
          Your role can view current calibration revisions, but starting or committing calibration requires SENSOR_CALIBRATE permission.
        </Alert>
      )}

      {isPumpRunning && (
        <Alert variant="danger" title="Pump Currently Running — Calibration Blocked">
          Stop the pump before starting a calibration session. TankView firmware blocks calibration start while the pump is running to avoid turbulent readings and safety interference.
        </Alert>
      )}

      {error && <Alert variant="danger" title="Firmware Calibration Validation">{error}</Alert>}

      <div class="grid grid-cols-1 lg:grid-cols-3 gap-4">
        <Card
          title="1. Select Sensor Wizard"
          subtitle="All calibration math and curve checks execute exclusively in ESP32 firmware."
        >
          <div class="space-y-4">
            <Select
              label="Target Sensor"
              value={selectedSensor}
              disabled={Boolean(preview?.sessionActive)}
              onChange={(v) => {
                const s = v as SensorType;
                setSelectedSensor(s);
                setRawInput(s === 'PRESSURE_HX710' ? '100000' : '120');
                setRefInput('0.0');
                setSpreadInput(s === 'PRESSURE_HX710' ? '40' : '5');
              }}
              options={[
                { value: 'FLOAT_SWITCH', label: 'Float Switch Setup Wizard (Binary)' },
                { value: 'RESISTIVE_REED', label: 'Resistive Reed Multi-Point Wizard' },
                { value: 'PRESSURE_HX710', label: 'HX710B Hydrostatic Pressure Wizard' },
              ]}
            />

            {sensorSummary && (
              <div class="p-3 rounded-lg border text-xs space-y-1.5" style={{ borderColor: 'var(--tv-border)', backgroundColor: 'var(--tv-surface-subtle)' }}>
                <div class="flex items-center justify-between">
                  <span style={{ color: 'var(--tv-text-muted)' }}>Persisted Revision</span>
                  <span class="font-semibold">Rev #{sensorSummary.calibrationRevision}</span>
                </div>
                <div class="flex items-center justify-between">
                  <span style={{ color: 'var(--tv-text-muted)' }}>Status</span>
                  <StatusIndicator
                    tone={sensorSummary.persisted ? 'success' : 'warning'}
                    label={sensorSummary.persisted ? 'Valid Stored' : 'Uncalibrated'}
                  />
                </div>
                {sensorSummary.stepCount !== undefined && (
                  <div class="flex items-center justify-between">
                    <span style={{ color: 'var(--tv-text-muted)' }}>Configured Reed Steps</span>
                    <span class="font-semibold">{sensorSummary.stepCount}</span>
                  </div>
                )}
              </div>
            )}

            <div class="flex flex-wrap gap-2">
              {!preview?.sessionActive ? (
                <Button
                  variant="primary"
                  size="sm"
                  disabled={!canCalibrate || isPumpRunning}
                  loading={busy}
                  onClick={() => void handleStart()}
                >
                  <Play size={15} />
                  Start Calibration Session
                </Button>
              ) : (
                <Button variant="secondary" size="sm" loading={busy} onClick={() => void handleCancel()}>
                  <RotateCcw size={15} />
                  Cancel Session (Keep Prior)
                </Button>
              )}
            </div>
          </div>
        </Card>

        <Card
          title="2. Capture Reference Samples"
          subtitle={
            selectedSensor === 'FLOAT_SWITCH'
              ? 'Verify float switch wiring polarity (NO/NC) and physical trigger action — no percentage table required.'
              : selectedSensor === 'PRESSURE_HX710'
                ? 'Capture 2 distinct ascending reference depths (e.g., 0.0 m empty and known filled depth in meters).'
                : 'Capture ordered step readings from lowest to highest reed resistance/ADC steps.'
          }
          headerRight={
            <StatusIndicator
              tone={preview?.sessionActive ? 'info' : 'neutral'}
              label={preview?.sessionActive ? `Session #${preview.sessionId}` : 'Idle'}
            />
          }
        >
          {!preview?.sessionActive ? (
            <p class="text-sm" style={{ color: 'var(--tv-text-muted)' }}>
              Start a calibration session first to capture stability-verified reference points.
            </p>
          ) : selectedSensor === 'FLOAT_SWITCH' ? (
            <div class="space-y-3 text-sm">
              <Alert variant="info" title="Float Switch Verification">
                Confirm the mechanical float switch toggles cleanly between <strong>BELOW_THRESHOLD</strong> and{' '}
                <strong>THRESHOLD_REACHED</strong> without erratic chatter. Current live state:{' '}
                <strong>{liveSensor?.floatSwitchState ?? 'UNKNOWN'}</strong>.
              </Alert>
              <p class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>
                Float switches never fabricate continuous tank percentages or liter volumes. Proceed to Step 3 to commit verification.
              </p>
            </div>
          ) : (
            <form onSubmit={(e) => void handleRecordSample(e)} class="space-y-3">
              <Input
                label={selectedSensor === 'PRESSURE_HX710' ? 'Raw HX710B ADC Count' : 'Raw Reed ADC / Resistance Value'}
                type="number"
                value={rawInput}
                onInput={setRawInput}
                required
              />
              <Input
                label={selectedSensor === 'PRESSURE_HX710' ? 'Reference Water Depth (meters)' : 'Reference Level (%)'}
                type="number"
                value={refInput}
                onInput={setRefInput}
                required
              />
              <Input
                label="Measured Reading Spread (Stability Check)"
                type="number"
                value={spreadInput}
                onInput={setSpreadInput}
                helperText={
                  selectedSensor === 'PRESSURE_HX710'
                    ? 'Firmware rejects unstable samples with spread > 5000 counts.'
                    : 'Firmware rejects unstable samples with spread > 50 units.'
                }
              />
              <Button type="submit" variant="primary" size="sm" loading={busy} disabled={!canCalibrate}>
                <Sliders size={15} />
                Capture Reference Point
              </Button>
            </form>
          )}
        </Card>

        <Card
          title="3. Firmware Validation & Commit"
          subtitle="Review firmware-computed span and curve before committing."
          headerRight={
            preview?.sessionActive && (
              <StatusIndicator
                tone={preview.previewValid ? 'success' : 'warning'}
                label={preview.previewValid ? 'Ready to Commit' : 'Incomplete'}
              />
            )
          }
        >
          <div class="space-y-3">
            <p class="text-xs" style={{ color: 'var(--tv-text-secondary)' }}>
              {preview?.validationMessage ?? 'No active calibration session.'}
            </p>

            {preview?.sessionActive && selectedSensor !== 'FLOAT_SWITCH' && (
              <>
                <CalibrationPreviewChart points={preview.points} unitLabel={unitLabel} />
                {preview.points.length > 0 && (
                  <ul class="text-xs space-y-1">
                    {preview.points.map((p) => (
                      <li key={p.index} class="flex justify-between font-mono">
                        <span>Point #{p.index + 1}</span>
                        <span>
                          Raw {p.rawValue} -&gt; {p.referenceValue} {unitLabel}
                        </span>
                      </li>
                    ))}
                  </ul>
                )}
                {preview.countsPerUnit !== null && (
                  <p class="text-xs font-medium" style={{ color: 'var(--tv-text)' }}>
                    Computed Sensitivity: {preview.countsPerUnit} counts/{unitLabel}
                  </p>
                )}
              </>
            )}

            {preview?.sessionActive && (
              <div class="pt-2 flex flex-wrap gap-2">
                <Button
                  variant="primary"
                  size="sm"
                  disabled={!canCalibrate || !preview.previewValid}
                  loading={busy}
                  onClick={() => setConfirmCommit(true)}
                >
                  <CheckCircle2 size={15} />
                  Commit Calibration
                </Button>
                <Button variant="secondary" size="sm" loading={busy} onClick={() => void handleCancel()}>
                  Discard
                </Button>
              </div>
            )}
          </div>
        </Card>
      </div>

      <ConfirmationDialog
        open={confirmCommit}
        title={`Commit ${selectedSensor} Calibration?`}
        message="This persists the validated calibration table to ESP32 storage and increments calibrationRevision. The pump will remain OFF and will not restart automatically."
        confirmLabel="Confirm & Persist Calibration"
        loading={busy}
        onCancel={() => setConfirmCommit(false)}
        onConfirm={() => void handleCommit()}
      />
    </div>
  );
}

import type { JSX } from 'preact';
import { useState } from 'preact/hooks';
import { CheckCircle2, ChevronLeft, ChevronRight, Wifi } from 'lucide-preact';
import { navigate } from '../app/router';
import { Alert, Button, Card, Input, PageHeader, PasswordInput, Select, StatusIndicator } from '../components/ui';
import { changeOwnPassword } from '../services/authService';
import {
  patchDeviceConfig,
  patchPumpConfig,
  updateNetworkMode,
  updateSensorSelection,
} from '../services/settingsService';
import { hydrateDashboardTelemetry } from '../services/telemetryService';
import { authStatus } from '../stores/authStore';
import { configRevision } from '../stores/deviceStore';
import { pushToast } from '../stores/toastStore';
import type { SensorType } from '../types/api';
import type { TankGeometryType } from '../types/telemetry';

const STEPS = [
  'Administrator Password',
  'Water Level Sensor',
  'Tank Size',
  'Sensor Verification',
  'Pumping Limits',
  'Optional Home Wi-Fi',
] as const;

export function SetupWizardPage(): JSX.Element {
  const factoryPwActive = Boolean(authStatus.value?.factoryDefaultActive);
  const [step, setStep] = useState(factoryPwActive ? 0 : 1);
  const [saving, setSaving] = useState(false);
  const [error, setError] = useState<string | null>(null);

  // Step 1: Password
  const [curPw, setCurPw] = useState('');
  const [newPw, setNewPw] = useState('');
  const [confirmPw, setConfirmPw] = useState('');
  const [pwDone, setPwDone] = useState(!factoryPwActive);

  // Step 2: Sensor
  const [sensor, setSensor] = useState<SensorType>('FLOAT_SWITCH');

  // Step 3: Tank
  const [geometry, setGeometry] = useState<TankGeometryType>('VERTICAL_CYLINDER');
  const [heightM, setHeightM] = useState('2.0');
  const [capacityL, setCapacityL] = useState('2000');

  // Step 4: Verification / Calibration
  const [verifiedInstall, setVerifiedInstall] = useState(false);

  // Step 5: Pump
  const [startPct, setStartPct] = useState('30');
  const [stopPct, setStopPct] = useState('90');
  const [maxRunMin, setMaxRunMin] = useState('30');

  // Step 6: Optional Wi-Fi
  const [wifiSsid, setWifiSsid] = useState('');
  const [wifiPass, setWifiPass] = useState('');

  const handleNext = async () => {
    setError(null);
    setSaving(true);
    try {
      if (step === 0 && !pwDone) {
        if (!curPw || newPw.length < 8 || newPw !== confirmPw) {
          setError('Enter the current password and a matching new password of at least 8 characters.');
          setSaving(false);
          return;
        }
        const res = await changeOwnPassword(curPw, newPw);
        if (!res.ok) {
          setError(res.error ?? 'Could not update password.');
          setSaving(false);
          return;
        }
        setPwDone(true);
      } else if (step === 1) {
        await updateSensorSelection({
          primarySensor: sensor,
          secondarySensor: 'NONE',
          configurationRevision: configRevision.value ?? undefined,
        });
      } else if (step === 2) {
        const h = Number(heightM);
        const cap = Number(capacityL);
        if (!Number.isFinite(h) || h <= 0 || !Number.isFinite(cap) || cap <= 0) {
          setError('Enter positive values for tank height and capacity.');
          setSaving(false);
          return;
        }
        await patchDeviceConfig({
          tank: { geometry, heightMeters: h, capacityLiters: cap },
          configurationRevision: configRevision.value ?? undefined,
        });
      } else if (step === 3) {
        if (!verifiedInstall) {
          setError('Please confirm that your water level sensor is properly installed before continuing.');
          setSaving(false);
          return;
        }
        await patchDeviceConfig({
          installationVerified: true,
          configurationRevision: configRevision.value ?? undefined,
        });
      } else if (step === 4) {
        const maxSec = Math.max(60, Math.min(7200, Math.round(Number(maxRunMin) * 60)));
        const payload: Record<string, unknown> = {
          maxContinuousRuntimeSec: maxSec,
          configurationRevision: configRevision.value ?? undefined,
        };
        if (sensor !== 'FLOAT_SWITCH') {
          payload.autoStartThresholdPct = Number(startPct);
          payload.autoStopThresholdPct = Number(stopPct);
        }
        await patchPumpConfig(payload);
      } else if (step === 5) {
        if (wifiSsid.trim()) {
          await updateNetworkMode({
            mode: 'STA',
            staSsid: wifiSsid.trim(),
            staPassword: wifiPass,
          });
        }
        await hydrateDashboardTelemetry(false);
        pushToast('Setup complete', 'success', 'TankView is ready for domestic operation.');
        navigate('/overview');
        return;
      }
      setStep((s) => Math.min(STEPS.length - 1, s + 1));
    } catch {
      setError('Could not save this step. Check your connection to TankView and try again.');
    } finally {
      setSaving(false);
    }
  };

  return (
    <div class="space-y-5 max-w-2xl mx-auto">
      <PageHeader
        title="Guided Initial Setup"
        description="A quick 6-step setup. No external router or internet connection is required."
        badge={<StatusIndicator tone="info" label={`Step ${step + 1} of ${STEPS.length}`} />}
        actions={
          <Button variant="secondary" size="sm" onClick={() => navigate('/overview')}>
            Exit to Home
          </Button>
        }
      />

      {/* Step progress strip */}
      <div class="grid grid-cols-6 gap-1.5" aria-label="Setup progress">
        {STEPS.map((label, idx) => (
          <div
            key={label}
            title={label}
            class="h-1.5 rounded-full transition-colors"
            style={{
              backgroundColor: idx <= step ? 'var(--tv-primary)' : 'var(--tv-border)',
            }}
          />
        ))}
      </div>

      {error && (
        <Alert variant="danger" title="Check this step">
          {error}
        </Alert>
      )}

      <Card title={`${step + 1}. ${STEPS[step]}`}>
        <div class="space-y-4">
          {step === 0 && (
            pwDone ? (
              <Alert variant="success" title="Personal password already set">
                Your administrator password has already been customized. Continue to choose your water sensor.
              </Alert>
            ) : (
              <div class="space-y-3">
                <p class="text-sm" style={{ color: 'var(--tv-text-secondary)' }}>
                  Replace the factory temporary password with a personal password (at least 8 characters).
                </p>
                <PasswordInput label="Current Password" value={curPw} onInput={setCurPw} />
                <PasswordInput label="New Password" value={newPw} onInput={setNewPw} />
                <PasswordInput label="Confirm New Password" value={confirmPw} onInput={setConfirmPw} />
              </div>
            )
          )}

          {step === 1 && (
            <div class="space-y-3">
              <p class="text-sm" style={{ color: 'var(--tv-text-secondary)' }}>
                Select the water level sensor connected to your tank. Float switch is the factory default.
              </p>
              <Select
                label="Water Level Sensor"
                value={sensor}
                onChange={(v) => setSensor(v as SensorType)}
                options={[
                  { value: 'FLOAT_SWITCH', label: 'Float Switch (Default)' },
                  { value: 'RESISTIVE_REED', label: 'Multi-Step Reed Switch' },
                  { value: 'PRESSURE_HX710', label: 'Pressure Sensor (HX710)' },
                ]}
              />
            </div>
          )}

          {step === 2 && (
            <div class="space-y-3">
              <p class="text-sm" style={{ color: 'var(--tv-text-secondary)' }}>
                Enter your tank dimensions so TankView can estimate water volume accurately.
              </p>
              <Select
                label="Tank Shape"
                value={geometry}
                onChange={(v) => setGeometry(v as TankGeometryType)}
                options={[
                  { value: 'VERTICAL_CYLINDER', label: 'Vertical Cylinder (Standard Overhead Tank)' },
                  { value: 'RECTANGULAR', label: 'Rectangular / Box Tank' },
                  { value: 'HORIZONTAL_CYLINDER', label: 'Horizontal Cylinder' },
                ]}
              />
              <div class="grid grid-cols-1 sm:grid-cols-2 gap-3">
                <Input label="Tank Height (meters)" type="number" value={heightM} onInput={setHeightM} />
                <Input label="Tank Capacity (liters)" type="number" value={capacityL} onInput={setCapacityL} />
              </div>
            </div>
          )}

          {step === 3 && (
            <div class="space-y-3">
              <p class="text-sm" style={{ color: 'var(--tv-text-secondary)' }}>
                Automatic pumping stays safely disabled until sensor installation is confirmed.
              </p>
              {sensor !== 'FLOAT_SWITCH' && (
                <Alert variant="info" title="Calibration recommended">
                  After finishing this wizard, open <strong>Settings &rarr; Advanced &rarr; Sensor Calibration</strong> to calibrate your {sensor === 'PRESSURE_HX710' ? 'pressure' : 'reed'} sensor.
                </Alert>
              )}
              <label class="flex items-start gap-2.5 text-sm cursor-pointer">
                <input
                  type="checkbox"
                  checked={verifiedInstall}
                  onChange={(e) => setVerifiedInstall((e.target as HTMLInputElement).checked)}
                  class="mt-1"
                />
                <span>
                  I confirm the selected water level sensor is physically installed in the tank and wired securely to TankView.
                </span>
              </label>
            </div>
          )}

          {step === 4 && (
            <div class="space-y-3">
              <p class="text-sm" style={{ color: 'var(--tv-text-secondary)' }}>
                Set safe pumping limits. Maximum pump runtime protects your motor automatically.
              </p>
              {sensor !== 'FLOAT_SWITCH' && (
                <div class="grid grid-cols-1 sm:grid-cols-2 gap-3">
                  <Input label="Auto Start Level (%)" type="number" value={startPct} onInput={setStartPct} />
                  <Input label="Auto Stop Level (%)" type="number" value={stopPct} onInput={setStopPct} />
                </div>
              )}
              <Input
                label="Maximum Pump Runtime (minutes)"
                type="number"
                value={maxRunMin}
                onInput={setMaxRunMin}
              />
            </div>
          )}

          {step === 5 && (
            <div class="space-y-3">
              <div class="flex items-center gap-2 text-sm" style={{ color: 'var(--tv-text-secondary)' }}>
                <Wifi size={16} aria-hidden="true" />
                <span>
                  Optional: connect TankView to your home router, or leave blank to keep using TankView&apos;s Direct Wi-Fi hotspot.
                </span>
              </div>
              <Input
                label="Home Wi-Fi Network Name (Optional)"
                value={wifiSsid}
                onInput={setWifiSsid}
                placeholder="Leave blank to keep Direct Wi-Fi"
              />
              <PasswordInput
                label="Home Wi-Fi Password (Optional)"
                value={wifiPass}
                onInput={setWifiPass}
              />
            </div>
          )}

          <div class="pt-3 border-t flex items-center justify-between gap-2" style={{ borderColor: 'var(--tv-border)' }}>
            <Button
              variant="secondary"
              disabled={step === 0 || saving}
              onClick={() => setStep((s) => Math.max(0, s - 1))}
            >
              <ChevronLeft size={15} aria-hidden="true" />
              Back
            </Button>
            <Button variant="primary" loading={saving} onClick={() => void handleNext()}>
              {step === STEPS.length - 1 ? (
                <>
                  <CheckCircle2 size={15} aria-hidden="true" />
                  {wifiSsid.trim() ? 'Save & Finish' : 'Finish (Keep Direct Wi-Fi)'}
                </>
              ) : (
                <>
                  Continue
                  <ChevronRight size={15} aria-hidden="true" />
                </>
              )}
            </Button>
          </div>
        </div>
      </Card>
    </div>
  );
}

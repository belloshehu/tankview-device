import type { JSX } from 'preact';
import { useCallback, useEffect, useState } from 'preact/hooks';
import {
  Activity,
  Cpu,
  Database,
  Gauge,
  KeyRound,
  LogOut,
  Monitor,
  ShieldAlert,
  ShieldCheck,
  Sliders,
  Wand2,
  Wifi,
  Wrench,
} from 'lucide-preact';
import { navigate } from '../app/router';
import {
  Alert,
  Button,
  Card,
  LoadingSpinner,
  PageHeader,
  PasswordInput,
  Select,
  StatusIndicator,
} from '../components/ui';
import { changeOwnPassword, logoutSession } from '../services/authService';
import { fetchDisplayConfig, updateDisplayConfig } from '../services/settingsService';
import { authStatus } from '../stores/authStore';
import { configRevision, deviceCapabilities, deviceInfo } from '../stores/deviceStore';
import { pushToast } from '../stores/toastStore';
import type { DisplayConfigData } from '../types/telemetry';

// ============================================================================
// Phase 18.1 Section 7: 7 Domestic Settings Groups
// ============================================================================

export function DomesticSettingsHubPage(): JSX.Element {
  const bleSupported = Boolean(deviceCapabilities.value?.features.bleImplemented);

  const groups = [
    {
      path: '/settings/sensors',
      title: 'Water Level Sensor',
      desc: 'Choose Float switch (default), Multi-step reed switch, or Pressure sensor.',
      icon: <Gauge size={18} aria-hidden="true" />,
    },
    {
      path: '/settings/tank',
      title: 'Tank Settings',
      desc: 'Set tank height, capacity in liters, and tank shape.',
      icon: <Database size={18} aria-hidden="true" />,
    },
    {
      path: '/settings/pump',
      title: 'Pumping Settings',
      desc: 'Start/stop levels (where supported), maximum pump runtime, and sensor options.',
      icon: <Activity size={18} aria-hidden="true" />,
    },
    {
      path: '/settings/connectivity',
      title: 'Connectivity',
      desc: bleSupported
        ? 'Direct Wi-Fi, existing Wi-Fi network, Bluetooth, and network reset.'
        : 'Direct Wi-Fi, existing Wi-Fi network, and network reset.',
      icon: <Wifi size={18} aria-hidden="true" />,
    },
    {
      path: '/settings/display',
      title: 'Display',
      desc: 'Adjust screen contrast and automatic display sleep timeout.',
      icon: <Monitor size={18} aria-hidden="true" />,
    },
    {
      path: '/settings/security',
      title: 'Security',
      desc: 'Change your administrator password or sign out of this device.',
      icon: <KeyRound size={18} aria-hidden="true" />,
    },
    {
      path: '/settings/advanced',
      title: 'Advanced Settings',
      desc: 'Sensor calibration, detailed diagnostics, fault history, firmware info, OTA update, and factory reset.',
      icon: <Wrench size={18} aria-hidden="true" />,
    },
  ];

  return (
    <div class="space-y-5">
      <PageHeader
        title="Settings"
        description="Manage your sensor, tank, pumping limits, Wi-Fi, display, and security."
        badge={<StatusIndicator tone="neutral" label={`Rev #${configRevision.value ?? '—'}`} />}
        actions={
          <Button variant="primary" size="sm" onClick={() => navigate('/wizard')}>
            <Wand2 size={14} aria-hidden="true" />
            Setup Wizard
          </Button>
        }
      />

      <div class="grid grid-cols-1 md:grid-cols-2 gap-4">
        {groups.map((item) => (
          <Card
            key={item.path}
            title={item.title}
            subtitle={item.desc}
            headerRight={<span style={{ color: 'var(--tv-primary)' }}>{item.icon}</span>}
          >
            <Button variant="secondary" size="sm" onClick={() => navigate(item.path)}>
              Open
            </Button>
          </Card>
        ))}
      </div>
    </div>
  );
}

// ============================================================================
// Display Settings (Contrast + Sleep Timeout)
// ============================================================================

export function DisplaySettingsPage(): JSX.Element {
  const [cfg, setCfg] = useState<DisplayConfigData | null>(null);
  const [contrast, setContrast] = useState(200);
  const [timeoutSec, setTimeoutSec] = useState('0');
  const [loading, setLoading] = useState(true);
  const [saving, setSaving] = useState(false);
  const [error, setError] = useState<string | null>(null);

  const load = useCallback(async () => {
    setLoading(true);
    setError(null);
    try {
      const data = await fetchDisplayConfig();
      setCfg(data);
      setContrast(data.contrast);
      setTimeoutSec(String(data.sleepTimeoutSec));
    } catch {
      setError('Could not load display settings.');
    } finally {
      setLoading(false);
    }
  }, []);

  useEffect(() => {
    void load();
  }, [load]);

  const handleSave = async () => {
    setSaving(true);
    setError(null);
    try {
      const updated = await updateDisplayConfig({
        contrast,
        sleepTimeoutSec: Number(timeoutSec),
      });
      setCfg(updated);
      pushToast('Display settings saved', 'success', `Contrast ${updated.contrast}, timeout ${updated.sleepTimeoutSec === 0 ? 'Always On' : `${updated.sleepTimeoutSec}s`}.`);
    } catch {
      setError('Failed to save display settings.');
    } finally {
      setSaving(false);
    }
  };

  return (
    <div class="space-y-5">
      <PageHeader
        title="Display Settings"
        description="Adjust the built-in LCD contrast and screen timeout."
        actions={
          <Button variant="secondary" size="sm" onClick={() => navigate('/settings')}>
            &larr; Settings
          </Button>
        }
      />

      {error && (
        <Alert variant="danger" title="Display settings error">
          {error}
        </Alert>
      )}

      <Card title="LCD Screen">
        {loading ? (
          <LoadingSpinner label="Loading display settings..." />
        ) : (
          <div class="space-y-5 max-w-md">
            <div>
              <div class="flex items-center justify-between text-sm mb-1.5">
                <label for="tv-contrast-range" class="font-medium">
                  Screen Contrast
                </label>
                <span class="font-mono text-xs px-2 py-0.5 rounded" style={{ backgroundColor: 'var(--tv-surface-subtle)' }}>
                  {contrast}
                </span>
              </div>
              <input
                id="tv-contrast-range"
                type="range"
                min={cfg?.minContrast ?? 150}
                max={cfg?.maxContrast ?? 235}
                step={5}
                value={contrast}
                onInput={(e) => setContrast(Number((e.target as HTMLInputElement).value))}
                class="w-full"
              />
              <div class="flex justify-between text-[11px] mt-1" style={{ color: 'var(--tv-text-muted)' }}>
                <span>Lighter ({cfg?.minContrast ?? 150})</span>
                <span>Default ({cfg?.defaultContrast ?? 200})</span>
                <span>Darker ({cfg?.maxContrast ?? 235})</span>
              </div>
            </div>

            <Select
              label="Display Timeout"
              value={timeoutSec}
              onChange={setTimeoutSec}
              options={[
                { value: '0', label: 'Always On' },
                { value: '30', label: '30 seconds' },
                { value: '60', label: '1 minute' },
                { value: '300', label: '5 minutes' },
              ]}
            />

            <div class="flex items-center gap-2 pt-2">
              <Button variant="primary" loading={saving} onClick={() => void handleSave()}>
                Save Display Settings
              </Button>
              <Button
                variant="secondary"
                disabled={saving}
                onClick={() => {
                  setContrast(cfg?.defaultContrast ?? 200);
                  setTimeoutSec('0');
                }}
              >
                Restore Default
              </Button>
            </div>
          </div>
        )}
      </Card>
    </div>
  );
}

// ============================================================================
// Security Settings (Change Administrator Password + Logout)
// ============================================================================

export function SecuritySettingsPage(): JSX.Element {
  const minLen = authStatus.value?.minPasswordLength ?? 8;
  const [currentPw, setCurrentPw] = useState('');
  const [newPw, setNewPw] = useState('');
  const [confirmPw, setConfirmPw] = useState('');
  const [submitted, setSubmitted] = useState(false);
  const [saving, setSaving] = useState(false);
  const [err, setErr] = useState<string | null>(null);
  const [okMsg, setOkMsg] = useState<string | null>(null);

  const curErr = !currentPw ? 'Enter your current password.' : null;
  const newErr =
    newPw.length < minLen
      ? `Use at least ${minLen} characters.`
      : newPw.toLowerCase().includes('admin')
        ? 'Avoid including "admin" in your password.'
        : null;
  const confirmErr = confirmPw !== newPw ? 'New passwords do not match.' : null;

  const handleChange = async (e: JSX.TargetedEvent<HTMLFormElement>) => {
    e.preventDefault();
    setSubmitted(true);
    setErr(null);
    setOkMsg(null);
    if (curErr || newErr || confirmErr) return;

    setSaving(true);
    const res = await changeOwnPassword(currentPw, newPw);
    setSaving(false);
    if (res.ok) {
      setCurrentPw('');
      setNewPw('');
      setConfirmPw('');
      setSubmitted(false);
      setOkMsg('Administrator password updated.');
    } else {
      setErr(res.error ?? 'Failed to change password.');
    }
  };

  return (
    <div class="space-y-5">
      <PageHeader
        title="Security"
        description="Manage your TankView administrator password and current session."
        actions={
          <Button variant="secondary" size="sm" onClick={() => navigate('/settings')}>
            &larr; Settings
          </Button>
        }
      />

      <div class="grid grid-cols-1 lg:grid-cols-2 gap-5">
        <Card title="Change Administrator Password">
          <div class="space-y-4">
            {okMsg && (
              <Alert variant="success" title="Saved">
                {okMsg}
              </Alert>
            )}
            {err && (
              <Alert variant="danger" title="Password not changed">
                {err}
              </Alert>
            )}
            <form onSubmit={(e) => void handleChange(e)} noValidate class="space-y-3.5">
              <PasswordInput
                label="Current Password"
                name="currentPassword"
                value={currentPw}
                onInput={setCurrentPw}
                autoComplete="current-password"
                required
                disabled={saving}
                error={curErr}
                forceShowError={submitted}
              />
              <PasswordInput
                label={`New Password (min ${minLen} characters)`}
                name="newPassword"
                value={newPw}
                onInput={setNewPw}
                autoComplete="new-password"
                required
                disabled={saving}
                error={newErr}
                forceShowError={submitted}
              />
              <PasswordInput
                label="Confirm New Password"
                name="confirmPassword"
                value={confirmPw}
                onInput={setConfirmPw}
                autoComplete="new-password"
                required
                disabled={saving}
                error={confirmErr}
                forceShowError={submitted}
              />
              <Button type="submit" variant="primary" loading={saving}>
                Update Password
              </Button>
            </form>
          </div>
        </Card>

        <Card title="Administrator Session">
          <div class="space-y-3 text-sm" style={{ color: 'var(--tv-text-secondary)' }}>
            <p>
              Signing out locks pump controls and settings on this browser while keeping the public Home screen readable.
            </p>
            <div>
              <Button variant="danger" onClick={() => void logoutSession()}>
                <LogOut size={15} aria-hidden="true" />
                Sign Out
              </Button>
            </div>
          </div>
        </Card>
      </div>
    </div>
  );
}

// ============================================================================
// Advanced Settings Hub (Calibration, Diagnostics, Fault History, Maintenance, Firmware/OTA, Factory Reset)
// ============================================================================

export function AdvancedSettingsPage(): JSX.Element {
  const info = deviceInfo.value;
  const otaSupported = Boolean(deviceCapabilities.value?.features.otaImplemented);

  const items = [
    {
      path: '/settings/calibration',
      title: 'Sensor Calibration',
      desc: 'Calibrate multi-step reed or pressure sensors and verify float installation.',
      icon: <Sliders size={18} aria-hidden="true" />,
    },
    {
      path: '/diagnostics',
      title: 'Detailed Diagnostics',
      desc: 'Memory, storage health, task status, and controller diagnostics.',
      icon: <Cpu size={18} aria-hidden="true" />,
    },
    {
      path: '/safety',
      title: 'Fault History & Safety',
      desc: 'Technical fault codes, safety interlock state, and fault acknowledgement.',
      icon: <ShieldAlert size={18} aria-hidden="true" />,
    },
    {
      path: '/settings/firmware',
      title: otaSupported ? 'Firmware Update & Factory Reset' : 'Firmware Info & Factory Reset',
      desc: `Version ${info?.firmwareVersion ?? '2.0'} (${info?.hardwareRevision ?? 'ESP32'}) · Signed updates and scoped factory reset.`,
      icon: <ShieldCheck size={18} aria-hidden="true" />,
    },
  ];

  return (
    <div class="space-y-5">
      <PageHeader
        title="Advanced Settings"
        description="Calibration, technical diagnostics, fault history, firmware updates, and factory reset."
        actions={
          <Button variant="secondary" size="sm" onClick={() => navigate('/settings')}>
            &larr; Settings
          </Button>
        }
      />

      <div class="grid grid-cols-1 md:grid-cols-2 gap-4">
        {items.map((item) => (
          <Card
            key={item.path}
            title={item.title}
            subtitle={item.desc}
            headerRight={<span style={{ color: 'var(--tv-primary)' }}>{item.icon}</span>}
          >
            <Button variant="secondary" size="sm" onClick={() => navigate(item.path)}>
              Open
            </Button>
          </Card>
        ))}
      </div>

      <Card
        title="Mandatory Protection Active"
        subtitle="Built-in pump safety limits remain permanently enabled."
        headerRight={<ShieldCheck size={18} style={{ color: 'var(--tv-success)' }} aria-hidden="true" />}
      >
        <p class="text-xs" style={{ color: 'var(--tv-text-secondary)' }}>
          Maximum pump runtime limits, sensor fault shutdown, and fail-safe OFF startup cannot be disabled from settings.
        </p>
      </Card>
    </div>
  );
}

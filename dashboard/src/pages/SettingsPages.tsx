import type { JSX } from 'preact';
import { useCallback, useEffect, useState } from 'preact/hooks';
import {
  Activity,
  Database,
  Download,
  Gauge,
  HardDrive,
  Network,
  RefreshCw,
  ShieldCheck,
  Sliders,
  Trash2,
  UserPlus,
  Users,
  Wifi,
  Zap,
} from 'lucide-preact';
import {
  Alert,
  Button,
  Card,
  ConfirmationDialog,
  DataTable,
  Dialog,
  Input,
  LoadingSpinner,
  MetricCard,
  PageHeader,
  PasswordInput,
  Select,
  StatusIndicator,
  Tabs,
  type DataTableColumn,
} from '../components/ui';
import { SettingsFormShell } from '../components/forms/SettingsFormShell';
import {
  createUserAccount,
  deleteUserAccount,
  fetchDeviceConfig,
  fetchEnergyConfig,
  fetchNetworkConfig,
  fetchNetworkScanResults,
  fetchPumpConfig,
  fetchSanitizedConfigBackup,
  fetchSecurityAudit,
  fetchStorageDiagnostics,
  fetchUsers,
  patchDeviceConfig,
  patchEnergyConfig,
  patchPumpConfig,
  resetUserPassword,
  revokeUserSessions,
  triggerNetworkReconnect,
  triggerNetworkScan,
  updateNetworkMode,
  updateSensorSelection,
  updateUserAccount,
} from '../services/settingsService';
import { triggerLocalDownload } from '../services/analyticsService';
import { isApiClientError } from '../services/apiClient';
import { hasAnyPermission, hasPermission } from '../stores/authStore';
import { configRevision } from '../stores/deviceStore';
import { networkStatus, safetyCapabilities, sensorStatus } from '../stores/telemetryStore';
import { pushToast } from '../stores/toastStore';
import type { SensorType } from '../types/api';
import type { UserRole } from '../types/auth';
import type {
  ConfigBackupData,
  DeviceConfigResponse,
  EnergyConfigData,
  NetworkConfigData,
  PumpConfigResponse,
  ScannedWifiNetwork,
  SecurityAuditItem,
  SystemStorageData,
  TankGeometryType,
  UserAccountItem,
  WifiOperatingMode,
} from '../types/telemetry';
import { navigate } from '../app/router';

// ============================================================================
// 1. Settings Hub Page
// ============================================================================

export function SettingsHubPage(): JSX.Element {
  const sections = [
    {
      path: '/settings/sensors',
      title: 'Sensor Selection',
      desc: 'Choose active primary & optional secondary water-level sensor.',
      icon: <Gauge size={18} />,
      perms: ['SENSOR_CONFIGURE'] as const,
    },
    {
      path: '/settings/calibration',
      title: 'Guided Sensor Calibration',
      desc: 'Float Switch, Resistive Reed, and HX710B Pressure calibration wizards.',
      icon: <Sliders size={18} />,
      perms: ['SENSOR_CALIBRATE'] as const,
    },
    {
      path: '/settings/tank',
      title: 'Tank Geometry',
      desc: 'Tank shape, height, nominal capacity, and live non-linear depth/volume preview.',
      icon: <Database size={18} />,
      perms: ['SENSOR_CONFIGURE', 'PUMP_CONFIGURE'] as const,
    },
    {
      path: '/settings/pump',
      title: 'Pump & Safety Limits',
      desc: 'Auto thresholds, bounded runtime limits, and anti-short-cycle cooldown.',
      icon: <Activity size={18} />,
      perms: ['PUMP_CONFIGURE'] as const,
    },
    {
      path: '/settings/energy',
      title: 'Energy & Electricity Tariff',
      desc: 'Rated pump power (kW or HP + efficiency), NGN currency, and local tariff.',
      icon: <Zap size={18} />,
      perms: ['PUMP_CONFIGURE', 'STATISTICS_READ'] as const,
    },
    {
      path: '/settings/connectivity',
      title: 'Connectivity & Wi-Fi',
      desc: 'Redacted Wi-Fi config, async network scan, mDNS, NTP, and reconnect.',
      icon: <Wifi size={18} />,
      perms: ['NETWORK_CONFIGURE', 'NETWORK_READ'] as const,
    },
    {
      path: '/settings/users',
      title: 'Users & Security Audit',
      desc: 'Local RBAC accounts (max 8), password resets, session revocation, audit log.',
      icon: <Users size={18} />,
      perms: ['USER_MANAGE', 'SECURITY_AUDIT_READ'] as const,
    },
    {
      path: '/settings/storage',
      title: 'Storage & Config Backup',
      desc: 'LittleFS/NVS capacity diagnostics and sanitized export-only config backup.',
      icon: <HardDrive size={18} />,
      perms: ['SYSTEM_DIAGNOSTICS', 'SECURITY_CONFIGURE'] as const,
    },
    {
      path: '/settings/firmware',
      title: 'Firmware & Security',
      desc: 'Signed dual-slot OTA updates, rollback, security posture, and scoped factory reset.',
      icon: <ShieldCheck size={18} />,
      perms: ['SECURITY_CONFIGURE', 'FIRMWARE_UPDATE', 'SYSTEM_DIAGNOSTICS'] as const,
    },
  ];

  const visible = sections.filter((s) => hasAnyPermission(s.perms));

  return (
    <div class="space-y-6">
      <PageHeader
        title="Settings"
        badge={<StatusIndicator tone="neutral" label={`Rev #${configRevision.value ?? '—'}`} />}
      />

      <div class="grid grid-cols-1 md:grid-cols-2 xl:grid-cols-3 gap-4">
        {visible.map((item) => (
          <Card key={item.path} title={item.title} subtitle={item.desc} headerRight={<span style={{ color: 'var(--tv-primary)' }}>{item.icon}</span>}>
            <Button variant="secondary" size="sm" onClick={() => navigate(item.path)}>
              Open Section
            </Button>
          </Card>
        ))}
      </div>

      <Card title="Safety Invariants (Non-Bypassable)" subtitle="Enforced permanently in firmware regardless of settings." headerRight={<ShieldCheck size={18} style={{ color: 'var(--tv-success)' }} />}>
        <p class="text-xs" style={{ color: 'var(--tv-text-secondary)' }}>
          Hardware overflow interlocks, dry-run protection, watchdog fail-safe OFF, and maximum runtime ceilings cannot
          be weakened or bypassed via any dashboard setting.
        </p>
      </Card>
    </div>
  );
}

// ============================================================================
// 2. Sensor Selection Page
// ============================================================================

export function SensorSettingsPage(): JSX.Element {
  const canEdit = hasPermission('SENSOR_CONFIGURE');
  const [cfg, setCfg] = useState<DeviceConfigResponse | null>(null);
  const [primary, setPrimary] = useState<SensorType>('FLOAT_SWITCH');
  const [secondary, setSecondary] = useState<SensorType>('NONE');
  const [saving, setSaving] = useState(false);
  const [confirmOpen, setConfirmOpen] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [conflict, setConflict] = useState<string | null>(null);
  const [success, setSuccess] = useState<string | null>(null);

  const load = useCallback(async () => {
    setConflict(null);
    const data = await fetchDeviceConfig();
    setCfg(data);
    setPrimary(data.sensors?.primarySensor ?? 'FLOAT_SWITCH');
    setSecondary(data.sensors?.secondarySensor ?? 'NONE');
  }, []);

  useEffect(() => {
    void load();
  }, [load]);

  const dirty =
    cfg !== null &&
    (primary !== (cfg.sensors?.primarySensor ?? 'FLOAT_SWITCH') ||
      secondary !== (cfg.sensors?.secondarySensor ?? 'NONE'));

  const performSave = async (): Promise<void> => {
    setSaving(true);
    setError(null);
    setConflict(null);
    setSuccess(null);
    try {
      await updateSensorSelection({
        primarySensor: primary,
        secondarySensor: secondary === primary ? 'NONE' : secondary,
        configurationRevision: cfg?.configurationRevision,
      });
      setConfirmOpen(false);
      setSuccess(`Sensor selection updated (${primary} primary, ${secondary === primary ? 'NONE' : secondary} secondary). Pump remains OFF.`);
      await load();
    } catch (err) {
      if (isApiClientError(err) && err.appError.category === 'CONFIG_CONFLICT') {
        setConflict(err.appError.userMessage);
      } else {
        setError(isApiClientError(err) ? err.appError.userMessage : 'Sensor selection update failed.');
      }
      setConfirmOpen(false);
    } finally {
      setSaving(false);
    }
  };

  return (
    <div class="space-y-6">
      <PageHeader
        title="Sensor Selection"
        actions={<Button variant="secondary" size="sm" onClick={() => navigate('/settings')}>Back</Button>}
      />

      <SettingsFormShell
        title="Active Sensor Assignment"
        subtitle="Factory default is FLOAT_SWITCH. Switching sensors invalidates incompatible calibration/prediction assumptions and never starts the pump."
        configRevision={cfg?.configurationRevision}
        dirty={dirty}
        saving={saving}
        canEdit={canEdit}
        conflictMessage={conflict}
        errorMessage={error}
        successMessage={success}
        onReload={() => void load()}
        onReset={() => {
          setPrimary(cfg?.sensors?.primarySensor ?? 'FLOAT_SWITCH');
          setSecondary(cfg?.sensors?.secondarySensor ?? 'NONE');
        }}
        onSubmit={() => setConfirmOpen(true)}
        saveLabel="Apply Sensor Selection"
      >
        <div class="grid grid-cols-1 md:grid-cols-2 gap-4">
          <Select
            label="Primary Water-Level Sensor"
            value={primary}
            disabled={!canEdit}
            onChange={(v) => setPrimary(v as SensorType)}
            options={[
              { value: 'FLOAT_SWITCH', label: 'Float Switch (Binary — Factory Default)' },
              { value: 'RESISTIVE_REED', label: 'Resistive Reed Ladder (Discrete Multi-Step)' },
              { value: 'PRESSURE_HX710', label: 'HX710B Hydrostatic Pressure (Continuous)' },
              { value: 'NONE', label: 'None (Advisory / Service Only)' },
            ]}
          />
          <Select
            label="Optional Secondary / Failover Sensor"
            value={secondary}
            disabled={!canEdit}
            onChange={(v) => setSecondary(v as SensorType)}
            options={[
              { value: 'NONE', label: 'None' },
              { value: 'FLOAT_SWITCH', label: 'Float Switch (Failover / High-Low)' },
              { value: 'RESISTIVE_REED', label: 'Resistive Reed Ladder' },
              { value: 'PRESSURE_HX710', label: 'HX710B Pressure Sensor' },
            ]}
          />
        </div>
      </SettingsFormShell>

      <ConfirmationDialog
        open={confirmOpen}
        title="Confirm Sensor Switch?"
        message={`Switch primary sensor to ${primary}? Verify physical wiring and complete the Guided Calibration Wizard if switching to an uncalibrated sensor. The pump will NOT start automatically.`}
        confirmLabel="Confirm Sensor Switch"
        loading={saving}
        onCancel={() => setConfirmOpen(false)}
        onConfirm={() => void performSave()}
      />
    </div>
  );
}

// ============================================================================
// 3. Tank Geometry Page (with Live Non-Linear SVG Preview)
// ============================================================================

function computePreviewVolumePct(geometry: TankGeometryType, depthPct: number): number {
  const x = Math.max(0, Math.min(1, depthPct / 100));
  if (geometry !== 'HORIZONTAL_CYLINDER') return +(x * 100).toFixed(1);
  const h = 2 * x;
  const theta = Math.acos(Math.max(-1, Math.min(1, 1 - h)));
  const area = theta - (1 - h) * Math.sqrt(Math.max(0, 2 * h - h * h));
  return +((area / Math.PI) * 100).toFixed(1);
}

export function TankGeometrySettingsPage(): JSX.Element {
  const canEdit = hasAnyPermission(['SENSOR_CONFIGURE', 'PUMP_CONFIGURE']);
  const [cfg, setCfg] = useState<DeviceConfigResponse | null>(null);
  const [geometry, setGeometry] = useState<TankGeometryType>('VERTICAL_CYLINDER');
  const [heightM, setHeightM] = useState('2.0');
  const [capacityL, setCapacityL] = useState('2000');
  const [saving, setSaving] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [conflict, setConflict] = useState<string | null>(null);
  const [success, setSuccess] = useState<string | null>(null);

  const load = useCallback(async () => {
    setConflict(null);
    const data = await fetchDeviceConfig();
    setCfg(data);
    setGeometry(data.tank?.geometry ?? 'VERTICAL_CYLINDER');
    setHeightM(String(data.tank?.heightMeters ?? 2.0));
    setCapacityL(String(data.tank?.capacityLiters ?? 2000));
  }, []);

  useEffect(() => {
    void load();
  }, [load]);

  const dirty =
    cfg !== null &&
    (geometry !== (cfg.tank?.geometry ?? 'VERTICAL_CYLINDER') ||
      heightM !== String(cfg.tank?.heightMeters ?? 2.0) ||
      capacityL !== String(cfg.tank?.capacityLiters ?? 2000));

  const handleSave = async (): Promise<void> => {
    const h = Number.parseFloat(heightM);
    const c = Number.parseFloat(capacityL);
    if (!Number.isFinite(h) || h <= 0.1 || h > 25) {
      setError('Tank height must be between 0.1 m and 25 m.');
      return;
    }
    if (!Number.isFinite(c) || c < 50 || c > 500000) {
      setError('Tank nominal capacity must be between 50 L and 500,000 L.');
      return;
    }
    setSaving(true);
    setError(null);
    setConflict(null);
    setSuccess(null);
    try {
      await patchDeviceConfig({
        geometry,
        heightMeters: h,
        capacityLiters: c,
        configurationRevision: cfg?.configurationRevision,
      });
      setSuccess('Tank geometry updated on ESP32.');
      await load();
    } catch (err) {
      if (isApiClientError(err) && err.appError.category === 'CONFIG_CONFLICT') {
        setConflict(err.appError.userMessage);
      } else {
        setError(isApiClientError(err) ? err.appError.userMessage : 'Failed to update tank geometry.');
      }
    } finally {
      setSaving(false);
    }
  };

  const sampleVolAt35 = computePreviewVolumePct(geometry, 35);

  return (
    <div class="space-y-6">
      <PageHeader
        title="Tank Geometry"
        actions={<Button variant="secondary" size="sm" onClick={() => navigate('/settings')}>Back</Button>}
      />

      <div class="grid grid-cols-1 lg:grid-cols-3 gap-4">
        <div class="lg:col-span-2">
          <SettingsFormShell
            title="Tank Dimensions & Shape"
            subtitle="Authoritative volume calculations execute in ESP32 TankModel."
            configRevision={cfg?.configurationRevision}
            dirty={dirty}
            saving={saving}
            canEdit={canEdit}
            conflictMessage={conflict}
            errorMessage={error}
            successMessage={success}
            onReload={() => void load()}
            onReset={() => {
              setGeometry(cfg?.tank?.geometry ?? 'VERTICAL_CYLINDER');
              setHeightM(String(cfg?.tank?.heightMeters ?? 2.0));
              setCapacityL(String(cfg?.tank?.capacityLiters ?? 2000));
            }}
            onSubmit={() => void handleSave()}
          >
            <Select
              label="Tank Geometry Type"
              value={geometry}
              disabled={!canEdit}
              onChange={(v) => setGeometry(v as TankGeometryType)}
              options={[
                { value: 'VERTICAL_CYLINDER', label: 'Vertical Cylinder (Linear Depth = Volume)' },
                { value: 'RECTANGULAR', label: 'Rectangular / Box Tank (Linear)' },
                { value: 'HORIZONTAL_CYLINDER', label: 'Horizontal Cylinder (Non-Linear Depth vs Volume)' },
                { value: 'CUSTOM_LOOKUP_TABLE', label: 'Custom Lookup Table' },
              ]}
            />
            <div class="grid grid-cols-1 sm:grid-cols-2 gap-4">
              <Input label="Tank Height (meters)" type="number" value={heightM} onInput={setHeightM} disabled={!canEdit} />
              <Input label="Nominal Capacity (Liters)" type="number" value={capacityL} onInput={setCapacityL} disabled={!canEdit} />
            </div>
          </SettingsFormShell>
        </div>

        <Card title="Geometry Preview" subtitle="Visual cross-section & non-linearity check">
          <div class="flex flex-col items-center gap-3">
            <svg viewBox="0 0 180 120" class="w-44 h-28" role="img" aria-label={`Preview of ${geometry} tank shape`}>
              {geometry === 'HORIZONTAL_CYLINDER' ? (
                <>
                  <rect x="20" y="25" width="140" height="70" rx="35" fill="var(--tv-surface-subtle)" stroke="var(--tv-primary)" stroke-width="2.5" />
                  <path d="M25,70 H155 A35,35 0 0 1 120,95 H60 A35,35 0 0 1 25,70 Z" fill="var(--tv-primary)" fill-opacity="0.3" />
                </>
              ) : geometry === 'RECTANGULAR' ? (
                <>
                  <rect x="30" y="18" width="120" height="84" rx="4" fill="var(--tv-surface-subtle)" stroke="var(--tv-primary)" stroke-width="2.5" />
                  <rect x="32" y="70" width="116" height="30" fill="var(--tv-primary)" fill-opacity="0.3" />
                </>
              ) : (
                <>
                  <ellipse cx="90" cy="24" rx="46" ry="10" fill="var(--tv-surface-subtle)" stroke="var(--tv-primary)" stroke-width="2" />
                  <rect x="44" y="24" width="92" height="72" fill="var(--tv-surface-subtle)" stroke="var(--tv-primary)" stroke-width="2" />
                  <rect x="46" y="70" width="88" height="25" fill="var(--tv-primary)" fill-opacity="0.3" />
                  <ellipse cx="90" cy="96" rx="46" ry="10" fill="var(--tv-primary)" fill-opacity="0.35" stroke="var(--tv-primary)" stroke-width="2" />
                </>
              )}
            </svg>
            <p class="text-xs text-center" style={{ color: 'var(--tv-text-secondary)' }}>
              At <strong>35.0%</strong> water depth, estimated volume is <strong>{sampleVolAt35}%</strong> of capacity (
              {Math.round(((Number.parseFloat(capacityL) || 0) * sampleVolAt35) / 100)} L).
            </p>
          </div>
        </Card>
      </div>
    </div>
  );
}

// ============================================================================
// 4. Pump & Safety Settings Page
// ============================================================================

export function PumpSettingsPage(): JSX.Element {
  const canEdit = hasPermission('PUMP_CONFIGURE');
  const isFloat = sensorStatus.value?.primarySensor === 'FLOAT_SWITCH';
  const [pumpCfg, setPumpCfg] = useState<PumpConfigResponse | null>(null);
  const [startPct, setStartPct] = useState('25');
  const [stopPct, setStopPct] = useState('90');
  const [maxRun, setMaxRun] = useState('1800');
  const [minRestart, setMinRestart] = useState('120');
  const [saving, setSaving] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [conflict, setConflict] = useState<string | null>(null);
  const [success, setSuccess] = useState<string | null>(null);

  const load = useCallback(async () => {
    setConflict(null);
    const data = await fetchPumpConfig();
    setPumpCfg(data);
    setStartPct(String(data.autoStartThresholdPct));
    setStopPct(String(data.autoStopThresholdPct));
    setMaxRun(String(data.maxContinuousRuntimeSec));
    setMinRestart(String(data.minRestartIntervalSec));
  }, []);

  useEffect(() => {
    void load();
  }, [load]);

  const dirty =
    pumpCfg !== null &&
    (startPct !== String(pumpCfg.autoStartThresholdPct) ||
      stopPct !== String(pumpCfg.autoStopThresholdPct) ||
      maxRun !== String(pumpCfg.maxContinuousRuntimeSec) ||
      minRestart !== String(pumpCfg.minRestartIntervalSec));

  const handleSave = async (): Promise<void> => {
    setSaving(true);
    setError(null);
    setConflict(null);
    setSuccess(null);
    try {
      await patchPumpConfig({
        autoStartThresholdPct: Number.parseFloat(startPct),
        autoStopThresholdPct: Number.parseFloat(stopPct),
        maxContinuousRuntimeSec: Number.parseInt(maxRun, 10),
        minRestartIntervalSec: Number.parseInt(minRestart, 10),
        configurationRevision: configRevision.value ?? undefined,
      });
      setSuccess('Pump configuration updated on ESP32.');
      await load();
    } catch (err) {
      if (isApiClientError(err) && err.appError.category === 'CONFIG_CONFLICT') {
        setConflict(err.appError.userMessage);
      } else {
        setError(isApiClientError(err) ? err.appError.userMessage : 'Failed to update pump settings.');
      }
    } finally {
      setSaving(false);
    }
  };

  return (
    <div class="space-y-6">
      <PageHeader
        title="Pump & Safety Settings"
        actions={<Button variant="secondary" size="sm" onClick={() => navigate('/settings')}>Back</Button>}
      />

      {isFloat && (
        <Alert variant="info" title="Float Switch Active — Percentage Thresholds Inactive">
          With a binary Float Switch selected, automatic start/stop is governed by the physical float switch state
          rather than percentage thresholds. Percentage thresholds apply only to calibrated Reed or HX710B sensors.
        </Alert>
      )}

      <SettingsFormShell
        title="Pump Control & Protection Limits"
        subtitle="Firmware enforces 5 <= start <= stop - 5 <= 98 and hard runtime ceiling <= 7200 s."
        configRevision={configRevision.value}
        dirty={dirty}
        saving={saving}
        canEdit={canEdit}
        conflictMessage={conflict}
        errorMessage={error}
        successMessage={success}
        onReload={() => void load()}
        onReset={() => void load()}
        onSubmit={() => void handleSave()}
      >
        <div class="grid grid-cols-1 sm:grid-cols-2 gap-4">
          <Input label="Auto-Start Threshold (%)" type="number" value={startPct} onInput={setStartPct} disabled={!canEdit || isFloat} />
          <Input label="Auto-Stop Threshold (%)" type="number" value={stopPct} onInput={setStopPct} disabled={!canEdit || isFloat} />
          <Input label="Max Continuous Runtime (sec)" type="number" value={maxRun} onInput={setMaxRun} disabled={!canEdit} helperText="Allowed range: 30..7200 seconds." />
          <Input label="Min Restart Cooldown (sec)" type="number" value={minRestart} onInput={setMinRestart} disabled={!canEdit} helperText="Anti-short-cycle cooldown: 10..3600 seconds." />
        </div>
      </SettingsFormShell>

      {safetyCapabilities.value && (
        <Alert variant="warning" title="Non-Editable Safety Guarantees">
          Physical predictive pumping is disabled, safety bypass is unsupported, and physical relay activation remains
          governed strictly by SafetyManager.
        </Alert>
      )}
    </div>
  );
}

// ============================================================================
// 5. Energy & Electricity Tariff Page
// ============================================================================

export function EnergySettingsPage(): JSX.Element {
  const canEdit = hasPermission('PUMP_CONFIGURE');
  const [cfg, setCfg] = useState<EnergyConfigData | null>(null);
  const [powerKw, setPowerKw] = useState('');
  const [hp, setHp] = useState('');
  const [eff, setEff] = useState('');
  const [tariff, setTariff] = useState('');
  const [currency, setCurrency] = useState('NGN');
  const [saving, setSaving] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [conflict, setConflict] = useState<string | null>(null);
  const [success, setSuccess] = useState<string | null>(null);

  const load = useCallback(async () => {
    setConflict(null);
    const data = await fetchEnergyConfig();
    setCfg(data);
    setPowerKw(data.ratedInputPowerKw !== null ? String(data.ratedInputPowerKw) : '');
    setHp(data.ratedHorsepower !== null ? String(data.ratedHorsepower) : '');
    setEff(data.motorEfficiency !== null ? String(data.motorEfficiency) : '');
    setTariff(data.electricityTariff !== null ? String(data.electricityTariff) : '');
    setCurrency(data.currencyCode || 'NGN');
  }, []);

  useEffect(() => {
    void load();
  }, [load]);

  const dirty =
    cfg !== null &&
    (powerKw !== (cfg.ratedInputPowerKw !== null ? String(cfg.ratedInputPowerKw) : '') ||
      hp !== (cfg.ratedHorsepower !== null ? String(cfg.ratedHorsepower) : '') ||
      eff !== (cfg.motorEfficiency !== null ? String(cfg.motorEfficiency) : '') ||
      tariff !== (cfg.electricityTariff !== null ? String(cfg.electricityTariff) : '') ||
      currency !== (cfg.currencyCode || 'NGN'));

  const handleSave = async (): Promise<void> => {
    setSaving(true);
    setError(null);
    setConflict(null);
    setSuccess(null);
    try {
      const updated = await patchEnergyConfig({
        ratedInputPowerKw: powerKw.trim() ? Number.parseFloat(powerKw) : 0,
        ratedHorsepower: hp.trim() ? Number.parseFloat(hp) : 0,
        motorEfficiency: eff.trim() ? Number.parseFloat(eff) : 0,
        electricityTariff: tariff.trim() ? Number.parseFloat(tariff) : 0,
        currencyCode: currency.trim().toUpperCase(),
        configurationRevision: configRevision.value ?? undefined,
      });
      setCfg(updated);
      setSuccess('Energy & electricity tariff parameters saved.');
    } catch (err) {
      if (isApiClientError(err) && err.appError.category === 'CONFIG_CONFLICT') {
        setConflict(err.appError.userMessage);
      } else {
        setError(isApiClientError(err) ? err.appError.userMessage : 'Invalid energy configuration.');
      }
    } finally {
      setSaving(false);
    }
  };

  return (
    <div class="space-y-6">
      <PageHeader
        title="Energy & Tariff"
        actions={<Button variant="secondary" size="sm" onClick={() => navigate('/settings')}>Back</Button>}
      />

      <Alert variant="info" title="No Hardcoded Tariff & No Electrical Sensor Installed">
        TankView defaults currency to <strong>NGN</strong> (Nigerian naira) but never hardcodes a utility tariff or
        silently assumes pump efficiency. Enter rated electrical input power (kW, preferred), or mechanical HP together
        with an explicit motor efficiency (0.15–1.00).
      </Alert>

      <SettingsFormShell
        title="Pump Power Rating & Local Tariff"
        configRevision={configRevision.value}
        dirty={dirty}
        saving={saving}
        canEdit={canEdit}
        conflictMessage={conflict}
        errorMessage={error}
        successMessage={success}
        onReload={() => void load()}
        onReset={() => void load()}
        onSubmit={() => void handleSave()}
      >
        {!cfg ? (
          <LoadingSpinner label="Loading energy configuration..." />
        ) : (
        <div class="grid grid-cols-1 sm:grid-cols-2 gap-4">
          <Input
            label="Rated Electrical Input Power (kW — Preferred)"
            type="number"
            value={powerKw}
            onInput={setPowerKw}
            disabled={!canEdit}
            placeholder="e.g., 1.1"
            helperText="Preferred over mechanical HP because it already includes motor losses."
          />
          <Input
            label="OR Motor Mechanical Horsepower (HP)"
            type="number"
            value={hp}
            onInput={setHp}
            disabled={!canEdit}
            placeholder="e.g., 1.0"
          />
          <Input
            label="Motor Efficiency (0.15..1.00 — Required for HP)"
            type="number"
            value={eff}
            onInput={setEff}
            disabled={!canEdit}
            placeholder="e.g., 0.75"
          />
          <Input
            label="Currency Code (ISO 4217)"
            value={currency}
            onInput={setCurrency}
            disabled={!canEdit}
            maxLength={6}
            helperText="Default: NGN (Nigerian naira)."
          />
          <Input
            label={`Electricity Tariff (${currency || 'NGN'} per kWh)`}
            type="number"
            value={tariff}
            onInput={setTariff}
            disabled={!canEdit}
            placeholder="Enter your local Band/utility tariff"
            helperText="Leave blank to show estimated kWh without monetary cost."
          />
        </div>
        )}
      </SettingsFormShell>
    </div>
  );
}

// ============================================================================
// 6. Network & Connectivity Page
// ============================================================================

export function NetworkSettingsPage(): JSX.Element {
  const canEdit = hasPermission('NETWORK_CONFIGURE');
  const netStat = networkStatus.value;
  const [netCfg, setNetCfg] = useState<NetworkConfigData | null>(null);
  const [networks, setNetworks] = useState<ScannedWifiNetwork[]>([]);
  const [scanning, setScanning] = useState(false);
  const [confirmReconnect, setConfirmReconnect] = useState(false);
  const [selectedMode, setSelectedMode] = useState<WifiOperatingMode>('AP');
  const [staSsid, setStaSsid] = useState('');
  const [staPassword, setStaPassword] = useState('');
  const [confirmModeOpen, setConfirmModeOpen] = useState(false);
  const [savingMode, setSavingMode] = useState(false);

  const load = useCallback(async () => {
    const [cfg, scan] = await Promise.all([fetchNetworkConfig(), fetchNetworkScanResults()]);
    setNetCfg(cfg);
    if (cfg.operatingMode === 'DISABLED' || cfg.operatingMode === 'AP' || cfg.operatingMode === 'STA' || cfg.operatingMode === 'AP+STA') {
      setSelectedMode(cfg.operatingMode);
    }
    setNetworks(scan.networks);
  }, []);

  useEffect(() => {
    void load();
  }, [load]);

  const handleScan = async (): Promise<void> => {
    setScanning(true);
    try {
      await triggerNetworkScan();
      const scan = await fetchNetworkScanResults();
      setNetworks(scan.networks);
      pushToast('Wi-Fi Scan Queued', 'info', 'Async Core 0 scan completed; cached results refreshed.');
    } catch (err) {
      pushToast('Scan Failed', 'danger', isApiClientError(err) ? err.appError.userMessage : 'Could not trigger scan.');
    } finally {
      setScanning(false);
    }
  };

  const handleReconnect = async (): Promise<void> => {
    try {
      await triggerNetworkReconnect();
      setConfirmReconnect(false);
      pushToast('Reconnect Queued', 'warning', 'Controller is reconnecting Wi-Fi on Core 0. Dashboard link may pause briefly.');
    } catch (err) {
      pushToast('Reconnect Failed', 'danger', isApiClientError(err) ? err.appError.userMessage : 'Reconnect request failed.');
    }
  };

  const handleApplyMode = async (): Promise<void> => {
    setSavingMode(true);
    try {
      const payload: { mode: WifiOperatingMode; staSsid?: string; staPassword?: string } = {
        mode: selectedMode,
      };
      if ((selectedMode === 'STA' || selectedMode === 'AP+STA') && staSsid.trim().length > 0) {
        payload.staSsid = staSsid.trim();
        payload.staPassword = staPassword;
      }
      const res = await updateNetworkMode(payload);
      setStaPassword('');
      setConfirmModeOpen(false);
      pushToast(
        'Connectivity Mode Updated',
        'success',
        selectedMode === 'AP' || selectedMode === 'AP+STA'
          ? `Mode persisted (${res.targetMode}). Direct AP URL: ${res.directApUrl}`
          : `Mode persisted (${res.targetMode}). Reconnect to the controller on the new link.`,
      );
      void load();
    } catch (err) {
      pushToast('Mode Change Rejected', 'danger', isApiClientError(err) ? err.appError.userMessage : 'Could not update Wi-Fi mode.');
    } finally {
      setSavingMode(false);
    }
  };

  const scanCols: readonly DataTableColumn<ScannedWifiNetwork>[] = [
    {
      key: 'ssid',
      header: 'SSID',
      render: (n) => (
        <button
          type="button"
          class="font-medium underline-offset-2 hover:underline text-left"
          onClick={() => setStaSsid(n.ssid)}
        >
          {n.ssid}
        </button>
      ),
    },
    { key: 'rssi', header: 'Signal (RSSI)', align: 'right', render: (n) => `${n.rssiDbm} dBm` },
    { key: 'ch', header: 'Channel', align: 'right', render: (n) => String(n.channel) },
  ];

  const activeApState = netCfg?.apState ?? netStat?.apState ?? 'OFF';
  const apSsid = netCfg?.apSsid ?? netStat?.apSsid ?? 'TankView-AP';
  const apIp = netCfg?.apIp ?? netStat?.apIp ?? '192.168.4.1';
  const apClients = netCfg?.apClientCount ?? netStat?.apClientCount ?? 0;

  return (
    <div class="space-y-6">
      <PageHeader
        title="Connectivity & Direct Wi-Fi"
        actions={
          <div class="flex items-center gap-2">
            {canEdit && (
              <>
                <Button variant="secondary" size="sm" loading={scanning} onClick={() => void handleScan()}>
                  <RefreshCw size={15} />
                  Scan Wi-Fi
                </Button>
                <Button variant="secondary" size="sm" onClick={() => setConfirmReconnect(true)}>
                  <Network size={15} />
                  Reconnect
                </Button>
              </>
            )}
            <Button variant="secondary" size="sm" onClick={() => navigate('/settings')}>Back</Button>
          </div>
        }
      />

      <Alert variant="info" title="Offline Autonomy & Credential Redaction">
        TankView operates 100% locally without internet. Stored Wi-Fi passwords and the unique per-device WPA2 AP key are write-only and never returned over REST; view the Direct AP key on the controller GLCD.
      </Alert>

      <div class="grid grid-cols-1 md:grid-cols-2 gap-4">
        <Card title="Active Link & Direct AP Status">
          <dl class="space-y-2 text-sm">
            <div class="flex justify-between"><dt style={{ color: 'var(--tv-text-muted)' }}>Operating Mode</dt><dd class="font-medium">{netCfg?.operatingMode ?? netStat?.operatingMode ?? '—'}</dd></div>
            <div class="flex justify-between"><dt style={{ color: 'var(--tv-text-muted)' }}>Direct AP SSID</dt><dd class="font-mono text-xs">{apSsid}</dd></div>
            <div class="flex justify-between"><dt style={{ color: 'var(--tv-text-muted)' }}>Direct AP State</dt><dd><StatusIndicator tone={activeApState === 'LOCAL_ACTIVE' ? 'success' : 'neutral'} label={`${activeApState} (${apClients} client${apClients === 1 ? '' : 's'})`} /></dd></div>
            <div class="flex justify-between"><dt style={{ color: 'var(--tv-text-muted)' }}>Direct AP / STA IP</dt><dd class="font-mono text-xs">{apIp} / {netStat?.staIp ?? '0.0.0.0'}</dd></div>
            <div class="flex justify-between"><dt style={{ color: 'var(--tv-text-muted)' }}>Configured Router SSID</dt><dd class="font-medium">{netCfg?.configuredSsid || 'None'}</dd></div>
            <div class="flex justify-between"><dt style={{ color: 'var(--tv-text-muted)' }}>mDNS Hostname</dt><dd class="font-mono text-xs">{netCfg?.hostname ?? netStat?.hostname ?? 'tankview.local'}</dd></div>
            <div class="flex justify-between"><dt style={{ color: 'var(--tv-text-muted)' }}>NTP Sync</dt><dd><StatusIndicator tone={netCfg?.ntpEnabled ? 'success' : 'neutral'} label={netCfg?.ntpEnabled ? 'Enabled (Optional LAN)' : 'Disabled (Offline)'} /></dd></div>
          </dl>
        </Card>

        <Card title="Preferred Connectivity Mode (Persisted)">
          <div class="space-y-3 text-sm">
            <Select
              label="Wi-Fi Operating Mode"
              value={selectedMode}
              disabled={!canEdit || savingMode}
              onChange={(v) => setSelectedMode(v as WifiOperatingMode)}
              options={[
                { value: 'DISABLED', label: 'Wi-Fi OFF (Offline Only — Max Heap)' },
                { value: 'AP', label: 'Standalone Direct AP (TankView Hotspot)' },
                { value: 'STA', label: 'Station (Router / MiFi LAN)' },
                { value: 'AP+STA', label: 'AP + Station (Resource-Gated)' },
              ]}
            />
            {(selectedMode === 'STA' || selectedMode === 'AP+STA') && canEdit && (
              <div class="space-y-2 pt-1">
                <Input
                  label="Router / MiFi SSID (optional if already saved)"
                  value={staSsid}
                  onInput={setStaSsid}
                  placeholder={netCfg?.configuredSsid || 'Click a network below or type SSID'}
                />
                <PasswordInput
                  label="WPA2 Password (8-63 chars)"
                  value={staPassword}
                  onInput={setStaPassword}
                  placeholder="Leave blank to keep saved credentials"
                />
              </div>
            )}
            {canEdit && (
              <div class="pt-1">
                <Button variant="primary" size="sm" loading={savingMode} onClick={() => setConfirmModeOpen(true)}>
                  <Wifi size={15} />
                  Apply &amp; Save Mode
                </Button>
              </div>
            )}
          </div>
        </Card>
      </div>

      <Card title="Nearby Wi-Fi Networks (Cached Core 0 Scan)">
        <DataTable
          caption="Scanned Wi-Fi networks"
          columns={scanCols}
          rows={networks}
          rowKey={(n) => `${n.ssid}-${n.channel}`}
          emptyTitle="No scan results cached"
        />
      </Card>

      <ConfirmationDialog
        open={confirmModeOpen}
        title={`Switch Connectivity Mode to ${selectedMode}?`}
        message={
          selectedMode === 'DISABLED'
            ? 'Turning Wi-Fi OFF will disconnect this dashboard until re-enabled via the controller GLCD and buttons. Core 1 sensing and pump safety continue uninterrupted.'
            : selectedMode === 'AP'
              ? `Controller will switch to Standalone Direct AP (${apSsid} at https://${apIp}). Connect your phone or PC directly to ${apSsid} using the key shown on the GLCD.`
              : 'Controller will persist and apply the new Wi-Fi mode on Core 0. Your browser connection may briefly switch. Core 1 pump safety continues uninterrupted.'
        }
        confirmLabel="Apply Mode"
        onCancel={() => setConfirmModeOpen(false)}
        onConfirm={() => void handleApplyMode()}
      />

      <ConfirmationDialog
        open={confirmReconnect}
        title="Reconnect Controller Wi-Fi?"
        message="Triggering a Wi-Fi reconnection may briefly interrupt your browser connection to the dashboard. Core 1 pump safety and sensing continue uninterrupted."
        confirmLabel="Trigger Reconnect"
        onCancel={() => setConfirmReconnect(false)}
        onConfirm={() => void handleReconnect()}
      />
    </div>
  );
}

// ============================================================================
// 7. User Management & Security Audit Page
// ============================================================================

export function UserManagementPage(): JSX.Element {
  const canManage = hasPermission('USER_MANAGE');
  const canAudit = hasPermission('SECURITY_AUDIT_READ');
  const [tab, setTab] = useState('users');
  const [users, setUsers] = useState<UserAccountItem[]>([]);
  const [audit, setAudit] = useState<SecurityAuditItem[]>([]);
  const [loading, setLoading] = useState(true);
  const [error, setError] = useState<string | null>(null);

  // Create user modal
  const [createOpen, setCreateOpen] = useState(false);
  const [newUsername, setNewUsername] = useState('');
  const [newDisplay, setNewDisplay] = useState('');
  const [newRole, setNewRole] = useState<UserRole>('OPERATOR');
  const [newPassword, setNewPassword] = useState('');
  const [busy, setBusy] = useState(false);

  // Reset password modal
  const [resetTarget, setResetTarget] = useState<UserAccountItem | null>(null);
  const [resetPass, setResetPass] = useState('');

  // Delete user confirmation
  const [deleteTarget, setDeleteTarget] = useState<UserAccountItem | null>(null);

  const load = useCallback(async () => {
    setLoading(true);
    setError(null);
    try {
      const [uRes, aRes] = await Promise.all([
        canManage ? fetchUsers() : Promise.resolve({ users: [] }),
        canAudit ? fetchSecurityAudit(16) : Promise.resolve({ events: [] }),
      ]);
      setUsers(uRes.users);
      setAudit(aRes.events);
    } catch (err) {
      setError(isApiClientError(err) ? err.appError.userMessage : 'Unable to load users/audit log.');
    } finally {
      setLoading(false);
    }
  }, [canManage, canAudit]);

  useEffect(() => {
    void load();
  }, [load]);

  const handleCreate = async (e: Event): Promise<void> => {
    e.preventDefault();
    setBusy(true);
    setError(null);
    try {
      await createUserAccount({
        username: newUsername.trim(),
        displayName: newDisplay.trim() || newUsername.trim(),
        role: newRole,
        password: newPassword,
      });
      setCreateOpen(false);
      setNewUsername('');
      setNewDisplay('');
      setNewPassword('');
      pushToast('User Created', 'success', 'Local RBAC user account created on controller.');
      await load();
    } catch (err) {
      setError(isApiClientError(err) ? err.appError.userMessage : 'Could not create user.');
    } finally {
      setBusy(false);
    }
  };

  const handleToggleStatus = async (u: UserAccountItem): Promise<void> => {
    try {
      await updateUserAccount(u.userId, { status: u.status === 'ACTIVE' ? 'DISABLED' : 'ACTIVE' });
      pushToast('User Updated', 'info', `${u.username} status toggled and active sessions revoked.`);
      await load();
    } catch (err) {
      pushToast('Update Blocked', 'danger', isApiClientError(err) ? err.appError.userMessage : 'Could not update user.');
    }
  };

  const handleDelete = async (): Promise<void> => {
    if (!deleteTarget) return;
    setBusy(true);
    try {
      await deleteUserAccount(deleteTarget.userId);
      setDeleteTarget(null);
      pushToast('User Deleted', 'success', 'Account removed from ESP32.');
      await load();
    } catch (err) {
      pushToast('Delete Blocked', 'danger', isApiClientError(err) ? err.appError.userMessage : 'Could not delete user.');
      setDeleteTarget(null);
    } finally {
      setBusy(false);
    }
  };

  const handleResetPassword = async (e: Event): Promise<void> => {
    e.preventDefault();
    if (!resetTarget) return;
    setBusy(true);
    try {
      await resetUserPassword(resetTarget.userId, resetPass);
      setResetTarget(null);
      setResetPass('');
      pushToast('Password Reset', 'success', `Updated passphrase for ${resetTarget.username} and revoked active sessions.`);
    } catch (err) {
      pushToast('Reset Failed', 'danger', isApiClientError(err) ? err.appError.userMessage : 'Password reset failed.');
    } finally {
      setBusy(false);
    }
  };

  const userCols: readonly DataTableColumn<UserAccountItem>[] = [
    { key: 'user', header: 'Username', render: (u) => <div><div class="font-semibold">{u.username}</div><div class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>{u.displayName}</div></div> },
    { key: 'role', header: 'Role', render: (u) => <StatusIndicator tone={u.role === 'ADMINISTRATOR' ? 'danger' : 'info'} label={u.role} /> },
    { key: 'status', header: 'Status', render: (u) => <StatusIndicator tone={u.status === 'ACTIVE' ? 'success' : 'warning'} label={u.status} /> },
    {
      key: 'actions',
      header: 'Actions',
      align: 'right',
      render: (u) => (
        <div class="flex flex-wrap justify-end gap-1.5">
          <Button variant="secondary" size="sm" onClick={() => void handleToggleStatus(u)}>
            {u.status === 'ACTIVE' ? 'Disable' : 'Enable'}
          </Button>
          <Button variant="secondary" size="sm" onClick={() => setResetTarget(u)}>
            Reset PW
          </Button>
          <Button
            variant="secondary"
            size="sm"
            onClick={() => void revokeUserSessions(u.userId).then(() => pushToast('Sessions Revoked', 'info', `Revoked sessions for ${u.username}.`))}
          >
            Revoke
          </Button>
          <Button variant="danger" size="sm" onClick={() => setDeleteTarget(u)}>
            <Trash2 size={14} />
          </Button>
        </div>
      ),
    },
  ];

  const auditCols: readonly DataTableColumn<SecurityAuditItem>[] = [
    { key: 'id', header: 'Event', render: (a) => <span class="font-mono text-xs">#{a.eventId} {a.type}</span> },
    { key: 'user', header: 'User ID', render: (a) => `#${a.userId}` },
    { key: 'res', header: 'Outcome', render: (a) => <StatusIndicator tone={a.success ? 'success' : 'danger'} label={a.success ? 'Allowed' : 'Denied'} /> },
    { key: 'detail', header: 'Redacted Detail', render: (a) => <span class="text-xs">{a.detail}</span> },
  ];

  return (
    <div class="space-y-6">
      <PageHeader
        title="Users & Audit"
        actions={
          <div class="flex items-center gap-2">
            {canManage && (
              <Button variant="primary" size="sm" onClick={() => setCreateOpen(true)}>
                <UserPlus size={15} />
                Create User
              </Button>
            )}
            <Button variant="secondary" size="sm" onClick={() => navigate('/settings')}>Back</Button>
          </div>
        }
      />

      {error && <Alert variant="danger" title="User Administration Error">{error}</Alert>}

      <Tabs
        idPrefix="users"
        label="User management sections"
        activeTab={tab}
        onChange={setTab}
        tabs={[
          { id: 'users', label: 'Local Users', badge: `${users.length}/8` },
          { id: 'audit', label: 'Security Audit Log', badge: audit.length },
        ]}
      />

      {loading ? (
        <LoadingSpinner label="Loading user accounts..." />
      ) : tab === 'users' ? (
        <Card title="Local RBAC Accounts" subtitle="The last active Administrator account is protected from deletion or demotion by firmware.">
          <DataTable caption="Local users" columns={userCols} rows={users} rowKey={(u) => u.userId} emptyTitle="No users found" />
        </Card>
      ) : (
        <Card title="Redacted Security Audit Events" subtitle="Zero password hashes or session tokens are ever recorded or exposed.">
          <DataTable caption="Security audit log" columns={auditCols} rows={audit} rowKey={(a) => a.eventId} emptyTitle="No audit events" />
        </Card>
      )}

      <Dialog open={createOpen} title="Create Local User" onClose={() => setCreateOpen(false)}>
        <form onSubmit={(e) => void handleCreate(e)} class="space-y-3">
          <Input label="Username" value={newUsername} onInput={setNewUsername} required />
          <Input label="Display Name" value={newDisplay} onInput={setNewDisplay} />
          <Select
            label="Role"
            value={newRole}
            onChange={(v) => setNewRole(v as UserRole)}
            options={[
              { value: 'VIEWER', label: 'Viewer (Read-Only)' },
              { value: 'OPERATOR', label: 'Operator (Pump Control & Ack)' },
              { value: 'SERVICE_TECHNICIAN', label: 'Service Technician (Calibration & Config)' },
              { value: 'ADMINISTRATOR', label: 'Administrator (Full Access)' },
            ]}
          />
          <PasswordInput
            label="Initial Passphrase (min 15 chars)"
            value={newPassword}
            onInput={setNewPassword}
            autoComplete="new-password"
            minLength={15}
            required
          />
          <div class="flex justify-end gap-2 pt-2">
            <Button variant="secondary" size="sm" onClick={() => setCreateOpen(false)}>Cancel</Button>
            <Button type="submit" variant="primary" size="sm" loading={busy}>Create Account</Button>
          </div>
        </form>
      </Dialog>

      <Dialog open={resetTarget !== null} title={`Reset Password — ${resetTarget?.username ?? ''}`} onClose={() => setResetTarget(null)}>
        <form onSubmit={(e) => void handleResetPassword(e)} class="space-y-3">
          <PasswordInput
            label="New Passphrase (min 15 chars)"
            value={resetPass}
            onInput={setResetPass}
            autoComplete="new-password"
            minLength={15}
            required
          />
          <div class="flex justify-end gap-2 pt-2">
            <Button variant="secondary" size="sm" onClick={() => setResetTarget(null)}>Cancel</Button>
            <Button type="submit" variant="primary" size="sm" loading={busy}>Reset Password</Button>
          </div>
        </form>
      </Dialog>

      <ConfirmationDialog
        open={deleteTarget !== null}
        title={`Delete User ${deleteTarget?.username ?? ''}?`}
        message="This permanently removes the local account and revokes its active sessions. Firmware blocks deletion of the last active Administrator."
        confirmLabel="Delete Account"
        danger
        loading={busy}
        onCancel={() => setDeleteTarget(null)}
        onConfirm={() => void handleDelete()}
      />
    </div>
  );
}

// ============================================================================
// 8. Storage Management & Sanitized Configuration Backup (Export-Only)
// ============================================================================

export function StorageBackupPage(): JSX.Element {
  const canBackup = hasPermission('SECURITY_CONFIGURE');
  const [storage, setStorage] = useState<SystemStorageData | null>(null);
  const [backup, setBackup] = useState<ConfigBackupData | null>(null);
  const [loading, setLoading] = useState(true);
  const [exporting, setExporting] = useState(false);

  const load = useCallback(async () => {
    setLoading(true);
    try {
      const st = await fetchStorageDiagnostics();
      setStorage(st);
    } finally {
      setLoading(false);
    }
  }, []);

  useEffect(() => {
    void load();
  }, [load]);

  const handleExportBackup = async (): Promise<void> => {
    setExporting(true);
    try {
      const data = await fetchSanitizedConfigBackup();
      setBackup(data);
      const json = JSON.stringify(data, null, 2);
      triggerLocalDownload(`tankview-config-backup-rev${data.configurationRevision}.json`, json, 'application/json;charset=utf-8');
      pushToast(
        'Sanitized Backup Downloaded',
        'success',
        'Exported redacted JSON configuration backup (zero credentials included).',
      );
    } catch (err) {
      pushToast(
        'Backup Export Failed',
        'danger',
        isApiClientError(err) ? err.appError.userMessage : 'Administrator permission required.',
      );
    } finally {
      setExporting(false);
    }
  };

  const usedPct = storage && storage.fsTotalBytes > 0 ? ((storage.fsUsedBytes / storage.fsTotalBytes) * 100).toFixed(1) : '0';

  return (
    <div class="space-y-6">
      <PageHeader
        title="Storage & Backup"
        actions={<Button variant="secondary" size="sm" onClick={() => navigate('/settings')}>Back</Button>}
      />

      {loading && !storage ? (
        <LoadingSpinner label="Loading storage diagnostics..." />
      ) : (
        <>
          <div class="grid grid-cols-1 sm:grid-cols-2 xl:grid-cols-4 gap-4">
            <MetricCard
              label="LittleFS Usage"
              value={`${usedPct}%`}
              detail={`${Math.round((storage?.fsUsedBytes ?? 0) / 1024)} / ${Math.round((storage?.fsTotalBytes ?? 0) / 1024)} KiB`}
            />
            <MetricCard
              label="Free Space"
              value={`${Math.round((storage?.fsFreeBytes ?? 0) / 1024)} KiB`}
              detail={storage?.fsMounted ? 'datafs mounted' : 'Filesystem unmounted'}
            />
            <MetricCard
              label="Historical Records"
              value={String(storage?.totalHistoricalRecords ?? 0)}
              detail={`Pending writes: ${storage?.pendingQueueDepth ?? 0}`}
            />
            <MetricCard
              label="Dropped Non-Critical"
              value={String(storage?.droppedNonCritical ?? 0)}
              detail={storage?.kvReady ? 'NVS healthy' : 'NVS unavailable'}
            />
          </div>

          <Card
            title="Sanitized Configuration Backup (Export-Only)"
            subtitle="DEC-P13-03: Export-only in Phase 13; signed transactional import is scheduled for Phase 17 Security Hardening."
            headerRight={<StatusIndicator tone="info" label="Export-Only" />}
          >
            <div class="space-y-3">
              <Alert variant="info" title="Zero Secrets Exported">
                Configuration backups strictly exclude Wi-Fi passwords, user password hashes, active session tokens,
                recovery secrets, and TLS private keys. LittleFS formatting is never permitted from the web dashboard.
              </Alert>

              {canBackup ? (
                <Button variant="primary" size="sm" loading={exporting} onClick={() => void handleExportBackup()}>
                  <Download size={15} />
                  Download Sanitized Backup JSON
                </Button>
              ) : (
                <p class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>
                  Administrator role (SECURITY_CONFIGURE) is required to export configuration backups.
                </p>
              )}

              {backup && (
                <pre
                  class="p-3 rounded-lg text-xs overflow-x-auto border"
                  style={{ backgroundColor: 'var(--tv-surface-subtle)', borderColor: 'var(--tv-border)' }}
                >
                  {JSON.stringify(backup, null, 2)}
                </pre>
              )}
            </div>
          </Card>
        </>
      )}
    </div>
  );
}

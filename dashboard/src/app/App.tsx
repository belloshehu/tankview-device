import { Component, type ComponentChildren, type JSX } from 'preact';
import { useEffect, useState } from 'preact/hooks';
import { authState } from '../stores/authStore';
import { initializeApplication } from '../services/authService';
import { currentPath, initHashRouter, resolveActiveRoute } from './router';
import { DashboardLayout } from '../layouts/DashboardLayout';
import { ErrorState, LoadingSpinner, ToastRegion } from '../components/ui';
import { TankViewLogo } from '../components/brand/TankViewLogo';
import { ChangePasswordPage, LoginPage } from '../pages/LoginPage';
import { SetupPage } from '../pages/SetupPage';
import { RecoveryPage } from '../pages/RecoveryPage';
import { OverviewPage } from '../pages/OverviewPage';
import { PumpPage } from '../pages/PumpPage';
import { PreferencesPage } from '../pages/PreferencesPage';
import { AccessDeniedPage, NotFoundPage } from '../pages/StatusPages';

function LazyPage({
  loader,
  label,
}: {
  loader: () => Promise<() => JSX.Element>;
  label: string;
}): JSX.Element {
  const [Comp, setComp] = useState<(() => JSX.Element) | null>(null);
  const [err, setErr] = useState<string | null>(null);

  useEffect(() => {
    let mounted = true;
    setComp(null);
    setErr(null);
    void loader()
      .then((C) => {
        if (mounted) setComp(() => C);
      })
      .catch((e: unknown) => {
        if (mounted) setErr(e instanceof Error ? e.message : `Failed to load ${label}`);
      });
    return () => {
      mounted = false;
    };
  }, [loader, label]);

  if (err) return <ErrorState title={`Failed to load ${label}`} message={err} />;
  if (!Comp) return <LoadingSpinner label={`Loading ${label}...`} />;
  return <Comp />;
}

const loadMonitoring = () => import('../pages/FeatureFoundations').then((m) => m.MonitoringPage);
const loadAnalytics = () => import('../pages/AnalyticsPage').then((m) => m.AnalyticsPage);
const loadPredictions = () => import('../pages/PredictionsDiagnosticsPage').then((m) => m.PredictionsDiagnosticsPage);
const loadMaintenance = () => import('../pages/MaintenancePage').then((m) => m.MaintenancePage);
const loadSafety = () => import('../pages/SafetyPage').then((m) => m.SafetyPage);
const loadCalibration = () => import('../pages/CalibrationWizardsPage').then((m) => m.CalibrationWizardsPage);
const loadDomesticSettingsHub = () =>
  import('../pages/DomesticSettingsPages').then((m) => m.DomesticSettingsHubPage);
const loadDisplaySettings = () =>
  import('../pages/DomesticSettingsPages').then((m) => m.DisplaySettingsPage);
const loadSecuritySettings = () =>
  import('../pages/DomesticSettingsPages').then((m) => m.SecuritySettingsPage);
const loadAdvancedSettings = () =>
  import('../pages/DomesticSettingsPages').then((m) => m.AdvancedSettingsPage);
const loadWizard = () => import('../pages/SetupWizardPage').then((m) => m.SetupWizardPage);
const loadSensorSettings = () => import('../pages/SettingsPages').then((m) => m.SensorSettingsPage);
const loadTankSettings = () => import('../pages/SettingsPages').then((m) => m.TankGeometrySettingsPage);
const loadPumpSettings = () => import('../pages/SettingsPages').then((m) => m.PumpSettingsPage);
const loadEnergySettings = () => import('../pages/SettingsPages').then((m) => m.EnergySettingsPage);
const loadNetworkSettings = () => import('../pages/SettingsPages').then((m) => m.NetworkSettingsPage);
const loadUserSettings = () => import('../pages/SettingsPages').then((m) => m.UserManagementPage);
const loadStorageSettings = () => import('../pages/SettingsPages').then((m) => m.StorageBackupPage);
const loadFirmwareSystem = () => import('../pages/FirmwareSystemPage').then((m) => m.FirmwareSystemPage);
const loadDiagnostics = () => import('../pages/DiagnosticsPage').then((m) => m.DiagnosticsPage);

interface ErrorBoundaryState {
  hasError: boolean;
  message: string;
}

class DashboardErrorBoundary extends Component<{ children: ComponentChildren }, ErrorBoundaryState> {
  override state: ErrorBoundaryState = { hasError: false, message: '' };

  static override getDerivedStateFromError(error: Error): ErrorBoundaryState {
    return { hasError: true, message: error.message || 'Unexpected dashboard rendering error.' };
  }

  override render(): ComponentChildren {
    if (this.state.hasError) {
      return (
        <div class="min-h-screen flex items-center justify-center p-6" style={{ backgroundColor: 'var(--tv-bg)' }}>
          <div class="max-w-md w-full">
            <ErrorState
              title="Dashboard Error"
              message={this.state.message}
              onRetry={() => {
                this.setState({ hasError: false, message: '' });
                void initializeApplication();
              }}
            />
          </div>
        </div>
      );
    }
    return this.props.children;
  }
}

function DevToolbarHost(): JSX.Element | null {
  const [Toolbar, setToolbar] = useState<(() => JSX.Element | null) | null>(null);

  useEffect(() => {
    if (!__ENABLE_MOCKS__) return;
    let active = true;
    void import('../components/dev/MockDevToolbar').then((mod) => {
      if (active) setToolbar(() => mod.MockDevToolbar);
    });
    return () => {
      active = false;
    };
  }, []);

  if (!__ENABLE_MOCKS__ || !Toolbar) return null;
  return <Toolbar />;
}

export function App(): JSX.Element {
  useEffect(() => {
    initHashRouter();
    void initializeApplication();
  }, []);

  const state = authState.value;
  const activeRoute = resolveActiveRoute(currentPath.value);

  useEffect(() => {
    if (typeof document !== 'undefined') {
      document.title = `${activeRoute.title} — TankView`;
    }
  }, [activeRoute.title]);

  const renderContent = (): JSX.Element => {
    if (state === 'INITIALIZING') {
      return (
        <div
          class="min-h-screen flex flex-col items-center justify-center gap-4 p-6"
          style={{ backgroundColor: 'var(--tv-bg)', color: 'var(--tv-text)' }}
        >
          <TankViewLogo size={42} subtitle="Water Controller" />
          <LoadingSpinner label="Connecting to TankView..." />
        </div>
      );
    }

    if (activeRoute.isAuthLayout) {
      switch (activeRoute.routeId) {
        case 'change-password':
          return <ChangePasswordPage />;
        case 'setup':
          return <SetupPage />;
        case 'recovery':
          return <RecoveryPage />;
        case 'login':
        default:
          return <LoginPage />;
      }
    }

    let page: JSX.Element;
    switch (activeRoute.routeId) {
      case 'overview':
        page = <OverviewPage />;
        break;
      case 'monitoring':
        page = <LazyPage loader={loadMonitoring} label="Live Monitoring" />;
        break;
      case 'pump':
        page = <PumpPage />;
        break;
      case 'wizard':
        page = <LazyPage loader={loadWizard} label="Guided Initial Setup" />;
        break;
      case 'analytics':
        page = <LazyPage loader={loadAnalytics} label="Historical Analytics" />;
        break;
      case 'predictions':
        page = <LazyPage loader={loadPredictions} label="Predictive Diagnostics" />;
        break;
      case 'maintenance':
        page = <LazyPage loader={loadMaintenance} label="Predictive Maintenance" />;
        break;
      case 'safety':
        page = <LazyPage loader={loadSafety} label="Fault History & Safety" />;
        break;
      case 'settings':
        page = <LazyPage loader={loadDomesticSettingsHub} label="Settings" />;
        break;
      case 'settings-sensors':
        page = <LazyPage loader={loadSensorSettings} label="Water Level Sensor" />;
        break;
      case 'settings-calibration':
        page = <LazyPage loader={loadCalibration} label="Sensor Calibration" />;
        break;
      case 'settings-tank':
        page = <LazyPage loader={loadTankSettings} label="Tank Settings" />;
        break;
      case 'settings-pump':
        page = <LazyPage loader={loadPumpSettings} label="Pumping Settings" />;
        break;
      case 'settings-energy':
        page = <LazyPage loader={loadEnergySettings} label="Energy Settings" />;
        break;
      case 'settings-connectivity':
        page = <LazyPage loader={loadNetworkSettings} label="Connectivity" />;
        break;
      case 'settings-display':
        page = <LazyPage loader={loadDisplaySettings} label="Display Settings" />;
        break;
      case 'settings-security':
        page = <LazyPage loader={loadSecuritySettings} label="Security" />;
        break;
      case 'settings-advanced':
        page = <LazyPage loader={loadAdvancedSettings} label="Advanced Settings" />;
        break;
      case 'settings-users':
        page = <LazyPage loader={loadUserSettings} label="User Management" />;
        break;
      case 'settings-storage':
        page = <LazyPage loader={loadStorageSettings} label="Storage & Backup" />;
        break;
      case 'settings-firmware':
        page = <LazyPage loader={loadFirmwareSystem} label="Firmware & Factory Reset" />;
        break;
      case 'diagnostics':
        page = <LazyPage loader={loadDiagnostics} label="Detailed Diagnostics" />;
        break;
      case 'preferences':
        page = <PreferencesPage />;
        break;
      case 'access-denied':
        page = <AccessDeniedPage />;
        break;
      case 'not-found':
      default:
        page = <NotFoundPage path={activeRoute.path} />;
        break;
    }

    return <DashboardLayout currentPath={activeRoute.path}>{page}</DashboardLayout>;
  };

  return (
    <DashboardErrorBoundary>
      {renderContent()}
      <ToastRegion />
      <DevToolbarHost />
    </DashboardErrorBoundary>
  );
}

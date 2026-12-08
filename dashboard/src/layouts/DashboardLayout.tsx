import type { ComponentChildren, JSX } from 'preact';
import { useEffect, useRef, useState } from 'preact/hooks';
import {
  Activity,
  BarChart3,
  Cpu,
  Droplets,
  LayoutDashboard,
  LogIn,
  LogOut,
  Menu,
  Moon,
  PanelLeftClose,
  PanelLeftOpen,
  Power,
  Settings,
  ShieldAlert,
  SlidersHorizontal,
  Sparkles,
  Sun,
  Wrench,
  X,
} from 'lucide-preact';
import type { Permission } from '../types/auth';
import { canViewAnyPermission, currentUser } from '../stores/authStore';
import { navigate } from '../app/router';
import { connectionStatus, dataAgeMs, nextRetrySec } from '../stores/connectionStore';
import { deviceInfo } from '../stores/deviceStore';
import {
  resolvedTheme,
  sidebarCollapsed,
  toggleSidebarCollapsed,
  toggleThemeComfort,
} from '../stores/preferencesStore';
import { logoutSession } from '../services/authService';
import { TankViewLogo } from '../components/brand/TankViewLogo';
import { Alert } from '../components/ui/Feedback';
import { Button, IconButton } from '../components/ui/Buttons';
import { NavigationItem } from '../components/ui/DataDisplay';
import { ConnectionIndicator } from '../components/ui/StatusIndicators';
import { formatRole } from '../utils/format';

interface NavEntry {
  path: string;
  label: string;
  icon: typeof LayoutDashboard;
  permissions?: readonly Permission[];
}

const NAV_ENTRIES: readonly NavEntry[] = [
  { path: '/overview', label: 'Overview', icon: LayoutDashboard, permissions: ['DEVICE_READ'] },
  { path: '/monitoring', label: 'Monitoring', icon: Droplets, permissions: ['SENSOR_READ'] },
  { path: '/pump', label: 'Pump', icon: Power, permissions: ['PUMP_READ'] },
  { path: '/analytics', label: 'Analytics', icon: BarChart3, permissions: ['HISTORY_READ', 'STATISTICS_READ'] },
  { path: '/predictions', label: 'Predictions', icon: Sparkles, permissions: ['PREDICTION_READ'] },
  { path: '/maintenance', label: 'Maintenance', icon: Wrench, permissions: ['PREDICTION_READ'] },
  { path: '/safety', label: 'Safety', icon: ShieldAlert, permissions: ['SAFETY_READ'] },
  {
    path: '/settings',
    label: 'Settings',
    icon: Settings,
    permissions: ['SENSOR_CONFIGURE', 'SENSOR_CALIBRATE', 'PUMP_CONFIGURE', 'NETWORK_CONFIGURE', 'USER_MANAGE'],
  },
  { path: '/diagnostics', label: 'Diagnostics', icon: Cpu, permissions: ['SYSTEM_DIAGNOSTICS'] },
  { path: '/preferences', label: 'Preferences', icon: SlidersHorizontal },
];

export interface DashboardLayoutProps {
  currentPath: string;
  children: ComponentChildren;
}

export function DashboardLayout({ currentPath, children }: DashboardLayoutProps): JSX.Element {
  const [drawerOpen, setDrawerOpen] = useState(false);
  const drawerDialogRef = useRef<HTMLDialogElement>(null);

  const user = currentUser.value;
  const info = deviceInfo.value;
  const collapsed = sidebarCollapsed.value;
  const isDark = resolvedTheme.value === 'dark';
  const conn = connectionStatus.value;

  const visibleNav = NAV_ENTRIES.filter((entry) => {
    if (__PROD_LITE__ && (entry.path === '/analytics' || entry.path === '/predictions' || entry.path === '/maintenance')) {
      return false;
    }
    return !entry.permissions || canViewAnyPermission(entry.permissions);
  });

  // Sync native <dialog> mobile drawer state via showModal()
  useEffect(() => {
    const dlg = drawerDialogRef.current;
    if (!dlg) return;
    if (drawerOpen) {
      dlg.returnValue = '';
      if (!dlg.open) {
        if (typeof dlg.showModal === 'function') {
          dlg.showModal();
        } else {
          dlg.setAttribute('open', '');
        }
      }
    } else if (dlg.open) {
      dlg.close();
    }
  }, [drawerOpen]);

  const isRouteActive = (entryPath: string): boolean => {
    if (entryPath === '/settings') {
      return currentPath === '/settings' || currentPath.startsWith('/settings/');
    }
    return currentPath === entryPath;
  };

  const renderNavList = (isMobile: boolean) => (
    <nav aria-label="Primary navigation" class="flex flex-col gap-1 p-2.5 flex-1 overflow-y-auto">
      {visibleNav.map((entry) => {
        const Icon = entry.icon;
        return (
          <NavigationItem
            key={entry.path}
            href={`#${entry.path}`}
            label={entry.label}
            icon={<Icon size={18} />}
            active={isRouteActive(entry.path)}
            collapsed={!isMobile && collapsed}
            onNavigate={isMobile ? () => setDrawerOpen(false) : undefined}
          />
        );
      })}
    </nav>
  );

  return (
    <div
      class="min-h-screen flex"
      style={{ backgroundColor: 'var(--tv-bg)', color: 'var(--tv-text)' }}
    >
      <a href="#main-content" class="skip-link">
        Skip to main content
      </a>

      {/* Desktop Fixed Sidebar */}
      <aside
        aria-label="Dashboard sidebar"
        class={`hidden lg:flex flex-col border-r shrink-0 sticky top-0 h-screen overflow-hidden transition-all ${collapsed ? 'w-[72px]' : 'w-60'}`}
        style={{
          backgroundColor: 'var(--tv-surface)',
          borderColor: 'var(--tv-border)',
        }}
      >
        <div
          class="h-16 flex items-center justify-between px-3.5 border-b"
          style={{ borderColor: 'var(--tv-border)' }}
        >
          <TankViewLogo size={30} showWordmark={!collapsed} />
          <IconButton
            label={collapsed ? 'Expand sidebar' : 'Collapse sidebar'}
            icon={collapsed ? <PanelLeftOpen size={18} aria-hidden="true" /> : <PanelLeftClose size={18} aria-hidden="true" />}
            onClick={toggleSidebarCollapsed}
          />
        </div>

        {renderNavList(false)}

        <div
          class="p-3 border-t text-xs"
          style={{ borderColor: 'var(--tv-border)', color: 'var(--tv-text-muted)' }}
        >
          {!collapsed ? (
            <div class="space-y-1">
              <div class="font-medium truncate" style={{ color: 'var(--tv-text)' }}>
                {info?.deviceName ?? 'TankView Controller'}
              </div>
              <div class="font-mono text-[11px] truncate">
                {info?.deviceId ?? 'LOCAL'} · {info?.firmwareVersion ?? '2.0'}
              </div>
            </div>
          ) : (
            <div class="flex justify-center" title={info?.deviceName ?? 'TankView'}>
              <Activity size={16} aria-hidden="true" />
            </div>
          )}
        </div>
      </aside>

      {/* Mobile Native Modal <dialog> Navigation Drawer */}
      <dialog
        ref={drawerDialogRef}
        id="tv-mobile-drawer"
        aria-label="Navigation menu"
        class="tv-drawer-dialog"
        onCancel={(e) => {
          e.preventDefault();
          setDrawerOpen(false);
        }}
        onClick={(e) => {
          if (e.target === drawerDialogRef.current) {
            setDrawerOpen(false);
          }
        }}
      >
        <div
          class="tv-drawer-sheet border-r"
          style={{
            backgroundColor: 'var(--tv-surface)',
            borderColor: 'var(--tv-border)',
            color: 'var(--tv-text)',
          }}
        >
          <div
            class="h-16 flex items-center justify-between px-4 border-b shrink-0"
            style={{ borderColor: 'var(--tv-border)' }}
          >
            <TankViewLogo size={28} />
            <IconButton
              label="Close navigation menu"
              icon={<X size={20} aria-hidden="true" />}
              onClick={() => setDrawerOpen(false)}
            />
          </div>
          {renderNavList(true)}
          <div
            class="p-3.5 border-t flex items-center justify-between gap-2 shrink-0"
            style={{ borderColor: 'var(--tv-border)' }}
          >
            {user ? (
              <>
                <div class="min-w-0">
                  <div class="text-sm font-semibold truncate">{user.username}</div>
                  <div class="text-xs truncate" style={{ color: 'var(--tv-text-muted)' }}>
                    {formatRole(user.role)}
                  </div>
                </div>
                <Button
                  variant="secondary"
                  size="sm"
                  onClick={() => {
                    setDrawerOpen(false);
                    void logoutSession();
                  }}
                >
                  <LogOut size={14} aria-hidden="true" />
                  Sign out
                </Button>
              </>
            ) : (
              <>
                <div class="min-w-0">
                  <div class="text-sm font-semibold truncate">Guest</div>
                  <div class="text-xs truncate" style={{ color: 'var(--tv-text-muted)' }}>
                    Read-only
                  </div>
                </div>
                <Button
                  variant="primary"
                  size="sm"
                  onClick={() => {
                    setDrawerOpen(false);
                    navigate('/login');
                  }}
                >
                  <LogIn size={14} aria-hidden="true" />
                  Sign in
                </Button>
              </>
            )}
          </div>
        </div>
      </dialog>

      {/* Main Content Shell */}
      <div class="flex-1 flex flex-col min-w-0">
        <header
          class="sticky top-0 z-20 h-16 flex items-center justify-between gap-3 px-4 sm:px-6 border-b"
          style={{
            backgroundColor: 'var(--tv-surface)',
            borderColor: 'var(--tv-border)',
          }}
        >
          <div class="flex items-center gap-2.5 min-w-0">
            <div class="lg:hidden flex items-center gap-2">
              <IconButton
                label="Open navigation menu"
                aria-expanded={drawerOpen}
                aria-controls="tv-mobile-drawer"
                icon={<Menu size={20} aria-hidden="true" />}
                onClick={() => setDrawerOpen(true)}
              />
              <TankViewLogo size={26} showWordmark={false} />
            </div>
            <div class="min-w-0">
              <div class="text-sm font-semibold truncate" style={{ color: 'var(--tv-text)' }}>
                {info?.deviceName ?? 'TankView 2.0'}
              </div>
            </div>
          </div>

          <div class="flex items-center gap-2 shrink-0">
            <ConnectionIndicator
              status={conn}
              ageMs={dataAgeMs.value}
              retryInSec={nextRetrySec.value}
            />

            <IconButton
              label={isDark ? 'Switch to light theme' : 'Switch to dark theme'}
              aria-pressed={isDark}
              icon={isDark ? <Sun size={18} aria-hidden="true" /> : <Moon size={18} aria-hidden="true" />}
              onClick={toggleThemeComfort}
            />

            {user ? (
              <div class="hidden sm:flex items-center gap-2 pl-2 border-l" style={{ borderColor: 'var(--tv-border)' }}>
                <div class="text-right leading-tight">
                  <div class="text-xs font-semibold">{user.username}</div>
                  <div class="text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>
                    {formatRole(user.role)}
                  </div>
                </div>
                <IconButton
                  label="Sign out"
                  icon={<LogOut size={17} aria-hidden="true" />}
                  onClick={() => void logoutSession()}
                />
              </div>
            ) : (
              <div class="flex items-center gap-2 pl-2 border-l" style={{ borderColor: 'var(--tv-border)' }}>
                <span
                  class="hidden md:inline text-[11px] font-medium px-2 py-0.5 rounded-full"
                  style={{
                    backgroundColor: 'var(--tv-surface-subtle)',
                    color: 'var(--tv-text-muted)',
                  }}
                >
                  Read-Only
                </span>
                <Button variant="primary" size="sm" onClick={() => navigate('/login')}>
                  <LogIn size={14} aria-hidden="true" />
                  Sign In
                </Button>
              </div>
            )}
          </div>
        </header>

        <main id="main-content" class="flex-1 p-4 sm:p-6 max-w-7xl w-full mx-auto">
          {conn === 'DISCONNECTED' && (
            <Alert variant="danger" title="Controller Disconnected" className="mb-4">
              Live updates are paused. Verify your device is connected to the local TankView Wi-Fi network.
            </Alert>
          )}
          {conn === 'STALE_DATA' && (
            <Alert variant="warning" title="Telemetry Stale" className="mb-4">
              No fresh telemetry frame has arrived recently. Values shown reflect the last known controller snapshot.
            </Alert>
          )}
          {children}
        </main>
      </div>
    </div>
  );
}

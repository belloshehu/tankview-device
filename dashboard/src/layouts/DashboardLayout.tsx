import type { ComponentChildren, JSX } from 'preact';
import { Home, Lock, LogOut, Moon, Power, Settings, Sun } from 'lucide-preact';
import { currentUser, isAuthenticated } from '../stores/authStore';
import { navigate } from '../app/router';
import { connectionStatus, dataAgeMs, nextRetrySec } from '../stores/connectionStore';
import { deviceInfo } from '../stores/deviceStore';
import { resolvedTheme, toggleThemeComfort } from '../stores/preferencesStore';
import { logoutSession } from '../services/authService';
import { TankViewLogo } from '../components/brand/TankViewLogo';
import { Alert } from '../components/ui/Feedback';
import { Button, IconButton } from '../components/ui/Buttons';
import { NavigationItem } from '../components/ui/DataDisplay';
import { ConnectionIndicator } from '../components/ui/StatusIndicators';

interface DomesticTab {
  path: string;
  label: string;
  icon: typeof Home;
  protectedTab?: boolean;
}

// Phase 18.1 Section 5: Strictly 3 primary navigation items — Home, Control, Settings
const DOMESTIC_TABS: readonly DomesticTab[] = [
  { path: '/overview', label: 'Home', icon: Home },
  { path: '/pump', label: 'Control', icon: Power, protectedTab: true },
  { path: '/settings', label: 'Settings', icon: Settings, protectedTab: true },
];

export interface DashboardLayoutProps {
  currentPath: string;
  children: ComponentChildren;
}

export function DashboardLayout({ currentPath, children }: DashboardLayoutProps): JSX.Element {
  const user = currentUser.value;
  const signedIn = isAuthenticated.value;
  const info = deviceInfo.value;
  const isDark = resolvedTheme.value === 'dark';
  const conn = connectionStatus.value;

  const isTabActive = (tabPath: string): boolean => {
    if (tabPath === '/settings') {
      return (
        currentPath === '/settings' ||
        currentPath.startsWith('/settings/') ||
        currentPath === '/diagnostics' ||
        currentPath === '/safety' ||
        currentPath === '/wizard'
      );
    }
    return currentPath === tabPath;
  };

  return (
    <div
      class="min-h-screen flex overflow-x-hidden"
      style={{ backgroundColor: 'var(--tv-bg)', color: 'var(--tv-text)' }}
    >
      <a href="#main-content" class="skip-link">
        Skip to main content
      </a>

      {/* Desktop Sidebar (3 clean domestic tabs) */}
      <aside
        aria-label="Dashboard sidebar"
        class="hidden lg:flex flex-col border-r shrink-0 sticky top-0 h-screen w-56"
        style={{
          backgroundColor: 'var(--tv-surface)',
          borderColor: 'var(--tv-border)',
        }}
      >
        <div
          class="h-16 flex items-center px-4 border-b"
          style={{ borderColor: 'var(--tv-border)' }}
        >
          <TankViewLogo size={30} showWordmark />
        </div>

        <nav aria-label="Primary navigation" class="flex flex-col gap-1.5 p-3 flex-1">
          {DOMESTIC_TABS.map((tab) => {
            const Icon = tab.icon;
            return (
              <NavigationItem
                key={tab.path}
                href={`#${tab.path}`}
                label={tab.label}
                icon={<Icon size={18} aria-hidden="true" />}
                active={isTabActive(tab.path)}
              />
            );
          })}
        </nav>

        <div
          class="p-3.5 border-t text-xs space-y-1"
          style={{ borderColor: 'var(--tv-border)', color: 'var(--tv-text-muted)' }}
        >
          <div class="font-medium truncate" style={{ color: 'var(--tv-text)' }}>
            {info?.deviceName ?? 'TankView'}
          </div>
          <div class="font-mono text-[11px] truncate">
            {info?.deviceId ?? 'LOCAL'} · v{info?.firmwareVersion ?? '2.0'}
          </div>
        </div>
      </aside>

      {/* Main Content Shell */}
      <div class="flex-1 flex flex-col min-w-0">
        <header
          class="sticky top-0 z-20 h-14 sm:h-16 flex items-center justify-between gap-2 px-3 sm:px-6 border-b"
          style={{
            backgroundColor: 'var(--tv-surface)',
            borderColor: 'var(--tv-border)',
          }}
        >
          <div class="flex items-center gap-2 min-w-0">
            <div class="lg:hidden flex items-center gap-1.5 min-w-0">
              <TankViewLogo size={24} showWordmark={false} />
              <span class="text-sm font-bold truncate" style={{ color: 'var(--tv-text)' }}>
                TankView
              </span>
            </div>
            <div class="hidden lg:block min-w-0">
              <div class="text-sm font-semibold truncate" style={{ color: 'var(--tv-text)' }}>
                {info?.deviceName ?? 'TankView Water Controller'}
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

            {signedIn && user ? (
              <Button variant="secondary" size="sm" onClick={() => void logoutSession()}>
                <LogOut size={14} aria-hidden="true" />
                <span class="hidden sm:inline">Sign Out</span>
              </Button>
            ) : (
              <Button variant="primary" size="sm" onClick={() => navigate('/login')}>
                <Lock size={14} aria-hidden="true" />
                <span>Admin</span>
              </Button>
            )}
          </div>
        </header>

        <main id="main-content" class="flex-1 p-4 sm:p-6 pb-24 lg:pb-6 max-w-5xl w-full mx-auto">
          {conn === 'DISCONNECTED' && (
            <Alert variant="danger" title="Controller Disconnected" className="mb-4">
              Unable to reach TankView. Check that your phone or computer is connected to the TankView Wi-Fi network.
            </Alert>
          )}
          {conn === 'STALE_DATA' && (
            <Alert variant="warning" title="Readings Delayed" className="mb-4">
              Showing the last reading received from TankView.
            </Alert>
          )}
          {children}
        </main>

        {/* Mobile-First Bottom Tab Bar (Home · Control · Settings) */}
        <nav
          aria-label="Mobile navigation"
          class="lg:hidden fixed bottom-0 inset-x-0 z-30 border-t grid grid-cols-3 h-16"
          style={{
            backgroundColor: 'var(--tv-surface)',
            borderColor: 'var(--tv-border)',
          }}
        >
          {DOMESTIC_TABS.map((tab) => {
            const Icon = tab.icon;
            const active = isTabActive(tab.path);
            return (
              <a
                key={tab.path}
                href={`#${tab.path}`}
                aria-current={active ? 'page' : undefined}
                class="flex flex-col items-center justify-center gap-0.5 text-xs font-medium transition-colors"
                style={{
                  color: active ? 'var(--tv-primary)' : 'var(--tv-text-muted)',
                }}
              >
                <span class="relative">
                  <Icon size={20} aria-hidden="true" />
                  {tab.protectedTab && !signedIn && (
                    <Lock
                      size={10}
                      aria-hidden="true"
                      class="absolute -top-1 -right-2"
                      style={{ color: 'var(--tv-text-muted)' }}
                    />
                  )}
                </span>
                <span>{tab.label}</span>
              </a>
            );
          })}
        </nav>
      </div>
    </div>
  );
}

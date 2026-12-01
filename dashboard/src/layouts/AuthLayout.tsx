import type { ComponentChildren, JSX } from 'preact';
import { Moon, ShieldCheck, Sun, WifiOff } from 'lucide-preact';
import { deviceInfo } from '../stores/deviceStore';
import { resolvedTheme, toggleThemeComfort } from '../stores/preferencesStore';
import { TankViewLogo } from '../components/brand/TankViewLogo';
import { IconButton } from '../components/ui/Buttons';

export interface AuthLayoutProps {
  title: string;
  subtitle?: string;
  children: ComponentChildren;
}

export function AuthLayout({ title, subtitle, children }: AuthLayoutProps): JSX.Element {
  const isDark = resolvedTheme.value === 'dark';
  const info = deviceInfo.value;

  return (
    <div
      class="min-h-screen flex flex-col justify-between px-4 py-6 sm:px-6"
      style={{ backgroundColor: 'var(--tv-bg)', color: 'var(--tv-text)' }}
    >
      <header class="w-full max-w-md mx-auto flex items-center justify-between gap-3">
        <TankViewLogo size={34} subtitle="Sightek Nigeria Limited" />
        <IconButton
          label={isDark ? 'Switch to light theme' : 'Switch to dark theme'}
          aria-pressed={isDark}
          variant="secondary"
          icon={isDark ? <Sun size={18} aria-hidden="true" /> : <Moon size={18} aria-hidden="true" />}
          onClick={toggleThemeComfort}
        />
      </header>

      <main id="main-content" class="w-full max-w-md mx-auto my-8">
        <div
          class="rounded-2xl border p-6 sm:p-7"
          style={{
            backgroundColor: 'var(--tv-surface)',
            borderColor: 'var(--tv-border)',
            boxShadow: 'var(--tv-shadow-md)',
          }}
        >
          <div class="mb-5">
            <h1 class="text-xl font-bold tracking-tight" style={{ color: 'var(--tv-text)' }}>
              {title}
            </h1>
            {subtitle && (
              <p class="text-sm mt-1" style={{ color: 'var(--tv-text-secondary)' }}>
                {subtitle}
              </p>
            )}
          </div>
          {children}
        </div>
      </main>

      <footer class="w-full max-w-md mx-auto text-center text-xs space-y-1.5" style={{ color: 'var(--tv-text-muted)' }}>
        <div class="inline-flex items-center justify-center gap-3 flex-wrap">
          <span class="inline-flex items-center gap-1">
            <WifiOff size={13} aria-hidden="true" />
            100% Local Offline Operation
          </span>
          <span class="inline-flex items-center gap-1">
            <ShieldCheck size={13} aria-hidden="true" />
            Local Authentication
          </span>
        </div>
        {info && (
          <div>
            Device: <span class="font-mono">{info.deviceId}</span> · FW {info.firmwareVersion}
          </div>
        )}
      </footer>
    </div>
  );
}

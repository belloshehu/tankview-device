import type { JSX } from 'preact';
import { Monitor, Moon, Sun } from 'lucide-preact';
import {
  resolvedTheme,
  setThemePreference,
  setTimeFormat,
  systemPrefersDark,
  themePreference,
  timeFormat,
  type ThemePreference,
  type TimeFormatPreference,
} from '../stores/preferencesStore';
import { Alert, Card, PageHeader, Select } from '../components/ui';

export function PreferencesPage(): JSX.Element {
  const currentTheme = themePreference.value;
  const osResolvedLabel = systemPrefersDark.value ? 'Dark' : 'Light';
  const currentTimeFmt = timeFormat.value;

  const themeOptions: ReadonlyArray<{
    value: ThemePreference;
    label: string;
    desc: string;
    Icon: typeof Monitor;
  }> = [
    {
      value: 'system',
      label: `System (Currently ${osResolvedLabel})`,
      desc: 'Follow your device operating system appearance automatically.',
      Icon: Monitor,
    },
    {
      value: 'light',
      label: 'Light',
      desc: 'High-clarity light palette optimized for daytime and utility-room use.',
      Icon: Sun,
    },
    {
      value: 'dark',
      label: 'Dark',
      desc: 'Low-glare slate palette optimized for dim environments and night monitoring.',
      Icon: Moon,
    },
  ];

  return (
    <div class="space-y-5">
      <PageHeader
        title="Display Preferences"
        description="Browser-local display preferences. No credentials or session tokens are stored in browser storage."
      />

      <Card
        title="Appearance Theme"
        subtitle={`Currently rendering: ${resolvedTheme.value === 'dark' ? 'Dark' : 'Light'} mode`}
      >
        <fieldset class="space-y-2.5">
          <legend class="visually-hidden">Select appearance theme</legend>
          <div class="grid grid-cols-1 md:grid-cols-3 gap-3">
            {themeOptions.map((opt) => {
              const Icon = opt.Icon;
              const selected = currentTheme === opt.value;
              return (
                <label
                  key={opt.value}
                  class="flex items-start gap-3 rounded-xl border p-3.5 cursor-pointer transition-colors"
                  style={{
                    backgroundColor: selected ? 'var(--tv-primary-soft)' : 'var(--tv-surface)',
                    borderColor: selected ? 'var(--tv-primary)' : 'var(--tv-border)',
                  }}
                >
                  <input
                    type="radio"
                    name="tv-theme-pref"
                    value={opt.value}
                    checked={selected}
                    onChange={() => setThemePreference(opt.value)}
                    class="mt-1"
                    style={{ accentColor: 'var(--tv-primary)' }}
                  />
                  <div class="min-w-0">
                    <div class="flex items-center gap-1.5 text-sm font-semibold" style={{ color: 'var(--tv-text)' }}>
                      <Icon size={15} aria-hidden="true" />
                      <span>{opt.label}</span>
                    </div>
                    <p class="text-xs mt-1" style={{ color: 'var(--tv-text-secondary)' }}>
                      {opt.desc}
                    </p>
                  </div>
                </label>
              );
            })}
          </div>
        </fieldset>
      </Card>

      <Card title="Time & Formatting">
        <div class="max-w-sm">
          <Select
            label="Timestamp Format"
            value={currentTimeFmt}
            onChange={(val) => setTimeFormat(val as TimeFormatPreference)}
            options={[
              { value: '24h', label: '24-hour clock (14:30:05)' },
              { value: '12h', label: '12-hour clock (2:30:05 PM)' },
            ]}
            helperText="Stored locally in this browser only."
          />
        </div>
      </Card>

      <Alert variant="info" title="Security & Storage Guarantee">
        Only non-sensitive display settings (theme and time format) are persisted in localStorage. Authentication
        cookies remain HttpOnly on the ESP32 controller and CSRF tokens stay in ephemeral memory only.
      </Alert>
    </div>
  );
}

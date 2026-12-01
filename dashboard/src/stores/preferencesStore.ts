import { computed, signal } from '@preact/signals';

export type ThemePreference = 'system' | 'light' | 'dark';
export type ResolvedTheme = 'light' | 'dark';
export type TimeFormatPreference = '24h' | '12h';

const THEME_STORAGE_KEY = 'tv_theme_scheme';
const TIME_FMT_STORAGE_KEY = 'tv_time_format';

function readStorage(key: string): string | null {
  try {
    return window.localStorage.getItem(key);
  } catch {
    return null;
  }
}

function writeStorage(key: string, value: string): void {
  try {
    window.localStorage.setItem(key, value);
  } catch {
    // Ignore storage quota / private-mode restrictions
  }
}

function removeStorage(key: string): void {
  try {
    window.localStorage.removeItem(key);
  } catch {
    // Ignore storage restrictions
  }
}

function getSystemDark(): boolean {
  if (typeof window === 'undefined' || typeof window.matchMedia !== 'function') {
    return false;
  }
  return window.matchMedia('(prefers-color-scheme: dark)').matches;
}

function loadInitialTheme(): ThemePreference {
  const saved = readStorage(THEME_STORAGE_KEY);
  if (saved === 'light' || saved === 'dark') return saved;
  return 'system';
}

function loadInitialTimeFormat(): TimeFormatPreference {
  const saved = readStorage(TIME_FMT_STORAGE_KEY);
  return saved === '12h' ? '12h' : '24h';
}

export const themePreference = signal<ThemePreference>(loadInitialTheme());
export const systemPrefersDark = signal<boolean>(getSystemDark());
export const timeFormat = signal<TimeFormatPreference>(loadInitialTimeFormat());
export const sidebarCollapsed = signal<boolean>(false);

export const resolvedTheme = computed<ResolvedTheme>(() => {
  const pref = themePreference.value;
  if (pref === 'light') return 'light';
  if (pref === 'dark') return 'dark';
  return systemPrefersDark.value ? 'dark' : 'light';
});

function syncColorSchemeMeta(pref: ThemePreference): void {
  if (typeof document === 'undefined') return;
  let meta = document.querySelector<HTMLMetaElement>('meta[name="color-scheme"]');
  if (!meta) {
    meta = document.createElement('meta');
    meta.name = 'color-scheme';
    document.head.appendChild(meta);
  }
  meta.content = pref === 'system' ? 'light dark' : pref;
}

export function setThemePreference(next: ThemePreference): void {
  themePreference.value = next;
  if (next === 'system') {
    removeStorage(THEME_STORAGE_KEY);
  } else {
    writeStorage(THEME_STORAGE_KEY, next);
  }
  syncColorSchemeMeta(next);
}

/**
 * Comfort two-state toggle for the top bar: flips between light and dark based
 * on the currently resolved appearance. Users can revert to OS-following mode
 * anytime in Preferences.
 */
export function toggleThemeComfort(): void {
  const next: ThemePreference = resolvedTheme.value === 'dark' ? 'light' : 'dark';
  setThemePreference(next);
}

export function setTimeFormat(fmt: TimeFormatPreference): void {
  timeFormat.value = fmt;
  writeStorage(TIME_FMT_STORAGE_KEY, fmt);
}

export function toggleSidebarCollapsed(): void {
  sidebarCollapsed.value = !sidebarCollapsed.value;
}

let listenersBound = false;

export function initPreferencesListeners(): void {
  syncColorSchemeMeta(themePreference.value);
  if (listenersBound || typeof window === 'undefined') return;
  listenersBound = true;

  if (typeof window.matchMedia === 'function') {
    const mq = window.matchMedia('(prefers-color-scheme: dark)');
    const onMqChange = (e: MediaQueryListEvent) => {
      systemPrefersDark.value = e.matches;
    };
    if (typeof mq.addEventListener === 'function') {
      mq.addEventListener('change', onMqChange);
    }
  }

  window.addEventListener('storage', (event: StorageEvent) => {
    if (event.key === THEME_STORAGE_KEY) {
      const next: ThemePreference =
        event.newValue === 'light' || event.newValue === 'dark' ? event.newValue : 'system';
      themePreference.value = next;
      syncColorSchemeMeta(next);
    } else if (event.key === TIME_FMT_STORAGE_KEY) {
      timeFormat.value = event.newValue === '12h' ? '12h' : '24h';
    }
  });
}

import { computed, signal } from '@preact/signals';
import type {
  AuthLifecycleState,
  AuthStatusResponse,
  AuthUserProfile,
  Permission,
  SetupStatusResponse,
  UserRole,
} from '../types/auth';

export const authState = signal<AuthLifecycleState>('INITIALIZING');
export const currentUser = signal<AuthUserProfile | null>(null);
// CSRF token is kept strictly in JS memory — NEVER stored in localStorage or URLs.
export const csrfToken = signal<string | null>(null);
export const sessionId = signal<string | null>(null);
export const authStatus = signal<AuthStatusResponse | null>(null);
export const setupStatus = signal<SetupStatusResponse | null>(null);
export const authError = signal<string | null>(null);

export const PUBLIC_MONITORING_PERMISSIONS: readonly Permission[] = [
  'DEVICE_READ',
  'SENSOR_READ',
  'PUMP_READ',
  'SAFETY_READ',
  'HISTORY_READ',
  'STATISTICS_READ',
  'PREDICTION_READ',
];

export const isAuthenticated = computed<boolean>(
  () => authState.value === 'AUTHENTICATED' && currentUser.value !== null,
);

export const mustChangePassword = computed<boolean>(
  () => Boolean(isAuthenticated.value && currentUser.value?.mustChangePassword),
);

export const currentRole = computed<UserRole | null>(() => currentUser.value?.role ?? null);

export function hasPermission(perm: Permission): boolean {
  const user = currentUser.value;
  if (!user) return false;
  return user.permissions.includes(perm);
}

export function hasAnyPermission(perms: readonly Permission[]): boolean {
  return perms.some((p) => hasPermission(p));
}

export function canViewPermission(perm: Permission): boolean {
  if (hasPermission(perm)) return true;
  return !isAuthenticated.value && PUBLIC_MONITORING_PERMISSIONS.includes(perm);
}

export function canViewAnyPermission(perms: readonly Permission[]): boolean {
  return perms.some((p) => canViewPermission(p));
}

export function setAuthenticatedSession(
  user: AuthUserProfile,
  nextSessionId: string,
  nextCsrfToken: string,
): void {
  currentUser.value = user;
  sessionId.value = nextSessionId;
  csrfToken.value = nextCsrfToken;
  authError.value = null;
  authState.value = 'AUTHENTICATED';
}

export function clearAuthSession(nextState: AuthLifecycleState = 'UNAUTHENTICATED'): void {
  currentUser.value = null;
  sessionId.value = null;
  csrfToken.value = null;
  authState.value = nextState;
}

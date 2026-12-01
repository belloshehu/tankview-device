import { signal } from '@preact/signals';
import type { Permission } from '../types/auth';
import { authState, hasAnyPermission } from '../stores/authStore';

export type RouteId =
  | 'login'
  | 'setup'
  | 'recovery'
  | 'overview'
  | 'monitoring'
  | 'pump'
  | 'analytics'
  | 'predictions'
  | 'maintenance'
  | 'safety'
  | 'settings'
  | 'settings-sensors'
  | 'settings-calibration'
  | 'settings-tank'
  | 'settings-pump'
  | 'settings-energy'
  | 'settings-connectivity'
  | 'settings-users'
  | 'settings-storage'
  | 'diagnostics'
  | 'preferences'
  | 'access-denied'
  | 'not-found';

export interface RouteDefinition {
  id: RouteId;
  path: string;
  title: string;
  publicOnly?: boolean;
  requiresAuth?: boolean;
  anyPermission?: readonly Permission[];
}

export const ROUTES: readonly RouteDefinition[] = [
  { id: 'login', path: '/login', title: 'Sign In', publicOnly: true },
  { id: 'setup', path: '/setup', title: 'Initial Administrator Setup', publicOnly: true },
  { id: 'recovery', path: '/recovery', title: 'Offline Password Recovery', publicOnly: true },
  { id: 'overview', path: '/overview', title: 'Overview', requiresAuth: true, anyPermission: ['DEVICE_READ'] },
  { id: 'monitoring', path: '/monitoring', title: 'Live Monitoring', requiresAuth: true, anyPermission: ['SENSOR_READ'] },
  { id: 'pump', path: '/pump', title: 'Pump Control', requiresAuth: true, anyPermission: ['PUMP_READ'] },
  {
    id: 'analytics',
    path: '/analytics',
    title: 'Analytics & History',
    requiresAuth: true,
    anyPermission: ['HISTORY_READ', 'STATISTICS_READ'],
  },
  {
    id: 'predictions',
    path: '/predictions',
    title: 'Predictive Intelligence',
    requiresAuth: true,
    anyPermission: ['PREDICTION_READ'],
  },
  {
    id: 'maintenance',
    path: '/maintenance',
    title: 'Predictive Maintenance',
    requiresAuth: true,
    anyPermission: ['PREDICTION_READ'],
  },
  { id: 'safety', path: '/safety', title: 'Safety & Faults', requiresAuth: true, anyPermission: ['SAFETY_READ'] },
  {
    id: 'settings',
    path: '/settings',
    title: 'Settings',
    requiresAuth: true,
    anyPermission: ['SENSOR_CONFIGURE', 'SENSOR_CALIBRATE', 'PUMP_CONFIGURE', 'NETWORK_CONFIGURE', 'USER_MANAGE'],
  },
  {
    id: 'settings-sensors',
    path: '/settings/sensors',
    title: 'Sensor Configuration',
    requiresAuth: true,
    anyPermission: ['SENSOR_CONFIGURE'],
  },
  {
    id: 'settings-calibration',
    path: '/settings/calibration',
    title: 'Sensor Calibration',
    requiresAuth: true,
    anyPermission: ['SENSOR_CALIBRATE'],
  },
  {
    id: 'settings-tank',
    path: '/settings/tank',
    title: 'Tank Geometry',
    requiresAuth: true,
    anyPermission: ['SENSOR_CONFIGURE', 'PUMP_CONFIGURE'],
  },
  {
    id: 'settings-pump',
    path: '/settings/pump',
    title: 'Pump & Safety Settings',
    requiresAuth: true,
    anyPermission: ['PUMP_CONFIGURE'],
  },
  {
    id: 'settings-energy',
    path: '/settings/energy',
    title: 'Energy & Tariff Settings',
    requiresAuth: true,
    anyPermission: ['PUMP_CONFIGURE', 'STATISTICS_READ'],
  },
  {
    id: 'settings-connectivity',
    path: '/settings/connectivity',
    title: 'Connectivity & Wi-Fi',
    requiresAuth: true,
    anyPermission: ['NETWORK_CONFIGURE', 'NETWORK_READ'],
  },
  {
    id: 'settings-users',
    path: '/settings/users',
    title: 'User Management',
    requiresAuth: true,
    anyPermission: ['USER_MANAGE', 'SECURITY_AUDIT_READ'],
  },
  {
    id: 'settings-storage',
    path: '/settings/storage',
    title: 'Storage & Config Backup',
    requiresAuth: true,
    anyPermission: ['SYSTEM_DIAGNOSTICS', 'SECURITY_CONFIGURE'],
  },
  {
    id: 'diagnostics',
    path: '/diagnostics',
    title: 'System Diagnostics',
    requiresAuth: true,
    anyPermission: ['SYSTEM_DIAGNOSTICS'],
  },
  { id: 'preferences', path: '/preferences', title: 'Preferences', requiresAuth: true },
  { id: 'access-denied', path: '/access-denied', title: 'Access Denied', requiresAuth: true },
];

export function normalizeHashPath(hash: string): string {
  const cleaned = hash.replace(/^#/, '').split('?')[0] ?? '';
  if (!cleaned || cleaned === '/') return '/overview';
  return cleaned.startsWith('/') ? cleaned : `/${cleaned}`;
}

export const currentPath = signal<string>(
  typeof window !== 'undefined' ? normalizeHashPath(window.location.hash) : '/overview',
);

let routerInitialized = false;

export function initHashRouter(): void {
  if (typeof window === 'undefined') return;
  currentPath.value = normalizeHashPath(window.location.hash);
  if (routerInitialized) return;
  routerInitialized = true;
  window.addEventListener('hashchange', () => {
    currentPath.value = normalizeHashPath(window.location.hash);
  });
}

export function navigate(path: string): void {
  const target = path.startsWith('/') ? path : `/${path}`;
  if (typeof window !== 'undefined') {
    window.location.hash = `#${target}`;
  }
  currentPath.value = target;
}

export interface ResolvedRoute {
  routeId: RouteId;
  path: string;
  title: string;
  isAuthLayout: boolean;
}

export function resolveActiveRoute(requestedPath: string): ResolvedRoute {
  const state = authState.value;

  if (state === 'SETUP_REQUIRED') {
    return {
      routeId: 'setup',
      path: '/setup',
      title: 'Initial Administrator Setup',
      isAuthLayout: true,
    };
  }

  if (
    state === 'UNAUTHENTICATED' ||
    state === 'AUTHENTICATING' ||
    state === 'SESSION_EXPIRED' ||
    state === 'TRANSPORT_RESTRICTED' ||
    state === 'CONNECTION_UNAVAILABLE'
  ) {
    if (requestedPath === '/recovery') {
      return {
        routeId: 'recovery',
        path: '/recovery',
        title: 'Offline Password Recovery',
        isAuthLayout: true,
      };
    }
    return {
      routeId: 'login',
      path: '/login',
      title: 'Sign In',
      isAuthLayout: true,
    };
  }

  // Authenticated state: redirect auth-only pages to /overview
  if (requestedPath === '/login' || requestedPath === '/setup' || requestedPath === '/recovery') {
    return {
      routeId: 'overview',
      path: '/overview',
      title: 'Overview',
      isAuthLayout: false,
    };
  }

  const matched = ROUTES.find((r) => r.path === requestedPath);
  if (!matched) {
    return {
      routeId: 'not-found',
      path: requestedPath,
      title: 'Page Not Found',
      isAuthLayout: false,
    };
  }

  if (matched.anyPermission && !hasAnyPermission(matched.anyPermission)) {
    return {
      routeId: 'access-denied',
      path: '/access-denied',
      title: 'Access Denied',
      isAuthLayout: false,
    };
  }

  return {
    routeId: matched.id,
    path: matched.path,
    title: matched.title,
    isAuthLayout: false,
  };
}

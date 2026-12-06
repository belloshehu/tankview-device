import { signal } from '@preact/signals';
import type { Permission } from '../types/auth';
import { authState, hasAnyPermission, isAuthenticated } from '../stores/authStore';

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
  | 'settings-firmware'
  | 'diagnostics'
  | 'preferences'
  | 'access-denied'
  | 'not-found';

export interface RouteDefinition {
  id: RouteId;
  path: string;
  title: string;
  publicOnly?: boolean;
  publicAccess?: boolean;
  requiresAuth?: boolean;
  anyPermission?: readonly Permission[];
}

export const ROUTES: readonly RouteDefinition[] = [
  { id: 'login', path: '/login', title: 'Sign In', publicOnly: true },
  { id: 'setup', path: '/setup', title: 'Initial Administrator Setup', publicOnly: true },
  { id: 'recovery', path: '/recovery', title: 'Offline Password Recovery', publicOnly: true },
  { id: 'overview', path: '/overview', title: 'Overview', publicAccess: true, anyPermission: ['DEVICE_READ'] },
  { id: 'monitoring', path: '/monitoring', title: 'Live Monitoring', publicAccess: true, anyPermission: ['SENSOR_READ'] },
  { id: 'pump', path: '/pump', title: 'Pump Status', publicAccess: true, anyPermission: ['PUMP_READ'] },
  {
    id: 'analytics',
    path: '/analytics',
    title: 'Analytics & History',
    publicAccess: true,
    anyPermission: ['HISTORY_READ', 'STATISTICS_READ'],
  },
  {
    id: 'predictions',
    path: '/predictions',
    title: 'Predictive Intelligence',
    publicAccess: true,
    anyPermission: ['PREDICTION_READ'],
  },
  {
    id: 'maintenance',
    path: '/maintenance',
    title: 'Predictive Maintenance',
    publicAccess: true,
    anyPermission: ['PREDICTION_READ'],
  },
  { id: 'safety', path: '/safety', title: 'Safety & Faults', publicAccess: true, anyPermission: ['SAFETY_READ'] },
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
    id: 'settings-firmware',
    path: '/settings/firmware',
    title: 'Firmware & Security',
    requiresAuth: true,
    anyPermission: ['SECURITY_CONFIGURE', 'FIRMWARE_UPDATE', 'SYSTEM_DIAGNOSTICS'],
  },
  {
    id: 'diagnostics',
    path: '/diagnostics',
    title: 'System Diagnostics',
    requiresAuth: true,
    anyPermission: ['SYSTEM_DIAGNOSTICS'],
  },
  { id: 'preferences', path: '/preferences', title: 'Preferences', publicAccess: true },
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
  const signedIn = isAuthenticated.value;

  if (state === 'CONNECTION_UNAVAILABLE') {
    return {
      routeId: 'login',
      path: '/login',
      title: 'Controller Unreachable',
      isAuthLayout: true,
    };
  }

  // Auth pages: accessible when signed out; redirect to /overview when already signed in
  if (requestedPath === '/login' || requestedPath === '/setup' || requestedPath === '/recovery') {
    if (signedIn) {
      return {
        routeId: 'overview',
        path: '/overview',
        title: 'Overview',
        isAuthLayout: false,
      };
    }
    if (requestedPath === '/recovery') {
      return {
        routeId: 'recovery',
        path: '/recovery',
        title: 'Offline Password Recovery',
        isAuthLayout: true,
      };
    }
    if (requestedPath === '/setup' || state === 'SETUP_REQUIRED') {
      return {
        routeId: 'setup',
        path: '/setup',
        title: 'Initial Administrator Setup',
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

  const matched = ROUTES.find((r) => r.path === requestedPath);
  if (!matched) {
    return {
      routeId: 'not-found',
      path: requestedPath,
      title: 'Page Not Found',
      isAuthLayout: false,
    };
  }

  // Public read-only monitoring routes are accessible without signing in
  if (matched.publicAccess) {
    if (signedIn && matched.anyPermission && !hasAnyPermission(matched.anyPermission)) {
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

  // Protected / admin routes require an authenticated session
  if (!signedIn) {
    if (state === 'SETUP_REQUIRED') {
      return {
        routeId: 'setup',
        path: '/setup',
        title: 'Initial Administrator Setup',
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

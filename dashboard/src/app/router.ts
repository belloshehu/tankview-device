import { signal } from '@preact/signals';
import type { Permission } from '../types/auth';
import {
  authState,
  hasAnyPermission,
  isAuthenticated,
  mustChangePassword,
} from '../stores/authStore';

export type RouteId =
  | 'login'
  | 'change-password'
  | 'setup'
  | 'recovery'
  | 'overview'
  | 'monitoring'
  | 'pump'
  | 'wizard'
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
  | 'settings-display'
  | 'settings-security'
  | 'settings-advanced'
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

// Phase 18.1: 3-tab domestic architecture — Home (public), Control (admin), Settings (admin)
export const ROUTES: readonly RouteDefinition[] = [
  { id: 'login', path: '/login', title: 'Administrator Unlock', publicOnly: true },
  { id: 'change-password', path: '/change-password', title: 'Change Administrator Password', requiresAuth: true },
  { id: 'setup', path: '/setup', title: 'Initial Administrator Setup', publicOnly: true },
  { id: 'recovery', path: '/recovery', title: 'Offline Password Recovery', publicOnly: true },
  { id: 'overview', path: '/overview', title: 'Home', publicAccess: true, anyPermission: ['DEVICE_READ'] },
  {
    id: 'pump',
    path: '/pump',
    title: 'Control',
    requiresAuth: true,
    anyPermission: ['PUMP_START', 'PUMP_STOP', 'PUMP_MODE_CHANGE', 'PUMP_READ'],
  },
  {
    id: 'wizard',
    path: '/wizard',
    title: 'Guided Initial Setup',
    requiresAuth: true,
    anyPermission: ['SENSOR_CONFIGURE', 'PUMP_CONFIGURE'],
  },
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
    title: 'Water Level Sensor',
    requiresAuth: true,
    anyPermission: ['SENSOR_CONFIGURE'],
  },
  {
    id: 'settings-tank',
    path: '/settings/tank',
    title: 'Tank Settings',
    requiresAuth: true,
    anyPermission: ['SENSOR_CONFIGURE', 'PUMP_CONFIGURE'],
  },
  {
    id: 'settings-pump',
    path: '/settings/pump',
    title: 'Pumping Settings',
    requiresAuth: true,
    anyPermission: ['PUMP_CONFIGURE'],
  },
  {
    id: 'settings-connectivity',
    path: '/settings/connectivity',
    title: 'Connectivity',
    requiresAuth: true,
    anyPermission: ['NETWORK_CONFIGURE', 'NETWORK_READ'],
  },
  {
    id: 'settings-display',
    path: '/settings/display',
    title: 'Display Settings',
    requiresAuth: true,
    anyPermission: ['PUMP_CONFIGURE', 'SENSOR_CONFIGURE'],
  },
  {
    id: 'settings-security',
    path: '/settings/security',
    title: 'Security',
    requiresAuth: true,
    anyPermission: ['DEVICE_READ'],
  },
  {
    id: 'settings-advanced',
    path: '/settings/advanced',
    title: 'Advanced Settings',
    requiresAuth: true,
    anyPermission: ['SENSOR_CALIBRATE', 'SYSTEM_DIAGNOSTICS', 'SECURITY_CONFIGURE', 'FIRMWARE_UPDATE'],
  },
  {
    id: 'settings-calibration',
    path: '/settings/calibration',
    title: 'Sensor Calibration',
    requiresAuth: true,
    anyPermission: ['SENSOR_CALIBRATE'],
  },
  {
    id: 'settings-energy',
    path: '/settings/energy',
    title: 'Energy & Tariff',
    requiresAuth: true,
    anyPermission: ['PUMP_CONFIGURE', 'STATISTICS_READ'],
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
    title: 'Storage & Backup',
    requiresAuth: true,
    anyPermission: ['SYSTEM_DIAGNOSTICS', 'SECURITY_CONFIGURE'],
  },
  {
    id: 'settings-firmware',
    path: '/settings/firmware',
    title: 'Firmware & Factory Reset',
    requiresAuth: true,
    anyPermission: ['SECURITY_CONFIGURE', 'FIRMWARE_UPDATE', 'SYSTEM_DIAGNOSTICS'],
  },
  {
    id: 'diagnostics',
    path: '/diagnostics',
    title: 'Detailed Diagnostics',
    requiresAuth: true,
    anyPermission: ['SYSTEM_DIAGNOSTICS'],
  },
  {
    id: 'safety',
    path: '/safety',
    title: 'Fault History & Safety',
    requiresAuth: true,
    anyPermission: ['SAFETY_READ'],
  },
  { id: 'monitoring', path: '/monitoring', title: 'Live Monitoring', publicAccess: true, anyPermission: ['SENSOR_READ'] },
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
    title: 'Predictive Diagnostics',
    requiresAuth: true,
    anyPermission: ['PREDICTION_READ'],
  },
  {
    id: 'maintenance',
    path: '/maintenance',
    title: 'Maintenance',
    requiresAuth: true,
    anyPermission: ['PREDICTION_READ'],
  },
  { id: 'preferences', path: '/preferences', title: 'Preferences', publicAccess: true },
  { id: 'access-denied', path: '/access-denied', title: 'Access Denied', requiresAuth: true },
];

export function normalizeHashPath(hash: string): string {
  const cleaned = hash.replace(/^#/, '').split('?')[0] ?? '';
  if (!cleaned || cleaned === '/' || cleaned === '/home') return '/overview';
  if (cleaned === '/control') return '/pump';
  return cleaned.startsWith('/') ? cleaned : `/${cleaned}`;
}

export const currentPath = signal<string>(
  typeof window !== 'undefined' ? normalizeHashPath(window.location.hash) : '/overview',
);

export const postLoginRedirectPath = signal<string>('/pump');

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
  const mustChange = mustChangePassword.value;

  if (state === 'CONNECTION_UNAVAILABLE') {
    return {
      routeId: 'login',
      path: '/login',
      title: 'Controller Unreachable',
      isAuthLayout: true,
    };
  }

  // Mandatory password change enforcement: temporary factory credential cannot open Control/Settings
  if (signedIn && mustChange && requestedPath !== '/overview') {
    return {
      routeId: 'change-password',
      path: '/change-password',
      title: 'Set Administrator Password',
      isAuthLayout: true,
    };
  }

  // Auth pages
  if (requestedPath === '/login' || requestedPath === '/setup' || requestedPath === '/recovery') {
    if (signedIn) {
      return {
        routeId: 'overview',
        path: '/overview',
        title: 'Home',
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
      title: 'Administrator Unlock',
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

  // Public Home opens immediately without any login screen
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

  // Control & Settings require Administrator authentication
  if (!signedIn) {
    postLoginRedirectPath.value = matched.path;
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
      title: 'Administrator Unlock',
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

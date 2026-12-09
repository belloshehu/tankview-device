// Strict Phase 10 Authentication, RBAC & Session types matching lib/Authentication/

export type UserRole = 'VIEWER' | 'OPERATOR' | 'SERVICE_TECHNICIAN' | 'ADMINISTRATOR';

export type Permission =
  | 'DEVICE_READ'
  | 'SENSOR_READ'
  | 'SENSOR_CONFIGURE'
  | 'SENSOR_CALIBRATE'
  | 'PUMP_READ'
  | 'PUMP_START'
  | 'PUMP_STOP'
  | 'PUMP_MODE_CHANGE'
  | 'PUMP_CONFIGURE'
  | 'SAFETY_READ'
  | 'FAULT_ACKNOWLEDGE'
  | 'FAULT_RESET_REQUEST'
  | 'HISTORY_READ'
  | 'STATISTICS_READ'
  | 'PREDICTION_READ'
  | 'PREDICTION_RESET'
  | 'NETWORK_READ'
  | 'NETWORK_CONFIGURE'
  | 'SYSTEM_DIAGNOSTICS'
  | 'USER_MANAGE'
  | 'SECURITY_CONFIGURE'
  | 'SECURITY_AUDIT_READ'
  | 'FIRMWARE_UPDATE'
  | 'FACTORY_RESET'
  | 'RECOVERY_MANAGE';

export type TransportSecurityMode =
  | 'TLS_REQUIRED_UNPROVISIONED'
  | 'TLS_ACTIVE'
  | 'TLS_INIT_FAILED'
  | 'MOCK_ISOLATED_TEST';

export type AuthLifecycleState =
  | 'INITIALIZING'
  | 'UNAUTHENTICATED'
  | 'AUTHENTICATING'
  | 'AUTHENTICATED'
  | 'SETUP_REQUIRED'
  | 'SESSION_EXPIRED'
  | 'ACCESS_DENIED'
  | 'CONNECTION_UNAVAILABLE'
  | 'TRANSPORT_RESTRICTED';

export interface AuthStatusResponse {
  authenticationEnforced: boolean;
  singleAdminMode?: boolean;
  factoryDefaultActive?: boolean;
  initialSetupCompleted: boolean;
  credentialStoreCorrupted: boolean;
  transportSecurityMode: TransportSecurityMode;
  authenticatedEndpointsPermitted: boolean;
  nvsEncryptionActive: boolean;
  physicalAuthActive: boolean;
  minPasswordLength: number;
  maxPasswordLength: number;
}

export interface SetupStatusResponse {
  setupRequired: boolean;
  setupCompleted: boolean;
  singleAdminMode?: boolean;
  factoryDefaultActive?: boolean;
  recoveryRequired: boolean;
  physicalAuthActive: boolean;
  physicalAuthRemainingSec: number;
  authenticatedEndpointsPermitted: boolean;
}

export interface AuthUserProfile {
  userId: number;
  username: string;
  displayName?: string;
  role: UserRole;
  status?: 'ACTIVE' | 'DISABLED' | 'EXPIRED' | 'FACTORY_TEMP';
  mustChangePassword?: boolean;
  permissions: Permission[];
}

export interface LoginRequest {
  username?: string;
  password: string;
  authMode?: 'cookie' | 'bearer';
}

export interface LoginResponse {
  userId: number;
  username: string;
  role: UserRole;
  sessionId: string;
  csrfToken: string;
  mustChangePassword?: boolean;
  idleTimeoutSec: number;
  absoluteTimeoutSec: number;
  permissions: Permission[];
}

export interface SetupRequest {
  username: string;
  displayName: string;
  password: string;
  physicalChallenge: string;
  authMode?: 'cookie' | 'bearer';
}

export interface SetupResponse {
  userId: number;
  username: string;
  role: UserRole;
  sessionId: string;
  csrfToken: string;
}

export interface RecoveryRequest {
  physicalChallenge: string;
  newPassword: string;
  username?: string;
}

export interface RecoveryResponse {
  recovered: boolean;
  adminUserId: number;
  allSessionsRevoked: boolean;
  operationalDataPreserved: boolean;
}

export interface AuthSessionResponse {
  authenticated: boolean;
  userId: number;
  username: string;
  sessionId: string;
  role: UserRole;
  authMethod: 'COOKIE' | 'BEARER';
  mustChangePassword?: boolean;
  credentialRevision: number;
}

export interface CsrfResponse {
  csrfToken: string;
  sessionId: string;
}

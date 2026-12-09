// Strict TypeScript wire contracts matching docs/api/openapi.yaml & lib/WebServer/ApiRouter.cpp

export interface ApiMeta {
  apiVersion: string;
  requestId: string;
  configRevision: number;
}

export interface ApiSuccessEnvelope<T> {
  success: true;
  data: T;
  meta: ApiMeta;
}

export interface ApiErrorDetail {
  code: string;
  message: string;
  detail: string | null;
}

export interface ApiErrorEnvelope {
  success: false;
  error: ApiErrorDetail;
  meta: ApiMeta;
}

export type ApiEnvelope<T> = ApiSuccessEnvelope<T> | ApiErrorEnvelope;

export type AppErrorCategory =
  | 'NETWORK_UNAVAILABLE'
  | 'TIMEOUT'
  | 'INVALID_REQUEST'
  | 'UNAUTHORIZED'
  | 'FORBIDDEN'
  | 'CONFIG_CONFLICT'
  | 'RATE_LIMITED'
  | 'SAFETY_DENIED'
  | 'RESOURCE_UNAVAILABLE'
  | 'SERVER_FAILURE'
  | 'INVALID_RESPONSE'
  | 'UNSUPPORTED_CAPABILITY'
  | 'TRANSPORT_RESTRICTED';

export interface AppError {
  category: AppErrorCategory;
  code: string;
  message: string;
  userMessage: string;
  httpStatus: number | null;
  detail: string | null;
  retryAfterSec: number | null;
}

export interface DeviceInfoResponse {
  deviceId: string;
  deviceName: string;
  firmwareVersion: string;
  hardwareRevision: string;
  apiVersion: string;
  uptimeSec: number;
}

export interface DeviceCapabilitiesResponse {
  apiVersion: string;
  supportedSensors: SensorType[];
  factoryDefaultSensor: SensorType;
  supportedOperatingModes: PumpOperatingMode[];
  communicationInterfaces: string[];
  features: {
    offlineAutonomy: boolean;
    authenticationRequiredForControl: boolean;
    physicalPumpActivationPermitted: boolean;
    physicalPredictivePumpingEnabled: boolean;
    bleImplemented: boolean;
    otaImplemented?: boolean;
    cloudImplemented: boolean;
  };
}

export interface PublicStatusResponse {
  deviceId: string;
  apiVersion: string;
  firmwareVersion: string;
  systemStatus: string;
  uptimeSec: number;
  timeValidity: TimeValidity;
  authenticationEnforced: boolean;
}

export type SensorType = 'FLOAT_SWITCH' | 'RESISTIVE_REED' | 'PRESSURE_HX710' | 'NONE';
export type PumpOperatingMode = 'OFF' | 'AUTOMATIC' | 'MANUAL' | 'SERVICE' | 'PREDICTIVE';
export type TimeValidity = 'UNAVAILABLE' | 'UNSYNCHRONIZED' | 'VALID_SYNCED' | 'SYNCED' | 'MONO_ONLY';

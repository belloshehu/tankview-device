/**
 * TankView 2.0 — Strongly Typed BLE Protocol Models for React Native (react-native-ble-plx)
 */

export const BLE_UNKNOWN_U16 = 0xffff;
export const BLE_UNKNOWN_U32 = 0xffffffff;
export const BLE_UNKNOWN_I16 = -32768;

export const BleMsgType = {
  AUTH_CHALLENGE_REQ: 0x01,
  AUTH_CHALLENGE_RSP: 0x02,
  AUTH_LOGIN_REQ: 0x03,
  AUTH_LOGIN_RSP: 0x04,
  AUTH_LOGOUT_REQ: 0x05,
  AUTH_SESSION_STATUS: 0x06,
  BOND_LIST_REQ: 0x07,
  BOND_LIST_RSP: 0x08,
  BOND_REVOKE_REQ: 0x09,
  BOND_REVOKE_RSP: 0x0a,
  DEVICE_INFO_RSP: 0x10,
  SUB_UPDATE_REQ: 0x11,
  SUB_UPDATE_RSP: 0x12,
  SNAPSHOT_SYNC_REQ: 0x13,
  TELEMETRY_LIVE: 0x20,
  TELEMETRY_PUMP: 0x21,
  TELEMETRY_PREDICT: 0x22,
  TELEMETRY_SAFETY: 0x23,
  TELEMETRY_FAULT: 0x24,
  TELEMETRY_CONFIG_EV: 0x25,
  TELEMETRY_NETWORK: 0x26,
  TELEMETRY_DIAG: 0x27,
  COMMAND_REQ: 0x30,
  COMMAND_RESULT: 0x31,
  CONFIG_GET_REQ: 0x40,
  CONFIG_SNAPSHOT_RSP: 0x41,
  CONFIG_PATCH_REQ: 0x42,
  CALIB_START_REQ: 0x44,
  CALIB_PREVIEW_REQ: 0x46,
  CALIB_COMMIT_REQ: 0x47,
  CALIB_CANCEL_REQ: 0x48,
  CALIB_STATUS_RSP: 0x49,
  HISTORY_START_REQ: 0x50,
  HISTORY_CHUNK_RSP: 0x51,
  HISTORY_CANCEL_REQ: 0x52,
  HISTORY_DONE_RSP: 0x53,
  WIFI_STATUS_REQ: 0x60,
  WIFI_STATUS_RSP: 0x61,
  WIFI_SCAN_REQ: 0x62,
  WIFI_SCAN_RSP: 0x63,
  WIFI_PROV_SET_REQ: 0x64,
  WIFI_PROV_STATUS: 0x65,
  WIFI_PROV_CANCEL: 0x66,
  DIAG_SUMMARY_REQ: 0x70,
  DIAG_SUMMARY_RSP: 0x71,
  DIAG_ACK_REQ: 0x72,
  DIAG_ACK_RSP: 0x73,
  MAINT_RECORD_REQ: 0x74,
  MAINT_RECORD_RSP: 0x75,
  ERROR_RSP: 0x7f,
} as const;
export type BleMsgType = (typeof BleMsgType)[keyof typeof BleMsgType];

export const BleErrorCode = {
  OK: 0x00,
  UNSUPPORTED_VERSION: 0x01,
  MALFORMED_FRAME: 0x02,
  OVERSIZED_PAYLOAD: 0x03,
  BAD_FRAGMENT: 0x04,
  REASSEMBLY_TIMEOUT: 0x05,
  LINK_NOT_ENCRYPTED: 0x06,
  UNAUTHENTICATED: 0x07,
  UNAUTHORIZED: 0x08,
  SESSION_EXPIRED: 0x09,
  PAIRING_CLOSED: 0x0a,
  BOND_STORAGE_FULL: 0x0b,
  BOND_NOT_FOUND: 0x0c,
  INVALID_CREDENTIALS: 0x0d,
  RATE_LIMITED: 0x0e,
  DUPLICATE_COMMAND: 0x0f,
  COMMAND_EXPIRED: 0x10,
  CONFIG_CONFLICT: 0x11,
  SAFETY_REJECTED: 0x12,
  RESOURCE_RESTRICTED: 0x13,
  TRANSFER_BUSY: 0x14,
  NOT_FOUND: 0x15,
  INVALID_PARAM: 0x16,
  INTERNAL: 0x17,
} as const;
export type BleErrorCode = (typeof BleErrorCode)[keyof typeof BleErrorCode];

export const BleCommandType = {
  PUMP_EMERGENCY_STOP: 1,
  PUMP_STOP: 2,
  PUMP_START_MANUAL: 3,
  PUMP_SET_MODE: 4,
  SENSOR_SET_SELECTION: 5,
  CONFIG_PATCH: 6,
  FAULT_ACKNOWLEDGE: 7,
  FAULT_RESET: 8,
  PREDICTION_RESET: 9,
  NETWORK_SCAN: 10,
  NETWORK_RECONNECT: 11,
} as const;
export type BleCommandType = (typeof BleCommandType)[keyof typeof BleCommandType];

export const BleSubscriptionBits = {
  LIVE_SENSOR: 0x0001,
  PUMP_STATUS: 0x0002,
  SAFETY_EVENTS: 0x0004,
  FAULT_EVENTS: 0x0008,
  PREDICTIONS: 0x0010,
  CONFIG_CHANGE: 0x0020,
  NETWORK: 0x0040,
  DIAGNOSTICS: 0x0080,
  ALL: 0x00ff,
} as const;

export interface BleLogicalMessage {
  version: number;
  msgType: BleMsgType;
  subCode: number;
  msgId: number;
  reqId: number;
  seq: number;
  body: Uint8Array;
}

export interface BleLiveTelemetry {
  primarySensor: number;
  secondarySensor: number;
  sensorHealth: number;
  measurementSource: 'UNKNOWN' | 'MEASURED' | 'ESTIMATED' | 'SIMULATED';
  waterLevelPct: number | null; // Strictly null for binary float switches!
  waterVolumeLiters: number | null;
  uncertaintyPct: number | null;
  floatState: 'UNKNOWN' | 'LOW_NEEDS_FILL' | 'HIGH_FULL';
  pumpState: number;
  operatingMode: number;
  commandedRelayOn: boolean;
  physicalFeedbackAvailable: boolean;
  physicalPumpVerifiedRunning: boolean;
  faultLockoutActive: boolean;
  currentRuntimeSec: number;
  configRevision: number;
  snapshotRevision: number;
  uptimeSec: number;
}

export interface BleCommandRequest {
  commandType: BleCommandType;
  expectedConfigRevision?: number;
  ttlSec?: number;
  paramA?: number;
  paramB?: number;
  dedupKey?: string;
}

export interface BleCommandResult {
  numericId: number;
  state: number;
  errorCode: BleErrorCode;
  commandId: string;
  detail: string;
}

import { EN } from '../i18n/en';
import type { SensorType, TimeValidity } from '../types/api';
import type { UserRole } from '../types/auth';
import type { FloatSwitchState } from '../types/telemetry';

export type TimeFormatPref = '24h' | '12h';
export type DateFormatPref = 'iso' | 'locale';

export function formatNumber(value: number | null | undefined, digits = 1): string {
  if (value === null || value === undefined || !Number.isFinite(value)) {
    return EN.common.unavailable;
  }
  return value.toFixed(digits);
}

export function formatOptionalPercent(value: number | null | undefined, digits = 1): string {
  if (value === null || value === undefined || !Number.isFinite(value)) {
    return EN.common.unavailable;
  }
  return `${value.toFixed(digits)}%`;
}

export function formatOptionalLiters(value: number | null | undefined): string {
  if (value === null || value === undefined || !Number.isFinite(value)) {
    return EN.common.unavailable;
  }
  return `${value.toLocaleString('en-US', { maximumFractionDigits: 1 })} L`;
}

export function formatOptionalMeters(value: number | null | undefined): string {
  if (value === null || value === undefined || !Number.isFinite(value)) {
    return EN.common.unavailable;
  }
  return `${value.toFixed(2)} m`;
}

export function formatDurationSec(seconds: number | null | undefined): string {
  if (seconds === null || seconds === undefined || !Number.isFinite(seconds) || seconds < 0) {
    return EN.common.unavailable;
  }
  const s = Math.round(seconds);
  if (s < 60) return `${s}s`;
  const mins = Math.floor(s / 60);
  const remSec = s % 60;
  if (mins < 60) return remSec > 0 ? `${mins}m ${remSec}s` : `${mins}m`;
  const hrs = Math.floor(mins / 60);
  const remMin = mins % 60;
  return remMin > 0 ? `${hrs}h ${remMin}m` : `${hrs}h`;
}

export function formatBytes(bytes: number | null | undefined): string {
  if (bytes === null || bytes === undefined || !Number.isFinite(bytes)) {
    return EN.common.unavailable;
  }
  if (bytes < 1024) return `${bytes} B`;
  return `${(bytes / 1024).toFixed(1)} KiB`;
}

export function formatTimestamp(
  epochSec: number | null,
  validity: TimeValidity,
  timeFormat: TimeFormatPref = '24h',
  dateFormat: DateFormatPref = 'iso'
): string {
  if (
    epochSec === null ||
    epochSec <= 0 ||
    (validity !== 'VALID_SYNCED' && validity !== 'SYNCED')
  ) {
    return EN.common.timeUnsynchronized;
  }
  const d = new Date(epochSec * 1000);
  if (dateFormat === 'iso') {
    const yyyy = d.getFullYear();
    const mm = String(d.getMonth() + 1).padStart(2, '0');
    const dd = String(d.getDate()).padStart(2, '0');
    const timeStr = d.toLocaleTimeString('en-GB', {
      hour12: timeFormat === '12h',
      hour: '2-digit',
      minute: '2-digit',
      second: '2-digit',
    });
    return `${yyyy}-${mm}-${dd} ${timeStr}`;
  }
  return d.toLocaleString(undefined, { hour12: timeFormat === '12h' });
}

export function formatAgeMs(ageMs: number | null | undefined): string {
  if (ageMs === null || ageMs === undefined || !Number.isFinite(ageMs)) {
    return EN.common.unknown;
  }
  if (ageMs < 1000) return `${Math.round(ageMs)} ms ago`;
  return `${Math.round(ageMs / 1000)}s ago`;
}

export function sensorDisplayName(sensor: SensorType | null | undefined): string {
  switch (sensor) {
    case 'FLOAT_SWITCH':
      return 'Float Switch (Factory Default)';
    case 'RESISTIVE_REED':
      return 'Resistive Reed Ladder';
    case 'PRESSURE_HX710':
      return 'Pressure Sensor (HX710B)';
    case 'NONE':
      return 'No Sensor (Sensorless)';
    default:
      return EN.common.unknown;
  }
}

export const formatSensorType = sensorDisplayName;

export function formatFloatState(state: FloatSwitchState | null | undefined): string {
  switch (state) {
    case 'THRESHOLD_REACHED':
      return 'Threshold Reached (Full)';
    case 'BELOW_THRESHOLD':
      return 'Below Threshold';
    case 'UNKNOWN':
    default:
      return EN.common.unknown;
  }
}

export function formatRole(role: UserRole): string {
  switch (role) {
    case 'ADMINISTRATOR':
      return 'Administrator';
    case 'SERVICE_TECHNICIAN':
      return 'Service Technician';
    case 'OPERATOR':
      return 'Operator';
    case 'VIEWER':
      return 'Viewer';
  }
}

export function formatClientTimeMs(
  epochMs: number | null | undefined,
  timeFormat: TimeFormatPref = '24h',
): string {
  if (epochMs === null || epochMs === undefined || !Number.isFinite(epochMs) || epochMs <= 0) {
    return EN.common.unavailable;
  }
  return new Date(epochMs).toLocaleTimeString('en-GB', {
    hour12: timeFormat === '12h',
    hour: '2-digit',
    minute: '2-digit',
    second: '2-digit',
  });
}

export function validateNistPasswordLocal(
  password: string,
  minLen = 15,
  maxLen = 64,
  username?: string,
  deviceId?: string,
): string | null {
  if (password.length < minLen) {
    return `Password must be at least ${minLen} characters long.`;
  }
  if (password.length > maxLen) {
    return `Password must be at most ${maxLen} characters long.`;
  }
  const lower = password.toLowerCase();
  if (username && username.trim().length >= 3 && lower.includes(username.trim().toLowerCase())) {
    return 'Password must not contain your username.';
  }
  if (deviceId && deviceId.trim().length >= 5 && lower.includes(deviceId.trim().toLowerCase())) {
    return 'Password must not contain the device ID.';
  }
  return null;
}

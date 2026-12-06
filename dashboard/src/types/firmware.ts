// Strict Phase 17 Firmware Update, Security Posture & Scoped Factory Reset types

export type FirmwareUpdateState =
  | 'IDLE'
  | 'CHECKING'
  | 'UPDATE_AVAILABLE'
  | 'AUTHORIZATION_REQUIRED'
  | 'PREPARING'
  | 'DOWNLOADING'
  | 'VERIFYING'
  | 'READY_TO_REBOOT'
  | 'REBOOTING'
  | 'VALIDATING_BOOT'
  | 'COMPLETED'
  | 'FAILED'
  | 'ROLLBACK_REQUIRED'
  | 'ROLLED_BACK'
  | 'RECOVERY_REQUIRED'
  | 'UNAVAILABLE';

export interface FirmwareStatusData {
  firmwareVersion: string;
  buildId: string;
  gitCommit: string;
  releaseChannel: string;
  hardwareRevision: string;
  securityVersion: number;
  configSchemaVersion: number;
  storageSchemaVersion: number;
  bleProtocolVersion: number;
  state: FirmwareUpdateState;
  lastError?: string;
  dualSlotSupported: boolean;
  rollbackSupported: boolean;
  signedVerificationEnabled?: boolean;
  signingKeyConfigured?: boolean;
  pendingBootVerify?: boolean;
  recoveryActive?: boolean;
  recoveryReason?: string;
  runningSlot?: string;
  targetSlot?: string;
  slotCapacityBytes?: number;
  minSecurityVersionFloor?: number;
  bytesReceived?: number;
  totalBytes?: number;
  progressPercent?: number;
  cancellable?: boolean;
  targetVersion?: string;
  lastResultMessage?: string;
}

export interface SecurityPostureData {
  transportMode?: string;
  tlsActive?: boolean;
  perDeviceCertProvisioned?: boolean;
  certFingerprintSha256?: string;
  secureBootEnabled?: boolean;
  flashEncryptionEnabled?: boolean;
  nvsEncryptionEnabled?: boolean;
  maxConcurrentTlsSockets?: number;
  estimatedHeapPerTlsSocketBytes?: number;
  signedOtaVerificationEnabled: boolean;
  efuseAntiRollbackEnabled: boolean;
  softwareDowngradeProtectionEnabled: boolean;
  releaseChannel: string;
  productionBuild: boolean;
}

export interface FirmwareManifestPayload {
  manifestVersion: number;
  productId: string;
  hardwareCompat: string;
  firmwareVersion: string;
  buildId: string;
  imageSizeBytes: number;
  imageSha256: string;
  signatureAlgorithm?: string;
  signingKeyId?: string;
  signatureBase64: string;
  minBootloaderVersion?: number;
  configSchemaVersion?: number;
  storageSchemaVersion?: number;
  releaseChannel: string;
  releaseNotesId?: string;
  minSecurityVersion: number;
}

export type FactoryResetScope =
  | 'NETWORK_ONLY'
  | 'AUTH_RECOVERY'
  | 'CONFIG_ONLY'
  | 'HISTORICAL_DATA'
  | 'OWNERSHIP_RESET'
  | 'FULL_FACTORY_RESET';

export interface FactoryResetResponse {
  scope: FactoryResetScope;
  safetyLockoutPreserved: boolean;
  manufacturingIdentityPreserved: boolean;
  floatSwitchRestored: boolean;
  rebootRecommended: boolean;
  detail: string;
}

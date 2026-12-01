/**
 * TankView 2.0 — Explicit Little-Endian Binary Protocol Codec & Base64 Helpers
 * Zero external serialization libraries; compatible with React Native & Node/Vitest.
 */

import {
  BLE_UNKNOWN_U16,
  BLE_UNKNOWN_U32,
  type BleCommandRequest,
  type BleCommandResult,
  type BleErrorCode,
  type BleLiveTelemetry,
  type BleLogicalMessage,
  BleMsgType,
} from './types.ts';
import { TANKVIEW_BLE_MAX_PAYLOAD_BYTES, TANKVIEW_BLE_PROTOCOL_VERSION } from './uuids.ts';

export const BLE_LOGICAL_HEADER_BYTES = 8;

const textEncoder = new TextEncoder();
const textDecoder = new TextDecoder();

export function bytesToBase64(bytes: Uint8Array): string {
  if (typeof Buffer !== 'undefined') {
    return Buffer.from(bytes).toString('base64');
  }
  let bin = '';
  for (let i = 0; i < bytes.length; i++) {
    bin += String.fromCharCode(bytes[i]);
  }
  return btoa(bin);
}

export function base64ToBytes(b64: string): Uint8Array {
  if (typeof Buffer !== 'undefined') {
    return new Uint8Array(Buffer.from(b64, 'base64'));
  }
  const bin = atob(b64);
  const out = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i++) {
    out[i] = bin.charCodeAt(i);
  }
  return out;
}

export class BinaryWriter {
  private buf: number[] = [];

  writeU8(v: number): void {
    this.buf.push(v & 0xff);
  }

  writeU16(v: number): void {
    this.buf.push(v & 0xff, (v >>> 8) & 0xff);
  }

  writeU32(v: number): void {
    this.buf.push(v & 0xff, (v >>> 8) & 0xff, (v >>> 16) & 0xff, (v >>> 24) & 0xff);
  }

  writeBytes(data: Uint8Array): void {
    for (let i = 0; i < data.length; i++) {
      this.buf.push(data[i]);
    }
  }

  writeString(str: string, maxLen = 255): void {
    const raw = textEncoder.encode(str);
    const len = Math.min(raw.length, maxLen, 255);
    this.writeU8(len);
    for (let i = 0; i < len; i++) {
      this.buf.push(raw[i]);
    }
  }

  toUint8Array(): Uint8Array {
    return new Uint8Array(this.buf);
  }
}

export class BinaryReader {
  private pos = 0;
  private readonly data: Uint8Array;

  constructor(data: Uint8Array) {
    this.data = data;
  }

  remaining(): number {
    return Math.max(0, this.data.length - this.pos);
  }

  readU8(): number {
    if (this.pos + 1 > this.data.length) throw new Error('BLE_MALFORMED_FRAME');
    return this.data[this.pos++];
  }

  readU16(): number {
    if (this.pos + 2 > this.data.length) throw new Error('BLE_MALFORMED_FRAME');
    const v = this.data[this.pos] | (this.data[this.pos + 1] << 8);
    this.pos += 2;
    return v >>> 0;
  }

  readU32(): number {
    if (this.pos + 4 > this.data.length) throw new Error('BLE_MALFORMED_FRAME');
    const v =
      (this.data[this.pos] |
        (this.data[this.pos + 1] << 8) |
        (this.data[this.pos + 2] << 16) |
        (this.data[this.pos + 3] << 24)) >>>
      0;
    this.pos += 4;
    return v;
  }

  readString(): string {
    const len = this.readU8();
    if (this.pos + len > this.data.length) throw new Error('BLE_MALFORMED_FRAME');
    const slice = this.data.subarray(this.pos, this.pos + len);
    this.pos += len;
    return textDecoder.decode(slice);
  }
}

export function encodeLogicalMessage(msg: BleLogicalMessage): Uint8Array {
  if (msg.body.length > TANKVIEW_BLE_MAX_PAYLOAD_BYTES) {
    throw new Error('BLE_OVERSIZED_PAYLOAD');
  }
  const w = new BinaryWriter();
  w.writeU8(msg.msgType);
  w.writeU8(msg.subCode);
  w.writeU16(msg.reqId);
  w.writeU16(msg.seq);
  w.writeU16(msg.body.length);
  w.writeBytes(msg.body);
  return w.toUint8Array();
}

export function decodeLogicalMessage(
  raw: Uint8Array,
  version: number,
  msgId: number,
): BleLogicalMessage {
  if (version !== TANKVIEW_BLE_PROTOCOL_VERSION) {
    throw new Error('BLE_UNSUPPORTED_VERSION');
  }
  if (raw.length < BLE_LOGICAL_HEADER_BYTES) {
    throw new Error('BLE_MALFORMED_FRAME');
  }
  const r = new BinaryReader(raw);
  const msgType = r.readU8() as BleMsgType;
  const subCode = r.readU8();
  const reqId = r.readU16();
  const seq = r.readU16();
  const bodyLen = r.readU16();
  if (bodyLen > TANKVIEW_BLE_MAX_PAYLOAD_BYTES || r.remaining() !== bodyLen) {
    throw new Error('BLE_MALFORMED_FRAME');
  }
  const body = raw.slice(BLE_LOGICAL_HEADER_BYTES, BLE_LOGICAL_HEADER_BYTES + bodyLen);
  return { version, msgType, subCode, msgId, reqId, seq, body };
}

export function encodeLoginRequest(
  reqId: number,
  seq: number,
  username: string,
  password: string,
): BleLogicalMessage {
  const w = new BinaryWriter();
  w.writeString(username, 23);
  w.writeString(password, 64);
  return {
    version: TANKVIEW_BLE_PROTOCOL_VERSION,
    msgType: BleMsgType.AUTH_LOGIN_REQ,
    subCode: 0,
    msgId: 0,
    reqId,
    seq,
    body: w.toUint8Array(),
  };
}

export function encodeSubscriptionUpdate(
  reqId: number,
  seq: number,
  mask: number,
): BleLogicalMessage {
  const w = new BinaryWriter();
  w.writeU16(mask & 0x00ff);
  return {
    version: TANKVIEW_BLE_PROTOCOL_VERSION,
    msgType: BleMsgType.SUB_UPDATE_REQ,
    subCode: 0,
    msgId: 0,
    reqId,
    seq,
    body: w.toUint8Array(),
  };
}

export function encodeCommandRequest(
  reqId: number,
  seq: number,
  cmd: BleCommandRequest,
): BleLogicalMessage {
  const w = new BinaryWriter();
  w.writeU8(cmd.commandType);
  w.writeU32(cmd.expectedConfigRevision ?? 0);
  w.writeU32(cmd.ttlSec ?? 15);
  w.writeU32(cmd.paramA ?? 0);
  w.writeU8(cmd.paramB ?? 0);
  w.writeString(cmd.dedupKey ?? '', 23);
  return {
    version: TANKVIEW_BLE_PROTOCOL_VERSION,
    msgType: BleMsgType.COMMAND_REQ,
    subCode: 0,
    msgId: 0,
    reqId,
    seq,
    body: w.toUint8Array(),
  };
}

export function decodeLiveTelemetry(body: Uint8Array): BleLiveTelemetry {
  const r = new BinaryReader(body);
  const primarySensor = r.readU8();
  const secondarySensor = r.readU8();
  const sensorHealth = r.readU8();
  const sourceTag = r.readU8();
  const levelDeci = r.readU16();
  const volDeci = r.readU32();
  const uncDeci = r.readU16();
  const floatRaw = r.readU8();
  const pumpState = r.readU8();
  const operatingMode = r.readU8();
  const flags = r.readU8();
  const currentRuntimeSec = r.readU32();
  const configRevision = r.readU32();
  const snapshotRevision = r.readU32();
  const uptimeSec = r.readU32();

  const sourceMap = ['UNKNOWN', 'MEASURED', 'ESTIMATED', 'SIMULATED'] as const;
  const floatMap = ['UNKNOWN', 'LOW_NEEDS_FILL', 'HIGH_FULL'] as const;

  return {
    primarySensor,
    secondarySensor,
    sensorHealth,
    measurementSource: sourceMap[sourceTag] ?? 'UNKNOWN',
    waterLevelPct: levelDeci === BLE_UNKNOWN_U16 ? null : levelDeci / 10,
    waterVolumeLiters: volDeci === BLE_UNKNOWN_U32 ? null : volDeci / 10,
    uncertaintyPct: uncDeci === BLE_UNKNOWN_U16 ? null : uncDeci / 10,
    floatState: floatMap[floatRaw] ?? 'UNKNOWN',
    pumpState,
    operatingMode,
    commandedRelayOn: (flags & 0x01) !== 0,
    physicalFeedbackAvailable: (flags & 0x02) !== 0,
    physicalPumpVerifiedRunning: (flags & 0x04) !== 0,
    faultLockoutActive: (flags & 0x08) !== 0,
    currentRuntimeSec,
    configRevision,
    snapshotRevision,
    uptimeSec,
  };
}

export function decodeCommandResult(body: Uint8Array): BleCommandResult {
  const r = new BinaryReader(body);
  const numericId = r.readU32();
  const state = r.readU8();
  const errorCode = r.readU8() as BleErrorCode;
  const commandId = r.readString();
  const detail = r.readString();
  return { numericId, state, errorCode, commandId, detail };
}

export interface BleMaintenanceSummary {
  overallHealth: number;
  pumpHealth: number;
  sensorHealth: number;
  waterSystemHealth: number;
  pumpBaselineReadiness: number;
  overallConfidence: number;
  activeFindingCount: number;
  dueScheduleCount: number;
  overdueScheduleCount: number;
  baselineFillDurationSec: number;
  recentFillDurationSec: number;
  fillDurationDeviationPct: number;
  shortStatus: string;
}

export function encodeDiagSummaryRequest(reqId: number, seq: number): BleLogicalMessage {
  return {
    version: TANKVIEW_BLE_PROTOCOL_VERSION,
    msgType: BleMsgType.DIAG_SUMMARY_REQ,
    subCode: 0,
    msgId: 0,
    reqId,
    seq,
    body: new Uint8Array(0),
  };
}

export function decodeDiagSummaryResponse(body: Uint8Array): BleMaintenanceSummary {
  const r = new BinaryReader(body);
  const overallHealth = r.readU8();
  const pumpHealth = r.readU8();
  const sensorHealth = r.readU8();
  const waterSystemHealth = r.readU8();
  const pumpBaselineReadiness = r.readU8();
  const overallConfidence = r.readU8();
  const activeFindingCount = r.readU8();
  const dueScheduleCount = r.readU8();
  const overdueScheduleCount = r.readU8();
  const baselineFillDurationSec = r.readU16();
  const recentFillDurationSec = r.readU16();
  const rawDev = r.readU16();
  const signedDev = rawDev >= 0x8000 ? rawDev - 0x10000 : rawDev;
  const shortStatus = r.readString();
  return {
    overallHealth,
    pumpHealth,
    sensorHealth,
    waterSystemHealth,
    pumpBaselineReadiness,
    overallConfidence,
    activeFindingCount,
    dueScheduleCount,
    overdueScheduleCount,
    baselineFillDurationSec,
    recentFillDurationSec,
    fillDurationDeviationPct: signedDev / 10,
    shortStatus,
  };
}

export function encodeDiagAckRequest(reqId: number, seq: number, findingId: number): BleLogicalMessage {
  const w = new BinaryWriter();
  w.writeU32(findingId);
  return {
    version: TANKVIEW_BLE_PROTOCOL_VERSION,
    msgType: BleMsgType.DIAG_ACK_REQ,
    subCode: 0,
    msgId: 0,
    reqId,
    seq,
    body: w.toUint8Array(),
  };
}

export function encodeMaintRecordRequest(
  reqId: number,
  seq: number,
  categoryCode: number,
  relatedFindingId: number,
  notes: string,
): BleLogicalMessage {
  const w = new BinaryWriter();
  w.writeU8(categoryCode);
  w.writeU32(relatedFindingId);
  w.writeString(notes, 47);
  return {
    version: TANKVIEW_BLE_PROTOCOL_VERSION,
    msgType: BleMsgType.MAINT_RECORD_REQ,
    subCode: 0,
    msgId: 0,
    reqId,
    seq,
    body: w.toUint8Array(),
  };
}

/**
 * TankView 2.0 — Variable ATT MTU (23..247) Fragmentation & Bounded Reassembly
 * Matches `lib/Ble/BleProtocol.cpp` 6-byte fragment header exactly.
 */

import { decodeLogicalMessage, encodeLogicalMessage } from './protocol.ts';
import type { BleLogicalMessage } from './types.ts';
import {
  TANKVIEW_BLE_DEFAULT_MTU,
  TANKVIEW_BLE_MAX_PAYLOAD_BYTES,
  TANKVIEW_BLE_PREFERRED_MTU,
  TANKVIEW_BLE_PROTOCOL_VERSION,
} from './uuids.ts';

export const BLE_FRAG_HEADER_BYTES = 6;
export const BLE_ATT_OVERHEAD_BYTES = 3;
export const BLE_MAX_FRAGMENTS = 64;
export const BLE_REASSEMBLY_TIMEOUT_MS = 5000;

const FLAG_FIRST = 0x01;
const FLAG_LAST = 0x02;
const FLAG_INDICATE = 0x04;

export function maxChunkPayloadBytes(attMtu: number): number {
  const eff = Math.max(TANKVIEW_BLE_DEFAULT_MTU, Math.min(TANKVIEW_BLE_PREFERRED_MTU, attMtu));
  return Math.max(1, eff - BLE_ATT_OVERHEAD_BYTES - BLE_FRAG_HEADER_BYTES);
}

export function fragmentLogicalMessage(
  msg: BleLogicalMessage,
  msgId: number,
  attMtu = TANKVIEW_BLE_DEFAULT_MTU,
  indicate = false,
): Uint8Array[] {
  const logical = encodeLogicalMessage(msg);
  const chunkSize = maxChunkPayloadBytes(attMtu);
  const fragCount = Math.ceil(logical.length / chunkSize);
  if (fragCount === 0 || fragCount > BLE_MAX_FRAGMENTS) {
    throw new Error('BLE_OVERSIZED_PAYLOAD');
  }

  const frames: Uint8Array[] = [];
  for (let i = 0; i < fragCount; i++) {
    const start = i * chunkSize;
    const end = Math.min(logical.length, start + chunkSize);
    const slice = logical.subarray(start, end);
    let flags = 0;
    if (i === 0) flags |= FLAG_FIRST;
    if (i + 1 === fragCount) flags |= FLAG_LAST;
    if (indicate) flags |= FLAG_INDICATE;

    const frame = new Uint8Array(BLE_FRAG_HEADER_BYTES + slice.length);
    frame[0] = TANKVIEW_BLE_PROTOCOL_VERSION;
    frame[1] = flags;
    frame[2] = i;
    frame[3] = fragCount;
    frame[4] = msgId & 0xff;
    frame[5] = (msgId >>> 8) & 0xff;
    frame.set(slice, BLE_FRAG_HEADER_BYTES);
    frames.push(frame);
  }
  return frames;
}

export class BleFrameReassembler {
  private active = false;
  private version = 0;
  private msgId = 0;
  private expectedCount = 0;
  private receivedCount = 0;
  private startedAtMs = 0;
  private chunks: Uint8Array[] = [];
  private totalBytes = 0;

  reset(): void {
    this.active = false;
    this.chunks = [];
    this.totalBytes = 0;
    this.receivedCount = 0;
  }

  pushFrame(frame: Uint8Array, nowMs = Date.now()): BleLogicalMessage | null {
    if (this.active && nowMs - this.startedAtMs >= BLE_REASSEMBLY_TIMEOUT_MS) {
      this.reset();
    }
    if (frame.length <= BLE_FRAG_HEADER_BYTES) {
      throw new Error('BLE_MALFORMED_FRAME');
    }

    const version = frame[0];
    const flags = frame[1];
    const fragIndex = frame[2];
    const fragCount = frame[3];
    const msgId = frame[4] | (frame[5] << 8);
    const chunk = frame.subarray(BLE_FRAG_HEADER_BYTES);

    if (version !== TANKVIEW_BLE_PROTOCOL_VERSION) {
      throw new Error('BLE_UNSUPPORTED_VERSION');
    }
    if (fragCount === 0 || fragCount > BLE_MAX_FRAGMENTS || fragIndex >= fragCount) {
      throw new Error('BLE_BAD_FRAGMENT');
    }

    if (!this.active) {
      if (fragIndex !== 0 || (flags & FLAG_FIRST) === 0) {
        throw new Error('BLE_BAD_FRAGMENT');
      }
      this.active = true;
      this.version = version;
      this.msgId = msgId;
      this.expectedCount = fragCount;
      this.receivedCount = 0;
      this.startedAtMs = nowMs;
      this.chunks = [];
      this.totalBytes = 0;
    } else if (
      msgId !== this.msgId ||
      fragCount !== this.expectedCount ||
      fragIndex !== this.receivedCount
    ) {
      this.reset();
      throw new Error('BLE_BAD_FRAGMENT');
    }

    if (this.totalBytes + chunk.length > TANKVIEW_BLE_MAX_PAYLOAD_BYTES + 8) {
      this.reset();
      throw new Error('BLE_OVERSIZED_PAYLOAD');
    }

    this.chunks.push(chunk.slice());
    this.totalBytes += chunk.length;
    this.receivedCount++;

    if (this.receivedCount === this.expectedCount) {
      if ((flags & FLAG_LAST) === 0) {
        this.reset();
        throw new Error('BLE_BAD_FRAGMENT');
      }
      const merged = new Uint8Array(this.totalBytes);
      let offset = 0;
      for (const c of this.chunks) {
        merged.set(c, offset);
        offset += c.length;
      }
      const ver = this.version;
      const id = this.msgId;
      this.reset();
      return decodeLogicalMessage(merged, ver, id);
    }
    return null;
  }
}

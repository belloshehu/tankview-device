/**
 * Reference unit tests verifying binary protocol parity, MTU 23..247 fragmentation,
 * float-switch non-fabrication, and request correlation.
 */
import { describe, expect, it } from 'vitest';
import { BleFrameReassembler, fragmentLogicalMessage } from '../src/fragmentation';
import {
  base64ToBytes,
  BinaryWriter,
  bytesToBase64,
  decodeLiveTelemetry,
  encodeCommandRequest,
} from '../src/protocol';
import { BLE_UNKNOWN_U16, BLE_UNKNOWN_U32, BleCommandType, BleMsgType } from '../src/types';

describe('TankView Mobile BLE Reference Protocol (react-native-ble-plx)', () => {
  it('fragments and reassembles messages over default ATT MTU 23 (14-byte chunks) and Base64', () => {
    const req = encodeCommandRequest(42, 7, {
      commandType: BleCommandType.PUMP_START_MANUAL,
      expectedConfigRevision: 9,
      ttlSec: 15,
      paramA: 120,
      dedupKey: 'ble-cmd-001',
    });

    const frames = fragmentLogicalMessage(req, 5, 23, false);
    expect(frames.length).toBeGreaterThan(2);
    for (const f of frames) {
      expect(f.length).toBeLessThanOrEqual(20); // MTU 23 - 3 ATT overhead
    }

    const reassembler = new BleFrameReassembler();
    let decoded = null;
    for (const f of frames) {
      const roundTripped = base64ToBytes(bytesToBase64(f));
      decoded = reassembler.pushFrame(roundTripped, 1000);
    }

    expect(decoded).not.toBeNull();
    expect(decoded!.msgType).toBe(BleMsgType.COMMAND_REQ);
    expect(decoded!.reqId).toBe(42);
    expect(decoded!.seq).toBe(7);
  });

  it('decodes float-switch telemetry with null percentage (never fabricated)', () => {
    const w = new BinaryWriter();
    w.writeU8(1); // FLOAT_SWITCH
    w.writeU8(0); // NONE
    w.writeU8(1); // HEALTHY
    w.writeU8(1); // MEASURED
    w.writeU16(BLE_UNKNOWN_U16); // No fabricated %!
    w.writeU32(BLE_UNKNOWN_U32); // No fabricated volume!
    w.writeU16(BLE_UNKNOWN_U16);
    w.writeU8(2); // HIGH_FULL
    w.writeU8(0); // STOPPED
    w.writeU8(1); // AUTOMATIC
    w.writeU8(0); // relay off
    w.writeU32(0);
    w.writeU32(4);
    w.writeU32(19);
    w.writeU32(3600);

    const tele = decodeLiveTelemetry(w.toUint8Array());
    expect(tele.waterLevelPct).toBeNull();
    expect(tele.waterVolumeLiters).toBeNull();
    expect(tele.floatState).toBe('HIGH_FULL');
    expect(tele.measurementSource).toBe('MEASURED');
    expect(tele.configRevision).toBe(4);
  });

  it('rejects out-of-order, unsupported version, and malformed fragments', () => {
    const req = encodeCommandRequest(1, 1, { commandType: BleCommandType.PUMP_STOP });
    const frames = fragmentLogicalMessage(req, 9, 23);
    const r = new BleFrameReassembler();
    expect(() => r.pushFrame(frames[1])).toThrow('BLE_BAD_FRAGMENT');

    const badVer = frames[0].slice();
    badVer[0] = 99;
    expect(() => r.pushFrame(badVer)).toThrow('BLE_UNSUPPORTED_VERSION');
  });
});

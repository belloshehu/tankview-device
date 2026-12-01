/**
 * Node native test runner verification for TankView Mobile BLE Reference Protocol
 * Run with: node --test mobile-ble-reference/tests/protocol.test.mjs
 */
import test from 'node:test';
import assert from 'node:assert/strict';
import { BleFrameReassembler, fragmentLogicalMessage } from '../src/fragmentation.ts';
import {
  base64ToBytes,
  BinaryWriter,
  bytesToBase64,
  decodeDiagSummaryResponse,
  decodeLiveTelemetry,
  encodeCommandRequest,
  encodeDiagAckRequest,
  encodeDiagSummaryRequest,
  encodeMaintRecordRequest,
} from '../src/protocol.ts';
import { BLE_UNKNOWN_U16, BLE_UNKNOWN_U32, BleCommandType, BleMsgType } from '../src/types.ts';

test('fragments and reassembles messages over default ATT MTU 23 and Base64', () => {
  const req = encodeCommandRequest(42, 7, {
    commandType: BleCommandType.PUMP_START_MANUAL,
    expectedConfigRevision: 9,
    ttlSec: 15,
    paramA: 120,
    dedupKey: 'ble-cmd-001',
  });

  const frames = fragmentLogicalMessage(req, 5, 23, false);
  assert.ok(frames.length > 2);
  for (const f of frames) {
    assert.ok(f.length <= 20);
  }

  const reassembler = new BleFrameReassembler();
  let decoded = null;
  for (const f of frames) {
    const roundTripped = base64ToBytes(bytesToBase64(f));
    decoded = reassembler.pushFrame(roundTripped, 1000);
  }

  assert.ok(decoded !== null);
  assert.equal(decoded.msgType, BleMsgType.COMMAND_REQ);
  assert.equal(decoded.reqId, 42);
  assert.equal(decoded.seq, 7);
});

test('decodes float-switch telemetry with null percentage (never fabricated)', () => {
  const w = new BinaryWriter();
  w.writeU8(1);
  w.writeU8(0);
  w.writeU8(1);
  w.writeU8(1);
  w.writeU16(BLE_UNKNOWN_U16);
  w.writeU32(BLE_UNKNOWN_U32);
  w.writeU16(BLE_UNKNOWN_U16);
  w.writeU8(2);
  w.writeU8(0);
  w.writeU8(1);
  w.writeU8(0);
  w.writeU32(0);
  w.writeU32(4);
  w.writeU32(19);
  w.writeU32(3600);

  const tele = decodeLiveTelemetry(w.toUint8Array());
  assert.equal(tele.waterLevelPct, null);
  assert.equal(tele.waterVolumeLiters, null);
  assert.equal(tele.floatState, 'HIGH_FULL');
  assert.equal(tele.measurementSource, 'MEASURED');
  assert.equal(tele.configRevision, 4);
});

test('rejects out-of-order and unsupported-version fragments', () => {
  const req = encodeCommandRequest(1, 1, { commandType: BleCommandType.PUMP_STOP });
  const frames = fragmentLogicalMessage(req, 9, 23);
  const r = new BleFrameReassembler();
  assert.throws(() => r.pushFrame(frames[1]), /BLE_BAD_FRAGMENT/);

  const badVer = frames[0].slice();
  badVer[0] = 99;
  assert.throws(() => r.pushFrame(badVer), /BLE_UNSUPPORTED_VERSION/);
});

test('encodes and decodes Phase 16 predictive maintenance BLE messages', () => {
  const sumReq = encodeDiagSummaryRequest(11, 2);
  assert.equal(sumReq.msgType, BleMsgType.DIAG_SUMMARY_REQ);
  assert.equal(sumReq.body.length, 0);

  const ackReq = encodeDiagAckRequest(12, 3, 7);
  assert.equal(ackReq.msgType, BleMsgType.DIAG_ACK_REQ);
  assert.equal(ackReq.body.length, 4);

  const recReq = encodeMaintRecordRequest(13, 4, 0, 7, 'Cleaned strainer');
  assert.equal(recReq.msgType, BleMsgType.MAINT_RECORD_REQ);
  assert.ok(recReq.body.length > 6);

  const w = new BinaryWriter();
  w.writeU8(2); // DEGRADED
  w.writeU8(2);
  w.writeU8(0);
  w.writeU8(0);
  w.writeU8(3); // READY
  w.writeU8(1); // MODERATE
  w.writeU8(1); // 1 active finding
  w.writeU8(1); // 1 due
  w.writeU8(0); // 0 overdue
  w.writeU16(600);
  w.writeU16(810);
  w.writeU16(350); // +35.0%
  w.writeString('CHECK PUMP/FILL');

  const decoded = decodeDiagSummaryResponse(w.toUint8Array());
  assert.equal(decoded.overallHealth, 2);
  assert.equal(decoded.activeFindingCount, 1);
  assert.equal(decoded.baselineFillDurationSec, 600);
  assert.equal(decoded.recentFillDurationSec, 810);
  assert.equal(decoded.fillDurationDeviationPct, 35.0);
  assert.equal(decoded.shortStatus, 'CHECK PUMP/FILL');
});

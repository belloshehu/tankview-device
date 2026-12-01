/**
 * TankView 2.0 — Reference `react-native-ble-plx` Integration Client
 *
 * Designed for React Native + Expo Development Builds (note: Expo Go does NOT bundle native BLE!).
 * Handles Android vs iOS MTU negotiation differences, Base64 framing, request correlation,
 * encrypted link login, telemetry subscription, and asynchronous command result tracking.
 *
 * NOTE: Contains ZERO hardcoded production credentials. Supply operator/admin credentials from UI.
 */

import { BleFrameReassembler, fragmentLogicalMessage } from './fragmentation';
import {
  base64ToBytes,
  bytesToBase64,
  decodeCommandResult,
  decodeLiveTelemetry,
  encodeCommandRequest,
  encodeLoginRequest,
  encodeSubscriptionUpdate,
} from './protocol';
import {
  BleCommandRequest,
  BleCommandResult,
  BleLiveTelemetry,
  BleLogicalMessage,
  BleMsgType,
  BleSubscriptionBits,
} from './types';
import {
  BLE_UUIDS,
  TANKVIEW_BLE_DEFAULT_MTU,
  TANKVIEW_BLE_PREFERRED_MTU,
} from './uuids';

// Minimal structural interface matching `react-native-ble-plx` Device & BleManager
export interface BlePlxSubscription {
  remove(): void;
}

export interface BlePlxCharacteristic {
  value: string | null;
}

export interface BlePlxDevice {
  id: string;
  name: string | null;
  mtu?: number;
  connect(): Promise<BlePlxDevice>;
  discoverAllServicesAndCharacteristics(): Promise<BlePlxDevice>;
  requestMTU(mtu: number): Promise<BlePlxDevice>;
  readCharacteristicForService(serviceUuid: string, charUuid: string): Promise<BlePlxCharacteristic>;
  writeCharacteristicWithResponseForService(
    serviceUuid: string,
    charUuid: string,
    base64Value: string,
  ): Promise<BlePlxCharacteristic>;
  monitorCharacteristicForService(
    serviceUuid: string,
    charUuid: string,
    listener: (error: Error | null, char: BlePlxCharacteristic | null) => void,
  ): BlePlxSubscription;
  cancelConnection(): Promise<BlePlxDevice>;
}

export interface BlePlxManager {
  startDeviceScan(
    uuids: string[] | null,
    options: { allowDuplicates?: boolean } | null,
    listener: (error: Error | null, device: BlePlxDevice | null) => void,
  ): void;
  stopDeviceScan(): void;
}

export class TankViewBleReferenceClient {
  private device: BlePlxDevice | null = null;
  private mtu: number = TANKVIEW_BLE_DEFAULT_MTU;
  private nextMsgId = 1;
  private nextReqId = 1;
  private nextSeq = 1;
  private subs: BlePlxSubscription[] = [];
  private teleReassembler = new BleFrameReassembler();
  private ctrlReassembler = new BleFrameReassembler();
  private secReassembler = new BleFrameReassembler();
  private pendingRequests = new Map<number, (msg: BleLogicalMessage) => void>();

  scanForControllers(
    manager: BlePlxManager,
    onFound: (device: BlePlxDevice) => void,
    onError: (err: Error) => void,
  ): () => void {
    manager.startDeviceScan([BLE_UUIDS.SVC_TELEMETRY], { allowDuplicates: false }, (err, dev) => {
      if (err) {
        onError(err);
        return;
      }
      if (dev && dev.name?.startsWith('TankView-')) {
        onFound(dev);
      }
    });
    return () => manager.stopDeviceScan();
  }

  async connect(device: BlePlxDevice, platform: 'android' | 'ios'): Promise<void> {
    let connected = await device.connect();
    connected = await connected.discoverAllServicesAndCharacteristics();
    if (platform === 'android') {
      // Android requires explicit requestMTU(); iOS negotiates MTU automatically in CoreBluetooth
      try {
        connected = await connected.requestMTU(TANKVIEW_BLE_PREFERRED_MTU);
      } catch {
        // Gracefully stay on default 23-byte ATT MTU
      }
    }
    this.device = connected;
    this.mtu = connected.mtu ?? TANKVIEW_BLE_DEFAULT_MTU;
  }

  async readDeviceInfo(): Promise<{ serial: string; firmware: string; hardware: string }> {
    if (!this.device) throw new Error('NOT_CONNECTED');
    const readStr = async (charUuid: string): Promise<string> => {
      const c = await this.device!.readCharacteristicForService(BLE_UUIDS.SVC_DEVICE_INFO, charUuid);
      return c.value ? new TextDecoder().decode(base64ToBytes(c.value)) : '';
    };
    return {
      serial: await readStr(BLE_UUIDS.CHR_SERIAL_NUMBER),
      firmware: await readStr(BLE_UUIDS.CHR_FIRMWARE_REV),
      hardware: await readStr(BLE_UUIDS.CHR_HARDWARE_REV),
    };
  }

  subscribeHandlers(
    onTelemetry: (t: BleLiveTelemetry) => void,
    onCommandResult: (r: BleCommandResult) => void,
  ): void {
    if (!this.device) throw new Error('NOT_CONNECTED');

    this.subs.push(
      this.device.monitorCharacteristicForService(
        BLE_UUIDS.SVC_TELEMETRY,
        BLE_UUIDS.CHR_TELEMETRY_NOTIFY,
        (_err, c) => {
          if (!c?.value) return;
          const msg = this.teleReassembler.pushFrame(base64ToBytes(c.value));
          if (msg && msg.msgType === BleMsgType.TELEMETRY_LIVE) {
            onTelemetry(decodeLiveTelemetry(msg.body));
          }
        },
      ),
    );

    const handleCorrelated = (reassembler: BleFrameReassembler, b64: string | null) => {
      if (!b64) return;
      const msg = reassembler.pushFrame(base64ToBytes(b64));
      if (!msg) return;
      const waiter = this.pendingRequests.get(msg.reqId);
      if (waiter) {
        this.pendingRequests.delete(msg.reqId);
        waiter(msg);
      }
      if (msg.msgType === BleMsgType.COMMAND_RESULT) {
        onCommandResult(decodeCommandResult(msg.body));
      }
    };

    this.subs.push(
      this.device.monitorCharacteristicForService(
        BLE_UUIDS.SVC_CONTROL,
        BLE_UUIDS.CHR_CONTROL_RESULT_IND,
        (_err, c) => handleCorrelated(this.ctrlReassembler, c?.value ?? null),
      ),
    );
    this.subs.push(
      this.device.monitorCharacteristicForService(
        BLE_UUIDS.SVC_SECURITY,
        BLE_UUIDS.CHR_SECURITY_RSP_IND,
        (_err, c) => handleCorrelated(this.secReassembler, c?.value ?? null),
      ),
    );
  }

  async login(username: string, password: string): Promise<BleLogicalMessage> {
    const reqId = this.nextReqId++;
    const msg = encodeLoginRequest(reqId, this.nextSeq++, username, password);
    return this.sendAndAwait(BLE_UUIDS.SVC_SECURITY, BLE_UUIDS.CHR_SECURITY_RX, msg);
  }

  async subscribeTelemetry(mask = BleSubscriptionBits.ALL): Promise<BleLogicalMessage> {
    const reqId = this.nextReqId++;
    const msg = encodeSubscriptionUpdate(reqId, this.nextSeq++, mask);
    return this.sendAndAwait(BLE_UUIDS.SVC_TELEMETRY, BLE_UUIDS.CHR_SUB_CONTROL, msg);
  }

  async sendCommand(cmd: BleCommandRequest): Promise<BleCommandResult> {
    const reqId = this.nextReqId++;
    const msg = encodeCommandRequest(reqId, this.nextSeq++, cmd);
    const rsp = await this.sendAndAwait(BLE_UUIDS.SVC_CONTROL, BLE_UUIDS.CHR_CONTROL_RX, msg);
    if (rsp.msgType !== BleMsgType.COMMAND_RESULT) {
      throw new Error(`BLE_COMMAND_ERROR_${rsp.subCode}`);
    }
    return decodeCommandResult(rsp.body);
  }

  async disconnect(): Promise<void> {
    for (const s of this.subs) s.remove();
    this.subs = [];
    this.pendingRequests.clear();
    if (this.device) {
      await this.device.cancelConnection();
      this.device = null;
    }
  }

  private async sendAndAwait(
    serviceUuid: string,
    charUuid: string,
    msg: BleLogicalMessage,
  ): Promise<BleLogicalMessage> {
    if (!this.device) throw new Error('NOT_CONNECTED');
    const frames = fragmentLogicalMessage(msg, this.nextMsgId++, this.mtu, false);
    const responsePromise = new Promise<BleLogicalMessage>((resolve) => {
      this.pendingRequests.set(msg.reqId, resolve);
    });
    for (const frame of frames) {
      await this.device.writeCharacteristicWithResponseForService(
        serviceUuid,
        charUuid,
        bytesToBase64(frame),
      );
    }
    return responsePromise;
  }
}

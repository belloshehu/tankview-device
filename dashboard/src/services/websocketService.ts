import type { CommandStatusData } from '../types/commands';
import type { WsEnvelope, WsTopic } from '../types/telemetry';
import { authState, currentUser, isAuthenticated } from '../stores/authStore';
import { applyCommandStatusUpdate } from '../stores/commandStore';
import {
  clockTickMs,
  connectionStatus,
  isDataStale,
  nextRetrySec,
  reconnectAttempt,
  setConnectionStatus,
} from '../stores/connectionStore';
import { applyWsEnvelope } from '../stores/telemetryStore';

const BACKOFF_SCHEDULE_SEC = [1, 2, 4, 8, 15, 30] as const;

type ResyncCallback = (reason: string) => void;
type SessionExpiredCallback = () => void;

class WebSocketService {
  private socket: WebSocket | null = null;
  private mockUnsubscribe: (() => void) | null = null;
  private reconnectTimer: ReturnType<typeof setTimeout> | null = null;
  private stalenessTimer: ReturnType<typeof setInterval> | null = null;
  private keepaliveTimer: ReturnType<typeof setInterval> | null = null;
  private intentionalClose = false;
  private onResync: ResyncCallback | null = null;
  private onSessionExpired: SessionExpiredCallback | null = null;

  configure(hooks: { onResync?: ResyncCallback; onSessionExpired?: SessionExpiredCallback }): void {
    this.onResync = hooks.onResync ?? null;
    this.onSessionExpired = hooks.onSessionExpired ?? null;
  }

  private canConnect(): boolean {
    const s = authState.value;
    return s !== 'INITIALIZING' && s !== 'CONNECTION_UNAVAILABLE';
  }

  private getAllowedTopics(): WsTopic[] {
    if (!isAuthenticated.value) {
      return [
        'device.status',
        'sensor.measurement',
        'sensor.health',
        'sensor.selection',
        'pump.status',
        'pump.session',
        'safety.status',
        'fault.active',
        'fault.event',
        'prediction.status',
        'prediction.estimate',
      ];
    }
    const perms = currentUser.value?.permissions ?? [];
    const topics: WsTopic[] = ['device.status', 'configuration.changed', 'command.result'];
    if (perms.includes('SENSOR_READ')) {
      topics.push('sensor.measurement', 'sensor.health', 'sensor.selection');
    }
    if (perms.includes('PUMP_READ')) {
      topics.push('pump.status', 'pump.session');
    }
    if (perms.includes('SAFETY_READ')) {
      topics.push('safety.status', 'fault.active', 'fault.event');
    }
    if (perms.includes('PREDICTION_READ')) {
      topics.push('prediction.status', 'prediction.estimate');
    }
    if (perms.includes('NETWORK_READ')) {
      topics.push('network.status');
    }
    if (perms.includes('SYSTEM_DIAGNOSTICS')) {
      topics.push('storage.status', 'system.health');
    }
    return topics;
  }

  private buildWsUrl(): string {
    // Never downgrade TLS: https -> wss, http -> ws. Never attach tokens to the URL.
    const protocol = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
    return `${protocol}//${window.location.host}/ws/v1`;
  }

  connect(): void {
    if (!this.canConnect()) {
      return;
    }
    this.intentionalClose = false;
    this.clearReconnectTimer();
    this.startStalenessClock();

    if (__ENABLE_MOCKS__) {
      void this.connectMock();
      return;
    }

    if (this.socket && (this.socket.readyState === WebSocket.OPEN || this.socket.readyState === WebSocket.CONNECTING)) {
      return;
    }

    setConnectionStatus(reconnectAttempt.value > 0 ? 'RECONNECTING' : 'CONNECTING');

    try {
      const ws = new WebSocket(this.buildWsUrl());
      this.socket = ws;

      ws.onopen = () => {
        setConnectionStatus('CONNECTED');
        this.startKeepalive();
        const topics = this.getAllowedTopics();
        try {
          ws.send(JSON.stringify({ action: 'subscribe', topics }));
        } catch {
          // Ignore send errors if closing immediately
        }
      };

      ws.onmessage = (event: MessageEvent) => {
        if (typeof event.data !== 'string') return;
        this.handleRawMessage(event.data);
      };

      ws.onclose = (event: CloseEvent) => {
        this.socket = null;
        this.stopKeepalive();
        if (this.intentionalClose) {
          setConnectionStatus('DISCONNECTED');
          return;
        }
        // RFC 6455 policy violation (1008) or custom 4401/4403 indicates session revocation/expiry
        if (isAuthenticated.value && (event.code === 1008 || event.code === 4401 || event.code === 4403)) {
          setConnectionStatus('SESSION_EXPIRED');
          this.onSessionExpired?.();
          return;
        }
        this.scheduleReconnect();
      };

      ws.onerror = () => {
        // Close event handles transition to RECONNECTING
      };
    } catch {
      this.scheduleReconnect();
    }
  }

  private async connectMock(): Promise<void> {
    if (this.mockUnsubscribe) {
      this.mockUnsubscribe();
      this.mockUnsubscribe = null;
    }
    setConnectionStatus('CONNECTING');
    const { mockBackend } = await import('../mocks/mockBackend');
    if (this.intentionalClose || !this.canConnect()) return;

    this.mockUnsubscribe = mockBackend.subscribeWs((frame) => {
      this.handleEnvelope(frame);
    });
    setConnectionStatus('CONNECTED');
    mockBackend.emitInitialWsSnapshot();
  }

  disconnect(): void {
    this.intentionalClose = true;
    this.clearReconnectTimer();
    this.stopStalenessClock();
    this.stopKeepalive();

    if (this.mockUnsubscribe) {
      this.mockUnsubscribe();
      this.mockUnsubscribe = null;
    }
    if (this.socket) {
      try {
        this.socket.close(1000, 'Client disconnect');
      } catch {
        // Ignore close errors
      }
      this.socket = null;
    }
    setConnectionStatus('DISCONNECTED');
  }

  private handleRawMessage(raw: string): void {
    try {
      const parsed = JSON.parse(raw) as WsEnvelope;
      if (!parsed || typeof parsed !== 'object' || !parsed.topic) return;
      this.handleEnvelope(parsed);
    } catch {
      // Ignore malformed frame safely
    }
  }

  private handleEnvelope(frame: WsEnvelope): void {
    if (frame.type === 'error') {
      const code = String((frame.data as { code?: unknown }).code ?? '');
      if (isAuthenticated.value && (code === 'SESSION_EXPIRED' || code === 'SESSION_EXPIRED_OR_REVOKED' || code === 'UNAUTHORIZED')) {
        this.disconnect();
        setConnectionStatus('SESSION_EXPIRED');
        this.onSessionExpired?.();
      }
      return;
    }

    if (frame.type === 'command_result' || frame.topic === 'command.result') {
      applyCommandStatusUpdate(frame.data as unknown as CommandStatusData);
    }

    const applyResult = applyWsEnvelope(frame);
    if (applyResult.requiresResync && applyResult.reason) {
      this.onResync?.(applyResult.reason);
    }
  }

  private scheduleReconnect(): void {
    if (this.intentionalClose || !this.canConnect()) return;
    const attempt = reconnectAttempt.value;
    const baseSec = BACKOFF_SCHEDULE_SEC[Math.min(attempt, BACKOFF_SCHEDULE_SEC.length - 1)] ?? 30;
    const jitterFactor = 0.8 + Math.random() * 0.4;
    const delaySec = Math.max(1, Math.round(baseSec * jitterFactor));

    reconnectAttempt.value = attempt + 1;
    nextRetrySec.value = delaySec;
    setConnectionStatus('RECONNECTING');

    this.clearReconnectTimer();
    this.reconnectTimer = setTimeout(() => {
      if (!this.intentionalClose && this.canConnect()) {
        this.connect();
      }
    }, delaySec * 1000);
  }

  private startKeepalive(): void {
    this.stopKeepalive();
    this.keepaliveTimer = setInterval(() => {
      if (this.socket && this.socket.readyState === WebSocket.OPEN) {
        try {
          this.socket.send(JSON.stringify({ action: 'ping' }));
        } catch {
          // Ignore send failures; onclose triggers reconnect
        }
      }
    }, 20000);
  }

  private stopKeepalive(): void {
    if (this.keepaliveTimer) {
      clearInterval(this.keepaliveTimer);
      this.keepaliveTimer = null;
    }
  }

  private clearReconnectTimer(): void {
    if (this.reconnectTimer) {
      clearTimeout(this.reconnectTimer);
      this.reconnectTimer = null;
    }
  }

  private startStalenessClock(): void {
    if (this.stalenessTimer) return;
    this.stalenessTimer = setInterval(() => {
      clockTickMs.value = Date.now();
      if (connectionStatus.value === 'CONNECTED' && isDataStale.value) {
        connectionStatus.value = 'STALE_DATA';
      }
    }, 1000);
  }

  private stopStalenessClock(): void {
    if (this.stalenessTimer) {
      clearInterval(this.stalenessTimer);
      this.stalenessTimer = null;
    }
  }
}

export const websocketService = new WebSocketService();

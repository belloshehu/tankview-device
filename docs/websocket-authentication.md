# TankView 2.0 WebSocket Authentication

## 1. Upgrade Handshake Flow
```mermaid
sequenceDiagram
    participant C as Client
    participant R as REST /api/v1/auth/ws-ticket
    participant W as WebSocketManager (/ws/v1)
    participant A as AuthenticationManager

    C->>R: POST /api/v1/auth/ws-ticket (valid session)
    R->>A: issueSingleUseWsTicket(sessionId, 30s)
    R-->>C: 200 { wsTicket }
    C->>W: GET /ws/v1 Upgrade (X-WS-Ticket OR Cookie OR Bearer)
    W->>A: consumeWsTicket() / validateToken()
    alt Valid & TLS Permitted
        W-->>C: 101 Switching Protocols
    else Invalid / Replayed / Unprovisioned TLS
        W->>A: AUDIT_UNAUTHORIZED_WS
        W-->>C: 401 / 403 / 503
    end
```

## 2. Ongoing Live Session Enforcement
- **Per-Topic RBAC**: Every `subscribe` request checks `AuthorizationManager::lookupWsTopicPermission(topic)` against the client's authenticated role; forbidden topics return `{"code":"TOPIC_FORBIDDEN"}` and log `AUDIT_UNAUTHORIZED_WS`.
- **Heartbeats Do NOT Extend Idle Timeout**: `WebSocketManager::tick()` revalidates `sessionId` with `extendIdle = false`. A browser tab left open indefinitely with only ping/pong heartbeats STILL expires cleanly after 30 minutes of real REST activity.
- **Immediate Revocation / Role-Change Disconnect**: Logout, admin session revocation, password change (`credentialRevision` increment), or role change causes `tick()` to send `SESSION_EXPIRED_OR_REVOKED` and immediately close the WebSocket socket.

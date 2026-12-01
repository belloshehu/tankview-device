# TankView 2.0 Embedded Web Server Architecture

## 1. Architecture Goals
The embedded HTTP/HTTPS + WebSocket server (`lib/WebServer/`) provides local web dashboard hosting, versioned `/api/v1` REST APIs, and `/ws/v1` WebSocket telemetry streaming on **Core 0**, while guaranteeing zero impact on Core 1 real-time sensing, safety interlocks, and pump control.

## 2. Component Ownership
```mermaid
flowchart LR
    Client["Local LAN / AP Client"] --> Transport["Esp32HttpServerTransport<br/>(Core 0 esp_http/https_server)"]
    Transport --> API["ApiRouter + ApiAuthRoutes<br/>(/api/v1/*)"]
    Transport --> WS["WebSocketManager<br/>(/ws/v1)"]
    Transport --> Static["StaticFileServer<br/>(Read-Only webui LittleFS)"]
    API --> Auth["AuthenticationManager &<br/>AuthorizationManager"]
    API --> GW["CommandGateway<br/>(Bounded Priority Queue)"]
    GW -->|"Non-blocking dequeue"| Core1["Core 1 ControlSafetyTask<br/>SafetyManager -> PumpController"]
    Core1 -->|"Lock-free snapshots"| Hub["InterCoreHub"]
    Hub --> Tel["TelemetryService"]
    Tel --> WS
    Tel --> API
```

## 3. Single-Server Lifecycle & Provisioning Mutual Exclusion
- `WebServerManager` (`lib/WebServer/WebServerManager.h`) coordinates server startup/teardown with `WiFiManager` and `ProvisioningManager`.
- During active first-boot or manual Wi-Fi provisioning (`ProvisioningManager::isActive() == true`), `CaptivePortal` exclusively owns port 80; `WebServerManager` stays stopped until provisioning completes.
- When operational STA or local AP is active and provisioning is idle, `WebServerManager::tick()` starts `Esp32HttpServerTransport` (choosing `esp_https_server` when per-device cert+key are provisioned in NVS `tv_tls`, or HTTP serving only non-sensitive discovery & static files while sensitive endpoints remain fail-closed `503`).
- `WebServerManager` advertises `_http._tcp` via `MdnsService` when STA is connected.

## 4. Resource Discipline
- **Core Affinity**: Pinned exclusively to **Core 0** (`cfg.core_id = 0`, Priority `2`, stack `6,144 B` HTTP / `8,192 B` HTTPS).
- **Zero Dynamic Heap Churn**: Request/response JSON buffers (`2 KiB` request max, `4 KiB` response), static file chunk buffer (`512 B`), and WebSocket slot queues (`4 clients × 4 slots × 448 B`) are statically allocated inside service objects.
- **Fail-Safe Independence**: If HTTP/HTTPS server initialization fails, `initFailed_` is set and local Core 1 control, safety, storage, and GLCD continue operating unaffected.

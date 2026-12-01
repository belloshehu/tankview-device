# TankView 2.0 Embedded API Testing Strategy

## 1. Automated Host Native Test Suites (Phases 9 & 10)
All server logic executes deterministically on host `[env:native]` using `MockHttpTransport`, `MockKeyValueStore`, `MockFileSystem`, and `MockClock`:
- `test_rest_api_core_and_device`: `/device`, `/capabilities`, `/status`, `/sensors/*`, `/calibration/*`, envelope format, float-switch null percentage honesty.
- `test_command_gateway_and_pump_api`: priority preemption, dedup (`409`), expiry, optimistic `configurationRevision` conflict (`409`), SafetyManager non-bypass.
- `test_history_stats_prediction_network_api`: cursor pagination, unsynced wall-clock null timestamps, redacted Wi-Fi credentials, non-fabricated CPU metrics.
- `test_websocket_and_telemetry_service`: WS upgrade auth, 16-topic subscriptions, coalesced telemetry masks, backpressure slow-client eviction, sequence gap notices.
- `test_api_security_static_and_multicore`: path traversal blocking (`403`), gzip asset resolution, port-80 mutual exclusion with `CaptivePortal`, rate limiting.
- Plus 5 Phase 10 security suites (`test_auth_hashing_and_credentials`, `test_rbac_and_user_management`, `test_sessions_csrf_and_rate_limiting`, `test_physical_recovery_and_audit`, `test_auth_ws_multicore_and_safety`).

## 2. API Contract Verification Script
Run [scripts/test_api_contract.sh](../scripts/test_api_contract.sh) to verify OpenAPI 3.1 route coverage against `ApiRouter.cpp`/`ApiAuthRoutes.cpp` and assert zero embedded private keys in firmware source.

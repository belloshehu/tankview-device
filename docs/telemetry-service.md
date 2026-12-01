# TankView 2.0 TelemetryService

## 1. Purpose
`TelemetryService` (`lib/TelemetryService/TelemetryService.h`) aggregates thread-safe, lock-free snapshots published by Core 1 (`ControlSafetyTask`) and Core 0 (`StorageTask`, `PredictionTask`, `NetworkTask`) via `InterCoreHub` into a single `AggregatedTelemetrySnapshot` consumed by REST handlers and `WebSocketManager`.

## 2. Coalesced Change-Driven Publication
- `TelemetryService::refresh()` inspects snapshot sequence counters and produces a bitmask (`TelemetryPublishMask`) indicating only the domains that actually changed (`pumpStatus`, `sensorMeasurement`, `safetyStatus`, `faultActive`, `networkStatus`, `predictionStatus`, `configurationChanged`).
- Prevents redundant WebSocket broadcasts and protects ESP32 Wi-Fi buffers and DRAM.

## 3. Truthful Metadata Preservation
- Preserves `TimeValidity` (`VALID_SYNCED` vs `UNSYNCHRONIZED`), `bootId`, `monotonicMs`, and `configRevision`.
- Preserves `isFloatOnly`, `directMeasurementValid`, `commandedRelayOn` vs `physicalPumpVerifiedRunning`, and `physicalPredictiveEnabled = false`.
- Never fabricates CPU percentages, wall-clock calendar timestamps when NTP is unsynced, or tank percentages for binary float switches.

# TankView 2.0 — Frontend State Management

**Root:** `dashboard/src/stores/`

---

## 1. Store Decomposition (Preact Signals)

State is partitioned into seven single-responsibility signal modules so high-frequency telemetry updates only re-render subscribed widgets rather than the entire dashboard tree:

| Store | Responsibility | Persistence | Cleared on Logout / Expiry |
|---|---|---|---|
| `authStore.ts` | `authState` (9 lifecycle states), `currentUser`, memory-only `csrfToken`, `sessionId`, `authStatus`, `setupStatus`, `hasPermission()` | Memory only | Yes |
| `telemetryStore.ts` | Per-domain signals (`sensorStatus`, `pumpStatus`, `safetyStatus`, `safetyCapabilities`, `activeFaults`, `predictionSummary`, `networkStatus`, `systemHealth`, `systemTasks`, `storageStatus`, `statisticsSummary`), `bootId`, `sequence`, `snapshotRevision` | Memory only | Yes |
| `connectionStore.ts` | `connectionStatus` (7 states), `wsConnected`, `lastDataReceivedAtMs`, `reconnectAttempt`, `nextRetrySec`, computed `isDataStale` | Memory only | Yes |
| `commandStore.ts` | Bounded queue (max 15) of asynchronous `CommandGateway` commands and computed `hasPendingCommands` | Memory only | Yes |
| `deviceStore.ts` | `deviceInfo`, `deviceCapabilities`, `publicStatus`, `configRevision` | Memory only | Preserved for login device banner |
| `preferencesStore.ts` | `themePreference` (`system \| light \| dark`), `resolvedTheme`, `timeFormat` (`24h \| 12h`), `sidebarCollapsed` | `localStorage` (`tv_theme_scheme`, `tv_time_format` ONLY) | No |
| `toastStore.ts` | Bounded accessible notification queue (max 4 toasts) | Memory only | Optional |

---

## 2. Reactivity & Memory Discipline

- Every store uses fixed-size or bounded arrays (e.g., max 15 tracked commands, max 4 toasts) to avoid unbounded memory growth in long-running wall-mounted monitoring browsers.
- Logout (`logoutSession()`) and session expiration (`handleSessionExpired()`) synchronously call `resetTelemetryStore()`, `resetCommandStore()`, `resetConnectionStore()`, and `clearAuthSession()` so zero protected operational data remains in RAM or DOM.

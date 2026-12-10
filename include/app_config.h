#ifndef TANKVIEW_APP_CONFIG_H
#define TANKVIEW_APP_CONFIG_H

#include <stddef.h>
#include <stdint.h>

#include "feature_config.h"

namespace tankview {
namespace app_config {

// Serial diagnostic baud rate
constexpr uint32_t SERIAL_BAUD_RATE = 115200UL;

// Hardware Task Watchdog timeout (seconds) for future control tasks
constexpr uint32_t WATCHDOG_TIMEOUT_SEC = 5UL;

// Button debouncing and gesture timing (milliseconds)
constexpr uint32_t BUTTON_DEBOUNCE_MS      = 35UL;
constexpr uint32_t BUTTON_LONG_PRESS_MS    = 1000UL;
constexpr uint32_t BUTTON_REPEAT_MS        = 250UL;
constexpr size_t   BUTTON_EVENT_QUEUE_SIZE = 16U;

// Display refresh & failure recovery policy (provisional <= 5 FPS)
constexpr uint8_t  DISPLAY_MAX_FPS                = 5U;
constexpr uint32_t DISPLAY_REFRESH_INTERVAL_MS    = 200UL;   // 1000 / 5 FPS
constexpr uint32_t DISPLAY_RECOVERY_INTERVAL_MS   = 5000UL;  // Non-blocking retry interval
constexpr uint8_t  DISPLAY_MAX_CONSECUTIVE_ERRORS = 3U;
constexpr size_t   DISPLAY_MAX_SCREENS            = 8U;
constexpr uint8_t  DISPLAY_CONTRAST_MIN           = 150U;
constexpr uint8_t  DISPLAY_CONTRAST_MAX           = 235U;
constexpr uint8_t  DISPLAY_DEFAULT_CONTRAST       = 200U;    // Preserves verified ST7567 contrast
constexpr uint16_t DISPLAY_DEFAULT_TIMEOUT_SEC    = 0U;      // 0 = Always On (options: 0, 30, 60, 300)

// Phase 2 hardware demonstration defaults (explicitly simulated, pump forced OFF)
constexpr uint8_t  DEMO_SIMULATED_LEVEL_PCT = 68U;
constexpr uint32_t DEMO_WAVE_STEP_MS        = 400UL;

// Phase 3 Universal Sensor Management bounds & defaults
constexpr size_t   MAX_HARDWARE_CAPABILITIES       = 28U;
constexpr size_t   SENSOR_EVENT_QUEUE_SIZE         = 24U;
constexpr size_t   REED_MAX_CALIBRATION_STEPS      = 16U;
constexpr size_t   TANK_MAX_LOOKUP_POINTS          = 16U;
constexpr size_t   PRESSURE_MAX_DEPTH_CAL_POINTS   = 10U;
constexpr uint32_t SENSOR_DEFAULT_STALE_MS         = 5000UL;
constexpr uint32_t SENSOR_SERIAL_DIAG_INTERVAL_MS  = 2000UL;
constexpr uint8_t  SENSOR_FAULT_CONFIRM_DEFAULT    = 3U;
constexpr uint8_t  SENSOR_RECOVERY_CONFIRM_DEFAULT = 3U;

// Phase 4 Pump Control, Session & Persistence bounds
constexpr size_t   PUMP_COMMAND_QUEUE_SIZE         = 12U;
constexpr size_t   PUMP_EVENT_QUEUE_SIZE           = 24U;
constexpr size_t   PUMP_SESSION_HISTORY_SIZE       = 16U;
constexpr size_t   PUMP_START_WINDOW_CAPACITY      = 16U;
constexpr uint32_t PUMP_DEFAULT_MAX_RUNTIME_SEC    = 1800UL;  // 30 min continuous cap
constexpr uint32_t PUMP_DEFAULT_MAX_MANUAL_SEC     = 600UL;   // 10 min manual cap
constexpr uint32_t PUMP_DEFAULT_MIN_RESTART_SEC    = 60UL;    // 60 s anti-short-cycle
constexpr uint32_t PUMP_DEFAULT_DAILY_RUNTIME_SEC  = 14400UL; // 4 h daily cap
constexpr uint8_t  PUMP_DEFAULT_MAX_STARTS_PER_HR  = 6U;
constexpr uint32_t PUMP_DEFAULT_START_CONFIRM_MS   = 3000UL;
constexpr uint32_t PUMP_DEFAULT_STOP_CONFIRM_MS    = 1000UL;
constexpr uint32_t PUMP_HARD_MAX_RUNTIME_SEC       = 7200UL;  // 2 h absolute upper bound

// Phase 5 Safety, Fault Management, System Health & Abnormal Filling bounds
constexpr size_t   FAULT_MAX_ACTIVE                = 16U;
constexpr size_t   FAULT_HISTORY_SIZE              = 24U;
constexpr size_t   SAFETY_EVENT_QUEUE_SIZE         = 32U;
constexpr uint32_t SAFETY_EVENT_RATE_LIMIT_MS      = 5000UL;
constexpr uint32_t SYSTEM_LOOP_BUDGET_US           = 50000UL;  // 50 ms deterministic loop budget
constexpr uint8_t  SYSTEM_MAX_MISSED_DEADLINES     = 5U;
constexpr uint32_t SYSTEM_HEAP_WARN_BYTES          = 49152UL;  // 48 KiB
constexpr uint32_t SYSTEM_HEAP_CRIT_BYTES          = 24576UL;  // 24 KiB
constexpr uint32_t FILL_DEFAULT_GRACE_SEC          = 60UL;
constexpr uint32_t FILL_DEFAULT_WINDOW_SEC         = 180UL;
constexpr float    FILL_DEFAULT_MIN_RISE_PCT       = 2.0f;
constexpr uint32_t FILL_DEFAULT_REED_STEP_SEC      = 300UL;
constexpr float    FILL_DEFAULT_UNEXPECTED_DROP_PCT = 3.0f;
constexpr uint32_t UNEXPECTED_RESET_COOLDOWN_SEC   = 60UL;
constexpr uint32_t BUZZER_MUTE_DEFAULT_SEC         = 300UL;
constexpr uint32_t BUZZER_ALARM_BURST_SEC          = 15UL;   // Bounded audible burst on new fault onset
constexpr uint8_t  FLOAT_MAX_SWITCHES_PER_MIN      = 8U;
constexpr float    PRESSURE_MAX_STEP_JUMP_PCT      = 25.0f;
constexpr uint8_t  FAULT_DEFAULT_CONFIRM_COUNT     = 3U;
constexpr uint8_t  FAULT_DEFAULT_RECOVERY_COUNT    = 3U;

// Phase 6 Persistent Storage, Retention & Flash Wear bounds
constexpr const char* STORAGE_DATAFS_LABEL            = "datafs";
constexpr const char* STORAGE_DATAFS_MOUNT_POINT      = "/data";
#if TANKVIEW_PROD_BUILD
constexpr size_t      STORAGE_WRITE_QUEUE_CAPACITY    = 8U;      // Phase 18 production bound
#else
constexpr size_t      STORAGE_WRITE_QUEUE_CAPACITY    = 12U;     // Phase 14 DRAM opt (behind 24-slot IPC)
#endif
constexpr uint32_t    STORAGE_DEFAULT_FLUSH_SEC       = 30UL;
constexpr uint32_t    STORAGE_STATS_CHECKPOINT_SEC    = 600UL;   // 10 min NVS counter checkpoint
constexpr uint32_t    STORAGE_LEVEL_PERIODIC_SEC      = 300UL;   // 5 min periodic level log
constexpr float       STORAGE_LEVEL_DELTA_PCT         = 2.0f;    // Significant change threshold
constexpr uint8_t     STORAGE_MAX_FS_USAGE_PCT        = 75U;     // Cap history usage of datafs
constexpr uint32_t    STORAGE_RESERVED_WEB_BYTES      = 0UL;     // Dedicated webui partition (Option A)
constexpr uint32_t    STORAGE_RESERVED_META_BYTES     = 65536UL; // 64 KiB reserved for metadata/models
constexpr uint32_t    STORAGE_SEGMENT_MAX_BYTES       = 16384UL; // 16 KiB bounded rotating segment
constexpr uint8_t     STORAGE_SEGMENTS_PER_CATEGORY   = 3U;
constexpr size_t      STORAGE_MAX_RECORD_PAYLOAD      = 160U;
constexpr size_t      STORAGE_MAX_FRAME_BYTES         = 224U;

// Phase 7 Predictive Intelligence Engine & ESP32 Multicore bounds (DEC-SEC-04)
constexpr uint16_t    PRED_MIN_VALID_SESSIONS         = 5U;
constexpr uint16_t    PRED_MIN_FLOAT_CYCLES           = 5U;
constexpr uint16_t    PRED_MIN_CONSUMPTION_OBS        = 4U;
constexpr float       PRED_DEFAULT_EWMA_ALPHA         = 0.20f;
constexpr float       PRED_OUTLIER_MAD_MULTIPLIER     = 3.5f;
constexpr float       PRED_MIN_READY_CONFIDENCE_PCT   = 70.0f;
constexpr float       PRED_MAX_READY_NORM_MAE_PCT     = 25.0f;
constexpr float       PRED_MAX_UNCERTAINTY_BAND_PCT   = 20.0f;
constexpr float       PRED_RUNTIME_CAP_FACTOR         = 0.80f;
constexpr uint32_t    PRED_MAX_RECOMMENDATION_AGE_MS  = 60000UL;
constexpr uint32_t    PRED_MAX_ESTIMATE_AGE_SEC       = 14400UL; // 4 h hard max before UNKNOWN
constexpr uint32_t    PRED_MODEL_STALE_AGE_SEC        = 2592000UL; // 30 days
constexpr uint32_t    PRED_MODEL_CHECKPOINT_SEC       = 300UL;   // 5 min dirty checkpoint cadence
constexpr size_t      PRED_ROLLING_WINDOW_SIZE        = 16U;
constexpr size_t      PRED_PAGINATION_BATCH_SIZE      = 8U;
constexpr size_t      PRED_TIME_BUCKETS_PER_DAY       = 24U;

// Phase 7 ESP32 Dual-Core FreeRTOS Task Configuration (4-task approved layout)
constexpr uint32_t    TASK_CONTROL_STACK_BYTES        = 4096UL;
constexpr uint32_t    TASK_PREDICTION_STACK_BYTES     = 3584UL;
constexpr uint32_t    TASK_STORAGE_STACK_BYTES        = 5120UL;  // Hosts consolidated Storage+Prediction in Phase 18 (HW-DEF-07)
constexpr uint32_t    TASK_DISPLAY_STACK_BYTES        = 3584UL;
constexpr uint8_t     TASK_CONTROL_PRIORITY           = 4U;
constexpr uint8_t     TASK_PREDICTION_PRIORITY        = 2U;
constexpr uint8_t     TASK_STORAGE_PRIORITY           = 2U;
constexpr uint8_t     TASK_DISPLAY_PRIORITY           = 1U;
constexpr uint32_t    TASK_CONTROL_PERIOD_MS          = 25UL;
constexpr uint32_t    TASK_PREDICTION_PERIOD_MS       = 1000UL;
constexpr uint32_t    TASK_STORAGE_PERIOD_MS          = 250UL;
constexpr uint32_t    TASK_DISPLAY_PERIOD_MS          = 200UL;
constexpr size_t      IPC_STORAGE_QUEUE_DEPTH         = 24U;
constexpr size_t      IPC_RECOMMENDATION_QUEUE_DEPTH  = 4U;
constexpr size_t      IPC_UI_ACTION_QUEUE_DEPTH       = 8U;

// Phase 8 Wi-Fi Connectivity, Secure Provisioning, mDNS & NTP bounds
constexpr const char* WIFI_AP_DEFAULT_IP              = "192.168.4.1";
constexpr const char* WIFI_AP_DEFAULT_SUBNET          = "255.255.255.0";
constexpr uint8_t     WIFI_AP_DEFAULT_CHANNEL         = 6U;
constexpr uint8_t     WIFI_AP_MAX_CLIENTS             = 2U;
constexpr uint32_t    WIFI_PROVISIONING_TIMEOUT_SEC   = 600UL;   // 10 min absolute timeout
constexpr uint32_t    WIFI_PROVISIONING_IDLE_SEC      = 300UL;   // 5 min inactivity timeout
constexpr uint8_t     WIFI_PROV_MAX_ATTEMPTS_PER_MIN  = 10U;
constexpr uint32_t    WIFI_MIN_SCAN_INTERVAL_MS       = 10000UL; // 10 s rate limit
constexpr size_t      WIFI_MAX_SCAN_RESULTS           = 16U;
constexpr uint32_t    WIFI_STA_CONNECT_TIMEOUT_MS     = 20000UL; // 20 s async connect timeout
constexpr uint32_t    WIFI_RECONNECT_BASE_SEC         = 5UL;
constexpr uint32_t    WIFI_RECONNECT_MAX_SEC          = 300UL;   // 5 min backoff cap
constexpr uint8_t     WIFI_MAX_CONSECUTIVE_FAILURES   = 10U;
constexpr uint32_t    WIFI_AP_STA_MIN_FREE_HEAP_BYTES = 49152UL; // 48 KiB minimum internal heap to admit AP+STA
constexpr uint32_t    WIFI_NTP_RETRY_INTERVAL_SEC     = 300UL;
constexpr uint32_t    WIFI_NTP_RESYNC_INTERVAL_SEC    = 3600UL;
constexpr uint32_t    TASK_NETWORK_STACK_BYTES        = 6144UL;
constexpr uint8_t     TASK_NETWORK_PRIORITY           = 2U;
constexpr uint32_t    TASK_NETWORK_PERIOD_MS          = 100UL;
constexpr size_t      IPC_NET_CMD_QUEUE_DEPTH         = 8U;
constexpr size_t      IPC_NET_EVT_QUEUE_DEPTH         = 16U;

// Phase 9 Embedded HTTP Server, REST API (/api/v1), WebSocket (/ws/v1) & Static Files bounds
constexpr const char* STORAGE_WEBUI_LABEL             = "webui";
constexpr const char* STORAGE_WEBUI_MOUNT_POINT       = "/webui";
constexpr const char* WEB_STATIC_ROOT_DIR             = "/www";
constexpr uint16_t    HTTP_SERVER_PORT                = 80U;
constexpr uint32_t    HTTP_SERVER_STACK_BYTES         = 6144UL;
constexpr uint8_t     HTTP_SERVER_TASK_PRIORITY       = 2U;      // Matches Network priority for prompt TLS handshakes (yields vTaskDelay(1) per request)
constexpr uint8_t     HTTP_MAX_OPEN_SOCKETS           = 6U;      // Up to 4 WS + 2 HTTP
constexpr size_t      HTTP_MAX_REQUEST_BODY_BYTES     = 2048U;
constexpr size_t      HTTP_MAX_RESPONSE_BYTES         = 4096U;
constexpr size_t      HTTP_MAX_URI_LENGTH             = 192U;
#if TANKVIEW_PROD_BUILD
constexpr size_t      WS_MAX_CLIENTS                  = 2U;      // Phase 18 production bound (saves ~3 KiB .bss)
constexpr size_t      WS_MAX_SUBS_PER_CLIENT          = 8U;      // Essential telemetry topics only
constexpr size_t      WS_MAX_MESSAGE_BYTES            = 768U;
constexpr size_t      WS_OUTBOUND_QUEUE_PER_CLIENT    = 2U;      // Topic-coalesced
#else
constexpr size_t      WS_MAX_CLIENTS                  = 4U;
constexpr size_t      WS_MAX_SUBS_PER_CLIENT          = 16U;
constexpr size_t      WS_MAX_MESSAGE_BYTES            = 1024U;
constexpr size_t      WS_OUTBOUND_QUEUE_PER_CLIENT    = 4U;      // Phase 14 DRAM opt (topic-coalesced)
#endif
constexpr uint32_t    WS_HEARTBEAT_INTERVAL_MS        = 15000UL;
constexpr uint32_t    WS_IDLE_TIMEOUT_MS              = 45000UL;
constexpr uint8_t     WS_MAX_DROPPED_BEFORE_EVICT     = 12U;
#if TANKVIEW_PROD_BUILD
constexpr size_t      CMD_GATEWAY_QUEUE_DEPTH         = 6U;
constexpr size_t      CMD_RESULT_RETENTION_CAPACITY   = 8U;      // Phase 18 production bound (saves ~2.2 KiB .bss)
#else
constexpr size_t      CMD_GATEWAY_QUEUE_DEPTH         = 8U;
constexpr size_t      CMD_RESULT_RETENTION_CAPACITY   = 16U;
#endif
constexpr uint32_t    CMD_DEFAULT_EXPIRY_MS           = 30000UL;
constexpr size_t      RATE_LIMIT_CLIENT_SLOTS         = 8U;
constexpr uint32_t    RATE_LIMIT_WINDOW_MS            = 60000UL;
constexpr uint16_t    RATE_LIMIT_HTTP_PER_MIN         = 120U;
constexpr uint16_t    RATE_LIMIT_MUTATION_PER_MIN     = 20U;
constexpr uint16_t    RATE_LIMIT_HISTORY_PER_MIN      = 30U;
constexpr uint16_t    RATE_LIMIT_SCAN_PER_MIN         = 6U;
constexpr uint16_t    RATE_LIMIT_WS_CONNECT_PER_MIN   = 12U;
constexpr uint16_t    RATE_LIMIT_WS_SUB_PER_MIN       = 30U;
constexpr uint16_t    RATE_LIMIT_MALFORMED_PER_MIN    = 15U;
constexpr size_t      HISTORY_MAX_PAGE_LIMIT          = 20U;
constexpr size_t      HISTORY_DEFAULT_PAGE_LIMIT      = 10U;
constexpr uint32_t    CALIBRATION_SESSION_TIMEOUT_MS  = 300000UL; // 5 min bounded calibration
constexpr size_t      SECURITY_EVENT_LOG_CAPACITY     = 8U;      // Phase 14 DRAM opt (SecurityAudit has 32)
constexpr uint32_t    TELE_INTERVAL_LEVEL_MS          = 1000UL;
constexpr uint32_t    TELE_INTERVAL_PUMP_MS           = 1000UL;
constexpr uint32_t    TELE_INTERVAL_SENSOR_HEALTH_MS  = 3000UL;
constexpr uint32_t    TELE_INTERVAL_PREDICTION_MS     = 5000UL;
constexpr uint32_t    TELE_INTERVAL_NETWORK_MS        = 5000UL;
constexpr uint32_t    TELE_INTERVAL_DIAGNOSTICS_MS    = 15000UL;

// Phase 10 / 18.1 Local Offline-First Authentication, RBAC, Sessions, CSRF, Recovery & TLS bounds
#if TANKVIEW_PROD_BUILD
constexpr size_t      AUTH_MAX_USERS                  = 1U;      // Phase 18.1 single-admin domestic model
constexpr size_t      AUTH_MAX_SESSIONS               = 3U;      // Phase 18 production bound (0 B PSRAM)
constexpr size_t      AUTH_MIN_PASSWORD_LEN           = 8U;      // Phase 18.1 domestic min length (8-64 chars)
#else
constexpr size_t      AUTH_MAX_USERS                  = 8U;
constexpr size_t      AUTH_MAX_SESSIONS               = 8U;
constexpr size_t      AUTH_MIN_PASSWORD_LEN           = 15U;
#endif
constexpr size_t      AUTH_MAX_PASSWORD_LEN           = 64U;
constexpr size_t      AUTH_SALT_BYTES                 = 16U;      // 128-bit CSPRNG salt
constexpr size_t      AUTH_HASH_BYTES                 = 32U;      // 256-bit PBKDF2-HMAC-SHA256
constexpr size_t      AUTH_TOKEN_BYTES                = 32U;      // 256-bit opaque session token
constexpr size_t      AUTH_CSRF_BYTES                 = 16U;      // 128-bit session-bound CSRF token
constexpr uint32_t    AUTH_PBKDF2_PROD_ITERATIONS     = 50000UL;  // Verified on HW in Phase 18
constexpr uint32_t    AUTH_PBKDF2_MIN_PROD_ITERATIONS = 10000UL;
constexpr uint32_t    AUTH_SESSION_IDLE_SEC           = 1800UL;   // 30 min monotonic idle timeout
constexpr uint32_t    AUTH_SESSION_ABS_SEC            = 28800UL;  // 8 h monotonic abs lifetime
constexpr uint32_t    AUTH_WS_TICKET_TTL_SEC          = 30UL;     // Single-use WS ticket TTL
constexpr uint32_t    AUTH_PHYS_CHALLENGE_TTL_SEC     = 180UL;    // 3 min operation-bound challenge
constexpr uint8_t     AUTH_PHYS_MAX_ATTEMPTS          = 3U;
constexpr size_t      AUTH_LOGIN_RL_SLOTS             = 8U;
constexpr uint8_t     AUTH_LOGIN_MAX_FAILS_WINDOW     = 5U;
constexpr uint32_t    AUTH_LOGIN_WINDOW_MS            = 300000UL; // 5 min window
constexpr uint32_t    AUTH_LOGIN_BASE_COOLDOWN_SEC    = 15UL;
constexpr uint32_t    AUTH_LOGIN_MAX_COOLDOWN_SEC     = 300UL;    // No permanent remote lockout
#if TANKVIEW_PROD_BUILD
constexpr size_t      AUTH_AUDIT_CAPACITY             = 16U;     // Phase 18 production bound (saves ~1.6 KiB .bss)
#elif defined(ARDUINO)
constexpr size_t      AUTH_AUDIT_CAPACITY             = 24U;     // Fits ESP32 static .dram0.bss headroom
#else
constexpr size_t      AUTH_AUDIT_CAPACITY             = 32U;
#endif
constexpr uint32_t    AUTH_AUDIT_RATE_LIMIT_MS        = 2000UL;
constexpr uint32_t    TASK_AUTH_WORKER_STACK_BYTES    = 4096UL;
constexpr uint8_t     TASK_AUTH_WORKER_PRIORITY       = 1U;
constexpr size_t      AUTH_WORKER_QUEUE_DEPTH         = 4U;
constexpr uint8_t     TLS_MAX_CONCURRENT_SOCKETS      = 1U;       // 0 B PSRAM ceiling (~42 KiB/mbedTLS session): strictly 1 active TLS socket + LRU purge + HTTP/1.1 Keep-Alive

// Phase 15: Bluetooth Low Energy (NimBLE) bounded protocol & security limits (0 B PSRAM)
static constexpr uint8_t  BLE_PROTOCOL_VERSION           = 1U;
static constexpr uint8_t  BLE_MAX_CONNECTIONS            = 1U;
static constexpr uint8_t  BLE_MAX_BONDS                  = 4U;
static constexpr uint16_t BLE_DEFAULT_ATT_MTU            = 23U;
static constexpr uint16_t BLE_PREFERRED_ATT_MTU          = 247U;
static constexpr uint16_t BLE_MAX_MESSAGE_PAYLOAD_BYTES  = 512U;
static constexpr uint8_t  BLE_MAX_FRAGMENTS_PER_MSG      = 32U;
static constexpr uint32_t BLE_REASSEMBLY_TIMEOUT_MS      = 5000UL;
static constexpr uint32_t BLE_PAIRING_WINDOW_SEC         = 120UL;
static constexpr uint32_t BLE_AUTH_TIMEOUT_MS            = 30000UL;
static constexpr uint32_t BLE_SESSION_TTL_MS             = 1800000UL;  // 30 min monotonic
static constexpr uint8_t  BLE_OUTBOUND_QUEUE_CAPACITY    = 6U;
static constexpr uint8_t  BLE_INBOUND_QUEUE_CAPACITY     = 4U;
static constexpr uint8_t  BLE_MAX_HISTORY_RECORDS_PER_REQ = 24U;
static constexpr uint32_t BLE_HISTORY_TRANSFER_TIMEOUT_MS = 30000UL;
static constexpr uint32_t BLE_TELEMETRY_LIVE_INTERVAL_MS  = 1000UL;
static constexpr uint32_t BLE_TELEMETRY_PRED_INTERVAL_MS  = 5000UL;
static constexpr uint32_t BLE_TELEMETRY_DIAG_INTERVAL_MS  = 15000UL;
static constexpr uint16_t BLE_ADV_INTERVAL_MIN_UNITS      = 320U;   // 200 ms (0.625 ms units)
static constexpr uint16_t BLE_ADV_INTERVAL_MAX_UNITS      = 640U;   // 400 ms (0.625 ms units)

// Phase 16: Predictive Maintenance & Advanced Fault Diagnostics (bounded, zero-heap, 0 B PSRAM)
static constexpr uint8_t  DIAG_MAX_FINDINGS               = 8U;
static constexpr uint8_t  DIAG_MAX_MAINT_SCHEDULES        = 8U;
static constexpr uint8_t  DIAG_MAX_MAINT_RECORDS          = 8U;
static constexpr uint8_t  DIAG_MAX_NOTIFICATIONS          = 6U;
static constexpr uint8_t  DIAG_MIN_LEARNING_SESSIONS      = 5U;
static constexpr uint8_t  DIAG_PERSISTENCE_REQUIRED       = 2U;    // Consecutive abnormal observations
static constexpr uint32_t DIAG_NOTIFICATION_COOLDOWN_MS   = 3600000UL;  // 1 hour dedup cooldown
static constexpr uint32_t DIAG_CHECKPOINT_INTERVAL_MS     = 300000UL;   // 5 min flash-wear batching

// Phase 17: Security Hardening, Signed Dual-Slot OTA & Production Recovery (4 MiB Flash / 0 B PSRAM)
static constexpr uint32_t OTA_APP_SLOT_CAPACITY_BYTES     = 1703936UL;  // 1,664 KiB (0x1A0000)
static constexpr size_t   OTA_STREAM_CHUNK_BYTES          = 2048U;      // Fixed streaming buffer (no full-image RAM load)
static constexpr uint32_t OTA_MIN_FREE_HEAP_BYTES         = 12288UL;    // Minimum free heap during active TLS session
static constexpr uint32_t OTA_MIN_LARGEST_BLOCK_BYTES     = 8192UL;     // Minimum contiguous block during active TLS session
static constexpr uint32_t OTA_BOOT_VALIDATE_WINDOW_MS     = 10000UL;    // 10 s healthy Core 1 run before confirming OTA boot
static constexpr uint8_t  OTA_MAX_CONSECUTIVE_BOOT_FAILS  = 3U;         // Auto-rollback / recovery threshold
static constexpr uint32_t OTA_UPLOAD_IDLE_TIMEOUT_MS      = 45000UL;    // Abort stalled upload
static constexpr size_t   PROD_LOG_RING_CAPACITY          = 16U;        // Bounded zero-heap production log ring

}  // namespace app_config
}  // namespace tankview

#endif  // TANKVIEW_APP_CONFIG_H

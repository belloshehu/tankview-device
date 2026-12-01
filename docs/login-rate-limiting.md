# TankView 2.0 Login Rate Limiting & Anti-Enumeration

## 1. Bounded Memory Design (`LoginRateLimiter`)
An attacker on the local Wi-Fi network could flood `POST /api/v1/auth/login` with thousands of fabricated usernames or spoofed client IPs to exhaust ESP32 DRAM or starve the Core 0 CPU. `LoginRateLimiter` (`lib/Authentication/LoginRateLimiter.h`) prevents both attacks with strictly bounded static memory:
- **Per-Account Table**: `AUTH_LOGIN_RL_SLOTS = 8` fixed LRU slots (`320 B` approx).
- **Per-Client IP Table**: `AUTH_LOGIN_RL_SLOTS = 8` fixed LRU slots.
- **Global Auth Workload Guard**: Caps total failed auth attempts across all sources within a sliding window.

## 2. Progressive Cooldown Without Permanent Remote Lockout
```mermaid
flowchart LR
    F["Failed Login"] --> C{"Failures in Window"}
    C -- "1-2" --> OK["Allowed (no delay)"]
    C -- "3" --> D1["15 s cooldown (429 + Retry-After)"]
    C -- "4" --> D2["30 s cooldown"]
    C -- "5" --> D3["60 s cooldown"]
    C -- "6" --> D4["120 s cooldown"]
    C -- "7+" --> D5["300 s max cooldown"]
    D5 -->|"Cooldown expires"| REC["Legitimate owner can log in"]
```
- **No Permanent Remote DoS Lockout**: A remote attacker on the LAN can NEVER permanently lock out the legitimate owner's administrator account; cooldowns cap at `300 s` and automatically expire on monotonic time.
- **Zero User Enumeration**: Unknown usernames run a dummy PBKDF2-HMAC-SHA256 verification and return the exact same `401 AUTH_INVALID_CREDENTIALS` response as wrong passwords.

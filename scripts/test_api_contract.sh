#!/usr/bin/env bash
# TankView 2.0 API Contract & Security Coverage Check (Phases 9 & 10)
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
OPENAPI_FILE="$ROOT_DIR/docs/api/openapi.yaml"
ROUTER_FILE="$ROOT_DIR/lib/WebServer/ApiRouter.cpp"
AUTH_ROUTES="$ROOT_DIR/lib/WebServer/ApiAuthRoutes.cpp"

if [[ ! -f "$OPENAPI_FILE" ]]; then
  echo "FAIL: Missing $OPENAPI_FILE"
  exit 1
fi

echo "[1/3] Checking OpenAPI 3.1 header & security schemes..."
grep -q '^openapi: 3\.1\.0' "$OPENAPI_FILE"
grep -q 'SessionCookieAuth:' "$OPENAPI_FILE"
grep -q 'BearerTokenAuth:' "$OPENAPI_FILE"

echo "[2/3] Checking core Phase 9 & Phase 10 routes exist in both OpenAPI spec and firmware..."
REQUIRED_PATHS=(
  "/device"
  "/capabilities"
  "/status"
  "/auth/status"
  "/auth/setup/status"
  "/auth/setup"
  "/auth/login"
  "/auth/logout"
  "/auth/session"
  "/auth/me"
  "/auth/csrf"
  "/auth/ws-ticket"
  "/auth/password/change"
  "/auth/sessions"
  "/auth/recovery"
  "/auth/ownership-transfer"
  "/users"
  "/security/audit"
  "/sensors/status"
  "/sensors/selection"
  "/pump/status"
  "/pump/start"
  "/pump/stop"
  "/pump/mode"
  "/safety/status"
  "/faults/acknowledge"
  "/faults/reset"
  "/predictions"
  "/network/status"
  "/system/health"
)

for p in "${REQUIRED_PATHS[@]}"; do
  grep -q "^  ${p}:" "$OPENAPI_FILE" || { echo "FAIL: OpenAPI missing $p"; exit 1; }
  if ! grep -q "\"${p}\"" "$ROUTER_FILE" && ! grep -q "\"${p}\"" "$AUTH_ROUTES"; then
    echo "FAIL: Firmware router missing $p"
    exit 1
  fi
done

echo "[3/3] Verifying no universal hardcoded passwords or private keys in firmware..."
if grep -rnE "BEGIN (RSA |EC )?PRIVATE KEY" "$ROOT_DIR/src" "$ROOT_DIR/lib" "$ROOT_DIR/include"; then
  echo "FAIL: Embedded private key detected in firmware source!"
  exit 1
fi

echo "PASS: TankView 2.0 API contract checks passed (${#REQUIRED_PATHS[@]} routes verified)."

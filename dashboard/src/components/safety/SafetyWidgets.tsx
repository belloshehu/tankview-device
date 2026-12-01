import type { JSX } from 'preact';
import { useState } from 'preact/hooks';
import { AlertOctagon, CheckCircle2, Clock, ShieldCheck } from 'lucide-preact';
import type {
  ConnectionStatus,
  FaultSummaryItem,
  SafetyCapabilitiesData,
  SafetyStatusData,
} from '../../types/telemetry';
import { requestFaultAcknowledge, requestFaultReset } from '../../services/commandService';
import { formatAgeMs, formatDurationSec } from '../../utils/format';
import {
  Alert,
  Button,
  Card,
  ConfirmationDialog,
  PermissionGuard,
  StatusIndicator,
} from '../ui';

export function StaleDataIndicator({
  connectionStatus,
  ageMs,
}: {
  connectionStatus: ConnectionStatus;
  ageMs: number | null;
}): JSX.Element | null {
  if (connectionStatus !== 'STALE_DATA' && connectionStatus !== 'RECONNECTING' && connectionStatus !== 'DISCONNECTED') {
    return null;
  }

  return (
    <div
      role="status"
      class="inline-flex items-center gap-1.5 rounded-lg border px-2.5 py-1 text-xs font-medium"
      style={{
        backgroundColor: 'var(--tv-warning-soft)',
        color: 'var(--tv-warning-text)',
        borderColor: 'var(--tv-warning)',
      }}
    >
      <Clock size={14} aria-hidden="true" />
      <span>
        {connectionStatus === 'DISCONNECTED'
          ? 'Retained snapshot (disconnected)'
          : connectionStatus === 'RECONNECTING'
            ? 'Reconnecting to controller...'
            : `Telemetry stale (${formatAgeMs(ageMs)})`}
      </span>
    </div>
  );
}

export function FaultAlertBanner({
  safety,
  faults,
}: {
  safety: SafetyStatusData | null;
  faults: readonly FaultSummaryItem[];
}): JSX.Element | null {
  const [ackBusy, setAckBusy] = useState(false);
  const [resetConfirmOpen, setResetConfirmOpen] = useState(false);
  const [resetBusy, setResetBusy] = useState(false);

  const active = faults.filter((f) => f.active);
  if (!safety?.lockoutActive && active.length === 0) return null;

  const isCritical =
    Boolean(safety?.lockoutActive) ||
    safety?.highestFaultSeverity === 'CRITICAL' ||
    active.some((f) => f.severity === 'CRITICAL');

  const unacknowledged = active.filter((f) => !f.acknowledged);

  const handleAck = async () => {
    setAckBusy(true);
    await requestFaultAcknowledge();
    setAckBusy(false);
  };

  const handleReset = async () => {
    setResetBusy(true);
    await requestFaultReset();
    setResetBusy(false);
    setResetConfirmOpen(false);
  };

  return (
    <div class="space-y-2">
      {/* Persistent non-flashing critical/active safety banner (WCAG 2.3.1 compliant) */}
      <Alert
        variant={isCritical ? 'danger' : 'warning'}
        title={
          safety?.lockoutActive
            ? `SAFETY LOCKOUT ACTIVE (${safety.safetyState})`
            : `${active.length} Active Fault(s) · Highest Severity: ${safety?.highestFaultSeverity ?? 'WARNING'}`
        }
      >
        <div class="space-y-2">
          <div>
            {safety?.rejectionReason && safety.rejectionReason !== 'NONE' && (
              <span class="mr-2">
                <strong>Condition:</strong> {safety.rejectionReason}
              </span>
            )}
            {safety?.requiredCorrectiveAction && safety.requiredCorrectiveAction !== 'NONE' && (
              <span>
                <strong>Action:</strong> {safety.requiredCorrectiveAction}
              </span>
            )}
          </div>

          {active.length > 0 && (
            <ul class="list-disc pl-4 space-y-0.5 text-xs">
              {active.slice(0, 3).map((f) => (
                <li key={f.faultId}>
                  <strong class="font-mono">{f.code}</strong> ({f.severity}
                  {f.latched ? ', latched' : ''}
                  {f.acknowledged ? ', acknowledged' : ''}): {f.correctiveAction}
                </li>
              ))}
            </ul>
          )}

          <div class="flex flex-wrap items-center gap-2 pt-1">
            {unacknowledged.length > 0 && (
              <PermissionGuard permission="FAULT_ACKNOWLEDGE">
                <Button variant="secondary" size="sm" loading={ackBusy} onClick={() => void handleAck()}>
                  Acknowledge Fault(s)
                </Button>
              </PermissionGuard>
            )}
            {safety?.lockoutActive && safety.recoveryEligible && (
              <PermissionGuard permission="FAULT_RESET_REQUEST">
                <Button variant="danger" size="sm" onClick={() => setResetConfirmOpen(true)}>
                  Request Lockout Reset
                </Button>
              </PermissionGuard>
            )}
            <a href="#/safety" class="text-xs font-semibold underline ml-auto">
              Inspect Safety Details
            </a>
          </div>
        </div>
      </Alert>

      <ConfirmationDialog
        open={resetConfirmOpen}
        title="Confirm Safety Lockout Reset"
        message="Confirm that the underlying physical hazard has been inspected and cleared? Resetting lockout will NOT automatically start the pump."
        confirmLabel="Submit Lockout Reset"
        danger
        loading={resetBusy}
        onConfirm={() => void handleReset()}
        onCancel={() => setResetConfirmOpen(false)}
      />
    </div>
  );
}

export function SafetySummary({
  safety,
  capabilities,
}: {
  safety: SafetyStatusData | null;
  capabilities: SafetyCapabilitiesData | null;
}): JSX.Element {
  const isNormal = safety?.safetyState === 'NORMAL' && !safety.lockoutActive;

  return (
    <Card
      title="Safety Interlock Summary"
      subtitle="Independent ESP32 Core 1 protection remains active regardless of dashboard state"
      headerRight={
        <StatusIndicator
          label={safety?.lockoutActive ? 'LOCKOUT' : safety?.safetyState ?? 'UNKNOWN'}
          tone={
            safety?.lockoutActive || safety?.safetyState === 'SHUTDOWN_REQUIRED'
              ? 'danger'
              : isNormal
                ? 'success'
                : 'warning'
          }
        />
      }
    >
      <div class="space-y-3 text-xs">
        <div class="flex items-center gap-2">
          {isNormal ? (
            <ShieldCheck size={16} style={{ color: 'var(--tv-success)' }} aria-hidden="true" />
          ) : (
            <AlertOctagon size={16} style={{ color: 'var(--tv-danger)' }} aria-hidden="true" />
          )}
          <span style={{ color: 'var(--tv-text-secondary)' }}>
            {safety?.requiredCorrectiveAction && safety.requiredCorrectiveAction !== 'NONE'
              ? safety.requiredCorrectiveAction
              : isNormal
                ? 'All active software and hardware safety interlocks report normal operation.'
                : 'Review active restrictions before operating pump.'}
          </span>
        </div>

        <dl class="grid grid-cols-2 sm:grid-cols-3 gap-3 pt-2 border-t" style={{ borderColor: 'var(--tv-border)' }}>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Start / Continue Auth</dt>
            <dd class="font-semibold mt-0.5">
              {safety
                ? `${safety.startAuthorized ? 'Start OK' : 'Start Blocked'} · ${safety.continueRunningAuthorized ? 'Run OK' : 'Stop Req'}`
                : 'Unavailable'}
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Active Faults</dt>
            <dd class="font-semibold mt-0.5">
              {safety ? `${safety.activeFaultCount} (${safety.highestFaultSeverity})` : 'Unavailable'}
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Independent Overflow HW</dt>
            <dd class="font-semibold mt-0.5 inline-flex items-center gap-1">
              {capabilities?.independentOverflowHwAvailable ? (
                <>
                  <CheckCircle2 size={12} style={{ color: 'var(--tv-success)' }} aria-hidden="true" />
                  Available
                </>
              ) : (
                'Not wired'
              )}
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Restart Restriction</dt>
            <dd class="font-semibold mt-0.5">
              {safety ? formatDurationSec(safety.restartRestrictionRemainingSec) : 'Unavailable'}
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Max Runtime Cap</dt>
            <dd class="font-semibold mt-0.5">
              {safety ? formatDurationSec(safety.maxPermittedRuntimeSec) : 'Unavailable'}
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Safety Bypass</dt>
            <dd class="font-semibold mt-0.5">Never permitted</dd>
          </div>
        </dl>
      </div>
    </Card>
  );
}

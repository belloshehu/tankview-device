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

function plainFaultMessage(
  topFault: FaultSummaryItem | undefined,
  safety: SafetyStatusData | null,
): string {
  const code = (topFault?.code ?? '').toUpperCase();
  if (code.includes('OVERFLOW')) return 'Tank overflow protection triggered. Pump stopped.';
  if (code.includes('DRY_RUN')) return 'Low water flow detected. Pump stopped to prevent dry run.';
  if (code.includes('MAX_RUNTIME')) return 'Pump stopped after reaching its maximum run time.';
  if (code.includes('FLT_CHATTER') || code.includes('FLOAT')) {
    return 'Float sensor signal is unstable. Check the float switch wiring.';
  }
  if (code.includes('ALL_SENS') || code.includes('SENS_OFF')) {
    return 'Water level sensor is offline. Check the sensor connection.';
  }
  if (code.includes('HEAP_CRIT') || code.includes('HEAP_WARN')) {
    return 'Controller memory is low. Restart the device if issues continue.';
  }
  if (code.includes('STOR_FAIL')) return 'Device storage needs attention.';
  if (code.includes('LCD_COMM')) return 'Controller screen is not responding.';
  if (code.includes('PROD_LOCKED')) return 'Pump output is locked off for safety.';
  if (code.includes('INST_UNVER')) return 'Initial setup verification is not complete yet.';
  if (topFault?.correctiveAction && topFault.correctiveAction !== 'NONE') {
    return topFault.correctiveAction;
  }
  if (safety?.requiredCorrectiveAction && safety.requiredCorrectiveAction !== 'NONE') {
    return safety.requiredCorrectiveAction;
  }
  return safety?.lockoutActive
    ? 'Pump is locked off for safety until the issue is resolved.'
    : 'Check the Safety tab for details.';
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
    safety?.highestFaultSeverity === 'CRIT' ||
    active.some((f) => f.severity === 'CRITICAL' || f.severity === 'CRIT');

  const unacknowledged = active.filter((f) => !f.acknowledged);
  const topFault = active[0];
  const extraCount = Math.max(0, active.length - 1);
  const summaryText = plainFaultMessage(topFault, safety);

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

  const title = safety?.lockoutActive
    ? 'Safety Lockout Active'
    : active.length === 1
      ? '1 System Alert'
      : `${active.length} System Alerts`;

  return (
    <div>
      {/* Persistent non-flashing safety alert banner (WCAG 2.3.1 compliant) */}
      <Alert variant={isCritical ? 'danger' : 'warning'} title={title}>
        <div class="flex flex-wrap items-center justify-between gap-2">
          <p class="text-xs">
            {summaryText}
            {extraCount > 0 && (
              <span class="ml-1.5 opacity-80">
                (+{extraCount} more)
              </span>
            )}
          </p>

          <div class="flex flex-wrap items-center gap-2">
            {unacknowledged.length > 0 && (
              <PermissionGuard permission="FAULT_ACKNOWLEDGE">
                <Button variant="secondary" size="sm" loading={ackBusy} onClick={() => void handleAck()}>
                  Acknowledge Fault
                </Button>
              </PermissionGuard>
            )}
            {safety?.lockoutActive && safety.recoveryEligible && (
              <PermissionGuard permission="FAULT_RESET_REQUEST">
                <Button variant="danger" size="sm" onClick={() => setResetConfirmOpen(true)}>
                  Reset Lockout
                </Button>
              </PermissionGuard>
            )}
            <a href="#/safety" class="text-xs font-semibold underline">
              View details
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
      title="Safety"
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
                ? 'All interlocks normal.'
                : 'Active safety restriction.'}
          </span>
        </div>

        <dl class="grid grid-cols-2 sm:grid-cols-3 gap-3 pt-2 border-t" style={{ borderColor: 'var(--tv-border)' }}>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Pump Auth</dt>
            <dd class="font-semibold mt-0.5">
              {safety
                ? `${safety.startAuthorized ? 'Start OK' : 'Blocked'} · ${safety.continueRunningAuthorized ? 'Run OK' : 'Stop'}`
                : 'Unavailable'}
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Faults</dt>
            <dd class="font-semibold mt-0.5">
              {safety ? `${safety.activeFaultCount} (${safety.highestFaultSeverity})` : 'Unavailable'}
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Overflow HW</dt>
            <dd class="font-semibold mt-0.5 inline-flex items-center gap-1">
              {capabilities?.independentOverflowHwAvailable ? (
                <>
                  <CheckCircle2 size={12} style={{ color: 'var(--tv-success)' }} aria-hidden="true" />
                  Yes
                </>
              ) : (
                'Not wired'
              )}
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Restart Wait</dt>
            <dd class="font-semibold mt-0.5">
              {safety ? formatDurationSec(safety.restartRestrictionRemainingSec) : 'Unavailable'}
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Max Runtime</dt>
            <dd class="font-semibold mt-0.5">
              {safety ? formatDurationSec(safety.maxPermittedRuntimeSec) : 'Unavailable'}
            </dd>
          </div>
          <div>
            <dt style={{ color: 'var(--tv-text-muted)' }}>Bypass</dt>
            <dd class="font-semibold mt-0.5">Never</dd>
          </div>
        </dl>
      </div>
    </Card>
  );
}

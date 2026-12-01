import type { JSX } from 'preact';
import { useState } from 'preact/hooks';
import { Play, Square } from 'lucide-preact';
import type { PumpOperatingMode } from '../../types/api';
import type { TrackedCommand } from '../../types/commands';
import type {
  ConnectionStatus,
  PumpConfigResponse,
  PumpStatusData,
  SafetyStatusData,
  SensorStatusData,
} from '../../types/telemetry';
import {
  isStartSubmissionInFlight,
  requestPumpModeChange,
  requestPumpStart,
  requestPumpStop,
} from '../../services/commandService';
import { timeFormat } from '../../stores/preferencesStore';
import { formatClientTimeMs, formatDurationSec, formatSensorType } from '../../utils/format';
import {
  Alert,
  Button,
  Card,
  ConfirmationDialog,
  DataTable,
  Input,
  PermissionGuard,
  Select,
  StatusIndicator,
} from '../ui';

export function OperatingModeSelector({
  pump,
  disabled,
}: {
  pump: PumpStatusData | null;
  disabled?: boolean;
}): JSX.Element {
  const [pendingMode, setPendingMode] = useState(false);

  const handleModeChange = async (val: string) => {
    setPendingMode(true);
    await requestPumpModeChange(val as PumpOperatingMode);
    setPendingMode(false);
  };

  return (
    <PermissionGuard
      permission="PUMP_MODE_CHANGE"
      fallback={
        <div class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>
          Operating Mode: <strong>{pump?.operatingMode ?? 'Unavailable'}</strong> (read-only)
        </div>
      }
    >
      <Select
        label="Operating Mode"
        value={pump?.operatingMode ?? 'OFF'}
        disabled={disabled || pendingMode}
        onChange={(v) => void handleModeChange(v)}
        options={[
          { value: 'OFF', label: 'OFF — Pump disabled' },
          { value: 'AUTOMATIC', label: 'AUTOMATIC — Sensor-driven hysteresis' },
          { value: 'MANUAL', label: 'MANUAL — Operator bounded runtime' },
          { value: 'SERVICE', label: 'SERVICE — Maintenance supervision' },
          { value: 'PREDICTIVE', label: 'PREDICTIVE — Disabled (DEC-SEC-04 physical lock)', disabled: true },
        ]}
        helperText="Mode transitions wait for authoritative CommandGateway confirmation."
      />
    </PermissionGuard>
  );
}

export function CommandStatus({
  commands,
}: {
  commands: readonly TrackedCommand[];
}): JSX.Element {
  return (
    <Card
      title="Command Execution Feedback"
      subtitle="Tracks RECEIVED -> QUEUED -> EXECUTING -> COMPLETED / REJECTED / EXPIRED / FAILED"
    >
      <DataTable
        caption="Recent controller commands"
        rows={commands}
        rowKey={(c) => c.commandId}
        emptyTitle="No commands submitted yet"
        emptyDescription="Pump and safety commands submitted in this session appear here with authoritative backend status."
        columns={[
          { key: 'id', header: 'ID', render: (c) => <span class="font-mono text-xs">{c.commandId}</span> },
          { key: 'label', header: 'Command', render: (c) => c.label },
          {
            key: 'status',
            header: 'State',
            render: (c) => (
              <StatusIndicator
                label={c.status}
                tone={
                  c.status === 'COMPLETED'
                    ? 'success'
                    : c.status === 'REJECTED' || c.status === 'FAILED' || c.status === 'EXPIRED'
                      ? 'danger'
                      : 'info'
                }
              />
            ),
          },
          { key: 'detail', header: 'Reason / Detail', render: (c) => c.rejectionReason ?? c.detail ?? '—' },
          {
            key: 'time',
            header: 'Updated',
            align: 'right',
            render: (c) => <span class="text-xs">{formatClientTimeMs(c.updatedAtMs, timeFormat.value)}</span>,
          },
        ]}
      />
    </Card>
  );
}

export function PumpControlPanel({
  pump,
  pumpConfig,
  safety,
  sensor,
  connectionStatus,
}: {
  pump: PumpStatusData | null;
  pumpConfig: PumpConfigResponse | null;
  safety: SafetyStatusData | null;
  sensor: SensorStatusData | null;
  connectionStatus: ConnectionStatus;
}): JSX.Element {
  const maxManualSec = pumpConfig?.maxManualRuntimeSec ?? 1200;
  const [durationMinutes, setDurationMinutes] = useState('5');
  const [confirmStartOpen, setConfirmStartOpen] = useState(false);
  const [submittingStart, setSubmittingStart] = useState(false);
  const [submittingStop, setSubmittingStop] = useState(false);

  const disconnected =
    connectionStatus === 'DISCONNECTED' ||
    connectionStatus === 'SESSION_EXPIRED' ||
    connectionStatus === 'TRANSPORT_RESTRICTED';

  const parsedMinutes = Number(durationMinutes);
  const durationSec = Number.isFinite(parsedMinutes) ? Math.round(parsedMinutes * 60) : 0;
  const durationError =
    durationSec < 15
      ? 'Minimum manual runtime is 15 seconds (0.25 min).'
      : durationSec > maxManualSec
        ? `Exceeds maximum manual bound (${formatDurationSec(maxManualSec)}).`
        : null;

  const startBlockedReason = disconnected
    ? 'Controller connection unavailable.'
    : safety?.lockoutActive
      ? `Safety lockout active: ${safety.rejectionReason}`
      : pump && !pump.startAuthorized
        ? `Start not authorized: ${pump.lastSafetyRejection || safety?.rejectionReason || 'Safety restriction'}`
        : null;

  const handleConfirmedStart = async () => {
    if (durationError || submittingStart || isStartSubmissionInFlight()) return;
    setSubmittingStart(true);
    await requestPumpStart(durationSec);
    setSubmittingStart(false);
    setConfirmStartOpen(false);
  };

  // Immediate authorized stop — NO confirmation delay!
  const handleImmediateStop = async () => {
    if (submittingStop) return;
    setSubmittingStop(true);
    await requestPumpStop(false);
    setSubmittingStop(false);
  };

  return (
    <Card
      title="Authorized Pump Controls"
      subtitle="Bounded manual start requires deliberate confirmation; stop executes immediately"
    >
      <div class="space-y-4">
        <PermissionGuard
          permission="PUMP_START"
          fallback={
            <Alert variant="info" title="Read-Only Operator Access">
              Your assigned role cannot submit pump start, stop, or mode commands.
            </Alert>
          }
        >
          {startBlockedReason && (
            <Alert variant="warning" title="Manual Start Currently Restricted">
              {startBlockedReason}
            </Alert>
          )}

          <div class="grid grid-cols-1 sm:grid-cols-2 gap-3 items-end">
            <Input
              label={`Bounded Manual Runtime (minutes, max ${Math.floor(maxManualSec / 60)}m)`}
              type="number"
              value={durationMinutes}
              onInput={setDurationMinutes}
              disabled={disconnected || submittingStart}
              error={durationError}
              forceShowError={Boolean(durationError)}
            />
            <div class="flex flex-wrap gap-2">
              <Button
                variant="primary"
                disabled={Boolean(startBlockedReason) || Boolean(durationError) || submittingStart}
                loading={submittingStart}
                onClick={() => setConfirmStartOpen(true)}
              >
                <Play size={15} aria-hidden="true" />
                Request Manual Start
              </Button>
              <Button
                variant="danger"
                disabled={disconnected || submittingStop}
                loading={submittingStop}
                onClick={() => void handleImmediateStop()}
              >
                <Square size={15} aria-hidden="true" />
                Stop Pump
              </Button>
            </div>
          </div>

          <p class="text-[11px]" style={{ color: 'var(--tv-text-muted)' }}>
            Note: The browser Stop button sends a network command and is <strong>not</strong> an independent hardware
            emergency stop. Independent local safety interlocks remain active on the ESP32 at all times.
          </p>
        </PermissionGuard>

        <div class="pt-3 border-t" style={{ borderColor: 'var(--tv-border)' }}>
          <OperatingModeSelector pump={pump} disabled={disconnected} />
        </div>
      </div>

      <ConfirmationDialog
        open={confirmStartOpen}
        title="Confirm Bounded Manual Pump Start"
        message={`Request manual pump start for ${formatDurationSec(durationSec)}? Current mode: ${pump?.operatingMode ?? 'Unknown'}. Active sensor: ${formatSensorType(sensor?.primarySensor)} (${sensor?.sensorHealth ?? 'Unknown'}). SafetyManager retains final authority and physical bench relay lock remains enforced.`}
        confirmLabel="Submit Start Command"
        cancelLabel="Cancel"
        loading={submittingStart}
        onConfirm={() => void handleConfirmedStart()}
        onCancel={() => setConfirmStartOpen(false)}
      />
    </Card>
  );
}

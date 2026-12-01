import { computed, signal } from '@preact/signals';
import type { CommandStatusData, TrackedCommand } from '../types/commands';

const MAX_TRACKED_COMMANDS = 15;

export const trackedCommands = signal<TrackedCommand[]>([]);

export const hasPendingCommands = computed<boolean>(() =>
  trackedCommands.value.some(
    (c) => c.status === 'PENDING' || c.status === 'ACCEPTED' || c.status === 'QUEUED' || c.status === 'EXECUTING',
  ),
);

export function upsertTrackedCommand(cmd: TrackedCommand, replaceId?: string): void {
  const existingIdx = trackedCommands.value.findIndex(
    (c) => c.commandId === cmd.commandId || (replaceId !== undefined && c.commandId === replaceId),
  );
  if (existingIdx >= 0) {
    const next = [...trackedCommands.value];
    next[existingIdx] = cmd;
    trackedCommands.value = next;
  } else {
    trackedCommands.value = [cmd, ...trackedCommands.value].slice(0, MAX_TRACKED_COMMANDS);
  }
}

export function applyCommandStatusUpdate(update: CommandStatusData): void {
  const existing = trackedCommands.value.find((c) => c.commandId === update.commandId);
  upsertTrackedCommand({
    commandId: update.commandId,
    label: existing?.label ?? update.commandType,
    status: update.status,
    submittedAtMs: existing?.submittedAtMs ?? update.createdAtMs,
    updatedAtMs: update.updatedAtMs || Date.now(),
    rejectionReason: update.rejectionReason,
    detail: update.detail,
  });
}

export function resetCommandStore(): void {
  trackedCommands.value = [];
}

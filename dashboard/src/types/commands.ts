// Centralized CommandGateway async command tracking types (Phase 9/10/11/12)

export type CommandLifecycleStatus =
  | 'PENDING'
  | 'RECEIVED'
  | 'ACCEPTED'
  | 'QUEUED'
  | 'EXECUTING'
  | 'COMPLETED'
  | 'REJECTED'
  | 'EXPIRED'
  | 'FAILED';

export interface CommandQueuedData {
  commandId: string;
  status: CommandLifecycleStatus;
  clearsActiveUnsafeCondition?: boolean;
  autoStartsPump?: boolean;
}

export interface CommandStatusData {
  commandId: string;
  commandType: string;
  status: CommandLifecycleStatus;
  createdAtMs: number;
  updatedAtMs: number;
  rejectionReason: string | null;
  detail: string | null;
}

export interface TrackedCommand {
  commandId: string;
  commandKey?: string;
  label: string;
  status: CommandLifecycleStatus;
  submittedAtMs: number;
  updatedAtMs: number;
  rejectionReason: string | null;
  detail: string | null;
}

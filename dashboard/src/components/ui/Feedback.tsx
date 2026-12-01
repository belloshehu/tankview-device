import type { ComponentChildren, JSX } from 'preact';
import {
  AlertCircle,
  AlertTriangle,
  CheckCircle2,
  Inbox,
  Info,
  Loader2,
  X,
} from 'lucide-preact';
import { dismissToast, toasts } from '../../stores/toastStore';
import { Button } from './Buttons';

export type AlertVariant = 'info' | 'success' | 'warning' | 'danger';

const ALERT_META: Record<
  AlertVariant,
  { bg: string; fg: string; border: string; Icon: typeof Info }
> = {
  info: {
    bg: 'var(--tv-info-soft)',
    fg: 'var(--tv-info-text)',
    border: 'var(--tv-info)',
    Icon: Info,
  },
  success: {
    bg: 'var(--tv-success-soft)',
    fg: 'var(--tv-success-text)',
    border: 'var(--tv-success)',
    Icon: CheckCircle2,
  },
  warning: {
    bg: 'var(--tv-warning-soft)',
    fg: 'var(--tv-warning-text)',
    border: 'var(--tv-warning)',
    Icon: AlertTriangle,
  },
  danger: {
    bg: 'var(--tv-danger-soft)',
    fg: 'var(--tv-danger-text)',
    border: 'var(--tv-danger)',
    Icon: AlertCircle,
  },
};

export interface AlertProps {
  variant?: AlertVariant;
  title?: string;
  children: ComponentChildren;
  className?: string;
}

export function Alert({ variant = 'info', title, children, className = '' }: AlertProps): JSX.Element {
  const cfg = ALERT_META[variant];
  const Icon = cfg.Icon;
  return (
    <div
      role={variant === 'danger' || variant === 'warning' ? 'alert' : 'status'}
      class={`flex items-start gap-3 rounded-xl border p-3.5 text-sm ${className}`}
      style={{
        backgroundColor: cfg.bg,
        color: cfg.fg,
        borderColor: cfg.border,
      }}
    >
      <Icon size={18} class="shrink-0 mt-0.5" aria-hidden="true" />
      <div class="min-w-0 flex-1">
        {title && <div class="font-semibold mb-0.5">{title}</div>}
        <div class="text-xs sm:text-sm leading-relaxed">{children}</div>
      </div>
    </div>
  );
}

export function ToastRegion(): JSX.Element {
  const items = toasts.value;
  return (
    <div
      aria-live="polite"
      aria-atomic="false"
      class="fixed bottom-4 right-4 z-50 flex flex-col gap-2 w-full max-w-sm px-4 sm:px-0 pointer-events-none"
    >
      {items.map((item) => {
        const cfg = ALERT_META[item.variant];
        const Icon = cfg.Icon;
        return (
          <div
            key={item.id}
            role="status"
            class="pointer-events-auto flex items-start gap-2.5 rounded-xl border p-3 shadow-md"
            style={{
              backgroundColor: 'var(--tv-surface)',
              color: 'var(--tv-text)',
              borderColor: cfg.border,
            }}
          >
            <Icon size={18} class="shrink-0 mt-0.5" style={{ color: cfg.fg }} aria-hidden="true" />
            <div class="min-w-0 flex-1">
              <div class="text-sm font-semibold">{item.title}</div>
              {item.message && (
                <div class="text-xs mt-0.5" style={{ color: 'var(--tv-text-secondary)' }}>
                  {item.message}
                </div>
              )}
            </div>
            <button
              type="button"
              onClick={() => dismissToast(item.id)}
              aria-label="Dismiss notification"
              class="p-1 rounded-md cursor-pointer"
              style={{ color: 'var(--tv-text-muted)' }}
            >
              <X size={14} aria-hidden="true" />
            </button>
          </div>
        );
      })}
    </div>
  );
}

export interface LoadingSpinnerProps {
  label?: string;
  size?: number;
}

export function LoadingSpinner({ label = 'Loading...', size = 24 }: LoadingSpinnerProps): JSX.Element {
  return (
    <div role="status" class="inline-flex items-center gap-2.5 text-sm" style={{ color: 'var(--tv-text-secondary)' }}>
      <Loader2 size={size} class="animate-spin" style={{ color: 'var(--tv-primary)' }} aria-hidden="true" />
      <span>{label}</span>
    </div>
  );
}

export interface SkeletonProps {
  className?: string;
  height?: string;
}

export function Skeleton({ className = '', height = '1rem' }: SkeletonProps): JSX.Element {
  return (
    <div
      aria-hidden="true"
      class={`animate-pulse rounded-md ${className}`}
      style={{
        height,
        backgroundColor: 'var(--tv-surface-subtle)',
      }}
    />
  );
}

export interface EmptyStateProps {
  title: string;
  description: string;
  action?: ComponentChildren;
}

export function EmptyState({ title, description, action }: EmptyStateProps): JSX.Element {
  return (
    <div
      class="flex flex-col items-center justify-center text-center rounded-xl border border-dashed p-8"
      style={{ borderColor: 'var(--tv-border-strong)', backgroundColor: 'var(--tv-surface-subtle)' }}
    >
      <Inbox size={32} class="mb-2" style={{ color: 'var(--tv-text-muted)' }} aria-hidden="true" />
      <h3 class="text-sm font-semibold" style={{ color: 'var(--tv-text)' }}>
        {title}
      </h3>
      <p class="text-xs mt-1 max-w-md" style={{ color: 'var(--tv-text-secondary)' }}>
        {description}
      </p>
      {action && <div class="mt-4">{action}</div>}
    </div>
  );
}

export interface ErrorStateProps {
  title?: string;
  message: string;
  onRetry?: () => void;
}

export function ErrorState({
  title = 'Unable to load data',
  message,
  onRetry,
}: ErrorStateProps): JSX.Element {
  return (
    <div
      role="alert"
      class="flex flex-col items-center justify-center text-center rounded-xl border p-8"
      style={{
        borderColor: 'var(--tv-danger)',
        backgroundColor: 'var(--tv-danger-soft)',
        color: 'var(--tv-danger-text)',
      }}
    >
      <AlertCircle size={32} class="mb-2" aria-hidden="true" />
      <h3 class="text-sm font-semibold">{title}</h3>
      <p class="text-xs mt-1 max-w-md">{message}</p>
      {onRetry && (
        <div class="mt-4">
          <Button variant="secondary" size="sm" onClick={onRetry}>
            Retry
          </Button>
        </div>
      )}
    </div>
  );
}

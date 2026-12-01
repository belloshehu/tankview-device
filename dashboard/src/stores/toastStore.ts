import { signal } from '@preact/signals';

export type ToastVariant = 'info' | 'success' | 'warning' | 'danger';

export interface ToastItem {
  id: string;
  title: string;
  message?: string;
  variant: ToastVariant;
  createdAtMs: number;
}

const MAX_TOASTS = 4;
let toastSeq = 1;

export const toasts = signal<ToastItem[]>([]);

export function pushToast(
  title: string,
  variant: ToastVariant = 'info',
  message?: string,
  durationMs = 5000,
): string {
  const id = `toast-${toastSeq++}`;
  const item: ToastItem = {
    id,
    title,
    message,
    variant,
    createdAtMs: Date.now(),
  };
  const next = [...toasts.value, item].slice(-MAX_TOASTS);
  toasts.value = next;

  if (durationMs > 0) {
    setTimeout(() => {
      dismissToast(id);
    }, durationMs);
  }
  return id;
}

export function dismissToast(id: string): void {
  toasts.value = toasts.value.filter((t) => t.id !== id);
}

export function clearToasts(): void {
  toasts.value = [];
}

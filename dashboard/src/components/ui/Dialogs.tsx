import type { ComponentChildren, JSX } from 'preact';
import { useEffect, useId, useRef } from 'preact/hooks';
import { X } from 'lucide-preact';
import { Button, IconButton } from './Buttons';

export interface DialogProps {
  open: boolean;
  title: string;
  description?: string;
  onClose: () => void;
  children: ComponentChildren;
  footer?: ComponentChildren;
}

/**
 * Accessible native modal <dialog> using showModal().
 * Omits redundant role="dialog" / aria-modal="true" (native semantics provide both).
 */
export function Dialog({
  open,
  title,
  description,
  onClose,
  children,
  footer,
}: DialogProps): JSX.Element {
  const dialogRef = useRef<HTMLDialogElement>(null);
  const titleId = useId();
  const descId = useId();

  useEffect(() => {
    const el = dialogRef.current;
    if (!el) return;
    if (open) {
      el.returnValue = '';
      if (!el.open) {
        if (typeof el.showModal === 'function') {
          el.showModal();
        } else {
          el.setAttribute('open', '');
        }
      }
    } else if (el.open) {
      el.close();
    }
  }, [open]);

  const handleBackdropClick = (e: JSX.TargetedMouseEvent<HTMLDialogElement>) => {
    if (e.target === dialogRef.current) {
      onClose();
    }
  };

  return (
    <dialog
      ref={dialogRef}
      aria-labelledby={titleId}
      aria-describedby={description ? descId : undefined}
      onCancel={(e) => {
        e.preventDefault();
        onClose();
      }}
      onClick={handleBackdropClick}
      class="w-full max-w-md rounded-2xl border p-0 m-auto"
      style={{
        backgroundColor: 'var(--tv-surface)',
        color: 'var(--tv-text)',
        borderColor: 'var(--tv-border)',
        boxShadow: 'var(--tv-shadow-md)',
      }}
    >
      <div class="flex items-start justify-between gap-3 px-5 py-4 border-b" style={{ borderColor: 'var(--tv-border)' }}>
        <div>
          <h2 id={titleId} class="text-base font-semibold">
            {title}
          </h2>
          {description && (
            <p id={descId} class="text-xs mt-1" style={{ color: 'var(--tv-text-secondary)' }}>
              {description}
            </p>
          )}
        </div>
        <IconButton icon={<X size={18} aria-hidden="true" />} label="Close dialog" onClick={onClose} />
      </div>
      <div class="px-5 py-4">{children}</div>
      {footer && (
        <div
          class="flex items-center justify-end gap-2 px-5 py-3 border-t"
          style={{ borderColor: 'var(--tv-border)', backgroundColor: 'var(--tv-surface-subtle)' }}
        >
          {footer}
        </div>
      )}
    </dialog>
  );
}

export interface ConfirmationDialogProps {
  open: boolean;
  title: string;
  message: string;
  confirmLabel?: string;
  cancelLabel?: string;
  danger?: boolean;
  loading?: boolean;
  onConfirm: () => void;
  onCancel: () => void;
}

export function ConfirmationDialog({
  open,
  title,
  message,
  confirmLabel = 'Confirm',
  cancelLabel = 'Cancel',
  danger = false,
  loading = false,
  onConfirm,
  onCancel,
}: ConfirmationDialogProps): JSX.Element {
  return (
    <Dialog
      open={open}
      title={title}
      onClose={onCancel}
      footer={
        <>
          {/* Put initial focus on the safe Cancel option */}
          <Button variant="secondary" autoFocus onClick={onCancel} disabled={loading}>
            {cancelLabel}
          </Button>
          <Button variant={danger ? 'danger' : 'primary'} loading={loading} onClick={onConfirm}>
            {confirmLabel}
          </Button>
        </>
      }
    >
      <p class="text-sm" style={{ color: 'var(--tv-text-secondary)' }}>
        {message}
      </p>
    </Dialog>
  );
}

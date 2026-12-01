import type { ComponentChildren, JSX } from 'preact';
import { Loader2 } from 'lucide-preact';

export type ButtonVariant = 'primary' | 'secondary' | 'outline' | 'danger' | 'ghost';
export type ButtonSize = 'sm' | 'md' | 'lg';

export interface ButtonProps {
  children: ComponentChildren;
  variant?: ButtonVariant;
  size?: ButtonSize;
  type?: 'button' | 'submit' | 'reset';
  disabled?: boolean;
  loading?: boolean;
  fullWidth?: boolean;
  className?: string;
  title?: string;
  autoFocus?: boolean;
  onClick?: (event: JSX.TargetedMouseEvent<HTMLButtonElement>) => void;
  'aria-label'?: string;
  'aria-expanded'?: boolean;
  'aria-controls'?: string;
}

const VARIANT_STYLES: Record<ButtonVariant, JSX.CSSProperties> = {
  primary: {
    backgroundColor: 'var(--tv-primary)',
    color: 'var(--tv-primary-contrast)',
    border: '1px solid transparent',
  },
  secondary: {
    backgroundColor: 'var(--tv-surface-subtle)',
    color: 'var(--tv-text)',
    border: '1px solid var(--tv-border)',
  },
  outline: {
    backgroundColor: 'transparent',
    color: 'var(--tv-text)',
    border: '1px solid var(--tv-border-strong)',
  },
  danger: {
    backgroundColor: 'var(--tv-danger)',
    color: '#ffffff',
    border: '1px solid transparent',
  },
  ghost: {
    backgroundColor: 'transparent',
    color: 'var(--tv-text-secondary)',
    border: '1px solid transparent',
  },
};

const SIZE_CLASSES: Record<ButtonSize, string> = {
  sm: 'min-h-8 px-3 py-1.5 text-xs gap-1.5',
  md: 'min-h-10 px-4 py-2 text-sm gap-2',
  lg: 'min-h-11 px-5 py-2.5 text-base gap-2',
};

export function Button({
  children,
  variant = 'primary',
  size = 'md',
  type = 'button',
  disabled = false,
  loading = false,
  fullWidth = false,
  className = '',
  title,
  autoFocus,
  onClick,
  'aria-label': ariaLabel,
  'aria-expanded': ariaExpanded,
  'aria-controls': ariaControls,
}: ButtonProps): JSX.Element {
  const isDisabled = disabled || loading;
  return (
    <button
      type={type}
      disabled={isDisabled}
      autoFocus={autoFocus}
      title={title}
      aria-label={ariaLabel}
      aria-expanded={ariaExpanded}
      aria-controls={ariaControls}
      aria-busy={loading || undefined}
      onClick={onClick}
      style={VARIANT_STYLES[variant]}
      class={`inline-flex items-center justify-center rounded-lg font-medium transition-opacity cursor-pointer disabled:opacity-50 disabled:cursor-not-allowed ${SIZE_CLASSES[size]} ${fullWidth ? 'w-full' : ''} ${className}`}
    >
      {loading && <Loader2 size={16} class="animate-spin shrink-0" aria-hidden="true" />}
      {children}
    </button>
  );
}

export interface IconButtonProps {
  icon: ComponentChildren;
  label: string;
  variant?: ButtonVariant;
  disabled?: boolean;
  className?: string;
  onClick?: (event: JSX.TargetedMouseEvent<HTMLButtonElement>) => void;
  'aria-expanded'?: boolean;
  'aria-controls'?: string;
  'aria-pressed'?: boolean;
}

export function IconButton({
  icon,
  label,
  variant = 'ghost',
  disabled = false,
  className = '',
  onClick,
  'aria-expanded': ariaExpanded,
  'aria-controls': ariaControls,
  'aria-pressed': ariaPressed,
}: IconButtonProps): JSX.Element {
  return (
    <button
      type="button"
      disabled={disabled}
      title={label}
      aria-label={label}
      aria-expanded={ariaExpanded}
      aria-controls={ariaControls}
      aria-pressed={ariaPressed}
      onClick={onClick}
      style={VARIANT_STYLES[variant]}
      class={`inline-flex items-center justify-center min-h-10 min-w-10 rounded-lg transition-opacity cursor-pointer disabled:opacity-50 disabled:cursor-not-allowed ${className}`}
    >
      {icon}
    </button>
  );
}

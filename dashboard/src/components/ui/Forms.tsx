import type { JSX } from 'preact';
import { useId, useState } from 'preact/hooks';
import { Eye, EyeOff } from 'lucide-preact';

export interface InputProps {
  label: string;
  value: string;
  onInput: (value: string) => void;
  type?: 'text' | 'email' | 'number' | 'search' | 'url';
  name?: string;
  placeholder?: string;
  autoComplete?: string;
  required?: boolean;
  disabled?: boolean;
  minLength?: number;
  maxLength?: number;
  helperText?: string;
  error?: string | null;
  forceShowError?: boolean;
}

export function Input({
  label,
  value,
  onInput,
  type = 'text',
  name,
  placeholder,
  autoComplete,
  required,
  disabled,
  minLength,
  maxLength,
  helperText,
  error,
  forceShowError = false,
}: InputProps): JSX.Element {
  const id = useId();
  const [touched, setTouched] = useState(false);
  const showError = Boolean(error && (touched || forceShowError));
  const errId = `${id}-err`;
  const helpId = `${id}-help`;

  return (
    <div class="flex flex-col gap-1.5">
      <label for={id} class="text-sm font-medium" style={{ color: 'var(--tv-text)' }}>
        {label}
        {required && (
          <span class="ml-0.5" style={{ color: 'var(--tv-danger)' }} aria-hidden="true">
            *
          </span>
        )}
      </label>
      <input
        id={id}
        name={name}
        type={type}
        value={value}
        placeholder={placeholder}
        autoComplete={autoComplete}
        required={required}
        disabled={disabled}
        minLength={minLength}
        maxLength={maxLength}
        aria-invalid={showError ? 'true' : undefined}
        aria-describedby={showError ? errId : helperText ? helpId : undefined}
        onBlur={() => setTouched(true)}
        onInput={(e) => onInput((e.currentTarget as HTMLInputElement).value)}
        class={`w-full min-h-10 rounded-lg border px-3 py-2 text-sm ${showError ? 'tv-user-invalid' : ''}`}
        style={{
          backgroundColor: 'var(--tv-surface)',
          color: 'var(--tv-text)',
          borderColor: showError ? 'var(--tv-danger)' : 'var(--tv-border-strong)',
        }}
      />
      {showError && (
        <p id={errId} role="alert" class="text-xs font-medium" style={{ color: 'var(--tv-danger-text)' }}>
          {error}
        </p>
      )}
      {!showError && helperText && (
        <p id={helpId} class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>
          {helperText}
        </p>
      )}
    </div>
  );
}

export interface PasswordInputProps {
  label: string;
  value: string;
  onInput: (value: string) => void;
  name?: string;
  placeholder?: string;
  autoComplete?: 'current-password' | 'new-password';
  required?: boolean;
  disabled?: boolean;
  minLength?: number;
  maxLength?: number;
  helperText?: string;
  error?: string | null;
  forceShowError?: boolean;
}

export function PasswordInput({
  label,
  value,
  onInput,
  name,
  placeholder,
  autoComplete = 'current-password',
  required,
  disabled,
  minLength,
  maxLength,
  helperText,
  error,
  forceShowError = false,
}: PasswordInputProps): JSX.Element {
  const id = useId();
  const [visible, setVisible] = useState(false);
  const [touched, setTouched] = useState(false);
  const showError = Boolean(error && (touched || forceShowError));
  const errId = `${id}-err`;
  const helpId = `${id}-help`;

  return (
    <div class="flex flex-col gap-1.5">
      <label for={id} class="text-sm font-medium" style={{ color: 'var(--tv-text)' }}>
        {label}
        {required && (
          <span class="ml-0.5" style={{ color: 'var(--tv-danger)' }} aria-hidden="true">
            *
          </span>
        )}
      </label>
      <div class="relative flex items-center">
        <input
          id={id}
          name={name}
          type={visible ? 'text' : 'password'}
          value={value}
          placeholder={placeholder}
          autoComplete={autoComplete}
          required={required}
          disabled={disabled}
          minLength={minLength}
          maxLength={maxLength}
          aria-invalid={showError ? 'true' : undefined}
          aria-describedby={showError ? errId : helperText ? helpId : undefined}
          onBlur={() => setTouched(true)}
          onInput={(e) => onInput((e.currentTarget as HTMLInputElement).value)}
          class={`w-full min-h-10 rounded-lg border pl-3 pr-11 py-2 text-sm ${showError ? 'tv-user-invalid' : ''}`}
          style={{
            backgroundColor: 'var(--tv-surface)',
            color: 'var(--tv-text)',
            borderColor: showError ? 'var(--tv-danger)' : 'var(--tv-border-strong)',
          }}
        />
        <button
          type="button"
          onClick={() => setVisible((v) => !v)}
          aria-label={visible ? 'Hide password' : 'Show password'}
          aria-pressed={visible}
          class="absolute right-1 inline-flex items-center justify-center min-h-8 min-w-8 rounded-md cursor-pointer"
          style={{ color: 'var(--tv-text-secondary)' }}
        >
          {visible ? <EyeOff size={16} aria-hidden="true" /> : <Eye size={16} aria-hidden="true" />}
        </button>
      </div>
      {showError && (
        <p id={errId} role="alert" class="text-xs font-medium" style={{ color: 'var(--tv-danger-text)' }}>
          {error}
        </p>
      )}
      {!showError && helperText && (
        <p id={helpId} class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>
          {helperText}
        </p>
      )}
    </div>
  );
}

export interface SelectOption {
  value: string;
  label: string;
  disabled?: boolean;
}

export interface SelectProps {
  label: string;
  value: string;
  options: readonly SelectOption[];
  onChange: (value: string) => void;
  disabled?: boolean;
  helperText?: string;
}

export function Select({
  label,
  value,
  options,
  onChange,
  disabled,
  helperText,
}: SelectProps): JSX.Element {
  const id = useId();
  return (
    <div class="flex flex-col gap-1.5">
      <label for={id} class="text-sm font-medium" style={{ color: 'var(--tv-text)' }}>
        {label}
      </label>
      <select
        id={id}
        value={value}
        disabled={disabled}
        onChange={(e) => onChange((e.currentTarget as HTMLSelectElement).value)}
        class="w-full min-h-10 rounded-lg border px-3 py-2 text-sm"
        style={{
          backgroundColor: 'var(--tv-surface)',
          color: 'var(--tv-text)',
          borderColor: 'var(--tv-border-strong)',
        }}
      >
        {options.map((opt) => (
          <option key={opt.value} value={opt.value} disabled={opt.disabled}>
            {opt.label}
          </option>
        ))}
      </select>
      {helperText && (
        <p class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>
          {helperText}
        </p>
      )}
    </div>
  );
}

export interface CheckboxProps {
  label: string;
  checked: boolean;
  onChange: (checked: boolean) => void;
  disabled?: boolean;
  description?: string;
}

export function Checkbox({ label, checked, onChange, disabled, description }: CheckboxProps): JSX.Element {
  const id = useId();
  return (
    <div class="flex items-start gap-2.5">
      <input
        id={id}
        type="checkbox"
        checked={checked}
        disabled={disabled}
        onChange={(e) => onChange((e.currentTarget as HTMLInputElement).checked)}
        class="mt-0.5 h-4 w-4 rounded cursor-pointer"
        style={{ accentColor: 'var(--tv-primary)' }}
      />
      <div class="leading-snug">
        <label for={id} class="text-sm font-medium cursor-pointer" style={{ color: 'var(--tv-text)' }}>
          {label}
        </label>
        {description && (
          <p class="text-xs mt-0.5" style={{ color: 'var(--tv-text-muted)' }}>
            {description}
          </p>
        )}
      </div>
    </div>
  );
}

export interface SwitchProps {
  label: string;
  checked: boolean;
  onChange: (checked: boolean) => void;
  disabled?: boolean;
  description?: string;
}

export function Switch({ label, checked, onChange, disabled, description }: SwitchProps): JSX.Element {
  const id = useId();
  return (
    <div class="flex items-center justify-between gap-4">
      <div class="min-w-0">
        <label for={id} class="text-sm font-medium block" style={{ color: 'var(--tv-text)' }}>
          {label}
        </label>
        {description && (
          <p class="text-xs mt-0.5" style={{ color: 'var(--tv-text-muted)' }}>
            {description}
          </p>
        )}
      </div>
      <button
        id={id}
        type="button"
        role="switch"
        aria-checked={checked}
        disabled={disabled}
        onClick={() => onChange(!checked)}
        class="relative inline-flex h-6 w-11 shrink-0 items-center rounded-full transition-colors cursor-pointer disabled:opacity-50"
        style={{
          backgroundColor: checked ? 'var(--tv-primary)' : 'var(--tv-border-strong)',
        }}
      >
        <span
          class="inline-block h-4 w-4 rounded-full bg-white transition-transform"
          style={{
            transform: checked ? 'translateX(24px)' : 'translateX(4px)',
          }}
        />
      </button>
    </div>
  );
}

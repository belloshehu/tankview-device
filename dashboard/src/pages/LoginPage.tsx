import type { JSX } from 'preact';
import { useState } from 'preact/hooks';
import { KeyRound, RefreshCw, ShieldCheck } from 'lucide-preact';
import { authError, authState, authStatus } from '../stores/authStore';
import {
  changeOwnPassword,
  initializeApplication,
  loginWithPassword,
  logoutSession,
} from '../services/authService';
import { navigate, postLoginRedirectPath } from '../app/router';
import { AuthLayout } from '../layouts/AuthLayout';
import { Alert, Button, PasswordInput } from '../components/ui';

export function LoginPage(): JSX.Element {
  const [password, setPassword] = useState('');
  const [submitted, setSubmitted] = useState(false);
  const [localError, setLocalError] = useState<string | null>(null);
  const [retryAfterSec, setRetryAfterSec] = useState<number | null>(null);

  const state = authState.value;
  const status = authStatus.value;
  const isSubmitting = state === 'AUTHENTICATING';
  const isTransportRestricted = state === 'TRANSPORT_RESTRICTED';
  const isDisconnected = state === 'CONNECTION_UNAVAILABLE';
  const factoryDefault = Boolean(status?.factoryDefaultActive);

  const passwordError = !password ? 'Enter your administrator password.' : null;

  const handleSubmit = async (e: JSX.TargetedEvent<HTMLFormElement>) => {
    e.preventDefault();
    setSubmitted(true);
    setLocalError(null);
    setRetryAfterSec(null);

    if (passwordError || isTransportRestricted) {
      return;
    }

    const res = await loginWithPassword('admin', password);
    if (res.ok) {
      setPassword('');
      if (res.mustChangePassword) {
        navigate('/change-password');
      } else {
        navigate(postLoginRedirectPath.value || '/pump');
      }
    } else {
      setLocalError(res.error ?? 'Sign-in failed.');
      setRetryAfterSec(res.retryAfterSec ?? null);
    }
  };

  return (
    <AuthLayout
      title="Administrator Access"
      subtitle="Enter your TankView password to control the pump or change settings."
    >
      <div class="space-y-4">
        {factoryDefault && (
          <Alert variant="info" title="First-time setup">
            Enter the temporary factory password from your TankView quick-start guide. You will be asked to choose a personal password right away.
          </Alert>
        )}

        {state === 'SESSION_EXPIRED' && (
          <Alert variant="warning" title="Session expired">
            Your administrator session ended. Enter your password to continue.
          </Alert>
        )}

        {isTransportRestricted && (
          <Alert variant="danger" title="TLS transport security required (DEC-SEC-01)">
            {authError.value ??
              'This controller blocks authenticated endpoints until a local TLS certificate is provisioned.'}
          </Alert>
        )}

        {isDisconnected && (
          <Alert variant="danger" title="Controller unreachable">
            <p>{authError.value ?? 'Unable to reach TankView on the local network.'}</p>
            <div class="mt-2.5">
              <Button variant="secondary" size="sm" onClick={() => void initializeApplication()}>
                <RefreshCw size={14} aria-hidden="true" />
                Retry Connection
              </Button>
            </div>
          </Alert>
        )}

        {localError && !isTransportRestricted && (
          <Alert variant="danger" title={retryAfterSec ? 'Too many attempts' : 'Incorrect password'}>
            {localError}
            {retryAfterSec ? ` Wait ${retryAfterSec}s before trying again.` : ''}
          </Alert>
        )}

        <form onSubmit={(e) => void handleSubmit(e)} noValidate class="space-y-4">
          <PasswordInput
            label="Administrator Password"
            name="password"
            value={password}
            onInput={setPassword}
            autoComplete="current-password"
            required
            disabled={isSubmitting || isTransportRestricted || isDisconnected}
            error={passwordError}
            forceShowError={submitted}
          />

          <Button
            type="submit"
            fullWidth
            loading={isSubmitting}
            disabled={isTransportRestricted || isDisconnected}
          >
            {isSubmitting ? 'Unlocking...' : 'Sign In'}
          </Button>
        </form>

        <div
          class="pt-3 border-t flex items-center justify-between gap-2 flex-wrap text-xs"
          style={{ borderColor: 'var(--tv-border)' }}
        >
          <a
            href="#/overview"
            class="inline-flex items-center gap-1.5 font-medium underline"
            style={{ color: 'var(--tv-text-secondary)' }}
          >
            &larr; Back to Home
          </a>
          <a
            href="#/recovery"
            class="inline-flex items-center gap-1.5 font-medium underline"
            style={{ color: 'var(--tv-primary)' }}
          >
            <KeyRound size={14} aria-hidden="true" />
            Forgot password?
          </a>
        </div>
      </div>
    </AuthLayout>
  );
}

export function ChangePasswordPage(): JSX.Element {
  const minLen = authStatus.value?.minPasswordLength ?? 8;
  const [currentPw, setCurrentPw] = useState('');
  const [newPw, setNewPw] = useState('');
  const [confirmPw, setConfirmPw] = useState('');
  const [submitted, setSubmitted] = useState(false);
  const [saving, setSaving] = useState(false);
  const [err, setErr] = useState<string | null>(null);

  const curErr = !currentPw ? 'Enter the current temporary password.' : null;
  const newErr =
    newPw.length < minLen
      ? `Choose at least ${minLen} characters.`
      : newPw.toLowerCase().includes('admin')
        ? 'Avoid using the word "admin" in your personal password.'
        : null;
  const confirmErr = confirmPw !== newPw ? 'Passwords do not match.' : null;

  const handleSubmit = async (e: JSX.TargetedEvent<HTMLFormElement>) => {
    e.preventDefault();
    setSubmitted(true);
    setErr(null);
    if (curErr || newErr || confirmErr) return;

    setSaving(true);
    const res = await changeOwnPassword(currentPw, newPw);
    setSaving(false);
    if (res.ok) {
      setCurrentPw('');
      setNewPw('');
      setConfirmPw('');
      navigate(postLoginRedirectPath.value || '/wizard');
    } else {
      setErr(res.error ?? 'Could not update password.');
    }
  };

  return (
    <AuthLayout
      title="Set Your Administrator Password"
      subtitle="Replace the temporary factory password before controlling the pump or changing settings."
    >
      <div class="space-y-4">
        <Alert variant="warning" title="Required for your safety">
          TankView blocks pump control and settings changes until you replace the temporary factory password.
        </Alert>

        {err && (
          <Alert variant="danger" title="Password not saved">
            {err}
          </Alert>
        )}

        <form onSubmit={(e) => void handleSubmit(e)} noValidate class="space-y-4">
          <PasswordInput
            label="Current Temporary Password"
            name="currentPassword"
            value={currentPw}
            onInput={setCurrentPw}
            autoComplete="current-password"
            required
            disabled={saving}
            error={curErr}
            forceShowError={submitted}
          />

          <PasswordInput
            label={`New Password (min ${minLen} characters)`}
            name="newPassword"
            value={newPw}
            onInput={setNewPw}
            autoComplete="new-password"
            required
            disabled={saving}
            error={newErr}
            forceShowError={submitted}
          />

          <PasswordInput
            label="Confirm New Password"
            name="confirmPassword"
            value={confirmPw}
            onInput={setConfirmPw}
            autoComplete="new-password"
            required
            disabled={saving}
            error={confirmErr}
            forceShowError={submitted}
          />

          <Button type="submit" fullWidth loading={saving}>
            <ShieldCheck size={16} aria-hidden="true" />
            Save New Password
          </Button>
        </form>

        <div
          class="pt-3 border-t flex items-center justify-between gap-2 text-xs"
          style={{ borderColor: 'var(--tv-border)' }}
        >
          <a href="#/overview" class="underline" style={{ color: 'var(--tv-text-secondary)' }}>
            &larr; View Home (Read-Only)
          </a>
          <button
            type="button"
            class="underline"
            style={{ color: 'var(--tv-text-muted)' }}
            onClick={() => void logoutSession()}
          >
            Sign out
          </button>
        </div>
      </div>
    </AuthLayout>
  );
}

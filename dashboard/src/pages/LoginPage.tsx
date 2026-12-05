import type { JSX } from 'preact';
import { useState } from 'preact/hooks';
import { KeyRound, RefreshCw } from 'lucide-preact';
import { authError, authState } from '../stores/authStore';
import { initializeApplication, loginWithPassword } from '../services/authService';
import { navigate } from '../app/router';
import { AuthLayout } from '../layouts/AuthLayout';
import { Alert, Button, Input, PasswordInput } from '../components/ui';

export function LoginPage(): JSX.Element {
  const [username, setUsername] = useState('');
  const [password, setPassword] = useState('');
  const [submitted, setSubmitted] = useState(false);
  const [localError, setLocalError] = useState<string | null>(null);
  const [retryAfterSec, setRetryAfterSec] = useState<number | null>(null);

  const state = authState.value;
  const isSubmitting = state === 'AUTHENTICATING';
  const isTransportRestricted = state === 'TRANSPORT_RESTRICTED';
  const isDisconnected = state === 'CONNECTION_UNAVAILABLE';

  const usernameError = !username.trim() ? 'Enter your username.' : null;
  const passwordError = !password ? 'Enter your password.' : null;

  const handleSubmit = async (e: JSX.TargetedEvent<HTMLFormElement>) => {
    e.preventDefault();
    setSubmitted(true);
    setLocalError(null);
    setRetryAfterSec(null);

    if (usernameError || passwordError || isTransportRestricted) {
      return;
    }

    const res = await loginWithPassword(username, password);
    if (res.ok) {
      setPassword('');
      navigate('/overview');
    } else {
      setLocalError(res.error ?? 'Sign-in failed.');
      setRetryAfterSec(res.retryAfterSec ?? null);
    }
  };

  return (
    <AuthLayout
      title="Sign in to TankView"
      subtitle="Authenticate with your local controller account."
    >
      <div class="space-y-4">
        {state === 'SESSION_EXPIRED' && (
          <Alert variant="warning" title="Session expired">
            Your previous session expired or was revoked on the controller. Sign in again to continue.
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
            <p>{authError.value ?? 'Unable to reach the TankView controller on the local network.'}</p>
            <div class="mt-2.5">
              <Button
                variant="secondary"
                size="sm"
                onClick={() => void initializeApplication()}
              >
                <RefreshCw size={14} aria-hidden="true" />
                Retry Connection
              </Button>
            </div>
          </Alert>
        )}

        {localError && !isTransportRestricted && (
          <Alert variant="danger" title={retryAfterSec ? 'Login rate limited' : 'Authentication failed'}>
            {localError}
            {retryAfterSec ? ` Wait ${retryAfterSec}s before trying again.` : ''}
          </Alert>
        )}

        <form onSubmit={(e) => void handleSubmit(e)} noValidate class="space-y-4">
          <Input
            label="Username"
            name="username"
            value={username}
            onInput={setUsername}
            autoComplete="username"
            required
            disabled={isSubmitting || isTransportRestricted || isDisconnected}
            error={usernameError}
            forceShowError={submitted}
            placeholder="e.g. admin"
          />

          <PasswordInput
            label="Password"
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
            {isSubmitting ? 'Signing in...' : 'Sign In'}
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
            &larr; Back to Live Monitoring
          </a>
          <a
            href="#/recovery"
            class="inline-flex items-center gap-1.5 font-medium underline"
            style={{ color: 'var(--tv-primary)' }}
          >
            <KeyRound size={14} aria-hidden="true" />
            Forgot administrator password?
          </a>
        </div>
      </div>
    </AuthLayout>
  );
}

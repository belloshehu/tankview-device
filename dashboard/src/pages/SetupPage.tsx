import type { JSX } from 'preact';
import { useState } from 'preact/hooks';
import { CheckCircle2, RefreshCw, ShieldCheck } from 'lucide-preact';
import { authError, authState, authStatus, setupStatus } from '../stores/authStore';
import { completeInitialSetup, refreshSetupStatus } from '../services/authService';
import { navigate } from '../app/router';
import { validateNistPasswordLocal } from '../utils/format';
import { AuthLayout } from '../layouts/AuthLayout';
import { Alert, Button, Input, PasswordInput } from '../components/ui';

export function SetupPage(): JSX.Element {
  const [username, setUsername] = useState('admin');
  const [displayName, setDisplayName] = useState('Administrator');
  const [challenge, setChallenge] = useState('');
  const [password, setPassword] = useState('');
  const [confirmPassword, setConfirmPassword] = useState('');
  const [submitted, setSubmitted] = useState(false);
  const [localError, setLocalError] = useState<string | null>(null);
  const [checkingPhysical, setCheckingPhysical] = useState(false);

  const sStatus = setupStatus.value;
  const aStatus = authStatus.value;
  const minLen = aStatus?.minPasswordLength ?? 15;
  const maxLen = aStatus?.maxPasswordLength ?? 64;
  const isSubmitting = authState.value === 'AUTHENTICATING';

  const usernameError =
    !username.trim() || username.trim().length < 3
      ? 'Username must be at least 3 characters.'
      : null;
  const challengeError =
    challenge.trim().length < 6 ? 'Enter the 6-character challenge code shown on the GLCD screen.' : null;
  const passwordError = validateNistPasswordLocal(password, minLen, maxLen);
  const confirmError =
    confirmPassword !== password ? 'Passwords do not match.' : null;

  const handleRefreshPhysical = async () => {
    setCheckingPhysical(true);
    await refreshSetupStatus();
    setCheckingPhysical(false);
  };

  const handleSubmit = async (e: JSX.TargetedEvent<HTMLFormElement>) => {
    e.preventDefault();
    setSubmitted(true);
    setLocalError(null);

    if (usernameError || challengeError || passwordError || confirmError) {
      return;
    }

    const res = await completeInitialSetup({
      username: username.trim(),
      displayName: displayName.trim() || username.trim(),
      password,
      physicalChallenge: challenge.trim().toUpperCase(),
    });

    if (res.ok) {
      setPassword('');
      setConfirmPassword('');
      navigate('/overview');
    } else {
      setLocalError(res.error ?? 'Initial setup failed.');
    }
  };

  return (
    <AuthLayout
      title="Initial Administrator Setup"
      subtitle="Create the primary local administrator account to unlock this TankView controller."
    >
      <div class="space-y-4">
        <Alert variant={sStatus?.physicalAuthActive ? 'success' : 'info'} title="Physical Authorization Required">
          <p>
            On the controller GLCD keypad, open <strong>Security &rarr; Physical Auth</strong> and confirm setup to
            generate a one-time 6-character challenge code.
          </p>
          <div class="mt-2 flex items-center justify-between gap-2">
            <span class="text-xs font-medium inline-flex items-center gap-1">
              {sStatus?.physicalAuthActive ? (
                <>
                  <CheckCircle2 size={14} aria-hidden="true" />
                  Window active ({sStatus.physicalAuthRemainingSec}s remaining)
                </>
              ) : (
                <>
                  <ShieldCheck size={14} aria-hidden="true" />
                  Awaiting GLCD confirmation
                </>
              )}
            </span>
            <Button
              variant="secondary"
              size="sm"
              loading={checkingPhysical}
              onClick={() => void handleRefreshPhysical()}
            >
              <RefreshCw size={13} aria-hidden="true" />
              Check GLCD
            </Button>
          </div>
        </Alert>

        {(localError || authError.value) && (
          <Alert variant="danger" title="Setup error">
            {localError ?? authError.value}
          </Alert>
        )}

        <form onSubmit={(e) => void handleSubmit(e)} noValidate class="space-y-3.5">
          <Input
            label="GLCD Physical Challenge Code"
            name="physicalChallenge"
            value={challenge}
            onInput={setChallenge}
            required
            maxLength={12}
            placeholder="6-character code from controller display"
            error={challengeError}
            forceShowError={submitted}
          />

          <Input
            label="Administrator Username"
            name="username"
            value={username}
            onInput={setUsername}
            autoComplete="username"
            required
            error={usernameError}
            forceShowError={submitted}
          />

          <Input
            label="Display Name"
            name="displayName"
            value={displayName}
            onInput={setDisplayName}
            placeholder="Facility Administrator"
          />

          <div
            class="rounded-lg border p-3 text-xs space-y-1"
            style={{
              backgroundColor: 'var(--tv-surface-subtle)',
              borderColor: 'var(--tv-border)',
              color: 'var(--tv-text-secondary)',
            }}
          >
            <div class="font-semibold" style={{ color: 'var(--tv-text)' }}>
              Password requirements
            </div>
            <ul class="list-disc pl-4 space-y-0.5">
              <li>Minimum {minLen} characters (up to {maxLen} characters).</li>
              <li>Avoid common words or default passwords; passphrases are encouraged.</li>
            </ul>
          </div>

          <PasswordInput
            label="Administrator Password"
            name="password"
            value={password}
            onInput={setPassword}
            autoComplete="new-password"
            required
            minLength={minLen}
            maxLength={maxLen}
            error={passwordError}
            forceShowError={submitted}
          />

          <PasswordInput
            label="Confirm Password"
            name="confirmPassword"
            value={confirmPassword}
            onInput={setConfirmPassword}
            autoComplete="new-password"
            required
            error={confirmError}
            forceShowError={submitted}
          />

          <Button type="submit" fullWidth loading={isSubmitting}>
            Complete Administrator Setup
          </Button>
        </form>

        <div
          class="pt-3 border-t text-xs"
          style={{ borderColor: 'var(--tv-border)' }}
        >
          <a
            href="#/overview"
            class="inline-flex items-center gap-1.5 font-medium underline"
            style={{ color: 'var(--tv-text-secondary)' }}
          >
            &larr; Back to Live Monitoring
          </a>
        </div>
      </div>
    </AuthLayout>
  );
}

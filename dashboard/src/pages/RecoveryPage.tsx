import type { JSX } from 'preact';
import { useState } from 'preact/hooks';
import { ArrowLeft, CheckCircle2, RefreshCw } from 'lucide-preact';
import { authStatus, setupStatus } from '../stores/authStore';
import { completePasswordRecovery, refreshSetupStatus } from '../services/authService';
import { navigate } from '../app/router';
import { validateNistPasswordLocal } from '../utils/format';
import { AuthLayout } from '../layouts/AuthLayout';
import { Alert, Button, Input, PasswordInput } from '../components/ui';

export function RecoveryPage(): JSX.Element {
  const [challenge, setChallenge] = useState('');
  const [newPassword, setNewPassword] = useState('');
  const [confirmPassword, setConfirmPassword] = useState('');
  const [submitted, setSubmitted] = useState(false);
  const [submitting, setSubmitting] = useState(false);
  const [checkingPhysical, setCheckingPhysical] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [recovered, setRecovered] = useState(false);

  const sStatus = setupStatus.value;
  const minLen = authStatus.value?.minPasswordLength ?? 15;
  const maxLen = authStatus.value?.maxPasswordLength ?? 64;

  const challengeError =
    challenge.trim().length < 6 ? 'Enter the 6-character physical recovery code from the GLCD.' : null;
  const passwordError = validateNistPasswordLocal(newPassword, minLen, maxLen);
  const confirmError = confirmPassword !== newPassword ? 'Passwords do not match.' : null;

  const handleRefresh = async () => {
    setCheckingPhysical(true);
    await refreshSetupStatus();
    setCheckingPhysical(false);
  };

  const handleSubmit = async (e: JSX.TargetedEvent<HTMLFormElement>) => {
    e.preventDefault();
    setSubmitted(true);
    setError(null);

    if (challengeError || passwordError || confirmError) return;

    setSubmitting(true);
    const res = await completePasswordRecovery({
      physicalChallenge: challenge.trim().toUpperCase(),
      newPassword,
    });
    setSubmitting(false);

    if (res.ok) {
      setNewPassword('');
      setConfirmPassword('');
      setRecovered(true);
    } else {
      setError(res.error ?? 'Recovery failed.');
    }
  };

  return (
    <AuthLayout
      title="Offline Password Recovery"
      subtitle="Reset the local administrator password using physical confirmation on the controller."
    >
      {recovered ? (
        <div class="space-y-4">
          <Alert variant="success" title="Administrator password reset">
            All active sessions were revoked. Tank geometry, calibration data, historical logs, and predictive
            models were preserved.
          </Alert>
          <Button fullWidth onClick={() => navigate('/login')}>
            Return to Sign In
          </Button>
        </div>
      ) : (
        <div class="space-y-4">
          <Alert variant={sStatus?.physicalAuthActive ? 'success' : 'info'} title="Physical Confirmation Steps">
            <ol class="list-decimal pl-4 space-y-1">
              <li>On the TankView GLCD keypad, open <strong>Security &rarr; Password Recovery</strong>.</li>
              <li>Confirm recovery to reveal the 6-character challenge code (valid for 180 seconds).</li>
              <li>Enter the code and set a new password below. No operational data will be erased.</li>
            </ol>
            <div class="mt-2.5 flex items-center justify-between gap-2">
              <span class="text-xs font-medium inline-flex items-center gap-1">
                {sStatus?.physicalAuthActive ? (
                  <>
                    <CheckCircle2 size={14} aria-hidden="true" />
                    Active ({sStatus.physicalAuthRemainingSec}s left)
                  </>
                ) : (
                  'Awaiting physical confirmation'
                )}
              </span>
              <Button variant="secondary" size="sm" loading={checkingPhysical} onClick={() => void handleRefresh()}>
                <RefreshCw size={13} aria-hidden="true" />
                Check Status
              </Button>
            </div>
          </Alert>

          {error && (
            <Alert variant="danger" title="Recovery failed">
              {error}
            </Alert>
          )}

          <form onSubmit={(e) => void handleSubmit(e)} noValidate class="space-y-3.5">
            <Input
              label="GLCD Physical Challenge Code"
              name="physicalChallenge"
              value={challenge}
              onInput={setChallenge}
              required
              placeholder="6-character code"
              error={challengeError}
              forceShowError={submitted}
            />

            <PasswordInput
              label="New Administrator Password"
              name="newPassword"
              value={newPassword}
              onInput={setNewPassword}
              autoComplete="new-password"
              required
              minLength={minLen}
              maxLength={maxLen}
              helperText={`Minimum ${minLen} characters. All existing sessions will be signed out.`}
              error={passwordError}
              forceShowError={submitted}
            />

            <PasswordInput
              label="Confirm New Password"
              name="confirmPassword"
              value={confirmPassword}
              onInput={setConfirmPassword}
              autoComplete="new-password"
              required
              error={confirmError}
              forceShowError={submitted}
            />

            <Button type="submit" fullWidth loading={submitting}>
              Reset Administrator Password
            </Button>
          </form>

          <div class="pt-3 border-t" style={{ borderColor: 'var(--tv-border)' }}>
            <a
              href="#/login"
              class="inline-flex items-center gap-1.5 text-xs font-medium underline"
              style={{ color: 'var(--tv-primary)' }}
            >
              <ArrowLeft size={14} aria-hidden="true" />
              Back to Sign In
            </a>
          </div>
        </div>
      )}
    </AuthLayout>
  );
}

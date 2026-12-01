import type { JSX } from 'preact';
import { Compass, ShieldOff } from 'lucide-preact';
import { currentUser } from '../stores/authStore';
import { navigate } from '../app/router';
import { Button, Card } from '../components/ui';
import { formatRole } from '../utils/format';

export function AccessDeniedPage(): JSX.Element {
  const user = currentUser.value;
  return (
    <Card className="max-w-lg mx-auto my-8">
      <div class="flex flex-col items-center text-center py-6 space-y-3">
        <ShieldOff size={40} style={{ color: 'var(--tv-danger)' }} aria-hidden="true" />
        <h1 class="text-lg font-bold">Access Denied</h1>
        <p class="text-sm" style={{ color: 'var(--tv-text-secondary)' }}>
          Your current role (<strong>{user ? formatRole(user.role) : 'Unknown'}</strong>) does not have permission to
          view this section. All authorization rules are strictly enforced by the TankView controller.
        </p>
        <Button onClick={() => navigate('/overview')}>Return to Overview</Button>
      </div>
    </Card>
  );
}

export function NotFoundPage({ path }: { path: string }): JSX.Element {
  return (
    <Card className="max-w-lg mx-auto my-8">
      <div class="flex flex-col items-center text-center py-6 space-y-3">
        <Compass size={40} style={{ color: 'var(--tv-text-muted)' }} aria-hidden="true" />
        <h1 class="text-lg font-bold">Page Not Found</h1>
        <p class="text-sm" style={{ color: 'var(--tv-text-secondary)' }}>
          No dashboard view exists for <code class="font-mono">{path}</code>.
        </p>
        <Button onClick={() => navigate('/overview')}>Return to Overview</Button>
      </div>
    </Card>
  );
}

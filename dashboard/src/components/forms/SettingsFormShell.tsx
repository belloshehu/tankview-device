import type { ComponentChildren, JSX } from 'preact';
import { Alert, Button, Card, StatusIndicator } from '../ui';

export interface SettingsFormShellProps {
  title: string;
  subtitle?: string;
  configRevision?: number | null;
  dirty: boolean;
  saving: boolean;
  canEdit: boolean;
  readOnlyNotice?: string;
  conflictMessage?: string | null;
  errorMessage?: string | null;
  successMessage?: string | null;
  onReload?: () => void;
  onReset?: () => void;
  onSubmit: (e: Event) => void;
  saveLabel?: string;
  children: ComponentChildren;
}

export function SettingsFormShell({
  title,
  subtitle,
  configRevision,
  dirty,
  saving,
  canEdit,
  readOnlyNotice = 'Your current role has read-only visibility on this configuration section.',
  conflictMessage,
  errorMessage,
  successMessage,
  onReload,
  onReset,
  onSubmit,
  saveLabel = 'Save Changes',
  children,
}: SettingsFormShellProps): JSX.Element {
  return (
    <Card
      title={title}
      subtitle={subtitle}
      headerRight={
        <div class="flex items-center gap-2 flex-wrap">
          {configRevision !== null && configRevision !== undefined && (
            <StatusIndicator tone="neutral" label={`Rev #${configRevision}`} />
          )}
          {dirty && <StatusIndicator tone="warning" label="Unsaved Changes" />}
        </div>
      }
    >
      <form
        onSubmit={(e) => {
          e.preventDefault();
          onSubmit(e);
        }}
        class="space-y-4"
        noValidate
      >
        {!canEdit && <Alert variant="info" title="Read-Only Access">{readOnlyNotice}</Alert>}
        {conflictMessage && (
          <Alert variant="warning" title="Configuration Revision Conflict (HTTP 409)">
            <div class="flex flex-wrap items-center justify-between gap-2">
              <span>{conflictMessage}</span>
              {onReload && (
                <Button variant="secondary" size="sm" onClick={onReload}>
                  Reload Latest From Controller
                </Button>
              )}
            </div>
          </Alert>
        )}
        {errorMessage && <Alert variant="danger" title="Validation or Controller Error">{errorMessage}</Alert>}
        {successMessage && <Alert variant="success" title="Configuration Synchronized">{successMessage}</Alert>}

        <div class="space-y-4">{children}</div>

        <div
          class="flex flex-wrap items-center justify-between gap-3 pt-4 border-t"
          style={{ borderColor: 'var(--tv-border)' }}
        >
          <span class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>
            Controller validates all bounds and never automatically restarts the pump after config updates.
          </span>
          <div class="flex items-center gap-2">
            {onReset && (
              <Button variant="secondary" size="sm" disabled={!dirty || saving} onClick={onReset}>
                Reset
              </Button>
            )}
            {canEdit && (
              <Button type="submit" variant="primary" size="sm" loading={saving} disabled={!dirty || saving}>
                {saveLabel}
              </Button>
            )}
          </div>
        </div>
      </form>
    </Card>
  );
}

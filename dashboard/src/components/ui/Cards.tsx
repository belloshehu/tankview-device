import type { ComponentChildren, JSX } from 'preact';
import type { MeasurementSource } from '../../types/telemetry';
import { SourceIndicator } from './StatusIndicators';

export interface CardProps {
  title?: string;
  subtitle?: string;
  headerRight?: ComponentChildren;
  children: ComponentChildren;
  className?: string;
  padded?: boolean;
}

export function Card({
  title,
  subtitle,
  headerRight,
  children,
  className = '',
  padded = true,
}: CardProps): JSX.Element {
  return (
    <section
      class={`rounded-xl border ${className}`}
      style={{
        backgroundColor: 'var(--tv-surface)',
        borderColor: 'var(--tv-border)',
        boxShadow: 'var(--tv-shadow-sm)',
      }}
    >
      {(title || headerRight) && (
        <header
          class="flex items-center justify-between gap-2 px-3.5 py-2 border-b"
          style={{ borderColor: 'var(--tv-border)' }}
        >
          <div class="min-w-0">
            {title && (
              <h2 class="text-xs font-semibold uppercase tracking-wide truncate" style={{ color: 'var(--tv-text)' }}>
                {title}
              </h2>
            )}
            {subtitle && (
              <p class="text-[11px] mt-0.5" style={{ color: 'var(--tv-text-muted)' }}>
                {subtitle}
              </p>
            )}
          </div>
          {headerRight && <div class="shrink-0 flex items-center gap-1.5">{headerRight}</div>}
        </header>
      )}
      <div class={padded ? 'p-3.5' : ''}>{children}</div>
    </section>
  );
}

export interface MetricCardProps {
  label: string;
  value: ComponentChildren;
  detail?: string;
  source?: MeasurementSource;
  ageMs?: number | null;
  icon?: ComponentChildren;
  badge?: ComponentChildren;
}

export function MetricCard({
  label,
  value,
  detail,
  source,
  ageMs,
  icon,
  badge,
}: MetricCardProps): JSX.Element {
  return (
    <div
      class="rounded-xl border p-2.5 flex flex-col gap-1"
      style={{
        backgroundColor: 'var(--tv-surface)',
        borderColor: 'var(--tv-border)',
        boxShadow: 'var(--tv-shadow-sm)',
      }}
    >
      <div class="flex items-center justify-between gap-1.5">
        <span class="text-[11px] font-medium truncate" style={{ color: 'var(--tv-text-muted)' }}>
          {label}
        </span>
        {icon && (
          <span aria-hidden="true" class="shrink-0" style={{ color: 'var(--tv-text-muted)' }}>
            {icon}
          </span>
        )}
      </div>

      <div class="text-sm font-semibold tracking-tight truncate" style={{ color: 'var(--tv-text)' }}>
        {value}
      </div>

      {(detail || source || badge) && (
        <div class="flex flex-wrap items-center justify-between gap-1 pt-0.5">
          {detail && (
            <span class="text-[11px] truncate" style={{ color: 'var(--tv-text-secondary)' }}>
              {detail}
            </span>
          )}
          {(source || badge) && (
            <div class="flex items-center gap-1 ml-auto">
              {source && <SourceIndicator source={source} ageMs={ageMs} />}
              {badge}
            </div>
          )}
        </div>
      )}
    </div>
  );
}

export interface PageHeaderProps {
  title: string;
  description?: string;
  badge?: ComponentChildren;
  actions?: ComponentChildren;
}

export function PageHeader({ title, description, badge, actions }: PageHeaderProps): JSX.Element {
  return (
    <div class="flex flex-col sm:flex-row sm:items-center sm:justify-between gap-2 mb-3.5">
      <div class="min-w-0">
        <div class="flex flex-wrap items-center gap-2">
          <h1 class="text-base sm:text-lg font-semibold tracking-tight" style={{ color: 'var(--tv-text)' }}>
            {title}
          </h1>
          {badge}
        </div>
        {description && (
          <p class="text-xs mt-0.5" style={{ color: 'var(--tv-text-secondary)' }}>
            {description}
          </p>
        )}
      </div>
      {actions && <div class="flex flex-wrap items-center gap-2 shrink-0">{actions}</div>}
    </div>
  );
}

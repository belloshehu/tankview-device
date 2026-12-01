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
          class="flex items-start justify-between gap-3 px-4 py-3 border-b"
          style={{ borderColor: 'var(--tv-border)' }}
        >
          <div class="min-w-0">
            {title && (
              <h2 class="text-sm font-semibold truncate" style={{ color: 'var(--tv-text)' }}>
                {title}
              </h2>
            )}
            {subtitle && (
              <p class="text-xs mt-0.5" style={{ color: 'var(--tv-text-muted)' }}>
                {subtitle}
              </p>
            )}
          </div>
          {headerRight && <div class="shrink-0 flex items-center gap-2">{headerRight}</div>}
        </header>
      )}
      <div class={padded ? 'p-4' : ''}>{children}</div>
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
      class="rounded-xl border p-4 flex flex-col gap-2"
      style={{
        backgroundColor: 'var(--tv-surface)',
        borderColor: 'var(--tv-border)',
        boxShadow: 'var(--tv-shadow-sm)',
      }}
    >
      <div class="flex items-center justify-between gap-2">
        <span class="text-xs font-medium uppercase tracking-wide" style={{ color: 'var(--tv-text-muted)' }}>
          {label}
        </span>
        {icon && (
          <span aria-hidden="true" style={{ color: 'var(--tv-text-secondary)' }}>
            {icon}
          </span>
        )}
      </div>

      <div class="text-2xl font-bold tracking-tight" style={{ color: 'var(--tv-text)' }}>
        {value}
      </div>

      <div class="flex flex-wrap items-center justify-between gap-2 pt-1">
        {detail && (
          <span class="text-xs" style={{ color: 'var(--tv-text-secondary)' }}>
            {detail}
          </span>
        )}
        <div class="flex items-center gap-1.5 ml-auto">
          {source && <SourceIndicator source={source} ageMs={ageMs} />}
          {badge}
        </div>
      </div>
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
    <div class="flex flex-col sm:flex-row sm:items-center sm:justify-between gap-3 mb-5">
      <div class="min-w-0">
        <div class="flex flex-wrap items-center gap-2">
          <h1 class="text-xl sm:text-2xl font-bold tracking-tight" style={{ color: 'var(--tv-text)' }}>
            {title}
          </h1>
          {badge}
        </div>
        {description && (
          <p class="text-sm mt-1" style={{ color: 'var(--tv-text-secondary)' }}>
            {description}
          </p>
        )}
      </div>
      {actions && <div class="flex flex-wrap items-center gap-2 shrink-0">{actions}</div>}
    </div>
  );
}

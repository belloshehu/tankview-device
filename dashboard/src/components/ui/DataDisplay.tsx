import type { ComponentChildren, JSX } from 'preact';
import { useRef } from 'preact/hooks';
import type { Permission } from '../../types/auth';
import { hasPermission } from '../../stores/authStore';
import { Button } from './Buttons';
import { EmptyState } from './Feedback';

export interface DataTableColumn<T> {
  key: string;
  header: string;
  render: (row: T) => ComponentChildren;
  align?: 'left' | 'right';
}

export interface DataTableProps<T> {
  columns: readonly DataTableColumn<T>[];
  rows: readonly T[];
  rowKey: (row: T, index: number) => string | number;
  emptyTitle?: string;
  emptyDescription?: string;
  caption?: string;
  stacked?: boolean;
  onRowClick?: (row: T) => void;
}

export function DataTable<T>({
  columns,
  rows,
  rowKey,
  emptyTitle = 'No records available',
  emptyDescription = 'There are no items to display for the selected filter.',
  caption,
  stacked = true,
  onRowClick,
}: DataTableProps<T>): JSX.Element {
  if (rows.length === 0) {
    return <EmptyState title={emptyTitle} description={emptyDescription} />;
  }

  return (
    <div
      class="tv-table-container"
      role="region"
      aria-label={caption ?? 'Data table'}
      tabIndex={0}
    >
      <table class={`w-full text-left border-collapse text-sm ${stacked ? 'tv-table-stacked' : ''}`}>
        {caption && <caption class="visually-hidden">{caption}</caption>}
        <thead>
          <tr style={{ backgroundColor: 'var(--tv-surface-subtle)', borderBottom: '1px solid var(--tv-border)' }}>
            {columns.map((col) => (
              <th
                key={col.key}
                scope="col"
                class={`px-3.5 py-2.5 text-xs font-semibold uppercase tracking-wide ${col.align === 'right' ? 'text-right' : 'text-left'}`}
                style={{ color: 'var(--tv-text-muted)' }}
              >
                {col.header}
              </th>
            ))}
          </tr>
        </thead>
        <tbody>
          {rows.map((row, idx) => (
            <tr
              key={rowKey(row, idx)}
              onClick={onRowClick ? () => onRowClick(row) : undefined}
              class={onRowClick ? 'cursor-pointer hover:opacity-95' : undefined}
              style={{
                borderBottom: idx < rows.length - 1 ? '1px solid var(--tv-border)' : 'none',
                backgroundColor: 'var(--tv-surface)',
              }}
            >
              {columns.map((col) => (
                <td
                  key={col.key}
                  data-label={col.header}
                  class={`px-3.5 py-2.5 ${col.align === 'right' ? 'text-right' : 'text-left'}`}
                  style={{ color: 'var(--tv-text)' }}
                >
                  {col.render(row)}
                </td>
              ))}
            </tr>
          ))}
        </tbody>
      </table>
    </div>
  );
}

export interface TabItem {
  id: string;
  label: string;
  badge?: string | number;
}

export interface TabsProps {
  idPrefix: string;
  label: string;
  tabs: readonly TabItem[];
  activeTab: string;
  onChange: (tabId: string) => void;
}

export function Tabs({ idPrefix, label, tabs, activeTab, onChange }: TabsProps): JSX.Element {
  const listRef = useRef<HTMLDivElement>(null);

  const handleKeyDown = (e: KeyboardEvent, currentIdx: number): void => {
    let nextIdx = currentIdx;
    if (e.key === 'ArrowRight') nextIdx = (currentIdx + 1) % tabs.length;
    else if (e.key === 'ArrowLeft') nextIdx = (currentIdx - 1 + tabs.length) % tabs.length;
    else if (e.key === 'Home') nextIdx = 0;
    else if (e.key === 'End') nextIdx = tabs.length - 1;
    else return;

    e.preventDefault();
    const target = tabs[nextIdx];
    if (!target) return;
    onChange(target.id);
    const buttons = listRef.current?.querySelectorAll<HTMLButtonElement>('[role="tab"]');
    buttons?.[nextIdx]?.focus();
  };

  return (
    <div ref={listRef} role="tablist" aria-label={label} class="tv-tablist">
      {tabs.map((tab, idx) => {
        const selected = tab.id === activeTab;
        return (
          <button
            key={tab.id}
            id={`${idPrefix}-tab-${tab.id}`}
            type="button"
            role="tab"
            aria-selected={selected ? 'true' : 'false'}
            tabIndex={selected ? 0 : -1}
            class="tv-tab"
            onClick={() => onChange(tab.id)}
            onKeyDown={(e) => handleKeyDown(e, idx)}
          >
            <span>{tab.label}</span>
            {tab.badge !== undefined && (
              <span
                class="text-[11px] px-1.5 py-0.5 rounded-full font-semibold"
                style={{
                  backgroundColor: selected ? 'var(--tv-primary-soft)' : 'var(--tv-surface-subtle)',
                  color: selected ? 'var(--tv-primary)' : 'var(--tv-text-muted)',
                }}
              >
                {tab.badge}
              </span>
            )}
          </button>
        );
      })}
    </div>
  );
}

export interface PaginationProps {
  page: number;
  totalPages: number;
  onPageChange: (nextPage: number) => void;
}

export function Pagination({ page, totalPages, onPageChange }: PaginationProps): JSX.Element {
  const safeTotal = Math.max(1, totalPages);
  return (
    <nav aria-label="Pagination" class="flex items-center justify-between gap-2 pt-3">
      <span class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>
        Page {page} of {safeTotal}
      </span>
      <div class="flex items-center gap-2">
        <Button
          variant="secondary"
          size="sm"
          disabled={page <= 1}
          onClick={() => onPageChange(page - 1)}
        >
          Previous
        </Button>
        <Button
          variant="secondary"
          size="sm"
          disabled={page >= safeTotal}
          onClick={() => onPageChange(page + 1)}
        >
          Next
        </Button>
      </div>
    </nav>
  );
}

export interface NavigationItemProps {
  href: string;
  label: string;
  icon: ComponentChildren;
  active: boolean;
  collapsed?: boolean;
  onNavigate?: () => void;
}

export function NavigationItem({
  href,
  label,
  icon,
  active,
  collapsed = false,
  onNavigate,
}: NavigationItemProps): JSX.Element {
  return (
    <a
      href={href}
      onClick={onNavigate}
      aria-current={active ? 'page' : undefined}
      title={collapsed ? label : undefined}
      class="flex items-center gap-3 min-h-10 px-3 py-2 rounded-lg text-sm font-medium transition-colors"
      style={{
        backgroundColor: active ? 'var(--tv-primary-soft)' : 'transparent',
        color: active ? 'var(--tv-primary)' : 'var(--tv-text-secondary)',
      }}
    >
      <span aria-hidden="true" class="shrink-0">
        {icon}
      </span>
      {!collapsed && <span class="truncate">{label}</span>}
    </a>
  );
}

export interface PermissionGuardProps {
  permission: Permission;
  children: ComponentChildren;
  fallback?: ComponentChildren;
}

export function PermissionGuard({
  permission,
  children,
  fallback = null,
}: PermissionGuardProps): JSX.Element | null {
  if (!hasPermission(permission)) {
    return <>{fallback}</>;
  }
  return <>{children}</>;
}

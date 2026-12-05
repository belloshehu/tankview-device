import type { JSX } from 'preact';

export interface TankViewLogoProps {
  size?: number;
  showWordmark?: boolean;
  subtitle?: string;
}

/**
 * TankView 2.0 brand logo (Sightek Nigeria Limited).
 * Served locally from /favicon.png (webui LittleFS, zero external requests);
 * framed subtly so the emblem remains crisp in both light and dark modes.
 */
export function TankViewLogo({
  size = 32,
  showWordmark = true,
  subtitle,
}: TankViewLogoProps): JSX.Element {
  return (
    <div class="inline-flex items-center gap-2.5 select-none">
      <img
        src="/favicon.png"
        alt={showWordmark ? '' : 'TankView 2.0'}
        aria-hidden={showWordmark ? 'true' : undefined}
        width={size}
        height={size}
        class="shrink-0 rounded-lg object-contain bg-white p-0.5 border"
        style={{
          width: `${size}px`,
          height: `${size}px`,
          borderColor: 'var(--tv-border)',
        }}
      />
      {showWordmark && (
        <div class="leading-tight">
          <div class="font-bold tracking-tight text-base" style={{ color: 'var(--tv-text)' }}>
            TankView <span style={{ color: 'var(--tv-primary)' }}>2.0</span>
          </div>
          {subtitle && (
            <div class="text-xs" style={{ color: 'var(--tv-text-muted)' }}>
              {subtitle}
            </div>
          )}
        </div>
      )}
    </div>
  );
}

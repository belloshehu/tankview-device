import type { JSX } from 'preact';

export interface TankViewLogoProps {
  size?: number;
  showWordmark?: boolean;
  subtitle?: string;
}

/**
 * Provisional TankView 2.0 geometric water-droplet emblem (Sightek Nigeria Limited).
 * Zero external image/font requests; scales cleanly in light and dark modes.
 */
export function TankViewLogo({
  size = 32,
  showWordmark = true,
  subtitle,
}: TankViewLogoProps): JSX.Element {
  return (
    <div class="inline-flex items-center gap-2.5 select-none">
      <svg
        width={size}
        height={size}
        viewBox="0 0 40 40"
        fill="none"
        aria-hidden="true"
        class="shrink-0"
      >
        <rect width="40" height="40" rx="10" fill="var(--tv-primary)" />
        <path
          d="M20 7.5C20 7.5 11.5 17.1 11.5 23.2C11.5 27.9 15.3 31.7 20 31.7C24.7 31.7 28.5 27.9 28.5 23.2C28.5 17.1 20 7.5 20 7.5Z"
          fill="var(--tv-primary-contrast)"
          fill-opacity="0.2"
          stroke="var(--tv-primary-contrast)"
          stroke-width="2"
          stroke-linejoin="round"
        />
        <path
          d="M14.2 24.4C15.8 23.2 17.8 23.2 20 24.4C22.2 25.6 24.2 25.6 25.8 24.4"
          stroke="var(--tv-primary-contrast)"
          stroke-width="2"
          stroke-linecap="round"
        />
        <circle cx="20" cy="20.2" r="1.5" fill="var(--tv-primary-contrast)" />
      </svg>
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

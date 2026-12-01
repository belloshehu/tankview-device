import { computed, signal } from '@preact/signals';

function getInitialReducedMotion(): boolean {
  if (typeof window === 'undefined' || typeof window.matchMedia !== 'function') {
    return false;
  }
  return window.matchMedia('(prefers-reduced-motion: reduce)').matches;
}

function getInitialHidden(): boolean {
  if (typeof document === 'undefined') return false;
  return document.visibilityState === 'hidden';
}

export const animationsPausedByUser = signal<boolean>(false);
export const documentHidden = signal<boolean>(getInitialHidden());
export const systemReducedMotion = signal<boolean>(getInitialReducedMotion());

export const animationsActive = computed<boolean>(
  () => !animationsPausedByUser.value && !documentHidden.value && !systemReducedMotion.value,
);

export function toggleAnimationsPaused(): void {
  animationsPausedByUser.value = !animationsPausedByUser.value;
}

export function setAnimationsPaused(paused: boolean): void {
  animationsPausedByUser.value = paused;
}

let bound = false;

export function initMonitoringUiListeners(): void {
  if (bound || typeof window === 'undefined') return;
  bound = true;

  if (typeof window.matchMedia === 'function') {
    const mq = window.matchMedia('(prefers-reduced-motion: reduce)');
    const onChange = (e: MediaQueryListEvent) => {
      systemReducedMotion.value = e.matches;
    };
    if (typeof mq.addEventListener === 'function') {
      mq.addEventListener('change', onChange);
    }
  }

  if (typeof document !== 'undefined') {
    document.addEventListener('visibilitychange', () => {
      documentHidden.value = document.visibilityState === 'hidden';
    });
  }
}

import { defineConfig } from 'vitest/config';
import preact from '@preact/preset-vite';

export default defineConfig({
  plugins: [preact()],
  define: {
    __ENABLE_MOCKS__: JSON.stringify(true),
    __APP_VERSION__: JSON.stringify('2.0.0-p18-test'),
    __PROD_LITE__: JSON.stringify(false),
  },
  test: {
    environment: 'happy-dom',
    globals: true,
    setupFiles: ['./tests/setup.ts'],
    include: ['tests/**/*.test.{ts,tsx}'],
    clearMocks: true,
    restoreMocks: true,
  },
});

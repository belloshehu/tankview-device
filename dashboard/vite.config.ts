import { defineConfig, loadEnv, type Plugin } from 'vite';
import preact from '@preact/preset-vite';
import tailwindcss from '@tailwindcss/vite';

function stripDevMocksPlugin(enableMocks: boolean): Plugin {
  return {
    name: 'tankview-strip-dev-mocks',
    enforce: 'pre',
    transform(code, id) {
      if (enableMocks || !id.includes('/src/')) return null;
      if (!code.includes('mocks/mockBackend') && !code.includes('components/dev/MockDevToolbar')) {
        return null;
      }
      return {
        code: code
          .replace(/import\(['"]\.\.\/mocks\/mockBackend['"]\)/g, 'Promise.reject(new Error("Mocks disabled"))')
          .replace(
            /import\(['"]\.\.\/components\/dev\/MockDevToolbar['"]\)/g,
            'Promise.resolve({ MockDevToolbar: () => null })',
          ),
        map: null,
      };
    },
  };
}

function stripProdLitePlugin(prodLite: boolean): Plugin {
  return {
    name: 'tankview-strip-prod-lite',
    enforce: 'pre',
    transform(code, id) {
      if (!prodLite || !id.includes('/src/app/App.tsx')) return null;
      const stub =
        'Promise.resolve(() => null)';
      return {
        code: code
          .replace(/import\(['"]\.\.\/pages\/FeatureFoundations['"]\)\.then\(\(m\)\s*=>\s*m\.MonitoringPage\)/g, stub)
          .replace(/import\(['"]\.\.\/pages\/AnalyticsPage['"]\)\.then\(\(m\)\s*=>\s*m\.AnalyticsPage\)/g, stub)
          .replace(/import\(['"]\.\.\/pages\/PredictionsDiagnosticsPage['"]\)\.then\(\(m\)\s*=>\s*m\.PredictionsDiagnosticsPage\)/g, stub)
          .replace(/import\(['"]\.\.\/pages\/MaintenancePage['"]\)\.then\(\(m\)\s*=>\s*m\.MaintenancePage\)/g, stub)
          .replace(/import\(['"]\.\.\/pages\/SettingsPages['"]\)\.then\(\(m\)\s*=>\s*m\.EnergySettingsPage\)/g, stub)
          .replace(/import\(['"]\.\.\/pages\/SettingsPages['"]\)\.then\(\(m\)\s*=>\s*m\.UserManagementPage\)/g, stub)
          .replace(/import\(['"]\.\.\/pages\/SettingsPages['"]\)\.then\(\(m\)\s*=>\s*m\.StorageBackupPage\)/g, stub),
        map: null,
      };
    },
  };
}

export default defineConfig(({ mode }) => {
  const env = loadEnv(mode, '.', '');
  const enableMocks = mode !== 'production' && env.VITE_MOCK_MODE === 'true';
  const prodLite = mode === 'production' && env.VITE_PROD_LITE === 'true';
  const apiTarget = env.VITE_API_TARGET || 'https://tankview.local';

  return {
    base: '/',
    plugins: [stripDevMocksPlugin(enableMocks), stripProdLitePlugin(prodLite), preact(), tailwindcss()],
    define: {
      __ENABLE_MOCKS__: JSON.stringify(enableMocks),
      __APP_VERSION__: JSON.stringify('2.0.0-p18'),
      __PROD_LITE__: JSON.stringify(prodLite),
    },
    build: {
      outDir: 'dist',
      emptyOutDir: true,
      sourcemap: false,
      target: 'es2022',
      minify: 'esbuild',
      cssMinify: true,
      reportCompressedSize: true,
      rollupOptions: {
        output: {
          // Keep staged /www/.../*.gz paths <= 31 chars for ESP-IDF SPIFFS/LittleFS compatibility
          entryFileNames: 'a/i-[hash:6].js',
          chunkFileNames: 'a/c-[hash:6].js',
          assetFileNames: 'a/[hash:6].[ext]',
        },
      },
    },
    server: {
      port: 5173,
      strictPort: true,
      proxy: enableMocks
        ? undefined
        : {
            '/api': {
              target: apiTarget,
              changeOrigin: true,
              secure: false,
            },
            '/ws': {
              target: apiTarget.replace(/^http/, 'ws'),
              ws: true,
              changeOrigin: true,
              secure: false,
            },
          },
    },
  };
});

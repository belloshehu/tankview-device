import type { JSX } from 'preact';
import { useState } from 'preact/hooks';
import { FlaskConical, KeyRound, RotateCcw, ShieldOff, X } from 'lucide-preact';
import type { UserRole } from '../../types/auth';
import type { TankGeometryType } from '../../types/telemetry';
import { MOCK_SCENARIOS, type MockScenarioId } from '../../mocks/scenarios';
import { mockBackend } from '../../mocks/mockBackend';
import { initializeApplication } from '../../services/authService';
import { hydrateDashboardTelemetry } from '../../services/telemetryService';
import { pushToast } from '../../stores/toastStore';

export function MockDevToolbar(): JSX.Element | null {
  if (!__ENABLE_MOCKS__) return null;

  const [open, setOpen] = useState(false);
  const [scenario, setScenario] = useState<MockScenarioId>(mockBackend.getScenarioId());
  const [simLevel, setSimLevel] = useState(65);
  const [geometry, setGeometry] = useState<TankGeometryType>('VERTICAL_CYLINDER');

  const handleScenarioChange = async (next: MockScenarioId) => {
    setScenario(next);
    mockBackend.setScenario(next);
    pushToast('Simulation scenario active', 'info', next);
    if (next === 'session_expired' || next === 'unauthorized_viewer' || next === 'device_disconnected') {
      await initializeApplication();
    } else {
      await hydrateDashboardTelemetry(true);
    }
  };

  const handleRoleSwitch = async (role: UserRole) => {
    mockBackend.switchMockRole(role);
    await initializeApplication();
    pushToast('Mock role switched', 'info', `Active mock role: ${role}`);
  };

  if (!open) {
    return (
      <button
        type="button"
        onClick={() => setOpen(true)}
        class="fixed bottom-4 left-4 z-40 inline-flex items-center gap-1.5 rounded-full px-3 py-1.5 text-xs font-semibold shadow-md cursor-pointer"
        style={{ backgroundColor: 'var(--tv-estimated)', color: '#ffffff' }}
        title="Open development mock simulator (excluded from production builds)"
      >
        <FlaskConical size={14} aria-hidden="true" />
        <span>SIM: {scenario}</span>
      </button>
    );
  }

  return (
    <aside
      aria-label="Development mock simulator controls"
      class="fixed bottom-4 left-4 z-40 w-80 max-w-[calc(100vw-2rem)] rounded-xl border p-3.5 shadow-lg text-xs space-y-2.5"
      style={{
        backgroundColor: 'var(--tv-surface)',
        borderColor: 'var(--tv-estimated)',
        color: 'var(--tv-text)',
      }}
    >
      <div class="flex items-center justify-between">
        <span class="font-bold flex items-center gap-1.5" style={{ color: 'var(--tv-estimated-text)' }}>
          <FlaskConical size={14} aria-hidden="true" />
          Dev Simulator (Excluded in Prod)
        </span>
        <button
          type="button"
          onClick={() => setOpen(false)}
          aria-label="Collapse mock toolbar"
          class="p-1 rounded cursor-pointer"
          style={{ color: 'var(--tv-text-muted)' }}
        >
          <X size={14} aria-hidden="true" />
        </button>
      </div>

      <div>
        <label class="block font-medium mb-1" for="tv-mock-scenario">
          Scenario ({MOCK_SCENARIOS.length} presets)
        </label>
        <select
          id="tv-mock-scenario"
          value={scenario}
          onChange={(e) => void handleScenarioChange((e.currentTarget as HTMLSelectElement).value as MockScenarioId)}
          class="w-full rounded-lg border px-2 py-1.5 text-xs"
          style={{
            backgroundColor: 'var(--tv-surface-subtle)',
            borderColor: 'var(--tv-border-strong)',
            color: 'var(--tv-text)',
          }}
        >
          {MOCK_SCENARIOS.map((sc) => (
            <option key={sc.id} value={sc.id}>
              {sc.label}
            </option>
          ))}
        </select>
      </div>

      <div>
        <label class="flex items-center justify-between font-medium mb-1" for="tv-mock-level">
          <span>Simulated Depth Level</span>
          <span class="font-mono">{simLevel}%</span>
        </label>
        <input
          id="tv-mock-level"
          type="range"
          min={0}
          max={100}
          value={simLevel}
          onInput={(e) => {
            const v = Number((e.currentTarget as HTMLInputElement).value);
            setSimLevel(v);
            mockBackend.setSimulatedWaterLevel(v);
          }}
          class="w-full"
        />
      </div>

      <div>
        <label class="block font-medium mb-1" for="tv-mock-geom">
          Tank Geometry
        </label>
        <select
          id="tv-mock-geom"
          value={geometry}
          onChange={(e) => {
            const g = (e.currentTarget as HTMLSelectElement).value as TankGeometryType;
            setGeometry(g);
            mockBackend.setSimulatedTankGeometry(g);
            void hydrateDashboardTelemetry(false);
          }}
          class="w-full rounded-lg border px-2 py-1 text-xs"
          style={{
            backgroundColor: 'var(--tv-surface-subtle)',
            borderColor: 'var(--tv-border-strong)',
            color: 'var(--tv-text)',
          }}
        >
          <option value="VERTICAL_CYLINDER">Vertical Cylinder</option>
          <option value="RECTANGULAR">Rectangular</option>
          <option value="HORIZONTAL_CYLINDER">Horizontal Cylinder (Non-Linear)</option>
          <option value="CUSTOM_LOOKUP_TABLE">Custom Geometry</option>
        </select>
      </div>

      <div>
        <div class="font-medium mb-1">Quick Role Switch</div>
        <div class="grid grid-cols-2 gap-1.5">
          {(['ADMINISTRATOR', 'SERVICE_TECHNICIAN', 'OPERATOR', 'VIEWER'] as const).map((r) => (
            <button
              key={r}
              type="button"
              onClick={() => void handleRoleSwitch(r)}
              class="rounded-md border px-2 py-1 text-[11px] font-medium cursor-pointer truncate"
              style={{
                backgroundColor: 'var(--tv-surface-subtle)',
                borderColor: 'var(--tv-border)',
                color: 'var(--tv-text)',
              }}
            >
              {r}
            </button>
          ))}
        </div>
      </div>

      <div class="flex flex-wrap gap-1.5">
        <button
          type="button"
          onClick={() => {
            mockBackend.simulateDeviceRestart();
            pushToast('Simulated ESP32 Reboot', 'warning', 'bootId incremented.');
          }}
          class="inline-flex items-center gap-1 rounded-md border px-2 py-1 text-[11px] font-medium cursor-pointer"
          style={{ borderColor: 'var(--tv-border)', backgroundColor: 'var(--tv-surface-subtle)' }}
        >
          <RotateCcw size={12} aria-hidden="true" />
          Simulate Reboot
        </button>
        <button
          type="button"
          onClick={() => {
            mockBackend.triggerPhysicalAuth();
            pushToast('GLCD Challenge Active', 'info', `Dev challenge: ${mockBackend.getPhysicalChallengeHint()}`);
          }}
          class="inline-flex items-center gap-1 rounded-md border px-2 py-1 text-[11px] font-medium cursor-pointer"
          style={{ borderColor: 'var(--tv-border)', backgroundColor: 'var(--tv-surface-subtle)' }}
        >
          <KeyRound size={12} aria-hidden="true" />
          GLCD ({mockBackend.getPhysicalChallengeHint()})
        </button>
        <button
          type="button"
          onClick={() => {
            const next =
              mockBackend.getTransportMode() === 'TLS_ACTIVE'
                ? 'TLS_REQUIRED_UNPROVISIONED'
                : 'TLS_ACTIVE';
            mockBackend.setTransportMode(next);
            void initializeApplication();
          }}
          class="inline-flex items-center gap-1 rounded-md border px-2 py-1 text-[11px] font-medium cursor-pointer"
          style={{ borderColor: 'var(--tv-border)', backgroundColor: 'var(--tv-surface-subtle)' }}
        >
          <ShieldOff size={12} aria-hidden="true" />
          Toggle TLS
        </button>
      </div>
    </aside>
  );
}

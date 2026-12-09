import type { JSX } from 'preact';
import { useState } from 'preact/hooks';
import { RotateCcw } from 'lucide-preact';
import { trackedCommands } from '../stores/commandStore';
import { connectionStatus } from '../stores/connectionStore';
import { animationsActive } from '../stores/monitoringUiStore';
import {
  activeFaults,
  deviceConfig,
  predictionSummary,
  publicHome,
  pumpConfig,
  pumpStatus,
  safetyStatus,
  sensorStatus,
} from '../stores/telemetryStore';
import { requestFaultReset } from '../services/commandService';
import { Alert, Button, Card, PageHeader } from '../components/ui';
import {
  FillingProgress,
  PumpRuntimeCard,
  PumpVisualization,
  WaterFlowPipe,
} from '../components/monitoring/PumpAndFlow';
import { CommandStatus, PumpControlPanel } from '../components/controls/PumpControls';
import { FaultAlertBanner } from '../components/safety/SafetyWidgets';

export function PumpPage(): JSX.Element {
  const home = publicHome.value;
  const pump = pumpStatus.value;
  const pConfig = pumpConfig.value;
  const cfg = deviceConfig.value;
  const safety = safetyStatus.value;
  const faults = activeFaults.value;
  const sensor = sensorStatus.value;
  const pred = predictionSummary.value;
  const commands = trackedCommands.value;
  const conn = connectionStatus.value;
  const animEnabled = animationsActive.value;
  const [resetting, setResetting] = useState(false);

  const protectionActive = Boolean(
    safety?.lockoutActive || home?.health.category === 'PUMP_STOPPED_PROTECTION',
  );

  const handleResetProtection = async () => {
    setResetting(true);
    await requestFaultReset();
    setResetting(false);
  };

  return (
    <div class="space-y-5">
      <PageHeader
        title="Control"
        description="Choose Automatic, Manual, or Off mode and safely start or stop the pump."
      />

      {protectionActive && (
        <Alert variant="danger" title={home?.health.headline ?? 'Pump stopped for protection'}>
          <div class="flex flex-col sm:flex-row sm:items-center justify-between gap-3">
            <span>
              {home?.health.recommendedAction ??
                'Inspect the tank and water supply, then reset protection to allow pumping again.'}
            </span>
            <Button
              variant="secondary"
              size="sm"
              loading={resetting}
              onClick={() => void handleResetProtection()}
            >
              <RotateCcw size={14} aria-hidden="true" />
              Reset Protection
            </Button>
          </div>
        </Alert>
      )}

      {!protectionActive && <FaultAlertBanner safety={safety} faults={faults} />}

      <div class="grid grid-cols-1 lg:grid-cols-2 gap-5">
        <PumpControlPanel
          pump={pump}
          pumpConfig={pConfig}
          safety={safety}
          sensor={sensor}
          connectionStatus={conn}
        />

        <Card title="Pump Status">
          <div class="space-y-4">
            <PumpVisualization pump={pump} connectionStatus={conn} animationsEnabled={animEnabled} />
            <WaterFlowPipe
              pump={pump}
              connectionStatus={conn}
              faultActive={protectionActive}
              animationsEnabled={animEnabled}
            />
          </div>
        </Card>
      </div>

      <div class="grid grid-cols-1 lg:grid-cols-2 gap-5">
        <PumpRuntimeCard pump={pump} safety={safety} animationsEnabled={animEnabled} />
        <FillingProgress sensor={sensor} pump={pump} config={cfg} prediction={pred} />
      </div>

      {commands.length > 0 && <CommandStatus commands={commands} />}
    </div>
  );
}

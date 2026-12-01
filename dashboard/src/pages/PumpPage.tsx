import type { JSX } from 'preact';
import { trackedCommands } from '../stores/commandStore';
import { connectionStatus } from '../stores/connectionStore';
import { animationsActive } from '../stores/monitoringUiStore';
import {
  activeFaults,
  deviceConfig,
  predictionSummary,
  pumpConfig,
  pumpStatus,
  safetyStatus,
  sensorStatus,
} from '../stores/telemetryStore';
import { Card, PageHeader } from '../components/ui';
import {
  FillingProgress,
  PumpRuntimeCard,
  PumpVisualization,
  WaterFlowPipe,
} from '../components/monitoring/PumpAndFlow';
import { CommandStatus, PumpControlPanel } from '../components/controls/PumpControls';
import { FaultAlertBanner } from '../components/safety/SafetyWidgets';

export function PumpPage(): JSX.Element {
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

  return (
    <div class="space-y-5">
      <PageHeader
        title="Pump Monitoring & Control"
        description="Authoritative pump state, bounded manual control, mode selection, and CommandGateway execution tracking."
      />

      <FaultAlertBanner safety={safety} faults={faults} />

      <div class="grid grid-cols-1 lg:grid-cols-2 gap-5">
        <Card title="Live Pump & Inlet Pipe">
          <div class="space-y-4">
            <PumpVisualization pump={pump} connectionStatus={conn} animationsEnabled={animEnabled} />
            <WaterFlowPipe
              pump={pump}
              connectionStatus={conn}
              faultActive={Boolean(safety?.lockoutActive)}
              animationsEnabled={animEnabled}
            />
          </div>
        </Card>

        <PumpControlPanel
          pump={pump}
          pumpConfig={pConfig}
          safety={safety}
          sensor={sensor}
          connectionStatus={conn}
        />
      </div>

      <div class="grid grid-cols-1 lg:grid-cols-2 gap-5">
        <PumpRuntimeCard pump={pump} safety={safety} animationsEnabled={animEnabled} />
        <FillingProgress sensor={sensor} pump={pump} config={cfg} prediction={pred} />
      </div>

      <CommandStatus commands={commands} />
    </div>
  );
}

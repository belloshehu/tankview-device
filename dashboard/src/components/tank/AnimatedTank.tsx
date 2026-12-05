import type { JSX } from 'preact';
import { useId } from 'preact/hooks';
import type {
  ConnectionStatus,
  FloatSwitchState,
  MeasurementSource,
  TankGeometryType,
} from '../../types/telemetry';
import { formatFloatState, formatNumber } from '../../utils/format';

export interface TankLevelScaleProps {
  x: number;
  topY: number;
  height: number;
  maxDepthMeters?: number | null;
}

export function TankLevelScale({
  x,
  topY,
  height,
  maxDepthMeters,
}: TankLevelScaleProps): JSX.Element {
  const ticks = [100, 75, 50, 25, 0];
  return (
    <g aria-hidden="true">
      {ticks.map((pct) => {
        const y = topY + height * (1 - pct / 100);
        const depthLabel =
          maxDepthMeters && maxDepthMeters > 0
            ? `${((pct / 100) * maxDepthMeters).toFixed(1)}m`
            : `${pct}%`;
        return (
          <g key={pct}>
            <line
              x1={x}
              y1={y}
              x2={x + 6}
              y2={y}
              stroke="var(--tv-text-muted)"
              stroke-width="1.2"
            />
            <text
              x={x - 4}
              y={y + 3.5}
              text-anchor="end"
              fill="var(--tv-text-muted)"
              font-size="9.5"
              font-family="ui-monospace, monospace"
            >
              {depthLabel}
            </text>
          </g>
        );
      })}
    </g>
  );
}

export interface TankUncertaintyBandProps {
  innerX: number;
  innerY: number;
  innerW: number;
  innerH: number;
  minPct: number | null;
  maxPct: number | null;
  isEstimated: boolean;
}

export function TankUncertaintyBand({
  innerX,
  innerY,
  innerW,
  innerH,
  minPct,
  maxPct,
  isEstimated,
}: TankUncertaintyBandProps): JSX.Element | null {
  if (minPct === null || maxPct === null || maxPct <= minPct) return null;
  const clampedMin = Math.max(0, Math.min(100, minPct));
  const clampedMax = Math.max(0, Math.min(100, maxPct));
  const yTop = innerY + innerH * (1 - clampedMax / 100);
  const yBot = innerY + innerH * (1 - clampedMin / 100);
  const bandH = Math.max(2, yBot - yTop);

  return (
    <g aria-hidden="true">
      <rect
        x={innerX}
        y={yTop}
        width={innerW}
        height={bandH}
        fill={isEstimated ? 'var(--tv-estimated)' : 'var(--tv-primary)'}
        fill-opacity="0.16"
      />
      <line
        x1={innerX}
        y1={yTop}
        x2={innerX + innerW}
        y2={yTop}
        stroke={isEstimated ? 'var(--tv-estimated)' : 'var(--tv-primary)'}
        stroke-width="1"
        stroke-dasharray="3 3"
        opacity="0.7"
      />
      <line
        x1={innerX}
        y1={yBot}
        x2={innerX + innerW}
        y2={yBot}
        stroke={isEstimated ? 'var(--tv-estimated)' : 'var(--tv-primary)'}
        stroke-width="1"
        stroke-dasharray="3 3"
        opacity="0.7"
      />
    </g>
  );
}

export interface TankWaterSurfaceProps {
  width: number;
  isEstimated: boolean;
  animated: boolean;
}

export function TankWaterSurface({
  width,
  isEstimated,
  animated,
}: TankWaterSurfaceProps): JSX.Element {
  const strokeColor = isEstimated ? 'var(--tv-estimated)' : 'var(--tv-primary)';
  const wavePath =
    'M 0 0 Q 20 -5 40 0 T 80 0 T 120 0 T 160 0 T 200 0 T 240 0 T 280 0 T 320 0 L 320 20 L 0 20 Z';

  return (
    <g aria-hidden="true">
      <g class={animated ? 'tv-wave-secondary' : ''}>
        <path
          d={wavePath}
          fill={strokeColor}
          fill-opacity={isEstimated ? '0.18' : '0.28'}
          transform="translate(0, -1)"
        />
      </g>
      <g class={animated ? 'tv-wave-primary' : ''}>
        <path
          d={wavePath}
          fill={strokeColor}
          fill-opacity={isEstimated ? '0.32' : '0.52'}
        />
        <line
          x1="0"
          y1="0"
          x2={width + 120}
          y2="0"
          stroke={strokeColor}
          stroke-width="1.5"
          stroke-dasharray={isEstimated ? '5 4' : undefined}
          opacity="0.85"
        />
      </g>
    </g>
  );
}

export interface AnimatedTankProps {
  geometry?: TankGeometryType;
  depthPct: number | null;
  volumePct?: number | null;
  volumeLiters?: number | null;
  capacityLiters?: number | null;
  depthMeters?: number | null;
  tankHeightMeters?: number | null;
  minPct?: number | null;
  maxPct?: number | null;
  source: MeasurementSource;
  isFloatOnly?: boolean;
  floatSwitchState?: FloatSwitchState | null;
  connectionStatus: ConnectionStatus;
  sensorFaulty?: boolean;
  stale?: boolean;
  inletActive?: boolean;
  animationsEnabled: boolean;
}

function geometryLabel(g: TankGeometryType): string {
  switch (g) {
    case 'VERTICAL_CYLINDER':
      return 'Vertical Cylinder';
    case 'RECTANGULAR':
      return 'Rectangular Tank';
    case 'HORIZONTAL_CYLINDER':
      return 'Horizontal Cylinder';
    case 'CUSTOM_LOOKUP_TABLE':
      return 'Custom Geometry';
    case 'UNCONFIGURED':
    default:
      return 'Standard Tank';
  }
}

export function AnimatedTank({
  geometry = 'VERTICAL_CYLINDER',
  depthPct,
  volumePct,
  volumeLiters,
  capacityLiters,
  depthMeters,
  tankHeightMeters,
  minPct = null,
  maxPct = null,
  source,
  isFloatOnly = false,
  floatSwitchState = null,
  connectionStatus,
  sensorFaulty = false,
  stale = false,
  inletActive = false,
  animationsEnabled,
}: AnimatedTankProps): JSX.Element {
  const uid = useId();
  const clipId = `tv-tank-clip-${uid}`;
  const hatchId = `tv-tank-hatch-${uid}`;
  const gradId = `tv-tank-grad-${uid}`;
  const glassId = `tv-tank-glass-${uid}`;

  const isDisconnected = connectionStatus === 'DISCONNECTED' || connectionStatus === 'SESSION_EXPIRED';
  const isEstimated = source === 'ESTIMATED';
  const hasValidFill = !isFloatOnly && !sensorFaulty && depthPct !== null && Number.isFinite(depthPct);
  const clampedDepth = hasValidFill ? Math.max(0, Math.min(100, depthPct)) : 0;

  // Inner tank bounding box inside 260x210 viewBox
  const innerX = geometry === 'HORIZONTAL_CYLINDER' ? 42 : 58;
  const innerY = geometry === 'HORIZONTAL_CYLINDER' ? 54 : 36;
  const innerW = geometry === 'HORIZONTAL_CYLINDER' ? 176 : 144;
  const innerH = geometry === 'HORIZONTAL_CYLINDER' ? 116 : 146;

  // Compositor-only translateY offset from bottom of inner tank
  const fillOffsetY = innerH * (1 - clampedDepth / 100);
  const waveAnimated = animationsEnabled && !isDisconnected && !stale && hasValidFill && clampedDepth > 1 && clampedDepth < 99;

  const tankShapeElement = () => {
    switch (geometry) {
      case 'HORIZONTAL_CYLINDER':
        return (
          <rect
            x={innerX}
            y={innerY}
            width={innerW}
            height={innerH}
            rx={innerH / 2}
            ry={innerH / 2}
          />
        );
      case 'RECTANGULAR':
        return <rect x={innerX} y={innerY} width={innerW} height={innerH} rx="6" />;
      case 'CUSTOM_LOOKUP_TABLE':
        return (
          <path
            d={`M ${innerX + 12} ${innerY} L ${innerX + innerW - 12} ${innerY} L ${innerX + innerW} ${innerY + innerH - 12} Q ${innerX + innerW} ${innerY + innerH} ${innerX + innerW - 12} ${innerY + innerH} L ${innerX + 12} ${innerY + innerH} Q ${innerX} ${innerY + innerH} ${innerX} ${innerY + innerH - 12} Z`}
          />
        );
      case 'VERTICAL_CYLINDER':
      default:
        return <rect x={innerX} y={innerY} width={innerW} height={innerH} rx="18" />;
    }
  };

  const accessibleSummary = isDisconnected
    ? 'Tank visualization: controller disconnected; live telemetry unavailable.'
    : isFloatOnly
      ? `Float switch tank visualization: ${formatFloatState(floatSwitchState)}. Continuous water percentage is not measured.`
      : sensorFaulty || !hasValidFill
        ? 'Tank visualization: water level unknown or sensor faulty.'
        : `${geometryLabel(geometry)} water level at ${formatNumber(clampedDepth, 1)} percent depth` +
          (volumePct !== null && volumePct !== undefined && Math.abs(volumePct - clampedDepth) >= 0.5
            ? ` (${formatNumber(volumePct, 1)} percent volume)`
            : '') +
          (volumeLiters !== null && volumeLiters !== undefined ? `, ${formatNumber(volumeLiters, 0)} liters` : '') +
          `, source: ${source}.`;

  const showNonLinearDiff =
    hasValidFill &&
    volumePct !== null &&
    volumePct !== undefined &&
    Math.abs(volumePct - clampedDepth) >= 0.5;

  return (
    <div class={`flex flex-col items-center ${animationsEnabled ? '' : 'tv-anim-paused'}`}>
      <svg
        viewBox="0 0 260 210"
        class="w-full max-w-[270px] h-auto select-none"
        role="img"
        aria-label={accessibleSummary}
      >
        <defs>
          <clipPath id={clipId}>{tankShapeElement()}</clipPath>
          <pattern id={hatchId} width="10" height="10" patternUnits="userSpaceOnUse" patternTransform="rotate(45)">
            <rect width="10" height="10" fill="var(--tv-estimated)" fill-opacity="0.22" />
            <line x1="0" y1="0" x2="0" y2="10" stroke="var(--tv-estimated)" stroke-width="2.5" stroke-opacity="0.45" />
          </pattern>
          <linearGradient id={gradId} x1="0" y1="0" x2="0" y2="1">
            <stop offset="0%" stop-color="var(--tv-primary)" stop-opacity="0.68" />
            <stop offset="100%" stop-color="var(--tv-primary)" stop-opacity="0.88" />
          </linearGradient>
          <linearGradient id={glassId} x1="0" y1="0" x2="1" y2="0">
            <stop offset="0%" stop-color="#ffffff" stop-opacity="0.22" />
            <stop offset="35%" stop-color="#ffffff" stop-opacity="0.06" />
            <stop offset="100%" stop-color="#ffffff" stop-opacity="0" />
          </linearGradient>
        </defs>

        {/* Inlet Pipe (top-left) */}
        <path
          d={`M 10 ${innerY + 14} H ${innerX + 14} V ${innerY + 26}`}
          fill="none"
          stroke={inletActive ? 'var(--tv-primary)' : 'var(--tv-border-strong)'}
          stroke-width="6"
          stroke-linecap="round"
          stroke-linejoin="round"
        />
        {/* Outlet Pipe (bottom-right) */}
        <path
          d={`M ${innerX + innerW} ${innerY + innerH - 18} H 250`}
          fill="none"
          stroke="var(--tv-border-strong)"
          stroke-width="6"
          stroke-linecap="round"
        />

        {/* Tank Lid */}
        <rect
          x={innerX + innerW * 0.25}
          y={innerY - 11}
          width={innerW * 0.5}
          height="10"
          rx="4"
          fill="var(--tv-text-muted)"
          fill-opacity="0.16"
          stroke="var(--tv-border-strong)"
          stroke-width="2"
        />

        {/* Transparent Tank Body (subtle gray tint to indicate transparency) */}
        <g fill="var(--tv-text-muted)" fill-opacity="0.12" stroke="none">
          {tankShapeElement()}
        </g>

        {/* Clipped Interior Water, Uncertainty, or Float Switch */}
        <g clip-path={`url(#${clipId})`}>
          {hasValidFill && (
            <>
              <g
                class="tv-water-level-group"
                style={{ transform: `translateY(${innerY + fillOffsetY}px)` }}
              >
                <rect
                  x={innerX - 4}
                  y="0"
                  width={innerW + 8}
                  height={innerH + 24}
                  fill={isEstimated ? `url(#${hatchId})` : `url(#${gradId})`}
                />
                <TankWaterSurface
                  width={innerW}
                  isEstimated={isEstimated}
                  animated={waveAnimated}
                />
              </g>
              <TankUncertaintyBand
                innerX={innerX}
                innerY={innerY}
                innerW={innerW}
                innerH={innerH}
                minPct={minPct}
                maxPct={maxPct}
                isEstimated={isEstimated}
              />
            </>
          )}

          {/* Dedicated Float Switch Internal Threshold Marker (NO invented % fill!) */}
          {isFloatOnly && !sensorFaulty && (
            <g aria-hidden="true">
              <line
                x1={innerX}
                y1={innerY + 34}
                x2={innerX + innerW}
                y2={innerY + 34}
                stroke="var(--tv-primary)"
                stroke-width="2"
                stroke-dasharray="5 4"
              />
              <line
                x1={innerX + innerW / 2}
                y1={innerY}
                x2={innerX + innerW / 2}
                y2={floatSwitchState === 'THRESHOLD_REACHED' ? innerY + 32 : innerY + 56}
                stroke="var(--tv-text-muted)"
                stroke-width="2"
              />
              <circle
                cx={innerX + innerW / 2}
                cy={floatSwitchState === 'THRESHOLD_REACHED' ? innerY + 34 : innerY + 58}
                r="10"
                fill={
                  floatSwitchState === 'THRESHOLD_REACHED'
                    ? 'var(--tv-success)'
                    : floatSwitchState === 'BELOW_THRESHOLD'
                      ? 'var(--tv-warning)'
                      : 'var(--tv-border-strong)'
                }
                stroke="var(--tv-surface)"
                stroke-width="2.5"
              />
            </g>
          )}

          {/* Subtle glass reflection streak to reinforce transparent wall */}
          <rect
            x={innerX}
            y={innerY}
            width={innerW * 0.28}
            height={innerH}
            fill={`url(#${glassId})`}
            pointer-events="none"
          />
        </g>

        {/* Tank Outer Outline */}
        <g
          fill="none"
          stroke={
            sensorFaulty
              ? 'var(--tv-danger)'
              : stale || isDisconnected
                ? 'var(--tv-warning)'
                : 'var(--tv-border-strong)'
          }
          stroke-width="2.5"
        >
          {tankShapeElement()}
        </g>

        {/* Scale Marks on Left (only for continuous/discrete level sensors) */}
        {!isFloatOnly && (
          <TankLevelScale
            x={innerX - 6}
            topY={innerY}
            height={innerH}
            maxDepthMeters={tankHeightMeters}
          />
        )}

        {/* Center Authoritative Text Readout */}
        <g aria-hidden="true">
          <rect
            x={innerX + innerW / 2 - 54}
            y={innerY + innerH / 2 - 22}
            width="108"
            height="44"
            rx="10"
            fill="var(--tv-surface)"
            fill-opacity="0.82"
            stroke="var(--tv-border)"
            stroke-width="1"
          />
          <text
            x={innerX + innerW / 2}
            y={innerY + innerH / 2 - 2}
            text-anchor="middle"
            fill="var(--tv-text)"
            font-size="15"
            font-weight="700"
          >
            {isDisconnected
              ? 'OFFLINE'
              : sensorFaulty
                ? 'FAULT'
                : isFloatOnly
                  ? floatSwitchState === 'THRESHOLD_REACHED'
                    ? 'HIGH / FULL'
                    : floatSwitchState === 'BELOW_THRESHOLD'
                      ? 'BELOW HIGH'
                      : 'UNKNOWN'
                  : hasValidFill
                    ? `${formatNumber(clampedDepth, 1)}%`
                    : 'UNKNOWN'}
          </text>
          <text
            x={innerX + innerW / 2}
            y={innerY + innerH / 2 + 14}
            text-anchor="middle"
            fill={isEstimated ? 'var(--tv-estimated-text)' : 'var(--tv-text-muted)'}
            font-size="9.5"
            font-weight="600"
          >
            {isDisconnected
              ? 'No controller link'
              : sensorFaulty
                ? 'Sensor invalid'
                : isFloatOnly
                  ? 'Float threshold only'
                  : hasValidFill
                    ? isEstimated
                      ? 'ESTIMATED (ADVISORY)'
                      : volumeLiters !== null && volumeLiters !== undefined
                        ? `${formatNumber(volumeLiters, 0)} L${capacityLiters ? ` / ${formatNumber(capacityLiters, 0)} L` : ''}`
                        : depthMeters !== null && depthMeters !== undefined
                          ? `Depth ${formatNumber(depthMeters, 2)} m`
                          : 'Measured level'
                    : 'Level unavailable'}
          </text>
        </g>

        {/* Bottom Geometry Tag */}
        <text
          x="130"
          y="202"
          text-anchor="middle"
          fill="var(--tv-text-muted)"
          font-size="10"
        >
          {geometryLabel(geometry)}
          {showNonLinearDiff && volumePct !== null && volumePct !== undefined
            ? ` · Depth ${formatNumber(clampedDepth, 1)}% ≠ Vol ${formatNumber(volumePct, 1)}%`
            : ''}
        </text>
      </svg>

      {/* Screen-reader authoritative description */}
      <p class="visually-hidden">{accessibleSummary}</p>
    </div>
  );
}

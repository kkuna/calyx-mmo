import { BEACONS } from '@calyx/shared/arena';
import type { ChatChannel, ChatLine, Member, Phase, SessionView } from '@calyx/shared/protocol';
import type { FittingView, Outfit } from '../engine/fitting';

export type { ChatChannel, ChatLine, Member, Phase, SessionView };

export type QualityLevel = 'low' | 'medium' | 'high';

export interface Settings {
  sensitivity: number;
  invertY: boolean;
  audio: boolean;
  quality: QualityLevel;
}

export interface HudData {
  ready: boolean;
  error: string;
  locked: boolean;
  stamina: number;
  yaw: number;
  targetBearing: number;
  target: number;
  distance: number;
  collected: number;
  settings: Settings;
  fitting: Outfit | null;
  fittingView: FittingView;
  nearLoom: boolean;
  session: SessionView | null;
  chat: readonly ChatLine[];
}

export interface HudActions {
  play(): void;
  release(): void;
  reset(): void;
  configure(patch: Partial<Settings>): void;
  fit(crown: boolean, guards: boolean): void;
  turn(direction: -1 | 1): void;
  inspect?(view: FittingView): void;
  closeFitting(keep: boolean): void;
  sendChat?(channel: ChatChannel, text: string): void;
  retryConnection?(): void;
  setTyping?(typing: boolean): void;
}

export interface HudHandle {
  update(patch: Partial<HudData>): void;
  dispose(): void;
}

export interface NoticeState {
  id: number;
  kind: 'relay' | 'complete' | 'reset';
  target: number;
  collected: number;
}

export const TOTAL_RELAYS = BEACONS.length;
// In BEACONS order. The trail can be completed in either direction.
export const RELAY_GUIDE = [
  { area: 'Meadow', hint: 'Look for the light on the meadow path.' },
  { area: 'Creek bend', hint: 'Follow the bank toward the broken arches.' },
  { area: 'High terrace', hint: 'Climb the stone steps below the ring.' },
];
export const MIN_SENSITIVITY = 0.2;
export const MAX_SENSITIVITY = 2.0;
export const DEFAULT_SENSITIVITY = 1.0;

export function clamp(value: number, min: number, max: number): number {
  if (!Number.isFinite(value)) return min;
  return Math.min(max, Math.max(min, value));
}

export function normalizeAngle(rad: number): number {
  if (!Number.isFinite(rad)) return 0;
  let wrapped = (rad + Math.PI) % (Math.PI * 2);
  if (wrapped < 0) wrapped += Math.PI * 2;
  return wrapped - Math.PI;
}

export function normalizeQuality(value: unknown, fallback: QualityLevel = 'medium'): QualityLevel {
  if (value === 'low' || value === 'medium' || value === 'high') {
    return value;
  }
  return fallback;
}

export function normalizeSettings(input?: Partial<Settings>, base?: Settings): Settings {
  const fallback: Settings = base ?? {
    sensitivity: DEFAULT_SENSITIVITY,
    invertY: false,
    audio: true,
    quality: 'medium',
  };

  const rawSensitivity =
    typeof input?.sensitivity === 'number' && Number.isFinite(input.sensitivity)
      ? input.sensitivity
      : fallback.sensitivity;

  return {
    sensitivity: Math.round(clamp(rawSensitivity, MIN_SENSITIVITY, MAX_SENSITIVITY) * 100) / 100,
    invertY: typeof input?.invertY === 'boolean' ? input.invertY : fallback.invertY,
    audio: typeof input?.audio === 'boolean' ? input.audio : fallback.audio,
    quality: normalizeQuality(input?.quality, fallback.quality),
  };
}

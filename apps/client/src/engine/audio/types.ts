import type { CombatFrame } from '@calyx/shared/combat-types';

export interface CalyxAudio {
  setActive(active: boolean): void;
  listen(x: number, z: number, yaw: number, attention: number, effort: number): void;
  update(
    dt: number,
    speed: number,
    grounded: boolean,
    roll: number,
    verticalSpeed: number,
    onStone: boolean,
    inWater?: boolean,
    path?: number,
  ): void;
  footstep(side: -1 | 1, speed: number, onStone: boolean, inWater: boolean, path?: number): void;
  relay(completed: boolean, step: number): void;
  combat(frame: CombatFrame, selfId: string): void;
  reset(): void;
  dispose(): void;
}

export interface SampleSpec {
  readonly file: string;
  readonly trim: number;
}

export interface LoadedSample {
  buffer: AudioBuffer | null;
  readonly trim: number;
}

export interface SampleLibrary {
  readonly stepGrass: readonly LoadedSample[];
  readonly stepTrail: readonly LoadedSample[];
  readonly stepStone: readonly LoadedSample[];
  readonly stepWater: readonly LoadedSample[];
  readonly landWater: readonly LoadedSample[];
  readonly relayCatch: readonly LoadedSample[];
  readonly cloth: readonly LoadedSample[];
  readonly lift: readonly LoadedSample[];
}

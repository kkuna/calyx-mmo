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
  ): void;
  footstep(side: -1 | 1, speed: number, onStone: boolean, inWater: boolean): void;
  relay(completed: boolean, step: number): void;
  dispose(): void;
}

export type SampleBankId =
  | 'stepGrass'
  | 'stepStone'
  | 'stepWater'
  | 'landWater'
  | 'impactSoft'
  | 'impactHeavy'
  | 'cloth';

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
  readonly stepStone: readonly LoadedSample[];
  readonly stepWater: readonly LoadedSample[];
  readonly landWater: readonly LoadedSample[];
  readonly impactSoft: readonly LoadedSample[];
  readonly impactHeavy: readonly LoadedSample[];
  readonly cloth: readonly LoadedSample[];
}

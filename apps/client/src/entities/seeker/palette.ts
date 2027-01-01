import { KIND, surface } from './geometry';
import type { Surface } from './geometry';

/**
 * One muted field palette shared by the body and the painted cloth. The opening view is back-lit,
 * so leathers and wools sit in the mid-tones: anything darker turns to mud on the shaded side.
 */
export const OXBLOOD = 0x80352c;
export const OXBLOOD_DEEP = 0x521f1d;
export const OCHRE = 0xb98a3e;
export const BONE = 0xd2c3a2;
export const TEAL = 0x56655e;

const { bone, cloth, cord, hair, leather, metal, plain, skin } = KIND;

export const M = {
  oxblood: surface(OXBLOOD, cloth, 0.9),
  oxbloodDeep: surface(OXBLOOD_DEEP, cloth, 0.92),
  oxbloodHide: surface(0x7d3a31, leather, 0.66),
  ochre: surface(OCHRE, cloth, 0.84),
  ochreDull: surface(0x8f6c38, cloth, 0.88),
  ochreCord: surface(0xa98143, cord, 0.84),
  teal: surface(TEAL, cloth, 0.9),
  tealDeep: surface(0x394d4a, cloth, 0.92),
  linen: surface(0xa99c80, cloth, 0.92),
  wool: surface(0x665c4f, cloth, 0.95),
  woolDark: surface(0x433c35, cloth, 0.95),
  bone: surface(BONE, bone, 0.58),
  boneShade: surface(0xa8946f, bone, 0.66),
  leather: surface(0x85644a, leather, 0.66),
  leatherDark: surface(0x5c4637, leather, 0.7),
  leatherLight: surface(0xad8d66, leather, 0.68),
  hide: surface(0x988667, leather, 0.82),
  sole: surface(0x2f2823, leather, 0.9),
  hemp: surface(0xb09a70, cord, 0.9),
  sinew: surface(0xcdbb95, cord, 0.8),
  wood: surface(0x5f3d27, hair, 0.55),
  woodLight: surface(0x94683f, hair, 0.55),
  steel: surface(0x626e73, metal, 0.44, 0.7),
  steelDark: surface(0x3a4347, metal, 0.5, 0.6),
  brass: surface(0xa67c43, metal, 0.42, 0.75),
  /** Salvaged machine shell: enamel worn through to metal. */
  verdigris: surface(0x587f74, metal, 0.52, 0.28),
  verdigrisPale: surface(0x8dab9b, metal, 0.52, 0.25),
  copper: surface(0xb96a40, metal, 0.4, 0.7),
  copperPale: surface(0xd08f62, metal, 0.36, 0.7),
  copperDeep: surface(0x6e4029, metal, 0.5, 0.6),
  enamel: surface(0x1e5c5f, metal, 0.34, 0.12),
  /** Creek reed, split and dried pale or steeped in petrol dye. */
  ivoryReed: surface(0xdccda8, bone, 0.6),
  petrol: surface(0x255f62, leather, 0.5),
  petrolDeep: surface(0x1b484b, leather, 0.55),
  bulrush: surface(0x6b4028, cloth, 0.9),
  skin: surface(0xa9714f, skin, 0.58),
  skinShade: surface(0x94593f, skin, 0.62),
  lip: surface(0x95574a, skin, 0.5),
  brow: surface(0x33231b, hair, 0.7),
  browDark: surface(0x2a1a16, plain, 0.8),
  glint: surface(0xfff4e0, plain, 0.2, 0, 0.5),
  hair: surface(0x45332a, hair, 0.5),
  hairDeep: surface(0x38291f, hair, 0.58),
  hairLight: surface(0x564033, hair, 0.48),
  eye: surface(0xb9aea0, plain, 0.32),
  iris: surface(0x5b4a33, plain, 0.2),
  pupil: surface(0x0c0a0a, plain, 0.15),
  glow: surface(0x2fe0cf, plain, 0.35, 0, 2.3),
  glowSoft: surface(0x2fd0c2, plain, 0.4, 0, 0.5),
} satisfies Record<string, Surface>;

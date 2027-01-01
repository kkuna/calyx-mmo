/** What makes one Seeker a different person from the next, and how a name picks it. */

/**
 * Changes to the sculpted face. Lengths are metres, angles radians and the rest fractions, all zero in the sculpt.
 * `LIMIT` is as far as each goes before skin folds or a feature stops looking like part of its face.
 */
export const LIMIT = {
  /** Breadth across the angles of the jaw. */
  jaw: 0.14,
  /** Breadth of the chin, and how far it stands forward. */
  chin: 0.24,
  chinOut: 0.0045,
  /** Stretch of everything below the eyes. */
  length: 0.07,
  /** Cheekbones outward, and the flesh below them. */
  cheek: 0.0044,
  soft: 0.0055,
  noseWide: 0.27,
  /** Drop of the tip, its reach, and the height of the bridge. */
  noseLong: 0.0038,
  noseOut: 0.0044,
  bridge: 0.0037,
  mouth: 0.13,
  lips: 0.3,
  /** Lift of the corners of the mouth. */
  smile: 0.0024,
  /** Each eye away from the nose, its size, and the lift of its outer corner. */
  eyeGap: 0.0018,
  eyeSize: 0.085,
  eyeTilt: 0.13,
  /** Rest of the upper lid, on the hinge that blinks it. */
  lid: 0.085,
  /** Height, slope toward the temple, arch, thickness and length toward the nose of the brows, and the bone under them. */
  brow: 0.003,
  browTilt: 0.0034,
  browArch: 0.0024,
  browFull: 0.46,
  browGap: 0.0035,
  ridge: 0.0022,
} as const;

export type Feature = keyof typeof LIMIT;
/** Each feature from -1 to 1 of its limit. */
export type Face = Record<Feature, number>;

const plain = Object.fromEntries(Object.keys(LIMIT).map((k) => [k, 0])) as Face;
const face = (f: Partial<Face>): Face => ({ ...plain, ...f });

/** Whole faces, modelled together so their parts belong to each other. */
export const FACES: readonly Face[] = [
  // Broad and warm: full cheeks and mouth, low bridge.
  face({ smile: 0.8, browTilt: -0.8, jaw: 0.45, soft: 0.7, cheek: 0.3, noseWide: 0.9, bridge: -0.6, lips: 0.85, mouth: 0.6, browFull: 0.25, brow: 0.3, eyeGap: 0.5 }),
  // Long and fine: high bridge, narrow jaw, thin level brows.
  face({ jaw: -0.75, length: 0.9, cheek: 0.55, soft: -0.6, noseOut: 0.7, noseLong: 0.6, noseWide: -0.5, bridge: 0.8, lips: -0.6, chin: -0.3, browFull: -1, browTilt: -0.45, eyeGap: -0.5, smile: 0.1 }),
  // Heart shaped: wide cheekbones, small chin, open eyes.
  face({ jaw: -0.95, chin: -0.85, length: -0.3, cheek: 0.9, soft: 0.1, noseWide: -0.65, noseLong: -0.8, bridge: -0.2, eyeSize: 1, eyeTilt: 0.35, lips: 0.5, mouth: -0.4, brow: 0.8, browArch: 0.9, browFull: -0.85, browTilt: -0.65, smile: 0.5 }),
  // Square: strong chin, heavy level brows over set-back eyes.
  face({ jaw: 1, chin: 0.9, chinOut: 0.7, soft: -0.4, noseWide: 0.25, bridge: 0.5, noseOut: 0.2, lips: -0.7, mouth: 0.4, eyeSize: -0.6, lid: 0.35, ridge: 1, brow: -0.3, browTilt: -0.45, browFull: 0.65, browArch: -0.8, smile: 0.2 }),
  // Round and young: short below the eyes, soft cheeks, small lifted nose.
  face({ length: -1, soft: 1, jaw: 0.25, chin: -0.4, chinOut: -0.6, cheek: -0.3, noseWide: 0.3, noseLong: -1, noseOut: -0.4, bridge: -0.5, eyeSize: 0.8, eyeGap: 0.3, lips: 0.2, mouth: -0.5, brow: 0.9, browTilt: -1, browFull: -0.35, smile: 1 }),
  // Aquiline: a long proud nose, hollow cheeks, swept brows.
  face({ cheek: 1, soft: -0.9, jaw: -0.2, length: 0.35, noseLong: 0.8, noseOut: 0.5, bridge: 0.9, noseWide: -0.1, eyeTilt: 0.6, eyeGap: -0.6, browTilt: -0.1, browArch: 0.6, browFull: -0.15, smile: 0.25, chinOut: 0.4, lips: -0.1 }),
  // Broad high cheekbones, low bridge, hooded almond eyes.
  face({ cheek: 1, soft: 0.5, jaw: 0.35, chin: -0.4, length: -0.1, bridge: -1, noseOut: -0.7, noseWide: 0.35, eyeTilt: 0.85, lid: 0.6, browTilt: -0.9, smile: 0.6, eyeGap: 0.9, eyeSize: -0.2, browArch: -0.5, browFull: -0.6, brow: 0.6, lips: 0.25 }),
  // Tall and strong: long jaw, wide nose, full mouth, brows that slope kindly.
  face({ length: 0.85, jaw: 0.45, chin: 0.5, chinOut: 0.9, noseWide: 0.8, noseLong: 0.3, bridge: 0.1, lips: 1, mouth: 0.3, cheek: 0.4, soft: -0.3, lid: 0.3, smile: 0.45, browTilt: -1, browFull: 0.35, eyeSize: 0.1, ridge: 0.3 }),
];

/** Hair dyes of nobody: every colour here grows. */
const HAIR = {
  black: 0x1d1817, umber: 0x45332a, chestnut: 0x5c3b2b, auburn: 0x77432b, copper: 0x9c5b31, honey: 0x9c7042, flax: 0xb89a68, ash: 0x85705a, silver: 0xa3a09a,
} as const;

/** Linear iris colour round the pupil and toward the rim. */
const IRIS = {
  dark: [[0.05, 0.02, 0.008], [0.022, 0.011, 0.006]],
  hazel: [[0.115, 0.046, 0.014], [0.05, 0.037, 0.017]],
  amber: [[0.2, 0.082, 0.016], [0.105, 0.044, 0.012]],
  green: [[0.105, 0.075, 0.022], [0.04, 0.072, 0.036]],
  blue: [[0.085, 0.105, 0.1], [0.035, 0.078, 0.125]],
  grey: [[0.1, 0.105, 0.1], [0.06, 0.078, 0.09]],
} as const;
export type Iris = (typeof IRIS)[keyof typeof IRIS];

interface Complexion {
  skin: number;
  lip: number;
  hair: readonly (keyof typeof HAIR)[];
  iris: readonly (keyof typeof IRIS)[];
  /** How readily it freckles, 0 to 1. */
  freckles: number;
}

const COMPLEXIONS: readonly Complexion[] = [
  { skin: 0xc48f73, lip: 0xb26f62, hair: ['copper', 'auburn', 'flax', 'chestnut'], iris: ['blue', 'green', 'grey'], freckles: 1 },
  { skin: 0xc1906b, lip: 0xab695b, hair: ['honey', 'flax', 'umber', 'ash'], iris: ['hazel', 'blue', 'green'], freckles: 0.5 },
  { skin: 0xb5835c, lip: 0xa26153, hair: ['black', 'umber', 'chestnut'], iris: ['dark', 'hazel', 'amber'], freckles: 0 },
  { skin: 0xa9714f, lip: 0x985b4c, hair: ['black', 'chestnut', 'silver'], iris: ['hazel', 'green', 'dark'], freckles: 0.3 },
  { skin: 0x8c5a3b, lip: 0x854c40, hair: ['black', 'umber', 'auburn'], iris: ['dark', 'amber', 'grey'], freckles: 0 },
  { skin: 0x6b4330, lip: 0x6e4037, hair: ['black', 'umber', 'chestnut'], iris: ['dark', 'amber'], freckles: 0 },
  { skin: 0x4e3024, lip: 0x5c3832, hair: ['black', 'silver', 'umber'], iris: ['dark', 'hazel'], freckles: 0 },
];

/** Ways of wearing it. `tail` is the one modelled with the body. */
export const STYLES = ['tail', 'crop', 'bob', 'plait', 'puff', 'coil', 'half'] as const;
export type Style = (typeof STYLES)[number];

/** Pigment pressed on by thumb: two strokes, each [x, y, x, y] on the face in the bind pose. */
type Strokes = readonly [readonly number[], readonly number[]];
const MARKS: readonly Strokes[] = [
  // Under the left eye.
  [[-0.05, 1.652, -0.034, 1.6475], [-0.046, 1.644, -0.034, 1.6405]],
  // Lip to chin.
  [[-0.0035, 1.5795, -0.0035, 1.5635], [0.0035, 1.5795, 0.0035, 1.5635]],
  // Across the right cheekbone.
  [[0.03, 1.643, 0.05, 1.654], [0.034, 1.6365, 0.053, 1.647]],
];
/** Bone, ochre and petrol. Bone only shows on deeper skin; on fair skin it gives way to rust. */
const PIGMENT = [0xd2c3a2, 0xb0743a, 0x3f5f66] as const, RUST = 0x8a3f2c;

/** Wool dyes from the same muted field palette as the kit. */
export const DYES = [0x35595c, 0x505a38, 0x7a5c30, 0x52445a, 0x414f66, 0x6a5e52] as const;

export interface Traits {
  face: Face;
  skin: number;
  lip: number;
  hair: number;
  iris: Iris;
  freckles: number;
  style: Style;
  marks: { strokes: Strokes; colour: number } | null;
}

/** Spelling that looks the same on a nameplate is the same person. */
export const person = (name: string): string => name.normalize('NFKC').trim().replace(/\s+/g, ' ').toLowerCase();

/** Evenly spread numbers in 0..1, the same for the same text on every machine. */
export function draws(text: string): () => number {
  let hash = 2166136261;
  for (let i = 0; i < text.length; i++) hash = Math.imul(hash ^ text.charCodeAt(i), 16777619);
  return () => {
    hash = (hash + 0x6d2b79f5) | 0;
    let t = Math.imul(hash ^ (hash >>> 15), hash | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

/** Changing this makes strangers of everybody. */
const SEED = 'calyx-5721';

export function traitsOf(name: string, seed = SEED): Traits {
  const next = draws(`${seed}/${person(name)}`);
  const pick = <T>(from: readonly T[]): T => from[Math.floor(next() * from.length)]!;
  const base = pick(FACES), complexion = pick(COMPLEXIONS), style = pick(STYLES);
  const hair = pick(complexion.hair), iris = pick(complexion.iris);
  const freckled = next(), marked = next(), strokes = pick(MARKS), colour = pick(PIGMENT);
  // A little of their own on top, so two people with one face are still only alike.
  const own = Object.fromEntries((Object.keys(LIMIT) as Feature[]).map((k) => [k, Math.max(-1, Math.min(1, base[k] + (next() - 0.5) * 0.44))])) as Face;
  return {
    face: own, skin: complexion.skin, lip: complexion.lip, hair: HAIR[hair], iris: IRIS[iris], style,
    freckles: freckled < complexion.freckles * 0.75 ? 0.45 + 0.55 * (freckled / (complexion.freckles * 0.75)) : 0,
    marks: marked < 0.3 ? { strokes, colour: colour === PIGMENT[0] && complexion.skin > 0xb00000 ? RUST : colour } : null,
  };
}

export const dyeOf = (name: string, seed = SEED): number => DYES[Math.floor(draws(`${seed}/wool/${person(name)}`)() * DYES.length)]!;

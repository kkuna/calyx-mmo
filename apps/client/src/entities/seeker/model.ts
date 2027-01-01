import type * as THREE from 'three';
import { buildBelt } from './belt';
import { buildChest } from './chest';
import { buildCloak } from './cloak';
import { SkinnedMeshBuilder } from './geometry';
import { buildGloves } from './gloves';
import { buildHair, buildHead, buildHeadgear } from './head';
import { buildLegs } from './legs';
import { buildBlade, buildBow } from './weapons';

type Builder = (b: SkinnedMeshBuilder) => void;

/** The person beneath the gear. */
const BODY: readonly Builder[] = [buildHead, buildHair];

/** One builder per equipment slot; each depends only on the shared anatomy in `body.ts`. */
const OUTFIT = {
  head: buildHeadgear,
  chest: buildChest,
  gloves: buildGloves,
  legs: buildLegs,
  cloak: buildCloak,
  primary: buildBow,
  secondary: buildBlade,
  kit: buildBelt,
} satisfies Record<string, Builder>;

/** Bakes the Seeker into one skinned, vertex-coloured geometry. */
export function buildSeekerBody(): THREE.BufferGeometry {
  const b = new SkinnedMeshBuilder();
  for (const build of [...BODY, ...Object.values(OUTFIT)]) build(b);
  return b.build();
}
